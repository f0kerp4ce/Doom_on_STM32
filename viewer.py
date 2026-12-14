#!/usr/bin/env python3
"""Frame viewer for the Nucleo virtual COM port.

Usage:  python viewer.py COM5            (Windows)
        python viewer.py /dev/ttyACM0    (Linux)
        python viewer.py /dev/cu.usbmodem1303   (macOS)

Install:  pip install pyserial pygame numpy
"""
import sys
import time

import numpy as np
import pygame
import serial

BAUD = 921600
W, H = 128, 64
FB_BYTES = W * H // 8            # 1024
BODY_LEN = 1 + FB_BYTES + 1      # buttons + framebuffer + xor
SYNC = b"\xA5\x5A"
SCALE = 6
BTN_NAMES = ["UP", "DWN", "L", "R", "ENTR"]


def decode(fb: bytes) -> np.ndarray:
    """SSD1306-style pages -> (H, W) array of 0/1."""
    pages = np.frombuffer(fb, dtype=np.uint8).reshape(H // 8, W)
    bits = (pages[:, None, :] >> np.arange(8, dtype=np.uint8)[None, :, None]) & 1
    return bits.reshape(H, W)


def main() -> None:
    if len(sys.argv) < 2:
        print(__doc__)
        sys.exit(1)

    ser = serial.Serial(sys.argv[1], BAUD, timeout=0.01)
    pygame.init()
    screen = pygame.display.set_mode((W * SCALE, H * SCALE + 24))
    pygame.display.set_caption("Nucleo frame viewer")
    font = pygame.font.SysFont("monospace", 14)
    clock = pygame.time.Clock()

    buf = bytearray()
    frame = np.zeros((H, W), dtype=np.uint8)
    buttons = 0
    good = bad = 0
    t_stat = time.time()
    fps = 0.0

    running = True
    while running:
        for ev in pygame.event.get():
            if ev.type == pygame.QUIT or (ev.type == pygame.KEYDOWN and ev.key == pygame.K_ESCAPE):
                running = False

        buf += ser.read(max(1, ser.in_waiting))

        # Extract every complete packet currently buffered, keep the latest
        while True:
            i = buf.find(SYNC)
            if i < 0:
                del buf[:-1]          # keep last byte in case it is 0xA5
                break
            if i > 0:
                del buf[:i]
            if len(buf) < 2 + BODY_LEN:
                break
            body = bytes(buf[2:2 + BODY_LEN])
            x = 0
            for b in body[:-1]:
                x ^= b
            if x == body[-1]:
                buttons = body[0]
                frame = decode(body[1:1 + FB_BYTES])
                if buttons & 0x80:        # bit 7 = invert flag (damage flash)
                    frame = 1 - frame
                good += 1
                del buf[:2 + BODY_LEN]
            else:
                bad += 1
                del buf[:2]           # false sync, resync on next marker

        now = time.time()
        if now - t_stat >= 1.0:
            fps = good / (now - t_stat)
            t_stat = now
            good = 0

        rgb = np.stack([frame * 255] * 3, axis=-1).astype(np.uint8)   # (H, W, 3)
        surf = pygame.surfarray.make_surface(np.transpose(rgb, (1, 0, 2)))
        surf = pygame.transform.scale(surf, (W * SCALE, H * SCALE))
        screen.fill((20, 20, 20))
        screen.blit(surf, (0, 0))

        pressed = [n for i, n in enumerate(BTN_NAMES) if (buttons >> i) & 1]
        text = f"{fps:4.1f} fps  bad:{bad}  btn: {' '.join(pressed) or '-'}"
        screen.blit(font.render(text, True, (200, 200, 200)), (4, H * SCALE + 4))
        pygame.display.flip()
        clock.tick(120)

    ser.close()
    pygame.quit()


if __name__ == "__main__":
    main()
