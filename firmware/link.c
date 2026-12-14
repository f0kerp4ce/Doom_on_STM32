#include "link.h"
#include <string.h>

/* Packet layout (MCU -> PC):
 *   [0]      0xA5  sync
 *   [1]      0x5A  sync
 *   [2]      button bits
 *   [3..1026] framebuffer (1024 bytes)
 *   [1027]   XOR of bytes [2..1026]
 */
#define PKT_LEN (2 + 1 + FB_BYTES + 1)

static UART_HandleTypeDef *h_uart;
static uint8_t pkt[PKT_LEN];
static volatile uint8_t tx_busy;
static uint8_t invert_flag;

/* Working framebuffer, separate from the packet so drawing never races the DMA */
static uint8_t fb_store[FB_BYTES];
uint8_t *fb = fb_store;

void link_init(UART_HandleTypeDef *huart)
{
    h_uart = huart;
    memset(pkt, 0, sizeof pkt);
    pkt[0] = 0xA5;
    pkt[1] = 0x5A;
    tx_busy = 0;
}

/* Needs the USART2 global interrupt enabled in CubeMX */
void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart == h_uart) {
        tx_busy = 0;
    }
}

int link_ready(void)
{
    return !tx_busy;
}

void link_set_invert(int on)
{
    invert_flag = on ? BTN_BIT_INVERT : 0;
}

void link_send_frame(uint8_t buttons)
{
    pkt[2] = buttons | invert_flag;
    memcpy(&pkt[3], fb_store, FB_BYTES);

    uint8_t x = 0;
    for (int i = 2; i < PKT_LEN - 1; i++) {
        x ^= pkt[i];
    }
    pkt[PKT_LEN - 1] = x;

    tx_busy = 1;
    if (HAL_UART_Transmit_DMA(h_uart, pkt, PKT_LEN) != HAL_OK) {
        tx_busy = 0;
    }
}

/* Buttons are active low (external 8.2k pull-up on the shield) */
uint8_t buttons_read(void)
{
    uint8_t b = 0;
    if (HAL_GPIO_ReadPin(BTN_UP_GPIO_Port,  BTN_UP_Pin)  == GPIO_PIN_RESET) b |= BTN_BIT_UP;
    if (HAL_GPIO_ReadPin(BTN_DWN_GPIO_Port, BTN_DWN_Pin) == GPIO_PIN_RESET) b |= BTN_BIT_DWN;
    if (HAL_GPIO_ReadPin(BTN_L_GPIO_Port,   BTN_L_Pin)   == GPIO_PIN_RESET) b |= BTN_BIT_L;
    if (HAL_GPIO_ReadPin(BTN_R_GPIO_Port,   BTN_R_Pin)   == GPIO_PIN_RESET) b |= BTN_BIT_R;
    if (HAL_GPIO_ReadPin(BTN_ENTR_GPIO_Port, BTN_ENTR_Pin) == GPIO_PIN_RESET) b |= BTN_BIT_ENTR;
    return b;
}

void fb_clear(void)
{
    memset(fb, 0, FB_BYTES);
}

void fb_pixel(int x, int y, int on)
{
    if ((unsigned)x >= FB_W || (unsigned)y >= FB_H) return;
    uint8_t mask = (uint8_t)(1u << (y & 7));
    if (on) fb[x + (y >> 3) * FB_W] |= mask;
    else    fb[x + (y >> 3) * FB_W] &= (uint8_t)~mask;
}

void fb_rect(int x, int y, int w, int h, int filled)
{
    for (int j = 0; j < h; j++) {
        for (int i = 0; i < w; i++) {
            int edge = (i == 0 || j == 0 || i == w - 1 || j == h - 1);
            if (filled || edge) fb_pixel(x + i, y + j, 1);
        }
    }
}

void demo_draw(uint32_t t_ms, uint8_t buttons)
{
    fb_clear();
    fb_rect(0, 0, FB_W, FB_H, 0);

    /* Bouncing 8x8 box (triangle waves, ~3 s / ~2 s periods) */
    int px = (int)((t_ms / 25) % (2 * (FB_W - 12)));
    int py = (int)((t_ms / 25) % (2 * (FB_H - 24)));
    if (px > FB_W - 12) px = 2 * (FB_W - 12) - px;
    if (py > FB_H - 24) py = 2 * (FB_H - 24) - py;
    fb_rect(2 + px, 2 + py, 8, 8, 1);

    /* Button indicators along the bottom: UP, DWN, L, R, ENTR */
    for (int i = 0; i < 5; i++) {
        fb_rect(8 + i * 16, FB_H - 14, 10, 10, (buttons >> i) & 1);
    }
}
