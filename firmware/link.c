#include "link.h"
#include <string.h>

/* Packets (MCU -> PC). Every packet starts with the sync bytes A5 5A and ends with an XOR of everything between
 * the sync bytes and the XOR byte itself.
 *
 *   FRAME   A5 5A 01 | buttons | frame_flags | seq | n | id[0..n-1] | len_lo len_hi | payload[len] | xor
 *             buttons      bits 0..4 buttons, bit 7 invert
 *             frame_flags  bit 0: key frame (the delta stage passed the frame through)
 *             seq          counts frames (wraps at 256): a gap tells the viewer that a delta frame cannot be trusted
 *             n, id[]      the pipeline: the stages that were applied, in this order. The viewer undoes them backwards.
 *   PALETTE A5 5A 02 | 16 x (R G B) | xor
 */
#define PKT_FRAME   0x01
#define PKT_PALETTE 0x02
#define PAL_PKT_LEN (3 + PALETTE_SIZE * 3 + 1)
#define FRAME_HDR   (3 + 1 + 1 + 1 + 1 + CODEC_MAX_STAGES + 2)
#define PKT_MAX     (PAL_PKT_LEN + FRAME_HDR + FB_BYTES + 1)     /* a plain frame is the longest possible one */

static UART_HandleTypeDef *h_uart;
static uint8_t pkt[PKT_MAX];
static volatile uint8_t tx_busy;
static uint8_t invert_flag;

static codec_pipeline_t pipeline;
static uint32_t frame_no;
static link_stats_t stats;

/* Working framebuffer, separate from the packet so drawing never races the DMA */
static uint8_t fb_store[FB_BYTES];
uint8_t *fb = fb_store;

uint8_t g_ink = COL_WHITE;

const uint8_t palette_rgb[PALETTE_SIZE][3] = {
#define X(name, r, g, b) { r, g, b },
    PALETTE_LIST(X)
#undef X
};

void link_init(UART_HandleTypeDef *huart)
{
    h_uart = huart;
    memset(pkt, 0, sizeof pkt);
    tx_busy = 0;
    frame_no = 0;
    const uint8_t ids[] = { LINK_PIPELINE };
    if (codec_pipeline_set(&pipeline, ids, (int)sizeof ids) != 0) pipeline.n = 0;     /* not allowed: plain frames */
}

int link_set_pipeline(const uint8_t *ids, int n)
{
    return codec_pipeline_set(&pipeline, ids, n);
}

const link_stats_t *link_stats(void)
{
    return &stats;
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

static uint8_t xor_of(const uint8_t *p, int n)
{
    uint8_t x = 0;
    while (n--) x ^= *p++;
    return x;
}

void link_send_frame(uint8_t buttons)
{
    int len = 0;

    /* Palette first, now and then */
    if (frame_no % LINK_PALETTE_INTERVAL == 0) {
        pkt[len++] = 0xA5; pkt[len++] = 0x5A; pkt[len++] = PKT_PALETTE;
        memcpy(&pkt[len], palette_rgb, sizeof palette_rgb);
        len += (int)sizeof palette_rgb;
        pkt[len] = xor_of(&pkt[len - 1 - (int)sizeof palette_rgb], 1 + (int)sizeof palette_rgb);
        len++;
    }

    /* Compress the frame */
    int key = (frame_no % LINK_KEY_INTERVAL == 0);
    const uint8_t *payload = fb_store;
    int plen = FB_BYTES;
    uint8_t n_stages = 0;
    uint32_t t0 = 0;
#ifdef DWT
    t0 = DWT->CYCCNT;
#endif
    if (pipeline.n) {
        const uint8_t *out;
        int r = codec_encode(&pipeline, fb_store, FB_BYTES, &key, &out);
        if (r >= 0 && r < FB_BYTES) {
            payload = out; plen = r; n_stages = pipeline.n;
        }
    }
    stats.raw_fallback = (n_stages == 0 && pipeline.n != 0);
#ifdef DWT
    stats.encode_cycles = DWT->CYCCNT - t0;
#else
    (void)t0; stats.encode_cycles = 0;
#endif

    /* Frame packet */
    int start = len;
    pkt[len++] = 0xA5; pkt[len++] = 0x5A;
    int body = len;
    pkt[len++] = PKT_FRAME;
    pkt[len++] = (uint8_t)(buttons | invert_flag);
    pkt[len++] = (uint8_t)(key ? 1 : 0);
    pkt[len++] = (uint8_t)frame_no;
    pkt[len++] = n_stages;
    for (int i = 0; i < n_stages; i++) pkt[len++] = pipeline.id[i];
    pkt[len++] = (uint8_t)(plen & 0xFF);
    pkt[len++] = (uint8_t)(plen >> 8);
    memcpy(&pkt[len], payload, (size_t)plen);
    len += plen;
    pkt[len] = xor_of(&pkt[body], len - body);
    len++;
    (void)start;

    stats.payload_bytes = (uint16_t)plen;
    stats.wire_bytes = (uint16_t)len;
    stats.key = (uint8_t)key;
    frame_no++;

    tx_busy = 1;
    if (HAL_UART_Transmit_DMA(h_uart, pkt, (uint16_t)len) != HAL_OK) {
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

void fb_pixel(int x, int y, int colour)
{
    fb_put(x, y, (uint8_t)colour);
}

void fb_rect(int x, int y, int w, int h, int filled)
{
    for (int j = 0; j < h; j++) {
        for (int i = 0; i < w; i++) {
            int edge = (i == 0 || j == 0 || i == w - 1 || j == h - 1);
            if (filled || edge) fb_put(x + i, y + j, COL_WHITE);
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
