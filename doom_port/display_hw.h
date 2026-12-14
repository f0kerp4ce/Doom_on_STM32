#ifndef DISPLAY_HW_H
#define DISPLAY_HW_H

/* Replaces doom-nano's slimmed Adafruit SSD1306 driver (SSD1306.h/.cpp and the
 * TWI/I2C code). Same buffer layout (SSD1306 pages), but instead of pushing the
 * buffer to an OLED, display() sends it to the PC viewer over the UART. */

#include "arduino_compat.h"

class DoomDisplay {
public:
    uint8_t *getBuffer(void) { return fb; }

    void drawPixel(int16_t x, int16_t y, uint16_t color) {
        if (x < 0 || x >= FB_W || y < 0 || y >= FB_H) return;
        if (color) fb[x + (y >> 3) * FB_W] |= (uint8_t)(1u << (y & 7));
        else       fb[x + (y >> 3) * FB_W] &= (uint8_t)~(1u << (y & 7));
    }

    /* 1bpp bitmap, MSB first, rows padded to whole bytes. Only set bits are drawn. */
    void drawBitmap(int16_t x, int16_t y, const uint8_t bitmap[], int16_t w, int16_t h, uint16_t color) {
        int16_t byteWidth = (w + 7) / 8;
        uint8_t byte = 0;
        for (int16_t j = 0; j < h; j++, y++) {
            for (int16_t i = 0; i < w; i++) {
                if (i & 7) byte <<= 1;
                else       byte = pgm_read_byte(&bitmap[j * byteWidth + i / 8]);
                if (byte & 0x80) drawPixel(x + i, y, color);
            }
        }
    }

    void clearRect(uint8_t x, uint8_t y, uint8_t w, uint8_t h) {
        for (int16_t i = x; i < x + w; i++)
            for (int16_t j = y; j < y + h; j++)
                drawPixel(i, j, 0);
    }

    void invertDisplay(bool i) { link_set_invert(i); }

    /* Wait for the previous frame to leave the UART, then queue this one */
    void display(void) {
        while (!link_ready()) { }
        link_send_frame(buttons_read());
    }
};

#endif
