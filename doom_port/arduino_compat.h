#ifndef ARDUINO_COMPAT_H
#define ARDUINO_COMPAT_H

/* Minimal Arduino-environment shim so doom-nano compiles unchanged-ish on the STM32.
 * Every doom-nano translation unit must include this FIRST, because it redefines
 * `double` (see below) and struct layouts must agree between files. */

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

/* Pulls in main.h (HAL) before any of the macros below are defined */
#include "link.h"

typedef bool boolean;
typedef const char *PGM_P;
class __FlashStringHelper;

#define PROGMEM
#define pgm_read_byte(addr) (*(const uint8_t *)(addr))
#define F(s) (reinterpret_cast<const __FlashStringHelper *>(s))

#ifndef PI
#define PI 3.1415926535897932384626433832795f
#endif

static inline uint32_t millis(void) { return HAL_GetTick(); }
static inline void delay(uint32_t ms) { HAL_Delay(ms); }

/* doom-nano was written for the ATmega328P, where `double` is a 32-bit float.
 * The Cortex-M4F only has a single-precision FPU, so keep that behaviour
 * (this is also what makes it fast). Defined after all system headers. */
#define double float

#undef min
#undef max
#undef abs
#define min(a, b) (((a) < (b)) ? (a) : (b))
#define max(a, b) (((a) > (b)) ? (a) : (b))
#define abs(x)    ((x) > 0 ? (x) : -(x))

/* newlib's itoa may or may not be declared depending on -std; use our own */
static inline char *doom_itoa(int v, char *buf, int base)
{
    (void)base; /* only base 10 is used */
    char tmp[12];
    int n = 0, neg = v < 0;
    unsigned u = neg ? (unsigned)(-v) : (unsigned)v;
    do { tmp[n++] = (char)('0' + u % 10); u /= 10; } while (u);
    int k = 0;
    if (neg) buf[k++] = '-';
    while (n) buf[k++] = tmp[--n];
    buf[k] = '\0';
    return buf;
}
#define itoa doom_itoa

/* Serial.println(...) calls in the original are only error messages */
static struct DummySerial {
    template <class T> void println(const T &) {}
} Serial;

#endif
