#!/usr/bin/env python3
"""Checks the whole compression chain.

  python tests/codec_test.py [game_frames.bin]

1. The C encoder (firmware/codec.c, built for the PC) and the Python encoder (framecodec.py) give the SAME bytes
   for every pipeline, on synthetic frames and on real game frames.
2. Python decoding gives back the original frame, bit for bit.
3. Pipelines that are not allowed are refused.
4. Damaged or missing packets: the viewer logic shows no wrong picture and recovers at the next key frame.

game_frames.bin is optional: raw 4096 byte frames, one after the other (the scripted game run makes one).
"""
import os
import subprocess
import sys
import tempfile

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, ROOT)
import framecodec as fc  # noqa: E402

FW = os.path.join(ROOT, "firmware")
fails = 0


def check(cond, msg):
    global fails
    if not cond:
        print("FAIL:", msg)
        fails += 1


def build_c_side(tmp):
    exe = os.path.join(tmp, "codec_c_side")
    stub = os.path.join(tmp, "main.h")
    open(stub, "w").write("#pragma once\n#include <stdint.h>\ntypedef struct{int d;}UART_HandleTypeDef;\n")
    cmd = ["gcc", "-std=gnu11", "-O1", "-Wall", "-Wextra", "-I", tmp, "-I", FW,
           os.path.join(HERE, "codec_c_side.c"), os.path.join(FW, "codec.c"), "-o", exe]
    subprocess.run(cmd, check=True)
    return exe


def synthetic_frames():
    rng = np.random.default_rng(7)
    fr = []
    fr.append(np.zeros((64, 128), np.uint8))                                   # blank
    fr.append(np.full((64, 128), 15, np.uint8))                                # one colour
    fr.append(rng.integers(0, 16, (64, 128)).astype(np.uint8))                 # noise: RLE cannot help
    fr.append((np.indices((64, 128)).sum(axis=0) % 2 * 9).astype(np.uint8))    # checkerboard
    g = np.zeros((64, 128), np.uint8); g[:, :] = (np.arange(128) // 8)[None, :]
    fr.append(g)                                                               # vertical colour bars
    r = np.zeros((64, 128), np.uint8); r[20:40, 30:100] = 6; r[50:, :] = 12
    fr.append(r)                                                               # rectangles
    # a long run exactly at the RLE limits (128 / 129 / 130 equal bytes, then different ones)
    e = np.zeros((64, 128), np.uint8); e.reshape(-1)[:260] = 3; e.reshape(-1)[260:300] = rng.integers(0, 16, 40)
    fr.append(e)
    fr.append(np.zeros((64, 128), np.uint8))                                   # back to blank: delta of noise -> blank
    for k in range(6):                                                         # a moving box: small deltas
        m = np.zeros((64, 128), np.uint8); m[10:30, 5 + 9 * k:25 + 9 * k] = 6
        fr.append(m)
    return [fc.frame_of(f) for f in fr]


def pixel_layout_test():
    """pixel (x, y) is nibble y*128+x, even nibble = low half of the byte"""
    img = np.zeros((64, 128), np.uint8)
    img[0, 0] = 5; img[0, 1] = 9; img[1, 0] = 3; img[63, 127] = 15
    f = fc.frame_of(img)
    check(f[0] == 0x95, f"first byte {f[0]:#x}, expected 0x95 (x=0 low nibble, x=1 high nibble)")
    check(f[64] == 0x03, "pixel (0,1) must be the low nibble of byte 64")
    check(f[4095] == 0xF0, "pixel (127,63) must be the high nibble of the last byte")
    t = fc.encode_transpose(f)
    check(t[0] == 0x35, f"transposed first byte {t[0]:#x}, expected 0x35 (x=0: y=0 -> low, y=1 -> high)")
    check(fc.decode_transpose(t) == f, "transpose does not invert")


def main():
    global fails
    frames = synthetic_frames()
    game = None
    if len(sys.argv) > 1:
        raw = open(sys.argv[1], "rb").read()
        game = [raw[i:i + fc.FB_BYTES] for i in range(0, len(raw) - fc.FB_BYTES + 1, fc.FB_BYTES)]
        print(f"{len(game)} game frames loaded")
    sets = [("synthetic", frames)] + ([("game", game)] if game else [])

    pipelines = [[], [3], [2], [2, 3], [1], [1, 3], [1, 2], [1, 2, 3], [3, 3], [2, 3, 3]]
    pixel_layout_test()
    with tempfile.TemporaryDirectory() as tmp:
        exe = build_c_side(tmp)
        for name, fs in sets:
            fpath = os.path.join(tmp, "frames.bin")
            open(fpath, "wb").write(b"".join(fs))
            for ids in pipelines:
                opath = os.path.join(tmp, "out.bin")
                r = subprocess.run([exe, fpath, opath, "20"] + [str(i) for i in ids])
                label = f"{name} {fc.pipeline_name(ids)}"
                if r.returncode != 0:
                    check(False, f"{label}: C refused a pipeline that should be allowed")
                    continue
                data = open(opath, "rb").read()
                pos, ref = 0, None
                for n, original in enumerate(fs):
                    key_out = data[pos]
                    ln = data[pos + 1] | (data[pos + 2] << 8)
                    pos += 3
                    check(ln != 0xFFFF, f"{label} frame {n}: a stage failed")
                    payload = data[pos:pos + ln]
                    pos += ln
                    # Python encoder, same inputs
                    key_in = (n % 20 == 0)
                    key_py = key_in or (1 in ids and ref is None)
                    py = fc.encode_pipeline(original, ids, fc.Ctx(ref, key_in))
                    check(key_out == (1 if (key_py or key_in) else 0) or 1 not in ids,
                          f"{label} frame {n}: key flag C={key_out} python={key_py}")
                    check(py == payload, f"{label} frame {n}: C and Python encoders differ ({len(payload)} vs {len(py)} bytes)")
                    # decoder
                    dec = fc.decode_pipeline(payload, ids, fc.Ctx(ref, bool(key_out)))
                    check(dec == original, f"{label} frame {n}: decoded frame differs from the original")
                    ref = original
                check(pos == len(data), f"{label}: leftover bytes")
            print(f"{name}: {len(pipelines)} pipelines x {len(fs)} frames checked")

        # pipelines that must be refused
        for bad in ([3, 1], [3, 2], [2, 1], [9], [1, 1], [2, 3, 3, 3, 3]):
            r = subprocess.run([exe, os.path.join(tmp, "frames.bin"), os.path.join(tmp, "o.bin"), "0"] + [str(i) for i in bad],
                               stdout=subprocess.DEVNULL)
            check(r.returncode == 3, f"pipeline {bad} should be refused")
    print("refused pipelines checked")

    # ---- loss handling, with packets built like link.c does (delta + RLE, key frame every 8)
    def packet(frame, ids, ref, key, seq, buttons=0):
        payload = fc.encode_pipeline(frame, ids, fc.Ctx(ref, key))
        body = bytes([fc.PKT_FRAME, buttons, 1 if key else 0, seq & 255, len(ids)]) + bytes(ids) + bytes([len(payload) & 255, len(payload) >> 8]) + payload
        return fc.SYNC + body + bytes([fc.xor_of(body)])
    ids = [1, 3]
    seq = []
    for k in range(40):
        m = np.zeros((64, 128), np.uint8); m[10:30, 3 * k:3 * k + 20] = 1 + k % 15
        seq.append(fc.frame_of(m))
    stream, ref = [], None
    for k, f in enumerate(seq):
        stream.append(packet(f, ids, ref, k % 8 == 0, k))
        ref = f

    def run(pkts):
        rx, shown = fc.Receiver(), []
        for p in pkts:
            for ev in rx.feed(p):
                if ev[0] == "frame":
                    shown.append(ev[1])
        return rx, shown

    rx, shown = run(stream)
    check(shown == seq, "clean stream: pictures differ")
    # (a) a whole packet is missing without any damage: the frame counter shows the gap, so nothing wrong is shown
    gap = stream[:11] + stream[12:]
    rx, shown = run(gap)
    wrong = [i for i, f in enumerate(shown) if f not in seq]
    check(not wrong, f"missing packet: {len(wrong)} wrong picture(s) shown")
    check(shown[-1] == seq[-1], "no recovery after a missing packet")
    check(len(shown) == 40 - (16 - 11), f"missing packet: expected the frames 12..15 to be held back, got {len(shown)} pictures")
    # (a2) the counter wraps at 256
    long = [packet(seq[k % 40], ids, seq[(k - 1) % 40] if k else None, k % 8 == 0, k) for k in range(300)]
    rx, shown = run(long)
    check(len(shown) == 300, f"counter wrap: only {len(shown)} of 300 pictures shown")
    # (b) one flipped bit inside a packet: checksum catches it, nothing wrong is shown
    broken = bytearray(stream[11]); broken[20] ^= 0x10
    rx, shown = run(stream[:11] + [bytes(broken)] + stream[12:])
    wrong = [i for i, f in enumerate(shown) if f not in seq]
    check(not wrong, f"damaged packet: {len(wrong)} wrong picture(s) shown")
    check(rx.bad >= 1, "damaged packet not counted")
    check(shown[-1] == seq[-1], "no recovery after a damaged packet")
    check(len(shown) == 40 - (16 - 11), f"expected the frames 11..15 to be held back, got {len(shown)} pictures")
    # (c) garbage between packets, and a split stream (bytes arrive in odd pieces)
    blob = b"\x00\xA5\x13" + b"".join(stream)
    rx = fc.Receiver(); shown = []
    for i in range(0, len(blob), 7):
        for ev in rx.feed(blob[i:i + 7]):
            if ev[0] == "frame":
                shown.append(ev[1])
    check(shown == seq, "stream cut into 7 byte pieces: pictures differ")
    # (d) a viewer started in the middle (first packets missed): waits for a key frame
    rx, shown = run(stream[3:])
    check(all(f in seq for f in shown) and shown[-1] == seq[-1], "viewer started late: wrong pictures or no recovery")
    print("loss handling checked")

    print("CODEC TEST FAILED (%d)" % fails if fails else "CODEC TEST OK")
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
