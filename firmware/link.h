#ifndef LINK_H
#define LINK_H

#include "main.h"
#include "colors.h"
#include "codec.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 128x64, 4 bits per pixel = 16 colours (palette in colors.h).
 * Row by row, pixel (x, y) is nibble number y*128 + x: byte index = (y*128 + x) / 2,
 * even nibble = low 4 bits, odd nibble = high 4 bits. */
#define FB_W 128
#define FB_H 64
#define FB_BYTES (FB_W * FB_H / 2)

/* Flag bits sent with every frame */
#define BTN_BIT_UP     (1u << 0)
#define BTN_BIT_DWN    (1u << 1)
#define BTN_BIT_L      (1u << 2)
#define BTN_BIT_R      (1u << 3)
#define BTN_BIT_ENTR   (1u << 4) /* PH0: needs SB55 closed and SB50 open */
#define BTN_BIT_INVERT (1u << 7) /* not a button: tells the viewer to invert the picture */

/* Compression pipeline used when the game starts (see codec.h). Override with -DLINK_PIPELINE=... */
#ifndef LINK_PIPELINE
#define LINK_PIPELINE ST_DELTA, ST_RLE
#endif
#define LINK_KEY_INTERVAL 60     /* a frame that does not depend on earlier ones every 60 frames (2 s at 30 fps) */
#define LINK_PALETTE_INTERVAL 60 /* the palette is repeated this often so a viewer started later gets it */

/* Working framebuffer. link_send_frame() compresses it into the packet buffer, so
 * drawing can continue while the previous frame is still being sent by DMA. */
extern uint8_t *fb;

static inline void fb_put(int x, int y, uint8_t colour)
{
    if ((unsigned)x >= FB_W || (unsigned)y >= FB_H) return;
    unsigned i = (unsigned)y * FB_W + (unsigned)x;
    uint8_t *p = &fb[i >> 1];
    if (i & 1) *p = (uint8_t)((*p & 0x0F) | (colour << 4));
    else       *p = (uint8_t)((*p & 0xF0) | (colour & 0x0F));
}

void link_init(UART_HandleTypeDef *huart);
int  link_ready(void);                 /* 1 when the previous frame is fully sent */
void link_send_frame(uint8_t buttons); /* only call when link_ready() */
void link_set_invert(int on);          /* sets BTN_BIT_INVERT in the following frames */

/* Choose the compression at run time. Returns 0, or -1 if the list is not allowed (nothing changes). */
int  link_set_pipeline(const uint8_t *ids, int n);

/* Statistics of the last frame sent */
typedef struct {
    uint16_t payload_bytes;   /* compressed frame */
    uint16_t wire_bytes;      /* everything on the cable for this frame, header and palette included */
    uint32_t encode_cycles;   /* CPU cycles spent compressing (0 if the cycle counter is not running) */
    uint8_t  key;             /* 1 = key frame */
    uint8_t  raw_fallback;    /* 1 = compression failed or did not help: plain frame sent */
} link_stats_t;
const link_stats_t *link_stats(void);

uint8_t buttons_read(void);

void fb_clear(void);
void fb_pixel(int x, int y, int colour);          /* colour = palette index */
void fb_rect(int x, int y, int w, int h, int filled);

/* Test pattern: bouncing box, border, button indicators */
void demo_draw(uint32_t t_ms, uint8_t buttons);

#ifdef __cplusplus
}
#endif

#endif
