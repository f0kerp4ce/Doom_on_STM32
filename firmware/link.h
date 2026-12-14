#ifndef LINK_H
#define LINK_H

#include "main.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 128x64, 1 bit per pixel, SSD1306-style layout:
 * byte index = x + (y / 8) * 128, bit = y % 8 (LSB = top row of the page) */
#define FB_W 128
#define FB_H 64
#define FB_BYTES (FB_W * FB_H / 8)

/* Flag bits sent in the packet header */
#define BTN_BIT_UP     (1u << 0)
#define BTN_BIT_DWN    (1u << 1)
#define BTN_BIT_L      (1u << 2)
#define BTN_BIT_R      (1u << 3)
#define BTN_BIT_ENTR   (1u << 4) /* PH0: needs SB55 closed and SB50 open */
#define BTN_BIT_INVERT (1u << 7) /* not a button: tells the viewer to invert the picture */

/* Working framebuffer. link_send_frame() copies it into the packet buffer, so
 * drawing can continue while the previous frame is still being sent by DMA. */
extern uint8_t *fb;

void link_init(UART_HandleTypeDef *huart);
int  link_ready(void);                 /* 1 when the previous frame is fully sent */
void link_send_frame(uint8_t buttons); /* only call when link_ready() */
void link_set_invert(int on);          /* sets BTN_BIT_INVERT in the following frames */

uint8_t buttons_read(void);

void fb_clear(void);
void fb_pixel(int x, int y, int on);
void fb_rect(int x, int y, int w, int h, int filled);

/* Test pattern: bouncing box, border, button indicators */
void demo_draw(uint32_t t_ms, uint8_t buttons);

#ifdef __cplusplus
}
#endif

#endif
