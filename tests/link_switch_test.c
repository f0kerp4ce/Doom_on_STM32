/* Host test for the whole sender (firmware/link.c + codec.c): draws frames, sends them through link_send_frame() while
 * the pipeline is switched at run time, and writes (a) everything that would go out on the UART and (b) the frames
 * that were drawn, for codec_test.py's companion check in run_link_switch.py.  Uses its own tiny HAL stub. */
#include <stdio.h>
#include <string.h>
#include "main.h"
#include "link.h"

static FILE *wire;
UART_HandleTypeDef huart_dummy;
HAL_StatusTypeDef HAL_UART_Transmit_DMA(UART_HandleTypeDef *h, uint8_t *d, uint16_t n)
{
    fwrite(d, 1, n, wire);
    HAL_UART_TxCpltCallback(h);
    return HAL_OK;
}
GPIO_PinState HAL_GPIO_ReadPin(void *p, int pin) { (void)p; (void)pin; return GPIO_PIN_SET; }

static uint32_t rng = 12345;
static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }

int main(int argc, char **argv)
{
    if (argc < 3) return 2;
    wire = fopen(argv[1], "wb");
    FILE *truth = fopen(argv[2], "wb");
    link_init(&huart_dummy);

    const uint8_t seqs[][4] = { { ST_DELTA, ST_RLE }, { ST_RLE }, { ST_DELTA, ST_TRANSPOSE, ST_RLE }, { 0 }, { ST_TRANSPOSE, ST_RLE }, { ST_DELTA } };
    const int lens[] = { 2, 1, 3, 0, 2, 1 };
    for (int f = 0; f < 600; f++) {
        if (f % 90 == 45) {                                   /* change the pipeline every 90 frames */
            int k = (f / 90) % 6;
            if (link_set_pipeline(seqs[k], lens[k]) != 0) { printf("pipeline %d refused\n", k); }
        }
        fb_clear();
        g_ink = COL_WALL;
        for (int y = 0; y < 56; y++) for (int x = 0; x < FB_W; x++) if ((x / 8 + y / 8 + f / 5) % 3 == 0) fb_pixel(x, y, g_ink);
        g_ink = COL_ENEMY;
        for (int y = 20; y < 40; y++) for (int x = f % 100; x < f % 100 + 20; x++) fb_pixel(x, y, g_ink);
        if (f % 50 == 49) for (int i = 0; i < 4096; i++) fb_pixel(rnd() % 128, rnd() % 64, rnd() % 16);   /* a noisy frame */
        link_send_frame((uint8_t)(f & 0x1F));
        fwrite(fb, 1, FB_BYTES, truth);
    }
    fclose(wire); fclose(truth);
    return 0;
}
