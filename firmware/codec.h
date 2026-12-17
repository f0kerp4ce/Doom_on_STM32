#ifndef CODEC_H
#define CODEC_H
/* Frame compression as a chain of small stages.
 *
 * A pipeline is a list of stage ids, e.g. { ST_DELTA, ST_TRANSPOSE, ST_RLE }. The encoder runs them left to right,
 * the viewer undoes them right to left. The list travels in the packet header, so the viewer needs no setting and
 * you can change the pipeline while the game is running.
 *
 * To add a stage (Huffman, LZ, ...):
 *   1. add an id to the enum below (and the same number in viewer.py),
 *   2. write  int my_encode(const uint8_t *in, int n, uint8_t *out, int cap, int *key)  in codec.c,
 *      returning the number of bytes written, or -1 if they do not fit in cap,
 *   3. add one line to STAGES[] in codec.c,
 *   4. write the matching decoder in viewer.py (DECODERS) and, for the what-if table, an encoder (ENCODERS).
 * codec_test.py checks the C encoder against the Python one byte by byte.
 */
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    ST_NONE      = 0,
    ST_DELTA     = 1,   /* XOR with the previous frame: only what changed is non-zero. Must be the FIRST stage. */
    ST_TRANSPOSE = 2,   /* pixels column by column instead of row by row (walls are vertical: longer runs) */
    ST_RLE       = 3,   /* PackBits style run length coding on bytes (two pixels per byte) */
    /* 4 = ST_HUFFMAN, free */
};

#define CODEC_MAX_STAGES 4

/* Largest output of any stage for an input of n bytes (RLE can grow data by 1/128 in the worst case). */
#define CODEC_BUF_SIZE(n) ((n) + (n) / 64 + 16)

typedef struct {
    uint8_t n;
    uint8_t id[CODEC_MAX_STAGES];
} codec_pipeline_t;

/* Checks the list (known ids, DELTA only first, DELTA and TRANSPOSE only on full frames) and stores it.
 * Returns 0, or -1 if the list is not allowed (then *p is unchanged). Forgets the delta reference. */
int  codec_pipeline_set(codec_pipeline_t *p, const uint8_t *ids, int n);

/* Runs the pipeline on one frame of n bytes (n = FB_BYTES, always the same).
 * *key (in): 1 = "this frame must not depend on earlier ones" (the delta stage passes the frame through).
 * *key (out): 1 if that is how this frame was coded (also when the delta stage had no reference yet).
 * Returns the number of payload bytes and sets *out to them (valid until the next call),
 * or -1 if a stage failed (the caller then sends the plain frame). */
int  codec_encode(const codec_pipeline_t *p, const uint8_t *frame, int n, int *key, const uint8_t **out);

void codec_reset(void);                 /* forget the delta reference: the next frame becomes a key frame */
const char *codec_stage_name(uint8_t id);

#ifdef __cplusplus
}
#endif
#endif
