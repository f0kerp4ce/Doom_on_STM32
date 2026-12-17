#ifndef BENCH_H
#define BENCH_H
/* Benchmark: one active period (64 samples at 480 Hz, classify) then a 5 s sleep.
 *
 * Four variants, identical window and data path; only the way the CPU waits for the next sample differs:
 *   POLL  the CPU spins on the IMU status register
 *   INT   the IMU's data-ready line (INT1 = PA12) wakes the CPU from WFI for every sample
 * each combined with cls_simple / cls_complex.
 *
 * Only cycles in which the CPU is awake are counted. Energy follows the course model:
 *   active: 0.5 mW per MHz of CPU clock      sleep: 15 uW
 */
#include "main.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BENCH_SAMPLES        64
#define BENCH_SLEEP_S        5
#define BENCH_ACTIVE_MW_PER_MHZ  0.5f
#define BENCH_SLEEP_UW           15.0f

/* 1: real STOP2 with an RTC wake-up (needs the RTC enabled in CubeMX, see README_BENCH.md)
 * 0: light sleep (WFI, woken by the 1 ms tick) until 5 s have passed. Works without the RTC. */
#ifndef BENCH_STOP2
#define BENCH_STOP2          1
#endif

enum { BENCH_POLL_SIMPLE, BENCH_POLL_COMPLEX, BENCH_INT_SIMPLE, BENCH_INT_COMPLEX, BENCH_ROWS };

typedef struct {
    uint8_t  valid;           /* 0: could not run (interrupt line not wired) */
    uint32_t algo_cycles;     /* the classifier alone */
    uint32_t total_cycles;    /* everything the CPU did while awake: collecting 64 samples + classifier */
    uint32_t wakeups;         /* interrupt variants: how often the CPU was woken */
} bench_row_t;

typedef struct {
    bench_row_t row[BENCH_ROWS];
    uint32_t    f_hz;         /* CPU clock the numbers were measured at */
    uint8_t     int_ok;       /* the INT1 line delivered an interrupt in the pre-flight check */
} bench_t;

/* Energy of a number of awake cycles at the measured clock, in microjoule */
float bench_energy_uj(const bench_t *b, uint32_t cycles);
float bench_sleep_energy_uj(void);

/* Blocking, about 1 s. Board must lie still. Leaves the IMU configured as the game expects. */
void bench_run(bench_t *b);

/* Blocking 5 s. IMU is powered down for the sleep and resumed afterwards (call motion_restart() after). */
void bench_sleep(void);

#ifdef __cplusplus
}
#endif
#endif
