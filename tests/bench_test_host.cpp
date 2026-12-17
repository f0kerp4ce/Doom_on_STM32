#include "main.h"
#include "link.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
extern "C" { extern int g_led1, g_led2, g_leds_on_at_stop; }
extern "C" {
extern uint8_t g_last_pkt[8192]; extern uint32_t g_tick, g_spi_cost_us; extern int g_autoinc;
extern int (*g_btn_fn)(int, uint32_t); extern void (*g_sig)(double, int16_t[3], int16_t[3]);
extern int g_stop2_count, g_wfi_count; extern uint8_t fc_reg[128]; void chip_reset(void);
}
extern "C" void sig_table(double, int16_t*, int16_t*);
#include "motion.h"
#include "doom_nano.cpp"

static uint32_t W = 0;                       /* time the CPU woke from the benchmark sleep */
static int pulse(uint32_t t, uint32_t a) { return t >= a && t < a + 200; }
static int btn(int pin, uint32_t t)
{
    if (pin == BTN_ENTR_Pin) return pulse(t, 4500) || pulse(t, 7000) || pulse(t, 8400) || (W && (pulse(t, W + 800) || pulse(t, W + 2900)));
    if (pin == BTN_DWN_Pin)  return pulse(t, 7500) || pulse(t, 7800) || pulse(t, 8100);
    if (pin == BTN_UP_Pin)   return W && (pulse(t, W + 2000) || pulse(t, W + 2300) || pulse(t, W + 2600));
    return 0;
}
static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)
static int ps_before = -1, ps_after_bench = -1, ps_end = -1, did_dump = 0, ps_menu_before = -1;

static int stray_pixels(void)        /* pixels on the table screen that are neither black nor the text colour */
{
    int n = 0;
    for (unsigned i = 0; i < FB_W * FB_H; i++) { uint8_t c = (fb[i >> 1] >> ((i & 1) * 4)) & 15; n += (c != COL_BLACK && c != COL_TEXT); }
    return n;
}
static int table_checked;
extern "C" void (*g_stop2_hook)(void);
static void on_sleep(void)                     /* the table is on the screen when the CPU goes to sleep */
{
    int n = stray_pixels(); table_checked = 1;
    printf("benchmark table screen when the sleep starts: %d stray pixels (must be 0)\n", n);
    CHECK(n == 0, "the benchmark table does not cover the whole screen: %d stray pixels (walls, menu box ... from the frame behind it)", n);
}

static int hook(int pin, uint32_t t)
{
    if (scene == GAME_PLAY && pin == BTN_UP_Pin) {
        { static uint32_t lo = 0; if (motion_overflows() != lo) { lo = motion_overflows(); printf("  overflow #%u noticed at t=%u ms (pstate %d, stop2 count %d, W=%u)\n", (unsigned)lo, (unsigned)t, pstate, g_stop2_count, (unsigned)W); } }
        if (!W && g_stop2_count >= 1) W = t;
        if (ps_menu_before < 0 && t >= 8350) ps_menu_before = pstate;
        if (W && ps_after_bench < 0 && t >= W + 1500) ps_after_bench = pstate;          /* waiting for FIRE */
        if (W && !did_dump && t >= W + 500 && getenv("DUMP")) {
            did_dump = 1; FILE *f = fopen("post_sleep.bin", "wb"); fwrite(g_last_pkt, 1, 1028, f); fclose(f);
        }
        if (W && ps_end < 0 && t >= W + 4300) {
            ps_end = pstate;
            printf("menu open before the benchmark: state %d (2 = MENU); slept: STOP2 %d x\n", ps_menu_before, g_stop2_count);
            printf("benchmark finished, waiting for FIRE: state %d (2 = MENU, must NOT have restarted: STOP2 count %d)\n", ps_after_bench, g_stop2_count);
            printf("after FIRE, then BACK to the pause screen: state %d (1 = PAUSE: still laid down, did not resume)\n", ps_end);
            printf("any LED lit when STOP2 was entered: %d (must be 0); LED1/2 after: %d %d\n", g_leds_on_at_stop, g_led1, g_led2);
    CHECK(g_leds_on_at_stop == 0, "LEDs burn during STOP2");
    printf("IMU registers after the run: CTRL1=%02x CTRL2=%02x FIFO_CTRL4=%02x\n", fc_reg[0x10], fc_reg[0x11], fc_reg[0x0A]);
            CHECK(ps_menu_before == PS_MENU, "menu not open");
            CHECK(g_stop2_count == 1, "benchmark ran %d times (FIRE to return must not start it again)", g_stop2_count);
            CHECK(ps_after_bench == PS_MENU, "not waiting in the menu after the benchmark (%d)", ps_after_bench);
            CHECK(ps_end == PS_PAUSE, "after BACK the game did not return to PAUSE (%d): laid-down state lost", ps_end);
            CHECK(fc_reg[0x10] == 0x08 && fc_reg[0x11] == 0x08 && fc_reg[0x0A] == 0x06, "IMU not resumed");
            CHECK(motion_overflows() == 0, "FIFO overflowed");
            printf(fails ? "BENCH MENU TEST FAILED (%d)\n" : "BENCH MENU OK\n", fails);
            exit(fails != 0);
        }
    }
    return btn(pin, t);
}

int main()
{
    SPI_HandleTypeDef spi; UART_HandleTypeDef uart;
    g_sig = sig_table; g_btn_fn = hook; g_stop2_hook = on_sleep;
    chip_reset(); g_autoinc = 1; g_spi_cost_us = 20;
    link_init(&uart);
    doom_init(&spi);
    for (;;) doom_loop();
}
