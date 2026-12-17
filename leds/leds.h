#ifndef LEDS_H
#define LEDS_H
/* PBL shield LEDs.
 *
 *  1. The 3 x 4 bicolor matrix: three 74HC595 shift registers in a chain on the shared SPI2 bus
 *     (SI = MOSI PC3, SCK = PB13) with the latch RCK on PB11. Outputs are active high.
 *     Used as a health bar: 12 LEDs, filled column by column, green = health left, red = health lost.
 *  2. LED1 (PB6) and LED2 (PC7): plain GREEN LEDs (not bicolor), active high. Used as mode lights.
 *
 * leds_init() sets up the three GPIO pins itself, nothing is needed in CubeMX for them.
 */
#include "main.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- physical orientation of the matrix. Check with leds_selftest() and flip if it is mirrored. ---- */
#define LEDS_X0_IS_LEFT   1     /* schematic column X0 is the left-most column when you look at the board */
#define LEDS_Y0_IS_TOP    0     /* schematic row Y0 is the top row */

/* ---- what the mode lights do while the game is NOT in play mode (pause, menu, benchmark, title) ---- */
#define LEDS_STOP_OFF       0   /* both off */
#define LEDS_STOP_ALTERNATE 1   /* the two lights blink alternately (LED1, LED2, LED1, ...) every 500 ms */
#ifndef LEDS_STOP_PATTERN
#define LEDS_STOP_PATTERN   LEDS_STOP_OFF
#endif

/* NULL disables everything (the functions below then do nothing). The handle must be the SPI2 handle. */
void leds_init(SPI_HandleTypeDef *hspi);

/* Health bar. health / max_health in 12 steps, rounded UP, so any health above 0 shows at least one
 * green LED and 0 health is all red. Sends to the chip only when the picture changes. */
void leds_health(uint8_t health, uint8_t max_health);

/* No game running (title screen): matrix dark. */
void leds_bar_off(void);

/* Mode lights: 1 = play (both on), 0 = stopped (see LEDS_STOP_PATTERN) */
void leds_mode(int play);
void leds_tick(void);                 /* call once per frame, only needed for LEDS_STOP_ALTERNATE */

/* Before STOP2 sleep: everything dark. leds_restore() brings back the last health bar and mode. */
void leds_dark(void);
void leds_restore(void);

/* Test pattern: lights the 12 matrix LEDs green one after the other in the order the health bar uses. */
void leds_selftest(void);

/* ---- exposed for tests ---- */
uint32_t leds_matrix_word(uint8_t n_green);     /* the 24-bit word for n_green (0..12) green LEDs */
uint8_t  leds_green_count(uint8_t health, uint8_t max_health);

#ifdef __cplusplus
}
#endif
#endif
