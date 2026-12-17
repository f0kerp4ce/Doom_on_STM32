#!/usr/bin/env python3
"""Builds link_switch_test.c, runs it, and checks that every frame arrives bit-exactly through the viewer's Receiver,
also across pipeline changes at run time, a plain-frame fallback, and the palette packets."""
import os, subprocess, sys, tempfile
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE)
sys.path.insert(0, ROOT)
import re
import numpy as np
import framecodec as fc

# the palette the firmware sends must be the one written in colors.h
PAL = np.array([[int(a), int(b), int(c)] for a, b, c in re.findall(r'X\(\w+,\s*(\d+),\s*(\d+),\s*(\d+)\)', open(os.path.join(ROOT, 'firmware', 'colors.h')).read())], np.uint8)
assert PAL.shape == (16, 3), PAL.shape

FW = os.path.join(ROOT, "firmware")
with tempfile.TemporaryDirectory() as tmp:
    open(os.path.join(tmp, "main.h"), "w").write("""#pragma once
#include <stdint.h>
typedef struct{int d;}UART_HandleTypeDef;
typedef enum{HAL_OK=0,HAL_ERROR=1}HAL_StatusTypeDef;
typedef enum{GPIO_PIN_RESET=0,GPIO_PIN_SET=1}GPIO_PinState;
#define BTN_UP_GPIO_Port ((void*)1)
#define BTN_UP_Pin 1
#define BTN_DWN_GPIO_Port ((void*)1)
#define BTN_DWN_Pin 2
#define BTN_L_GPIO_Port ((void*)1)
#define BTN_L_Pin 3
#define BTN_R_GPIO_Port ((void*)1)
#define BTN_R_Pin 4
#define BTN_ENTR_GPIO_Port ((void*)1)
#define BTN_ENTR_Pin 5
GPIO_PinState HAL_GPIO_ReadPin(void*,int);
HAL_StatusTypeDef HAL_UART_Transmit_DMA(UART_HandleTypeDef*,uint8_t*,uint16_t);
void HAL_UART_TxCpltCallback(UART_HandleTypeDef*);
""")
    exe = os.path.join(tmp, "t")
    subprocess.run(["gcc", "-std=gnu11", "-O1", "-Wall", "-Wextra", "-I", tmp, "-I", FW, os.path.join(HERE, "link_switch_test.c"),
                    os.path.join(FW, "link.c"), os.path.join(FW, "codec.c"), "-o", exe], check=True)
    wire, truth = os.path.join(tmp, "wire.bin"), os.path.join(tmp, "truth.bin")
    subprocess.run([exe, wire, truth], check=True)
    data = open(wire, "rb").read(); raw = open(truth, "rb").read()
    truth_frames = [raw[i:i + fc.FB_BYTES] for i in range(0, len(raw), fc.FB_BYTES)]

rx = fc.Receiver(); got = []; pal = 0; seen = set(); sizes = {}; keys = 0
for ev in rx.feed(data):
    if ev[0] == "palette":
        pal += 1
        assert (ev[1] == PAL).all(), 'palette on the wire differs from colors.h'
    elif ev[0] == "frame":
        got.append(ev[1]); name = fc.pipeline_name(ev[2].ids); seen.add(name); sizes.setdefault(name, []).append(ev[2].wire); keys += ev[2].key
    else:
        print("FAIL: frame lost:", ev); sys.exit(1)
ok = len(got) == len(truth_frames) and all(a == b for a, b in zip(got, truth_frames))
print(f"{len(got)} of {len(truth_frames)} frames, all identical: {ok}; palettes {pal}; key frames {keys}; bad {rx.bad}")
for n, w in sizes.items():
    print(f"  {n:22s} {len(w):4d} frames  avg {sum(w)/len(w):6.0f} B  max {max(w)} B")
fail = (not ok) or rx.bad or pal < 9 or len(seen) < 5
print("LINK SWITCH TEST FAILED" if fail else "LINK SWITCH TEST OK")
sys.exit(1 if fail else 0)
