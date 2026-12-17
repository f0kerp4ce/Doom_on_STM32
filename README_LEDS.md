# LEDs: health bar and mode lights

## What it does
* **3 x 4 matrix = health bar.** 12 LEDs, filled column by column (left column top to bottom, then the next column, ...).
  Health 0 = all 12 red. Each LED is green while there is health for it, red after. 11/12 health = only the bottom-right LED red.
  Health is rounded up, so 1 hp still shows one green LED. Full health = `PLAYER_MAX_HEALTH` (100, the medikit cap).
* **LED1 + LED2 = mode.** Both on in play mode. Pause, menu, benchmark and title screen: off.
* The matrix is dark on the title screen, and everything is switched off before the benchmark's STOP2 sleep (and restored after it).
* After a reset the 12 LEDs light up green one by one (about 2 s) so you can see the fill order. Set `LEDS_BOOT_SWEEP 0` to remove it.

## Two things that differ from your request
1. **LED1 and LED2 are green-only** (D1, D2 = `LED_GREEN` on the UI sheet). They cannot be red. So "red" for pause/menu/benchmark is **off**.
   If you want pause to be more visible, build with `-DLEDS_STOP_PATTERN=LEDS_STOP_ALTERNATE`: the two lights then blink alternately.
   (The only red things on the shield are the matrix LEDs.)
2. LED1/LED2 sit behind a 10 kohm resistor on the schematic (R38/R40), so they may look dim. That is the hardware, not the code.
   Driving them active-high is my reading of the schematic; if they stay dark in play mode, tell me.

## Files
* `leds/leds.c`, `leds/leds.h`: the driver. `doom_port/doom_nano.cpp` has the hooks (search for `leds_`).
* `leds/tests/test_leds.c`: host test. Add `leds/leds.c` to `target_sources` in CMake.

## CubeMX
Nothing new is required: `leds_init()` configures PB11 (matrix RCK), PB6 (LED1) and PC7 (LED2) as outputs itself.
If CubeMX already generated those pins as outputs, that is fine too. Do not give them another function (PB6 is not used by anything else here).
SPI2 is the same handle as the IMU: `doom_init(&hspi2)` already passes it on.

## How the matrix is wired (checked against the schematic netlist, Matrix.SchDoc)
SI -> U1 -> U2 -> U3 (each QH' feeds the next SI), SCK shared, RCK (PB11) shared, /G tied to GND (outputs always enabled), 1.8 k in series with every LED.
Outputs are active high. Net to chip output:

| chip | QA | QB | QC | QD | QE | QF | QG | QH |
|---|---|---|---|---|---|---|---|---|
| U1 | G_X0_Y0 | G_X1_Y0 | G_X2_Y0 | G_X3_Y0 | G_X0_Y1 | G_X1_Y1 | G_X2_Y1 | G_X3_Y1 |
| U2 | G_X0_Y2 | G_X1_Y2 | G_X2_Y2 | G_X3_Y2 | R_X0_Y0 | R_X1_Y0 | R_X2_Y0 | R_X3_Y0 |
| U3 | R_X0_Y1 | R_X1_Y1 | R_X2_Y1 | R_X3_Y1 | R_X0_Y2 | R_X1_Y2 | R_X2_Y2 | R_X3_Y2 |

Sending 3 bytes (U3 first, then U2, then U1) and pulsing RCK shows them. The word is then simply: bit `x + 4y` = green LED (x, y), bit `12 + x + 4y` = red LED (x, y).
The matrix shares SPI2 with the IMU, so IMU traffic also shifts the 595s, but nothing changes on the LEDs until RCK is pulsed. Every update therefore sends all 3 bytes fresh. IMU CS is high during that, so the IMU ignores it. The matrix is only rewritten when the picture changes.

## Not verifiable without the board
The netlist tells which net is on which chip pin. It does **not** tell which physical corner is X0/Y0. I assumed X0 = left, Y0 = top
(`LEDS_X0_IS_LEFT`, `LEDS_Y0_IS_TOP` in `leds.h`). Watch the boot sweep: it should run down the left column, then the next one, and end at the bottom right.
If it runs the wrong way, flip those two defines (one flips left/right, the other top/bottom). Also still open: whether LED1/LED2 really are active high (see above).

## What was tested (simulated 74HC595 chain on the host)
* Mapping: a separate transcription of the netlist (chip pin to net name) is used to decode what the fake chain shows, for health 100, 91, 50, 8, 1, 0, and 11/12.
  Every case has exactly the expected number of green LEDs in column order, the rest red, and never a LED with both colours.
* No SPI traffic while health is unchanged (100 calls = 0 latches).
* Scripted game run: lights on in play, off in pause and menu, on again after BACK, bar full at full health.
* Benchmark: every LED is dark when STOP2 is entered, and restored afterwards.
* Strict compile (-Wall -Wextra -Wdouble-promotion) is clean.
