/* Host helper for codec_test.py: runs firmware/codec.c on frames from a file.
 *   codec_c_side frames.bin out.bin key_every id id id ...
 * frames.bin = N frames of 4096 bytes. out.bin gets, per frame: key_out (1 byte), length (2 bytes LE), payload.
 * length 0xFFFF = a stage failed (the firmware would send the plain frame). */
#include <stdio.h>
#include <stdlib.h>
#include "link.h"
#include "codec.h"

int main(int argc, char **argv)
{
    if (argc < 4) return 2;
    FILE *in = fopen(argv[1], "rb"), *out = fopen(argv[2], "wb");
    int key_every = atoi(argv[3]);
    uint8_t ids[32]; int n = 0;
    for (int i = 4; i < argc && n < 32; i++) ids[n++] = (uint8_t)atoi(argv[i]);
    codec_pipeline_t p;
    if (codec_pipeline_set(&p, ids, n) != 0) { fputc(0xEE, out); fclose(out); return 3; }

    static uint8_t frame[FB_BYTES];
    for (int f = 0; fread(frame, 1, FB_BYTES, in) == FB_BYTES; f++) {
        int key = key_every > 0 && f % key_every == 0;
        const uint8_t *res = 0;
        int len = codec_encode(&p, frame, FB_BYTES, &key, &res);
        fputc(key, out);
        if (len < 0) { fputc(0xFF, out); fputc(0xFF, out); continue; }
        fputc(len & 0xFF, out); fputc(len >> 8, out);
        fwrite(res, 1, (size_t)len, out);
    }
    fclose(out);
    return 0;
}
