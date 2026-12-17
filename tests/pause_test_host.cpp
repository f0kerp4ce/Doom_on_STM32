#include "main.h"
#include "link.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
extern "C" {
extern uint8_t g_last_pkt[8192];
extern uint8_t g_matrix_out[24]; extern int g_led1, g_led2, g_matrix_latches;
extern uint32_t g_tick; extern int g_autoinc; extern int (*g_btn_fn)(int, uint32_t);
extern void (*g_sig)(double, int16_t[3], int16_t[3]); extern int g_uart_frames;
void chip_reset(void);
}
/* scenario first: arduino_compat.h turns 'double' into 'float', which must not touch these signatures */
/* ---- physical scenario (ms of virtual time) ---- */
static int hand(double t) { return t >= 4000 && !(t >= 8000 && t < 10500); }   /* 0-4 s table, 8-10.5 s table */
static double spikes[] = { 6500, 9600, 14500 };
static void sig(double t, int16_t a[3], int16_t g[3])
{
    double ax = 0, ay = 0, az = 8197, gx = 0, gy = 0;
    if (hand(t)) {
        double s = sin(2 * M_PI * 9 * t / 1000.0);
        ax += 0.05 * 8197 * s; ay += 0.04 * 8197 * cos(2 * M_PI * 7 * t / 1000.0);
        gx += 5 / 0.035 * s;   gy += 4 / 0.035 * cos(2 * M_PI * 11 * t / 1000.0);
    }
    for (double s0 : spikes) if (t >= s0 && t < s0 + 20) ax += 3 * 8197;
    a[0] = (int16_t)ax; a[1] = (int16_t)ay; a[2] = (int16_t)az;
    g[0] = (int16_t)(gx + 140); g[1] = (int16_t)(gy - 90); g[2] = 60;
}

/* ---- scripted buttons ---- */
static int btn(int pin, uint32_t t)
{
    if (pin == BTN_ENTR_Pin) return (t >= 4500 && t < 4700) || (t >= 10000 && t < 10200) || (t >= 12300 && t < 12500) || (t >= 13000 && t < 13200);
    if (pin == BTN_UP_Pin)   return (t >= 5000 && t < 6000) || (t >= 12700 && t < 12900);
    if (pin == BTN_DWN_Pin)  return (t >= 12000 && t < 12200);
    return 0;
}

#include "doom_nano.cpp"


/* ---- checkpoints ---- */
struct Snap { double x, y, dx, dy; int ps, cx, done; int l1, l2, greens, reds, latches; unsigned hud; };
static unsigned hud_sum(void)      /* health and key symbols and numbers: x < 58, rows 56..63 */
{
    unsigned h = 0;
    for (int y = 56; y < 64; y++) for (int x = 0; x < 58; x++) { unsigned i = y * FB_W + x; h = h * 31 + ((fb[i >> 1] >> ((i & 1) * 4)) & 15); }
    return h;
}
static Snap S[12];
static const uint32_t CK[12] = { 5000, 6400, 7400, 9800, 10400, 11000, 12000, 13500, 14400, 15500, 0, 0 };
static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static void finish(void)
{
    #define MOVED(i,j) hypot(S[j].x - S[i].x, S[j].y - S[i].y)
    double back1 = -((S[2].x - S[1].x) * S[1].dx + (S[2].y - S[1].y) * S[1].dy);
    double back2 = -((S[9].x - S[8].x) * S[8].dx + (S[9].y - S[8].y) * S[8].dy);
    printf("t=5.0 s state %d | walked forward %.2f cells by 6.4 s\n", S[0].ps, hypot(S[1].x - S[0].x, S[1].y - S[0].y));
    printf("shake at 6.5 s: moved back %.2f cells (state %d)\n", back1, S[2].ps);
    printf("laid down since 8.0 s: state at 9.8 s = %d (1 = PAUSE), moved while paused: %.3f (shake at 9.6 s was thrown away)\n", S[3].ps, MOVED(3, 4));
    printf("FIRE at 10.0 s: state at 11.0 s = %d (2 = MENU); hand held since 10.5 s, still state %d at 12.0 s\n", S[5].ps, S[6].ps);
    printf("menu: ALGO toggled -> complex=%d; BACK with controller in hand -> state at 13.5 s = %d (0 = PLAY)\n", S[7].cx, S[7].ps);
    printf("second shake at 14.5 s: moved back %.2f cells\n", back2);
    CHECK(S[0].ps == PS_PLAY, "playing at 5 s: state %d (stale 'laid' from the title screen paused the game?)", S[0].ps);
    CHECK(MOVED(0, 1) > 0.5, "did not walk forward");
    CHECK(back1 > 0.5, "first dash too short / not backward: %.2f", back1);
    CHECK(S[3].ps == PS_PAUSE, "not paused at 9.8 s (%d)", S[3].ps);
    CHECK(MOVED(3, 4) < 0.001, "world moved while paused");
    CHECK(S[5].ps == PS_MENU, "menu not open at 11 s (%d)", S[5].ps);
    CHECK(S[6].ps == PS_MENU, "picking up the controller left the menu (%d): unpause lock broken", S[6].ps);
    CHECK(S[7].cx == 1, "ALGO did not toggle to complex");
    CHECK(S[7].ps == PS_PLAY, "BACK with the controller in hand did not resume (%d)", S[7].ps);
    CHECK(back2 > 0.5, "second dash after resume failed: %.2f", back2);
    CHECK(MOVED(7, 8) < 0.6, "walked on its own after resume: %.2f", MOVED(7, 8));
    /* LEDs: mode lights follow the state, the bar follows player.health (100 here, never hurt in this script) */
    printf("LED1/LED2 at 5 s (play): %d %d | 9.8 s (pause): %d %d | 11 s (menu): %d %d | 13.5 s (play again): %d %d\n",
           S[0].l1, S[0].l2, S[3].l1, S[3].l2, S[5].l1, S[5].l2, S[7].l1, S[7].l2);
    printf("matrix at 5 s: %d green %d red; %d latches in the whole run\n", S[0].greens, S[0].reds, S[9].latches);
    CHECK(S[7].hud == S[1].hud, "HUD differs after the menu (leftovers of the menu box in the HUD rows?)");
    CHECK(S[0].l1 && S[0].l2, "play: both mode lights must be on");
    CHECK(!S[3].l1 && !S[3].l2, "pause: lights must be off");
    CHECK(!S[5].l1 && !S[5].l2, "menu: lights must be off");
    CHECK(S[7].l1 && S[7].l2, "after BACK: lights must be on again");
    CHECK(S[0].greens == 12 && S[0].reds == 0, "full health: expected 12 green, got %d green %d red", S[0].greens, S[0].reds);
    CHECK(S[9].latches == S[0].latches, "matrix rewritten %d times while health was unchanged", S[9].latches - S[0].latches);
    printf(fails ? "PAUSE TEST FAILED (%d)\n" : "PAUSE/MENU/DASH OK\n", fails);
    exit(fails != 0);
}

static int hook(int pin, uint32_t t)
{
    if (scene == GAME_PLAY && pin == BTN_UP_Pin) {
        static int lp = -1, lL = -1; int L = input_laid_down();
        if (getenv("TRACE") && (pstate != lp || L != lL)) { printf("  t=%u ms: pstate=%d laid=%d\n", t, pstate, L); lp = pstate; lL = L; }
        for (int i = 0; i < 10; i++)
            if (CK[i] && !S[i].done && t >= CK[i]) {
                if (getenv("DUMP") && (i == 3 || i == 5)) { char fn[32]; sprintf(fn, "frame%d.bin", i); FILE *f = fopen(fn, "wb"); fwrite(g_last_pkt, 1, 1028, f); fclose(f); }
                int gr = 0, rd = 0; for (int k = 0; k < 12; k++) { gr += g_matrix_out[k]; rd += g_matrix_out[12 + k]; }
                S[i] = { player.pos.x, player.pos.y, player.dir.x, player.dir.y, pstate, input_is_complex(), 1, g_led1, g_led2, gr, rd, g_matrix_latches, hud_sum() };
            }
        if (t >= 16000) finish();
    }
    return btn(pin, t);
}

int main()
{
    SPI_HandleTypeDef spi; UART_HandleTypeDef uart;
    g_sig = sig; g_btn_fn = hook;
    chip_reset(); g_autoinc = 1;
    link_init(&uart);
    doom_init(&spi);
    for (;;) doom_loop();
}
