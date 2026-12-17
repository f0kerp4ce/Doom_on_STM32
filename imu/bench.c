#include "bench.h"
#include "imu.h"
#include "classify.h"
#include "motion.h"
#include "prof.h"

#ifndef IMU_INT1_Pin
#define IMU_INT1_Pin  GPIO_PIN_12        /* PA12 on the PBL shield */
#endif

#if BENCH_STOP2
extern RTC_HandleTypeDef hrtc;           /* from CubeMX (RTC enabled, wake-up interrupt on) */
extern void SystemClock_Config(void);    /* from main.c: the clocks fall back to 4 MHz MSI after STOP2 */
#endif

static imu_pair_t win[BENCH_SAMPLES];

/* ---------- interrupt plumbing ---------- */
static volatile uint8_t  drdy_flag;
static volatile uint32_t t_wake;         /* DWT cycle counter on entering the interrupt */

/* Overrides the weak HAL callback. The HAL's own EXTI handler (about 30 cycles) runs before this and is not counted. */
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
    if (GPIO_Pin == IMU_INT1_Pin) { t_wake = DWT->CYCCNT; drdy_flag = 1; }
}

static inline uint32_t cyc(void) { return DWT->CYCCNT; }

/* ---------- one run: collect 64 samples, then classify ---------- */
static uint32_t collect_polling(void)
{
    uint32_t t0 = cyc();
    int n = 0;
    while (n < BENCH_SAMPLES) {
        int s = imu_status();
        if (s >= 0 && (s & 0x03) == 0x03 && imu_read_pair(&win[n]) == IMU_OK) n++;
    }
    return cyc() - t0;                    /* the CPU is awake for the whole window */
}

static uint32_t collect_interrupt(uint32_t *wakeups)
{
    uint32_t busy = 0, wakes = 0;
    int n = 0;

    HAL_SuspendTick();                    /* only the IMU may wake the CPU, not the 1 ms tick */
    drdy_flag = 0;
    uint32_t seg = cyc();                 /* start of the current awake segment */
    imu_drdy_int(1);

    while (n < BENCH_SAMPLES) {
        int slept = 0;
        __disable_irq();                  /* no gap between "is there a sample?" and going to sleep */
        if (!drdy_flag) {
            busy += cyc() - seg;          /* close the awake segment */
            __WFI();                      /* wakes on the pending interrupt even with PRIMASK set */
            slept = 1;
        }
        __enable_irq();                   /* the interrupt runs here and sets drdy_flag / t_wake */
        if (!drdy_flag) { seg = cyc(); continue; }          /* spurious wake-up */
        if (slept) { seg = t_wake; wakes++; }
        drdy_flag = 0;
        if (imu_read_pair(&win[n]) == IMU_OK) n++;
    }
    imu_drdy_int(0);
    busy += cyc() - seg;
    HAL_ResumeTick();
    *wakeups = wakes;
    return busy;
}

static void run_variant(int interrupt, int complex, bench_row_t *r)
{
    cls_t c;
    uint32_t wakes = 0;
    uint32_t busy = interrupt ? collect_interrupt(&wakes) : collect_polling();
    uint32_t algo = 0;
    if (complex) { PROF_MEASURE(algo, cls_complex(win, 0, &c)); }
    else         { PROF_MEASURE(algo, cls_simple (win, 0, &c)); }
    r->valid = 1;
    r->algo_cycles = algo;
    r->total_cycles = busy + algo;
    r->wakeups = wakes;
}

/* Does the INT1 line reach the MCU? (PA12 must be an EXTI pin, rising edge, interrupt enabled in CubeMX) */
static int int_line_works(void)
{
    imu_pair_t dummy;
    imu_drdy_int(0);
    (void)imu_read_pair(&dummy);          /* clear a latched line */
    drdy_flag = 0;
    imu_drdy_int(1);
    uint32_t t0 = HAL_GetTick();
    while (!drdy_flag && HAL_GetTick() - t0 < 20) { }      /* a sample comes every 2 ms */
    int ok = drdy_flag;
    imu_drdy_int(0);
    (void)imu_read_pair(&dummy);
    drdy_flag = 0;
    return ok;
}

void bench_run(bench_t *b)
{
    for (int i = 0; i < BENCH_ROWS; i++) b->row[i] = (bench_row_t){ 0, 0, 0, 0 };
    b->f_hz = HAL_RCC_GetHCLKFreq();
    b->int_ok = (uint8_t)int_line_works();

    /* let the 480 Hz stream settle, then run the four variants on fresh data */
    run_variant(0, 0, &b->row[BENCH_POLL_SIMPLE]);
    run_variant(0, 1, &b->row[BENCH_POLL_COMPLEX]);
    if (b->int_ok) {
        run_variant(1, 0, &b->row[BENCH_INT_SIMPLE]);
        run_variant(1, 1, &b->row[BENCH_INT_COMPLEX]);
    }
}

/* ---------- energy model ---------- */
float bench_energy_uj(const bench_t *b, uint32_t cycles)
{
    float f_mhz = (float)b->f_hz / 1e6f;
    float p_mw  = BENCH_ACTIVE_MW_PER_MHZ * f_mhz;      /* mW while awake */
    float t_s   = (float)cycles / (float)b->f_hz;
    return p_mw * t_s * 1000.0f;                        /* mW * s = mJ -> uJ */
}
float bench_sleep_energy_uj(void) { return BENCH_SLEEP_UW * BENCH_SLEEP_S; }

/* ---------- sleep ---------- */
void bench_sleep(void)
{
    imu_power_down();
#if BENCH_STOP2
    HAL_SuspendTick();
    HAL_RTCEx_SetWakeUpTimer_IT(&hrtc, BENCH_SLEEP_S - 1, RTC_WAKEUPCLOCK_CK_SPRE_16BITS);   /* counts (n + 1) seconds */
    HAL_PWREx_EnterSTOP2Mode(PWR_STOPENTRY_WFI);
    SystemClock_Config();                                /* clocks are back at the 4 MHz reset default */
    HAL_RTCEx_DeactivateWakeUpTimer(&hrtc);
    HAL_ResumeTick();
#else
    uint32_t t0 = HAL_GetTick();
    while (HAL_GetTick() - t0 < BENCH_SLEEP_S * 1000u) __WFI();   /* sleeps between 1 ms ticks */
#endif
    imu_resume();
    HAL_Delay(10);                                       /* sensor start-up */
}
