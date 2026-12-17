#ifndef PROF_H
#define PROF_H

/* Cycle counting with the Cortex-M4 DWT cycle counter (counts CPU clock cycles).
 *
 *   prof_init();                          // once at start-up
 *   PROF_MEASURE(cycles, algo(buf, n));   // cycles = CPU cycles used by algo()
 *
 * Time  = cycles / f_cpu          (f_cpu = HAL_RCC_GetHCLKFreq())
 * Interrupts are disabled while measuring, otherwise SysTick (every 1 ms)
 * and the UART DMA would add their cycles to the result. */

#include "main.h"
#include <stdint.h>

static inline void prof_init(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL  |= DWT_CTRL_CYCCNTENA_Msk;
}

static inline uint32_t prof_now(void) { return DWT->CYCCNT; }

/* Cost of the measurement itself (two counter reads), subtracted from results */
static inline uint32_t prof_overhead(void)
{
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    uint32_t t0 = DWT->CYCCNT;
    uint32_t t1 = DWT->CYCCNT;
    __set_PRIMASK(primask);
    return t1 - t0;
}

#define PROF_MEASURE(result, code)                         \
    do {                                                   \
        uint32_t _pm = __get_PRIMASK();                    \
        __disable_irq();                                   \
        uint32_t _t0 = DWT->CYCCNT;                        \
        code;                                              \
        uint32_t _t1 = DWT->CYCCNT;                        \
        __set_PRIMASK(_pm);                                \
        (result) = _t1 - _t0 - prof_overhead();            \
    } while (0)

#endif
