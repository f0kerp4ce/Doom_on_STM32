#include <stdio.h>
#include <string.h>
#include "main.h"
#include "leds.h"
extern uint8_t g_matrix_out[24]; extern int g_led1, g_led2, g_matrix_latches;
extern uint32_t g_tick; extern int g_autoinc;
static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

/* Independent transcription of the schematic netlist: which net each 74HC595 output drives.
 * (pin 15 = QA, 1 = QB, 2 = QC, 3 = QD, 4 = QE, 5 = QF, 6 = QG, 7 = QH). Position 0..7 = U1, 8..15 = U2, 16..23 = U3. */
static const char *NET[24] = {
    "G_X0_Y0","G_X1_Y0","G_X2_Y0","G_X3_Y0","G_X0_Y1","G_X1_Y1","G_X2_Y1","G_X3_Y1",    /* U1 */
    "G_X0_Y2","G_X1_Y2","G_X2_Y2","G_X3_Y2","R_X0_Y0","R_X1_Y0","R_X2_Y0","R_X3_Y0",    /* U2 */
    "R_X0_Y1","R_X1_Y1","R_X2_Y1","R_X3_Y1","R_X0_Y2","R_X1_Y2","R_X2_Y2","R_X3_Y2" };  /* U3 */

/* what the board shows: grid[row y][column x] = 'G', 'R', 'B' (both, a bug) or '.' */
static void physical(char grid[3][4])
{
    memset(grid, '.', 12);
    for (int p = 0; p < 24; p++) {
        if (!g_matrix_out[p]) continue;
        char color = NET[p][0]; int x = NET[p][3] - '0', y = NET[p][6] - '0';
        char *cell = &grid[y][x];
        *cell = (*cell == '.') ? color : 'B';
    }
}
static void show(const char *title, char g[3][4])
{
    printf("%-26s  %c%c%c%c\n%26s  %c%c%c%c\n%26s  %c%c%c%c\n", title, g[0][0], g[0][1], g[0][2], g[0][3], "", g[1][0], g[1][1], g[1][2], g[1][3], "", g[2][0], g[2][1], g[2][2], g[2][3]);
}
static int count(char g[3][4], char c) { int n = 0; for (int y = 0; y < 3; y++) for (int x = 0; x < 4; x++) n += g[y][x] == c; return n; }

int main(void)
{
    SPI_HandleTypeDef h; char g[3][4];
    leds_init(&h);
    CHECK(count((physical(g), g), 'G') == 0, "matrix not dark after init");

    int hp[] = { 100, 91, 50, 8, 1, 0 };
    for (unsigned i = 0; i < sizeof hp / sizeof *hp; i++) {
        leds_health((uint8_t)hp[i], 100); physical(g);
        char t[40]; sprintf(t, "health %d / 100", hp[i]); show(t, g);
        int ng = leds_green_count((uint8_t)hp[i], 100);
        CHECK(count(g, 'G') == ng && count(g, 'R') == 12 - ng && count(g, 'B') == 0, "health %d: %d green %d red", hp[i], count(g, 'G'), count(g, 'R'));
        /* column by column, left to right, top to bottom: the greens are exactly the first ng LEDs of that order */
        for (int k = 0; k < 12; k++) {
            char cell = g[k % 3][k / 3];
            CHECK(cell == (k < ng ? 'G' : 'R'), "health %d: position %d is %c", hp[i], k, cell);
        }
    }
    /* the example from the request: 11/12 health -> only the bottom right LED is red */
    leds_health(11, 12); physical(g);
    show("11 / 12 health", g);
    CHECK(g[2][3] == 'R' && count(g, 'G') == 11, "11/12: bottom right must be the only red one");
    leds_health(0, 12); physical(g);
    CHECK(count(g, 'R') == 12 && count(g, 'G') == 0, "0 health: all red");
    leds_health(12, 12); physical(g);
    CHECK(count(g, 'G') == 12, "full health: all green");

    /* the chip is only written when the picture changes */
    int l0 = g_matrix_latches;
    for (int i = 0; i < 100; i++) leds_health(12, 12);
    CHECK(g_matrix_latches == l0, "needless SPI traffic: %d extra latches", g_matrix_latches - l0);
    leds_health(11, 12);
    CHECK(g_matrix_latches == l0 + 1, "change not latched once");

    /* mode lights */
    leds_mode(1); CHECK(g_led1 && g_led2, "play: both on");
    leds_mode(0); CHECK(!g_led1 && !g_led2, "stopped: both off");
    leds_mode(1); leds_dark(); physical(g);
    CHECK(!g_led1 && !g_led2 && count(g, 'G') + count(g, 'R') == 0, "dark: everything off");
    leds_restore(); physical(g);
    CHECK(g_led1 && g_led2 && count(g, 'G') == 11 && g[2][3] == 'R', "restore: bar and lights back");
    leds_bar_off(); physical(g); CHECK(count(g, 'G') + count(g, 'R') == 0, "title screen: matrix dark");
    leds_restore(); physical(g); CHECK(count(g, 'G') + count(g, 'R') == 0, "restore must not bring back a bar when none is shown");

    printf(fails ? "LED TEST FAILED (%d)\n" : "LEDS OK\n", fails);
    return fails != 0;
}
