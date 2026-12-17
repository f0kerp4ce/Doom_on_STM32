# Benchmark mode (menu: BENCHMARK)

Pause the game (lay the board down), press FIRE for the menu, pick **BENCHMARK**, press FIRE.
It runs four variants (about 1 s), shows the table, sleeps 5 s, then adds the sleep numbers below the table.
FIRE returns to the menu.

## What is measured
One active period = collect 64 samples at 480 Hz (133 ms), then classify them. All four variants read the same 12 bytes per sample from the IMU. Only the way the CPU waits differs.

| Row | Waiting for the next sample |
|---|---|
| POL S / POL C | the CPU spins on the IMU status register (awake for the whole 133 ms) |
| INT S / INT C | the IMU's data-ready line (INT1 = PA12) wakes the CPU from `WFI`, one wake-up per sample, tick suspended |

S = `cls_simple`, C = `cls_complex`.

Columns: `ALGK` kilocycles of the classifier alone, `UJ` its energy, `TOTK` kilocycles the CPU was **awake** for the whole period (collecting + classifying), `UJ` that energy.
Below the table (after the sleep): `SLEEP 5S 15UW 75UJ` and `SHARE PCT`, the sleep energy as a percentage of (active + sleep) for each row, in table order.

Energy follows the course model: 0.5 mW per MHz while awake, 15 uW asleep. **These are model numbers, not measurements.** The board has no current sensor. Note that 0.5 mW/MHz x f x (cycles / f) = 0.5 nJ per cycle, independent of the clock, so in this model the clock only matters for how long the period lasts.

How the awake cycles are counted: the DWT cycle counter is read when the CPU wakes (first thing in the interrupt) and just before it goes back to `WFI`; only the segments in between are added up.

## CubeMX changes you need (once)
1. **PA12**: `GPIO_EXTI12`, mode "External Interrupt Mode with Rising edge trigger detection", no pull, user label `IMU_INT1`. NVIC tab: enable **EXTI line[15:10] interrupts**. Without this the benchmark detects it in a pre-flight check, shows `NO INT1` and marks the two INT rows `N/A`.
2. **RTC** (for the real STOP2 sleep): RCC -> LSE = Crystal/Ceramic Resonator (the Nucleo-64 has the 32.768 kHz crystal). RTC: Activate Clock Source, tick **Internal WakeUp**, clock source LSE. NVIC: enable **RTC wake-up interrupt through EXTI line 20**. Leave the prescalers at the defaults (127 / 255).
3. Add `imu/bench.c` to `target_sources` in CMake.

No RTC yet? Set `#define BENCH_STOP2 0` in `bench.h` (or `-DBENCH_STOP2=0`). The sleep is then a light `WFI` sleep until 5 s have passed, which works without the RTC but is not STOP2.

## What was verified (simulated chip, no hardware)
* Polling collects 64 consecutive samples with no gaps; the interrupt variant wakes exactly once per sample (64 wake-ups) and the tick is suspended while it sleeps.
* At 80 MHz the polling rows cost about 10.6 M awake cycles (5.3 mJ), the interrupt rows about 0.2 M. The simulated SPI transaction cost was set to 40 us, so these are only a plausibility check.
* The sleep: IMU powered down before STOP2, RTC armed for 5 s, `SystemClock_Config()` called after the wake-up, IMU back at 480 Hz + FIFO afterwards.
* Menu run: BENCHMARK runs once, FIFO does not overflow, the laid-down state survives, BACK returns to PAUSE (not to play), FIRE to leave the screen does not start the benchmark again.
* A missing INT1 connection does not hang.

## NOT verified: needs your board
* The **algorithm cycle counts** (host shows 0).
* **STOP2 itself**: the clocks come back at the 4 MHz default and `SystemClock_Config()` restores them. If the viewer shows garbage after the wake-up, the UART needs a re-init (tell me). While debugging with ST-LINK, STOP modes can drop the debug connection.
* `HAL_RTCEx_SetWakeUpTimer_IT` is called with 3 arguments (the STM32L4 HAL signature). If your HAL version complains about the argument count, tell me.
* The 5 s are as accurate as the LSE crystal.
* For a **measured** sleep current (instead of the model), the Nucleo has the IDD jumper JP6 for a multimeter. That would be the base for an energy-versus-frequency measurement.
