#!/usr/bin/env python3
"""Frame viewer for the Nucleo virtual COM port (16 colours, compressed frames).

Usage:  python viewer.py COM5            (Windows)
        python viewer.py /dev/ttyACM0    (Linux)
        python viewer.py /dev/cu.usbmodem1303   (macOS)
        python viewer.py --file capture.bin     (replay a recorded stream, no board needed)

Install:  pip install pyserial pygame numpy
Needs framecodec.py next to this file (packet parser and the decompression stages).

The bottom bar shows what the link carries: the size of the frames actually sent, and a "what-if" table with
the size the same pictures would have with other pipelines, worked out on the PC.
Keys: ESC quit, R record the raw byte stream to capture.bin (press again to stop).
"""
import sys
import time
from collections import deque

import numpy as np
import pygame

import framecodec as fc

BAUD = 921600
LINK_BYTES_PER_S = BAUD / 10          # 8N1: 10 bit times per byte
TARGET_FPS = 30
W, H = fc.W, fc.H
SCALE = 6
BAR_H = 150
BTN_NAMES = ["UP", "DWN", "L", "R", "ENTR"]
RAW_WIRE = fc.header_len(0) + fc.FB_BYTES

# pipelines compared in the what-if table (stage ids, see framecodec.py)
CANDIDATES = [
    [],
    [fc.ST_RLE],
    [fc.ST_TRANSPOSE, fc.ST_RLE],
    [fc.ST_DELTA, fc.ST_RLE],
    [fc.ST_DELTA, fc.ST_TRANSPOSE, fc.ST_RLE],
]
WHATIF_PERIOD = 0.25                  # s between two what-if samples (the Python encoders are not free)
WINDOW = 60                           # frames / samples that the averages and maxima cover

GREY_PALETTE = np.array([[i * 17] * 3 for i in range(16)], dtype=np.uint8)   # until the board sends its palette


def to_surface(image: np.ndarray, palette: np.ndarray, invert: bool):
    rgb = palette[image]                              # (H, W, 3)
    if invert:
        rgb = 255 - rgb
    surf = pygame.surfarray.make_surface(np.ascontiguousarray(np.transpose(rgb, (1, 0, 2))))
    return pygame.transform.scale(surf, (W * SCALE, H * SCALE))


def link_load(nbytes: float) -> float:
    return 100.0 * nbytes * TARGET_FPS / LINK_BYTES_PER_S


class Source:
    """Serial port or a recorded file."""
    def __init__(self, arg: str, replay: bool):
        self.replay = replay
        if replay:
            self.data = open(arg, "rb").read()
            self.pos = 0
            self.t0 = time.time()
        else:
            import serial
            self.ser = serial.Serial(arg, BAUD, timeout=0.01)

    def read(self) -> bytes:
        if self.replay:                                # pace it like the real link
            due = int((time.time() - self.t0) * LINK_BYTES_PER_S)
            chunk = self.data[self.pos:due]
            self.pos = max(self.pos, min(due, len(self.data)))
            if self.pos >= len(self.data):
                self.pos, self.t0 = 0, time.time()     # loop
            return chunk
        return self.ser.read(max(1, self.ser.in_waiting))

    def close(self):
        if not self.replay:
            self.ser.close()


def main() -> None:
    args = sys.argv[1:]
    if not args:
        print(__doc__)
        sys.exit(1)
    replay = args[0] == "--file"
    src = Source(args[1] if replay else args[0], replay)

    pygame.init()
    screen = pygame.display.set_mode((W * SCALE, H * SCALE + BAR_H))
    pygame.display.set_caption("Nucleo frame viewer")
    font = pygame.font.SysFont("monospace", 14)
    clock = pygame.time.Clock()

    receiver = fc.Receiver()
    palette = GREY_PALETTE
    image = np.zeros((H, W), dtype=np.uint8)
    last_frame = None                  # previous decoded frame, for the what-if table
    waiting_key = False
    buttons = 0
    ids_now = []
    key_now = False
    good = 0
    dropped = 0
    t_stat = time.time()
    fps = 0.0
    wire_hist = deque(maxlen=WINDOW)
    whatif = [deque(maxlen=WINDOW) for _ in CANDIDATES]
    t_whatif = 0.0
    rec = None

    running = True
    while running:
        for ev in pygame.event.get():
            if ev.type == pygame.QUIT or (ev.type == pygame.KEYDOWN and ev.key == pygame.K_ESCAPE):
                running = False
            elif ev.type == pygame.KEYDOWN and ev.key == pygame.K_r:
                if rec:
                    rec.close()
                    rec = None
                else:
                    rec = open("capture.bin", "wb")

        data = src.read()
        if data and rec:
            rec.write(data)

        for ev in receiver.feed(data) if data else []:
            if ev[0] == "palette":
                palette = ev[1]
            elif ev[0] == "lost":
                dropped += 1
                waiting_key = True          # cannot decode until the next key frame
            else:
                _, frame, pk = ev
                prev_ref = last_frame
                last_frame = frame
                waiting_key = False
                buttons, ids_now, key_now = pk.buttons, pk.ids, pk.key
                image = fc.image_of(frame)
                good += 1
                wire_hist.append(pk.wire)
                now = time.time()
                if now - t_whatif >= WHATIF_PERIOD and prev_ref is not None:
                    t_whatif = now
                    for k, ids in enumerate(CANDIDATES):
                        payload = fc.encode_pipeline(frame, ids, fc.Ctx(prev_ref, False))
                        whatif[k].append(fc.header_len(len(ids)) + len(payload))
        if receiver.ref is None and not waiting_key and receiver.bad:
            waiting_key = True              # a damaged packet: wait for the next key frame

        now = time.time()
        if now - t_stat >= 1.0:
            fps = good / (now - t_stat)
            t_stat = now
            good = 0

        screen.fill((20, 20, 20))
        screen.blit(to_surface(image, palette, bool(buttons & 0x80)), (0, 0))

        y = H * SCALE + 3
        gray, white = (170, 170, 170), (225, 225, 225)
        pressed = [n for i, n in enumerate(BTN_NAMES) if (buttons >> i) & 1]
        text = (f"{fps:4.1f} fps  bad:{receiver.bad} lost:{dropped}  btn: {' '.join(pressed) or '-'}  "
                f"{fc.pipeline_name(ids_now)}{' KEY' if key_now else ''}{'  REC' if rec else ''}")
        screen.blit(font.render(text, True, white), (4, y))
        y += 17
        if waiting_key:
            screen.blit(font.render("waiting for a key frame (a packet was lost) ...", True, (240, 140, 100)), (4, y))
        elif wire_hist:
            avg, worst = sum(wire_hist) / len(wire_hist), max(wire_hist)
            text = (f"sent: avg {avg:5.0f} B  max {worst:5d} B  raw {RAW_WIRE} B  saved {100 * (1 - avg / RAW_WIRE):3.0f}%  "
                    f"link@{TARGET_FPS}fps {link_load(avg):3.0f}% (max {link_load(worst):3.0f}%)")
            ok = link_load(worst) <= 100
            screen.blit(font.render(text, True, (120, 220, 120) if ok else (240, 120, 100)), (4, y))
        y += 19
        screen.blit(font.render("what-if (same pictures, other pipeline)      avg     max   saved   link@30 avg/max",
                                True, gray), (4, y))
        y += 16
        for k, ids in enumerate(CANDIDATES):
            h = whatif[k]
            if not h:
                continue
            avg, worst = sum(h) / len(h), max(h)
            mark = ">" if ids == list(ids_now) else " "
            name = fc.pipeline_name(ids)
            text = (f"{mark} {name:<22}{avg:12.0f}{worst:8d}   {100 * (1 - avg / RAW_WIRE):4.0f}%   "
                    f"{link_load(avg):4.0f}% /{link_load(worst):4.0f}%")
            col = (120, 220, 120) if mark == ">" else gray
            screen.blit(font.render(text, True, col), (4, y))
            y += 15
        pygame.display.flip()
        clock.tick(120)

    if rec:
        rec.close()
    src.close()
    pygame.quit()


if __name__ == "__main__":
    main()
