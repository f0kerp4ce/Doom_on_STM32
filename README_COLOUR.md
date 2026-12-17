# 16 colours and compressed frames

## Files
* `firmware/colors.h`   the palette (16 colours, one place to edit) and the ink
* `firmware/codec.h/.c` the compression stages (**new: add `firmware/codec.c` to `target_sources`**)
* `firmware/link.h/.c`  4 bit framebuffer, packets, key frames, palette packets (**rewritten: if you edited your own copy, port your changes**)
* `doom_port/ink.h`     which colour each entity type has (new), `display.h`, `display_hw.h`, `doom_nano.cpp` changed
* `viewer.py` + `framecodec.py` (put both in the same folder)
* `tests/`              `codec_test.py`, `run_link_switch.py` (Python + gcc on the PC), `ink_test_host.cpp`

## Colours
* The framebuffer is 4 bits per pixel: 4096 bytes, pixel (x, y) is nibble `y*128+x`, even nibble = low half of the byte.
* `PALETTE_LIST` in `colors.h` has the 16 colours, chosen from real Doom frames (see `colour_analysis/`): walls, background, gun, muzzle flash, enemy red and the unused door/exit slots are [data] colours from the analysis; fireball, medikit, key and the interface colours (HUD, text, accent) are [hand] picked. The comment on each line says which. **Change them there only**: the firmware sends the palette to the viewer
  at start and then every 2 s, the viewer needs no edit.
* Drawing uses an "ink": `g_ink` is the colour that `drawPixel(x, y, 1)` and everything built on it (text, bitmaps, sprites, wall columns) paints with.
  `drawPixel(x, y, 0)` paints black. So code that used to say "white" now says "ink".
* Per type: `type_colour()` in `doom_port/ink.h` maps every `E_*` type to a palette entry. The renderer sets the ink to it before it draws a wall column or a sprite.
  Current table: wall, door, locked door, exit, enemy, fireball, medikit, key. To give the enemy another colour, change one line in `PALETTE_LIST`;
  to give a type its own colour, add a `COL_` entry (or reuse one) and edit its `case`.
  Other palette entries: gun, muzzle flash, HUD health, HUD keys, text, accent (logo, menu frame, cursor).
* Not done: walls are one colour (still dithered by distance), no per-state colours (e.g. an enemy that is hit). Both are one-liners later.

## Compression
A pipeline is a list of stages that the encoder applies left to right and the viewer undoes right to left. The list is in every packet header,
so the viewer needs no setting and you can switch while the game runs.

| stage | what it does | note |
|---|---|---|
| `ST_DELTA` | XOR with the previous frame, so unchanged pixels become 0 | must be the first stage; a key frame every 60 frames and after every pipeline change |
| `ST_TRANSPOSE` | stores the picture column by column | walls are vertical; with dithered walls it does not help yet (below) |
| `ST_RLE` | PackBits: runs of 2..129 equal bytes, or up to 128 literal bytes | never more than 1/128 larger than its input |

* Default: `ST_DELTA, ST_RLE` (`LINK_PIPELINE` in `link.h`, or `-DLINK_PIPELINE=ST_RLE` etc.). At run time: `link_set_pipeline(ids, n)`; it returns -1 and changes nothing if the list is not allowed.
* If the result is not smaller than the plain frame, the plain frame is sent (`link_stats()->raw_fallback`).
* A frame counter and the checksum let the viewer notice a lost or damaged packet. It then shows no picture that depends on the lost one and
  waits for the next key frame (at most 2 s). The viewer says so in the bar.
* Frame packet: `A5 5A 01 | buttons | flags | seq | n | ids... | len(2) | payload | xor`; palette packet: `A5 5A 02 | 16 x RGB | xor`.

### Adding a stage (Huffman, ...)
1. `codec.h`: a new id in the enum (4 is free).  2. `codec.c`: `int st_x(in, n, out, cap, &key)` returning the bytes written (or -1) and one line in `STAGES[]`.
3. `framecodec.py`: a decoder and an encoder, and one entry in each table.  4. Run `python tests/codec_test.py`: it checks that the C and Python
encoders give the same bytes and that decoding gives the frame back, for every pipeline in its list (add yours to `pipelines` in the test).
A stage that needs the previous frame can keep its own copy like `st_delta` does. Two warnings: a stage that changes the length cannot come before `DELTA` or
`TRANSPOSE` (the pipeline check refuses it), and the table in the bottom bar of the viewer compares fixed candidates (`CANDIDATES` in `viewer.py`), add yours there to see it.

## Measured (scripted game run on the PC, the frames where the picture changes: walking, turning, dash, menu)
Raw 4 bit frame = 4105 B = 134 % of the link at 30 fps (this is why compression is needed). 92 160 B/s is the 921600 baud limit.

| pipeline | avg | worst frame | saved (avg) | link at 30 fps avg / worst |
|---|---|---|---|---|
| RLE | 1185 B | 1559 B | 71 % | 39 % / 51 % |
| TRANSPOSE + RLE | 1449 B | 1949 B | 65 % | 47 % / 63 % |
| **DELTA + RLE (default)** | 418 B | 2040 B | 90 % | 14 % / 66 % |
| DELTA + TRANSPOSE + RLE | 519 B | 2492 B | 87 % | 17 % / 81 % |

Transpose loses today because the walls are dithered (a checkerboard-like pattern has no long runs in either direction). With solid wall shades it should win; the viewer's what-if table will show it.
This scene is a corridor without enemies in view and slow turning. Real play, especially fast turning, will be worse for DELTA (the whole picture moves); watch the "max" column while you play.

## Viewer
`python viewer.py COM5`. The bottom bar shows the pipeline in use, the real bytes per frame (avg, max), the link load at 30 fps, and a what-if table:
the same pictures encoded with five pipelines on the PC. `R` records the byte stream to `capture.bin`, `python viewer.py --file capture.bin` plays it back without a board.

## RAM and CPU
* Static RAM added: framebuffer 4 KB (was 1), `frozen` copy 4 KB (was 1), delta reference 4 KB, two stage buffers 8.2 KB, packet buffer 4.1 KB: about 25 KB in total, of 128 KB.
  `arm-none-eabi-size` will give the exact numbers.
* CPU: not measured here (no ARM build in my workspace). `link_stats()->encode_cycles` is the CPU time spent on compression in the last frame, if the DWT cycle counter is running
  (`prof_init()` starts it). Expect delta + RLE over 4096 bytes to be a few tens of thousands of cycles; TRANSPOSE costs a few times more. Please read the real number from `link_stats()`.
* The wall drawing now writes one nibble per pixel instead of one byte per 8 pixels, so rendering is a bit slower. Also not measured on the board.

## Tests that ran (PC, simulated chip)
* `codec_test.py`: 10 pipelines on synthetic frames (blank, noise, checkerboard, long runs at the 128/129/130 limits, ...) and on 318 real game frames:
  the C encoder and the Python encoder give identical bytes, decoding returns the original, forbidden pipelines are refused.
  Loss handling: a missing packet, a damaged packet, garbage between packets, a stream cut into 7 byte pieces, a viewer started in the middle: no wrong picture is ever shown, and it recovers.
* `run_link_switch.py`: the real `link.c` sends 600 frames while the pipeline changes six times, including plain-frame fallback on noisy frames: all 600 arrive identical.
* The scripted game run with all five pipelines gives identical pictures. Entity ink test: enemy, fireball, medikit, key and wall columns each draw only in their own colour.
* Pause, menu, benchmark and LED tests still pass.
* Not seen yet: the enemy, key and medikit in a real scene (the scripted corridor has none in view), and everything on the real board and cable.

## Fixes after the first colour test on hardware
1. Keys, medikits and enemies were drawn in the wall colour: the `g_ink = type_colour(type)` line sat in `updateEntities` instead of `renderEntities`. Moved.
2. Benchmark table / menu remnants: `doom_nano.cpp` still had the old 1-bit `#define FB_BYTES (W*H/8)` = 1024 bytes, which hid the real 4-bit size (4096). The table screen's `memset`, and the `frozen` copies for pause/menu, only covered the top quarter of the screen, so game pixels and menu text showed around the table. Removed the define; also the frame is restored from `frozen` when the menu is left, so the menu box cannot leave pixels in the HUD rows.
Tests: `tests/bench_test_host.cpp` checks that the table screen has no pixel besides black and the text colour; `pause_test_host.cpp` checks the HUD after the menu; `ink_test_host.cpp` renders real entities.
