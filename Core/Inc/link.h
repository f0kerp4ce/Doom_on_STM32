#ifndef LINK_H
#define LINK_H

#include "main.h"
#include <stdint.h>

/* 128x64, 1 bit per pixel, SSD1306-style layout:
 * byte index = x + (y / 8) * 128, bit = y % 8 (LSB = top row of the page) */
#define FB_W 128
#define FB_H 64
#define FB_BYTES (FB_W * FB_H / 8)

/* Button bits sent in the packet header */
#define BTN_BIT_UP   (1u << 0)
#define BTN_BIT_DWN  (1u << 1)
#define BTN_BIT_L    (1u << 2)
#define BTN_BIT_R    (1u << 3)
#define BTN_BIT_ENTR (1u << 4) 

/* Framebuffer lives inside the UART packet, so there is no copy before sending */
extern uint8_t *fb;

void link_init(UART_HandleTypeDef *huart);
int  link_ready(void);                 /* 1 when the previous frame is fully sent */
void link_send_frame(uint8_t buttons); /* only call when link_ready() */

uint8_t buttons_read(void);

void fb_clear(void);
void fb_pixel(int x, int y, int on);
void fb_rect(int x, int y, int w, int h, int filled);

/* Test pattern: bouncing box, border, button indicators */
void demo_draw(uint32_t t_ms, uint8_t buttons);

#endif
