# Step: 480 Hz FIFO, classifier, pause / menu / dash

## What changed
| File | Change |
|---|---|
| `imu/imu.c/.h` | accel + gyro at **480 Hz**, FIFO in stream mode batching both. New: `imu_fifo_read`, `imu_fifo_level`, `imu_fifo_flush`, `imu_fifo_overflowed` |
| `imu/classify.c/.h` | **new**: `cls_simple` (integer) and `cls_complex` (float) on a 64-sample window |
| `imu/motion.c/.h` | **new**: drains the FIFO, gravity-projected yaw, runs the classifier every 32 samples, debounces laid-down and shock |
| `doom_port/input.*`, `doom_nano.cpp` | pause / menu / dash state machine. `gyro_yaw.c` is no longer used by the game (only by the compass demo page) |

Add `classify.c` and `motion.c` to the CMake `target_sources`. The code uses `sqrtf`, `acosf` and `fabsf`, so link `m` and make sure the float ABI is hard (CubeMX default on the L4 build).

## Controls
* UP / DWN walk, L / R pan at a fixed speed, gyro adds 1:1 turning (turning is now measured around gravity, so it also works when the board is tilted), FIRE shoots.
* **Shake** the controller: dash backward (about 1.4 cells).
* **Lay it flat and still** for about 0.8 s: PAUSE. Pick it up: play resumes.
* **FIRE while paused**: menu. Picking the controller up does nothing while the menu is open. BACK returns to PAUSE (and if you hold the board at that point, play resumes).
* Menu: BACK, ALGO (simple / complex), CALIBRATE (board lying still, 0.4 s), QUIT TO TITLE, plus a readout of the last classifier run (CYC = CPU cycles, MG = size of the biggest jerk).

## What was verified (host, no hardware)
* Register config of `imu_init` equals what ST's own driver writes for the same settings (7 registers diffed).
* FIFO decoding agrees with ST's `lsm6dsv16bx_fifo_out_raw_get`. 2 s polled every 20 ms gives every sample exactly once, in order. A stalled loop is detected as overflow and recovers.
* Yaw: 100 dps for 2 s with the board tilted 40 degrees reads 199.9 degrees (expected 200). A jerk with a gyro glitch adds 0.00 degrees.
* Classifier: both algorithms give the same laid-down / shock decisions on the synthetic scenarios.
* Scripted game run: pause, menu lock, ALGO toggle, BACK-resume and the dash all behave as above. A bump on the table does **not** unpause (it spoils up to 3 windows, so pick-up needs 4).

## NOT verified: needs your board
* **Thresholds** are guesses from datasheet noise levels. Tune in `classify.h` and `motion.h`:
  * `CLS_ACC_P2P_LSB` / `CLS_GYR_P2P_LSB` (simple) and `CLS_CX_SIGMA_LSB` / `CLS_CX_GYR_RMS_LSB` (complex): how still counts as "lying on a table". If it pauses while you hold the board still, lower them. If it never pauses on the table, raise them.
  * `CLS_SHOCK_MG` (2200): how hard a shake must be. `MOTION_SHOCK_COOLDOWN` (336 samples = 0.7 s).
  * `MOTION_LAID_HOPS` (12 = 0.8 s) and `MOTION_PICKED_HOPS` (4 = 0.27 s).
  * `DASH_SPEED` / `DASH_FRAMES` in `doom_nano.cpp`.
* **Cycle counts** (the CYC readout) only mean something on the real chip. The host shows 0.
* The FIFO depth of the real chip is not asserted anywhere. The driver only relies on the overflow flag.
* Holding the board still and flat in your hands may be classified as "laid down". The stillness limits are what separates the two, so test that first.

## For the report (your own words)
The two algorithms to compare are `cls_simple` and `cls_complex`. Read their cycle counts from the menu, note the CPU clock, and use 0.5 mW/MHz active and 15 uW sleep for the energy. The sleep mode itself is not implemented yet.


## Update (17 Dec): turning and set-down dash
* **Turning** is back to the original behaviour: the view turns with the rotation of the board about its own z axis (`MOTION_YAW_GRAVITY 0` in `motion.h`). Set it to 1 for the gravity-based version. `MOTION_YAW_AXIS` picks x / y / z if you hold the board differently.
* **Dash when laying the controller down**: setting the board on the table is a jolt too. A shock is now only confirmed one hop (67 ms) later, and thrown away if the board is then lying flat and still. The counter `motion_bumps_rejected()` shows how often that happened. If it still dashes on setting down, tweak in this order:
  1. `CLS_SHOCK_MG` in `classify.h` (2200): raise to 2800 to 3500 so only real shakes pass. Check the MG readout in the menu after a shake and after setting the board down, and put the threshold between the two.
  2. `CLS_ACC_P2P_LSB` / `CLS_GYR_P2P_LSB`: the board must count as "still" within 67 ms after the jolt. If it rocks on the table a little, raise them.
  3. `MOTION_SHOCK_COOLDOWN` is only for repeated shakes.
