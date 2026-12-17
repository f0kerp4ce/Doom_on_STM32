#include "leds.h"

/* Pins on the PBL shield / Nucleo-L476RG */
#ifndef MATRIX_RCK_Pin
#define MATRIX_RCK_GPIO_Port GPIOB
#define MATRIX_RCK_Pin       GPIO_PIN_11
#endif
#ifndef LED1_Pin
#define LED1_GPIO_Port       GPIOB
#define LED1_Pin             GPIO_PIN_6
#endif
#ifndef LED2_Pin
#define LED2_GPIO_Port       GPIOC
#define LED2_Pin             GPIO_PIN_7
#endif

/* Wiring, from the shield schematic (Matrix.SchDoc): SI -> U1 -> U2 -> U3 (QH' feeds the next SI).
 * Shifting 24 bits MSB first, the first byte ends up in U3, the second in U2, the last in U1,
 * and bit 0 of a byte is that chip's QA, bit 7 its QH. Net names: G_Xn_Ym / R_Xn_Ym (green / red LED of column n, row m).
 *
 *   U1: QA G_X0_Y0  QB G_X1_Y0  QC G_X2_Y0  QD G_X3_Y0  QE G_X0_Y1  QF G_X1_Y1  QG G_X2_Y1  QH G_X3_Y1
 *   U2: QA G_X0_Y2  QB G_X1_Y2  QC G_X2_Y2  QD G_X3_Y2  QE R_X0_Y0  QF R_X1_Y0  QG R_X2_Y0  QH R_X3_Y0
 *   U3: QA R_X0_Y1  QB R_X1_Y1  QC R_X2_Y1  QD R_X3_Y1  QE R_X0_Y2  QF R_X1_Y2  QG R_X2_Y2  QH R_X3_Y2
 *
 * As one 24-bit word w = U3:U2:U1 that is simply: bit (x + 4*y) = green LED (x,y), bit (12 + x + 4*y) = red LED (x,y). */
#define GREEN_BIT(x, y)  ((x) + 4 * (y))
#define RED_BIT(x, y)    (12 + (x) + 4 * (y))

static SPI_HandleTypeDef *spi;
static int      play_mode;
static int      mode_known;              /* leds_mode() was called at least once since init */
static uint8_t  n_green_now = 0;
static int      have_bar;                /* 0: no game running, matrix stays dark */
static int      dark;
static uint32_t shown = 0xFFFFFFFFu;     /* what the chain currently shows, impossible value = unknown */
static uint32_t blink_t0;

/* The health bar is filled column by column, from the left column's top LED to the right column's bottom LED
 * (with the default orientation). Position 0 is the first LED, position 11 is the bottom right one. */
static void seq_to_xy(uint8_t i, uint8_t *x, uint8_t *y)
{
    uint8_t col = i / 3, row = i % 3;
    *x = LEDS_X0_IS_LEFT ? col : (uint8_t)(3 - col);
    *y = LEDS_Y0_IS_TOP  ? row : (uint8_t)(2 - row);
}

uint32_t leds_matrix_word(uint8_t n_green)
{
    uint32_t w = 0;
    for (uint8_t i = 0; i < 12; i++) {
        uint8_t x, y; seq_to_xy(i, &x, &y);
        w |= 1u << (i < n_green ? GREEN_BIT(x, y) : RED_BIT(x, y));
    }
    return w;
}

uint8_t leds_green_count(uint8_t health, uint8_t max_health)
{
    if (max_health == 0 || health == 0) return 0;
    uint32_t n = ((uint32_t)health * 12u + max_health - 1u) / max_health;     /* rounded up */
    return (uint8_t)(n > 12 ? 12 : n);
}

static void matrix_write(uint32_t w)
{
    if (!spi || w == shown) return;
    uint8_t b[3] = { (uint8_t)(w >> 16), (uint8_t)(w >> 8), (uint8_t)w };       /* U3, U2, U1 */
    HAL_SPI_Transmit(spi, b, 3, 10);                                             /* IMU CS stays high: the IMU ignores it */
    HAL_GPIO_WritePin(MATRIX_RCK_GPIO_Port, MATRIX_RCK_Pin, GPIO_PIN_SET);       /* latch: outputs change now */
    HAL_GPIO_WritePin(MATRIX_RCK_GPIO_Port, MATRIX_RCK_Pin, GPIO_PIN_RESET);
    shown = w;
}

static void mode_write(int led1, int led2)
{
    HAL_GPIO_WritePin(LED1_GPIO_Port, LED1_Pin, led1 ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(LED2_GPIO_Port, LED2_Pin, led2 ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

void leds_init(SPI_HandleTypeDef *hspi)
{
    spi = hspi;
    if (!spi) return;
    GPIO_InitTypeDef g = {0};
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    g.Mode = GPIO_MODE_OUTPUT_PP; g.Pull = GPIO_NOPULL; g.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_WritePin(MATRIX_RCK_GPIO_Port, MATRIX_RCK_Pin, GPIO_PIN_RESET);
    mode_write(0, 0);
    g.Pin = MATRIX_RCK_Pin; HAL_GPIO_Init(MATRIX_RCK_GPIO_Port, &g);
    g.Pin = LED1_Pin;       HAL_GPIO_Init(LED1_GPIO_Port, &g);
    g.Pin = LED2_Pin;       HAL_GPIO_Init(LED2_GPIO_Port, &g);
    shown = 0xFFFFFFFFu; n_green_now = 0; have_bar = 0; play_mode = 0; mode_known = 0; dark = 0;
    matrix_write(0);                                                             /* everything off */
}

void leds_health(uint8_t health, uint8_t max_health)
{
    n_green_now = leds_green_count(health, max_health);
    have_bar = 1;
    if (!dark) matrix_write(leds_matrix_word(n_green_now));
}

void leds_bar_off(void)
{
    have_bar = 0;
    if (!dark) matrix_write(0);
}

void leds_mode(int play)
{
    int p = play != 0;
    if (mode_known && p == play_mode) return;           /* called every frame: only act on a change */
    mode_known = 1;
    play_mode = p;
    if (!spi || dark) return;
    if (play_mode) mode_write(1, 1);
    else { blink_t0 = HAL_GetTick(); mode_write(LEDS_STOP_PATTERN == LEDS_STOP_ALTERNATE, 0); }
}

void leds_tick(void)
{
    if (!spi || dark || play_mode || LEDS_STOP_PATTERN != LEDS_STOP_ALTERNATE) return;
    int phase = ((HAL_GetTick() - blink_t0) / 500u) & 1u;
    mode_write(phase == 0, phase == 1);
}

void leds_dark(void)
{
    if (!spi) return;
    dark = 1;
    matrix_write(0);
    mode_write(0, 0);
}

void leds_restore(void)
{
    if (!spi) return;
    dark = 0;
    matrix_write(have_bar ? leds_matrix_word(n_green_now) : 0);
    mode_known = 0;
    leds_mode(play_mode);                    /* writes the lights again */
}

void leds_selftest(void)
{
    if (!spi) return;
    for (uint8_t n = 0; n <= 12; n++) { matrix_write(leds_matrix_word(n)); HAL_Delay(120); }
    HAL_Delay(300);
    leds_restore();
}
