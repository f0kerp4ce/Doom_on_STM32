#include "motion.h"
#include "prof.h"
#include <math.h>

#define DT            (1.0f / IMU_ODR_HZ)
#define RAD_PER_LSB   (IMU_GYRO_DPS_PER_LSB * 0.017453293f)
#define DEADZONE_RAD  (MOTION_DEADZONE_DPS * 0.017453293f)

static imu_pair_t ring[CLS_WIN];
static uint8_t    head;                 /* next slot to write = index of the oldest sample once full */
static uint32_t   filled;               /* samples seen since (re)start, saturates meaning "full" */
static uint32_t   since_run;            /* new samples since the last classifier run */
static uint32_t   nsamples;             /* running sample counter (time base: 1/480 s) */

static float  bias[3];                  /* gyro zero-rate offset in LSB */
static float  up[3] = { 0, 0, 1 };      /* low-passed accel direction (up), unit length after normalising */
static int    up_valid;
static float  yaw_acc;                  /* radians, positive = right */
static uint32_t blank_until;

static int       use_complex;
static cls_t     last;
static uint32_t  last_cycles;
static uint32_t  overflows;

static uint32_t  flat_run, moving_run;
static int       laid;
static int       shock_pending;
static int       shock_candidate;     /* shock seen, waiting one hop to see whether the board came to rest */
static uint32_t  bumps_rejected;
static uint32_t  cooldown_until;

/* ---------- per-sample work ---------- */
static void on_sample(const imu_pair_t *s)
{
    float ax = s->acc.x, ay = s->acc.y, az = s->acc.z;

    /* gravity direction: slow low-pass of the accel vector, normalised on use */
    if (!up_valid) { up[0] = ax; up[1] = ay; up[2] = az; up_valid = 1; }
    else { up[0] += (ax - up[0]) * (1.0f / 32); up[1] += (ay - up[1]) * (1.0f / 32); up[2] += (az - up[2]) * (1.0f / 32); }

    /* hard jerks upset the gyro offset and the gravity estimate: ignore the gyro for a while */
    float a2 = (ax * ax + ay * ay + az * az) * (1.0f / ((float)IMU_1G_LSB * IMU_1G_LSB));
    if (a2 > MOTION_BLANK_G2) blank_until = nsamples + MOTION_BLANK_SAMPLES;

    float gx = s->gyr.x - bias[0], gy = s->gyr.y - bias[1], gz = s->gyr.z - bias[2];

    /* slow offset tracking while the gyro is almost still (tau about 4 s) */
    if (fabsf(gx) < 43 && fabsf(gy) < 43 && fabsf(gz) < 43 && nsamples >= blank_until) {
        bias[0] += gx * (1.0f / 2048); bias[1] += gy * (1.0f / 2048); bias[2] += gz * (1.0f / 2048);
    }

    if (nsamples >= blank_until) {
#if MOTION_YAW_GRAVITY
        float n2 = up[0] * up[0] + up[1] * up[1] + up[2] * up[2];
        if (n2 > 1.0f) {
            float inv = 1.0f / sqrtf(n2);
            /* rotation rate about the vertical axis. Clockwise seen from above is negative about "up". */
            float w = -(gx * up[0] + gy * up[1] + gz * up[2]) * inv * RAD_PER_LSB;   /* positive = turn right */
            if (fabsf(w) > DEADZONE_RAD) yaw_acc += w * DT;
        }
#else
        float gaxis = (MOTION_YAW_AXIS == 0) ? gx : (MOTION_YAW_AXIS == 1) ? gy : gz;
        float w = -gaxis * RAD_PER_LSB;                   /* clockwise seen from above = turn right */
        if (fabsf(w) > DEADZONE_RAD) yaw_acc += w * DT;
#endif
    }
    nsamples++;
}

static void run_classifier(void)
{
    cls_t c;
    if (use_complex) { PROF_MEASURE(last_cycles, cls_complex(ring, head, &c)); }
    else             { PROF_MEASURE(last_cycles, cls_simple (ring, head, &c)); }
    last = c;

    if (c.flat_still) { flat_run++; moving_run = 0; }
    else              { moving_run++; flat_run = 0; }
    if (!laid && flat_run   >= MOTION_LAID_HOPS)   laid = 1;
    if ( laid && moving_run >= MOTION_PICKED_HOPS) laid = 0;

    /* A shake leaves the board in motion; setting it down on a table is also a jolt, but afterwards the board
     * lies flat and still. So a shock is only confirmed one hop later, and only if the board is not quiet. */
    if (shock_candidate) {
        shock_candidate = 0;
        if (c.hop_quiet) bumps_rejected++; else shock_pending = 1;
    }
    if (c.shock && nsamples >= cooldown_until) {
        shock_candidate = 1;
        cooldown_until = nsamples + MOTION_SHOCK_COOLDOWN;
    }
}

static void push(const imu_pair_t *s)
{
    on_sample(s);
    ring[head] = *s;
    head = (uint8_t)((head + 1) & (CLS_WIN - 1));
    if (filled < CLS_WIN) filled++;
    if (++since_run >= CLS_HOP && filled >= CLS_WIN) { since_run = 0; run_classifier(); }
}

/* ---------- public ---------- */
/* restart the sample stream (new FIFO, refill the window) without touching the laid-down state */
static void restart_stream(void)
{
    imu_fifo_flush();
    (void)imu_fifo_overflowed();
    yaw_acc = 0; shock_pending = 0; shock_candidate = 0;
    filled = 0; since_run = 0;                 /* refill 64 samples before the next classification */
    blank_until = nsamples + 24;               /* 50 ms: let the filters settle */
    cooldown_until = nsamples + 48;
    up_valid = 0;
}

void motion_restart(void) { restart_stream(); }

/* Fresh start after a pause or at game start: also forget the laid-down state and its counters */
void motion_flush(void)
{
    restart_stream();
    laid = 0; flat_run = moving_run = 0;
}

void motion_poll(void)
{
    imu_pair_t buf[16];
    for (int rounds = 0; rounds < 4; rounds++) {
        int n = imu_fifo_read(buf, 16);
        for (int i = 0; i < n; i++) push(&buf[i]);
        if (n < 16) break;
    }
    if (imu_fifo_overflowed()) {               /* main loop stalled: stream has a hole, restart cleanly */
        overflows++;
        float keep = yaw_acc;
        restart_stream();                      /* laid-down state survives the hole */
        yaw_acc = keep;
    }
}

int motion_calibrate(void)
{
    imu_fifo_flush();
    float s[3] = { 0, 0, 0 }, ax = 0, ay = 0, az = 0;
    int16_t lo[3] = { 32767, 32767, 32767 }, hi[3] = { -32768, -32768, -32768 };
    int got = 0;
    uint32_t t0 = HAL_GetTick();
    imu_pair_t buf[16];
    while (got < MOTION_CAL_SAMPLES && HAL_GetTick() - t0 < 1500) {
        int n = imu_fifo_read(buf, 16);
        for (int i = 0; i < n && got < MOTION_CAL_SAMPLES; i++, got++) {
            int16_t g[3] = { buf[i].gyr.x, buf[i].gyr.y, buf[i].gyr.z };
            for (int k = 0; k < 3; k++) { s[k] += g[k]; if (g[k] < lo[k]) lo[k] = g[k]; if (g[k] > hi[k]) hi[k] = g[k]; }
            ax += buf[i].acc.x; ay += buf[i].acc.y; az += buf[i].acc.z;
        }
        if (n == 0) HAL_Delay(2);
    }
    int ok = got >= MOTION_CAL_SAMPLES;
    for (int k = 0; k < 3; k++) if (hi[k] - lo[k] > 200) ok = 0;   /* more than 7 dps spread: board was moving */
    if (ok) for (int k = 0; k < 3; k++) bias[k] = s[k] / got;
    restart_stream();                          /* keeps "laid down" (calibrating from the pause menu) */
    if (ok) { up[0] = ax / got; up[1] = ay / got; up[2] = az / got; up_valid = 1; }
    return ok;
}

int motion_init(SPI_HandleTypeDef *hspi)
{
    int r = imu_init(hspi);
    if (r != IMU_OK) return r;
    prof_init();
    nsamples = 0; head = 0; laid = 0; flat_run = moving_run = 0; overflows = 0;
    motion_calibrate();
    return IMU_OK;
}

float motion_take_yaw_rad(void) { float y = yaw_acc; yaw_acc = 0; return y; }
int   motion_laid_down(void)    { return laid; }
int   motion_take_shock(void)   { int s = shock_pending; shock_pending = 0; return s; }
void  motion_set_complex(int on){ use_complex = on != 0; }
int   motion_is_complex(void)   { return use_complex; }
uint32_t motion_last_cycles(void){ return last_cycles; }
uint16_t motion_last_peak_mg(void){ return last.peak_mg; }
uint32_t motion_overflows(void) { return overflows; }
uint32_t motion_bumps_rejected(void) { return bumps_rejected; }
