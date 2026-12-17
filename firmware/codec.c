#include "codec.h"
#include "link.h"          /* FB_W, FB_H, FB_BYTES */
#include <string.h>

/* ---------- stage: DELTA ---------- */
static uint8_t prev[FB_BYTES];
static int     prev_valid;

static int st_delta(const uint8_t *in, int n, uint8_t *out, int cap, int *key)
{
    if (n > cap || n > FB_BYTES) return -1;
    if (*key || !prev_valid) {
        memcpy(out, in, (size_t)n);                 /* key frame: the viewer must not use its reference */
        *key = 1;
    } else {
        for (int i = 0; i < n; i++) out[i] = in[i] ^ prev[i];
    }
    memcpy(prev, in, (size_t)n);
    prev_valid = 1;
    return n;
}

/* ---------- stage: TRANSPOSE ----------
 * in : row by row, pixel (x, y) is nibble y*FB_W + x (even nibble = low half of the byte)
 * out: column by column, pixel (x, y) is nibble x*FB_H + y */
static int st_transpose(const uint8_t *in, int n, uint8_t *out, int cap, int *key)
{
    (void)key;
    if (n != FB_BYTES || cap < n) return -1;
    for (int x = 0; x < FB_W; x++) {
        const uint8_t *col = in + (x >> 1);
        const int sh = (x & 1) * 4;
        uint8_t *o = out + x * (FB_H / 2);
        for (int y = 0; y < FB_H; y += 2) {
            uint8_t lo = (col[(y    ) * (FB_W / 2)] >> sh) & 0x0F;
            uint8_t hi = (col[(y + 1) * (FB_W / 2)] >> sh) & 0x0F;
            *o++ = (uint8_t)(lo | (hi << 4));
        }
    }
    return n;
}

/* ---------- stage: RLE (PackBits) ----------
 * control byte c:  c < 0x80  : copy the next c+1 bytes (1..128)
 *                  c >= 0x80 : repeat the next byte (c & 0x7F) + 2 times (2..129)
 * A literal block ends where a run of 3 or more equal bytes starts; a run of 2 at the start of a token is a run. */
static int st_rle(const uint8_t *in, int n, uint8_t *out, int cap, int *key)
{
    (void)key;
    int i = 0, o = 0;
    while (i < n) {
        int r = 1;
        while (i + r < n && in[i + r] == in[i] && r < 129) r++;
        if (r >= 2) {
            if (o + 2 > cap) return -1;
            out[o++] = (uint8_t)(0x80 | (r - 2));
            out[o++] = in[i];
            i += r;
        } else {
            int start = i, l = 0;
            while (i < n && l < 128) {
                if (l > 0 && i + 2 < n && in[i] == in[i + 1] && in[i + 1] == in[i + 2]) break;
                i++; l++;
            }
            if (o + 1 + l > cap) return -1;
            out[o++] = (uint8_t)(l - 1);
            memcpy(&out[o], &in[start], (size_t)l);
            o += l;
        }
    }
    return o;
}

/* ---------- table of stages ---------- */
typedef struct {
    uint8_t id;
    const char *name;
    uint8_t keeps_len;      /* output has as many bytes as the input */
    uint8_t full_frame;     /* only works on a whole frame, so everything before it must keep the length */
    int (*encode)(const uint8_t *in, int n, uint8_t *out, int cap, int *key);
} stage_t;

static const stage_t STAGES[] = {
    { ST_DELTA,     "DELTA",     1, 1, st_delta     },
    { ST_TRANSPOSE, "TRANSPOSE", 1, 1, st_transpose },
    { ST_RLE,       "RLE",       0, 0, st_rle       },
};
#define N_STAGES ((int)(sizeof STAGES / sizeof STAGES[0]))

static const stage_t *find(uint8_t id)
{
    for (int i = 0; i < N_STAGES; i++) if (STAGES[i].id == id) return &STAGES[i];
    return 0;
}

const char *codec_stage_name(uint8_t id)
{
    const stage_t *s = find(id);
    return s ? s->name : "?";
}

int codec_pipeline_set(codec_pipeline_t *p, const uint8_t *ids, int n)
{
    if (n < 0 || n > CODEC_MAX_STAGES) return -1;
    int same_len = 1;
    for (int i = 0; i < n; i++) {
        const stage_t *s = find(ids[i]);
        if (!s) return -1;
        if (s->id == ST_DELTA && i != 0) return -1;
        if (s->full_frame && !same_len) return -1;
        if (!s->keeps_len) same_len = 0;
    }
    p->n = (uint8_t)n;
    for (int i = 0; i < n; i++) p->id[i] = ids[i];
    codec_reset();
    return 0;
}

void codec_reset(void)
{
    prev_valid = 0;
}

static uint8_t buf_a[CODEC_BUF_SIZE(FB_BYTES)];
static uint8_t buf_b[CODEC_BUF_SIZE(FB_BYTES)];

int codec_encode(const codec_pipeline_t *p, const uint8_t *frame, int n, int *key, const uint8_t **out)
{
    const uint8_t *cur = frame;
    int len = n;
    int k = *key;
    for (int i = 0; i < p->n; i++) {
        const stage_t *s = find(p->id[i]);
        uint8_t *dst = (cur == buf_a) ? buf_b : buf_a;
        int r = s ? s->encode(cur, len, dst, (int)sizeof buf_a, &k) : -1;
        if (r < 0) return -1;
        cur = dst;
        len = r;
    }
    *key = k;
    *out = cur;
    return len;
}
