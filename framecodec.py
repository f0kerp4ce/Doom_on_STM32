"""Packet parser and compression stages for the Nucleo frame link (the PC side of firmware/codec.c and link.c).

No pygame or serial here, so tests can import it. A stage has a decoder (needed by the viewer) and an encoder
(only used by the viewer's "what-if" table and by the tests, which compare it byte by byte with the C encoder).

To add a stage: pick an id (same number as in codec.h), write decode_x(data, ctx) and encode_x(data, ctx),
and add them to DECODERS / ENCODERS / NAMES.
"""
import numpy as np

W, H = 128, 64
FB_BYTES = W * H // 2            # 4096: 4 bits per pixel
SYNC = b"\xA5\x5A"
PKT_FRAME, PKT_PALETTE = 0x01, 0x02
MAX_STAGES = 4
MAX_PAYLOAD = FB_BYTES + FB_BYTES // 64 + 16

ST_NONE, ST_DELTA, ST_TRANSPOSE, ST_RLE = 0, 1, 2, 3
NAMES = {ST_DELTA: "DELTA", ST_TRANSPOSE: "TRANSPOSE", ST_RLE: "RLE"}
SHORT = {ST_DELTA: "D", ST_TRANSPOSE: "T", ST_RLE: "RLE"}


class NoReference(Exception):
    """A delta frame arrived but the previous frame is not known (a packet was lost): wait for a key frame."""


class Ctx:
    """State the stages share: the last decoded frame (the delta reference) and whether this frame is a key frame."""
    def __init__(self, ref=None, key=False):
        self.ref = ref
        self.key = key


# ---------------------------------------------------------------- nibble helpers
def unpack(frame: bytes) -> np.ndarray:
    """Packed bytes -> one value per pixel in storage order."""
    a = np.frombuffer(frame, dtype=np.uint8)
    out = np.empty(a.size * 2, dtype=np.uint8)
    out[0::2] = a & 0x0F
    out[1::2] = a >> 4
    return out


def pack(nib: np.ndarray) -> bytes:
    return (nib[0::2] | (nib[1::2] << 4)).astype(np.uint8).tobytes()


def image_of(frame: bytes) -> np.ndarray:
    """Row-major packed frame -> (H, W) array of palette indices."""
    return unpack(frame).reshape(H, W)


def frame_of(image: np.ndarray) -> bytes:
    return pack(np.ascontiguousarray(image, dtype=np.uint8).reshape(-1))


# ---------------------------------------------------------------- DELTA
def decode_delta(data: bytes, ctx: Ctx) -> bytes:
    if ctx.key:
        return data
    if ctx.ref is None:
        raise NoReference()
    return (np.frombuffer(data, np.uint8) ^ np.frombuffer(ctx.ref, np.uint8)).tobytes()


def encode_delta(data: bytes, ctx: Ctx) -> bytes:
    if ctx.key or ctx.ref is None:
        return data
    return (np.frombuffer(data, np.uint8) ^ np.frombuffer(ctx.ref, np.uint8)).tobytes()


# ---------------------------------------------------------------- TRANSPOSE
def encode_transpose(data: bytes, ctx: Ctx = None) -> bytes:
    """row by row (nibble y*W+x)  ->  column by column (nibble x*H+y)"""
    return pack(np.ascontiguousarray(unpack(data).reshape(H, W).T).reshape(-1))


def decode_transpose(data: bytes, ctx: Ctx = None) -> bytes:
    return pack(np.ascontiguousarray(unpack(data).reshape(W, H).T).reshape(-1))


# ---------------------------------------------------------------- RLE (PackBits)
def encode_rle(data: bytes, ctx: Ctx = None) -> bytes:
    """Same output as st_rle() in codec.c, but works on runs instead of bytes so it is fast enough for the viewer."""
    a = np.frombuffer(data, np.uint8)
    n = a.size
    if n == 0:
        return b""
    # run_at[i] = how many equal bytes start at i (to the end of that run)
    change = np.flatnonzero(a[1:] != a[:-1]) + 1
    edges = np.concatenate(([0], change, [n]))
    lens = np.diff(edges)
    run_at = np.repeat(lens, lens) - (np.arange(n) - np.repeat(edges[:-1], lens))
    long_runs = np.flatnonzero(run_at >= 3)           # positions where a run of 3 or more begins
    out = bytearray()
    i = 0
    while i < n:
        r = min(int(run_at[i]), 129)
        if r >= 2:
            out.append(0x80 | (r - 2))
            out.append(int(a[i]))
            i += r
        else:
            k = np.searchsorted(long_runs, i + 1)
            stop = int(long_runs[k]) if k < long_runs.size else n
            end = min(stop, i + 128, n)
            out.append(end - i - 1)
            out += a[i:end].tobytes()
            i = end
    return bytes(out)


def decode_rle(data: bytes, ctx: Ctx = None) -> bytes:
    out = bytearray()
    i, n = 0, len(data)
    while i < n:
        c = data[i]
        i += 1
        if c < 0x80:
            out += data[i:i + c + 1]
            i += c + 1
        else:
            out += bytes([data[i]]) * ((c & 0x7F) + 2)
            i += 1
    return bytes(out)


DECODERS = {ST_DELTA: decode_delta, ST_TRANSPOSE: decode_transpose, ST_RLE: decode_rle}
ENCODERS = {ST_DELTA: encode_delta, ST_TRANSPOSE: encode_transpose, ST_RLE: encode_rle}


def encode_pipeline(frame: bytes, ids, ctx: Ctx) -> bytes:
    for sid in ids:
        frame = ENCODERS[sid](frame, ctx)
    return frame


def decode_pipeline(payload: bytes, ids, ctx: Ctx) -> bytes:
    for sid in reversed(ids):
        payload = DECODERS[sid](payload, ctx)
    if len(payload) != FB_BYTES:
        raise ValueError(f"decoded frame has {len(payload)} bytes, expected {FB_BYTES}")
    return payload


def header_len(n_stages: int) -> int:
    """Bytes of a frame packet apart from the payload: sync 2, type, buttons, flags, seq, n, ids, len 2, xor"""
    return 2 + 1 + 1 + 1 + 1 + 1 + n_stages + 2 + 1


def pipeline_name(ids) -> str:
    return "+".join(NAMES.get(i, f"#{i}") for i in ids) if ids else "RAW"


# ---------------------------------------------------------------- packets
class Packet:
    def __init__(self, kind, **kw):
        self.kind = kind
        self.__dict__.update(kw)


def xor_of(b: bytes) -> int:
    return int(np.bitwise_xor.reduce(np.frombuffer(b, np.uint8))) if b else 0


class Parser:
    """Feed it bytes with feed(); iterate packets with packets(). Counts packets with a bad checksum in .bad."""
    def __init__(self):
        self.buf = bytearray()
        self.bad = 0

    def feed(self, data: bytes):
        self.buf += data

    def packets(self):
        buf = self.buf
        while True:
            i = buf.find(SYNC)
            if i < 0:
                del buf[:-1]                       # keep a lone A5 in case the 5A comes next
                return
            if i > 0:
                del buf[:i]
            if len(buf) < 3:
                return
            kind = buf[2]
            if kind == PKT_PALETTE:
                total = 2 + 1 + 48 + 1
                if len(buf) < total:
                    return
                body = bytes(buf[2:total - 1])
                if xor_of(body) == buf[total - 1]:
                    pal = np.frombuffer(body[1:], np.uint8).reshape(16, 3).copy()
                    del buf[:total]
                    yield Packet("palette", palette=pal)
                else:
                    self.bad += 1
                    del buf[:2]
            elif kind == PKT_FRAME:
                if len(buf) < 7:
                    return
                n = buf[6]
                if n > MAX_STAGES:
                    self.bad += 1
                    del buf[:2]
                    continue
                if len(buf) < 7 + n + 2:
                    return
                plen = buf[7 + n] | (buf[8 + n] << 8)
                if plen > MAX_PAYLOAD:
                    self.bad += 1
                    del buf[:2]
                    continue
                total = header_len(n) + plen
                if len(buf) < total:
                    return
                body = bytes(buf[2:total - 1])
                if xor_of(body) == buf[total - 1]:
                    pkt = Packet("frame", buttons=buf[3], key=bool(buf[4] & 1), seq=buf[5], ids=list(buf[7:7 + n]),
                                 payload=bytes(buf[9 + n:9 + n + plen]), wire=total)
                    del buf[:total]
                    yield pkt
                else:
                    self.bad += 1
                    del buf[:2]
            else:
                self.bad += 1
                del buf[:2]


class Receiver:
    """Parser + decoder + loss handling, the same logic the viewer uses.

    feed(bytes) returns a list of events:
        ("palette", ndarray(16,3))
        ("frame", frame_bytes, packet)       a frame was decoded (packet.ids, .key, .buttons, .wire)
        ("lost", reason)                     a frame could not be decoded; nothing is shown until a key frame arrives
    A damaged packet (bad checksum) or a gap in the frame counter throws away the delta reference, so frames that
    depend on it are not shown until the next key frame.
    """
    def __init__(self):
        self.parser = Parser()
        self.ref = None
        self.lost = 0
        self.last_seq = None

    @property
    def bad(self):
        return self.parser.bad

    def feed(self, data: bytes):
        events = []
        bad_before = self.parser.bad
        self.parser.feed(data)
        for pk in self.parser.packets():
            if self.parser.bad > bad_before:        # a damaged packet came before this one
                self.ref = None
                bad_before = self.parser.bad
            if pk.kind == "palette":
                events.append(("palette", pk.palette))
                continue
            if self.last_seq is not None and pk.seq != (self.last_seq + 1) & 0xFF:
                self.ref = None                      # a frame went missing: the delta reference is out of date
            self.last_seq = pk.seq
            try:
                frame = decode_pipeline(pk.payload, pk.ids, Ctx(self.ref, pk.key))
            except (NoReference, ValueError, IndexError) as e:
                self.lost += 1
                self.ref = None if isinstance(e, NoReference) else self.ref
                events.append(("lost", type(e).__name__))
                continue
            self.ref = frame
            events.append(("frame", frame, pk))
        if self.parser.bad > bad_before:
            self.ref = None
        return events
