#include "gyro_yaw.h"
#include "imu.h"
#include <math.h>

#define DEG2RAD 0.017453292f

static int     enabled;
static float   bias_lsb;          /* zero-rate offset of the yaw axis */
static float   accum_rad;
static float   rate_dps;
static float   last_rate;
static uint32_t last_t;
static int     have_last;

static int16_t axis_of(const imu_raw_t *g)
{
    return YAW_AXIS == 0 ? g->x : (YAW_AXIS == 1 ? g->y : g->z);
}

int yaw_init(void)
{
    enabled = 0; accum_rad = 0; rate_dps = 0; have_last = 0;
    HAL_Delay(120);                                   /* gyro start-up time */

    for (int attempt = 0; attempt < 5; attempt++) {
        float sum = 0; int n = 0; int16_t lo = 32767, hi = -32768;
        uint32_t t0 = HAL_GetTick();
        while (n < 96 && HAL_GetTick() - t0 < 1500) {
            if (!imu_gyro_data_ready()) continue;
            imu_raw_t g;
            if (imu_read_gyro(&g) != IMU_OK) continue;
            int16_t v = axis_of(&g);
            sum += v; n++;
            if (v < lo) lo = v;
            if (v > hi) hi = v;
        }
        if (n < 48) return -1;                        /* no gyro data */
        bias_lsb = sum / (float)n;
        enabled = 1;
        if ((hi - lo) < 300) break;                   /* spread < ~10 dps: board was still */
    }
    return 0;
}

void yaw_poll(void)
{
    if (!enabled) return;
    if (!imu_gyro_data_ready()) return;
    imu_raw_t g;
    if (imu_read_gyro(&g) != IMU_OK) return;
    uint32_t now = HAL_GetTick();

    float raw = (float)axis_of(&g);
    float dps = (raw - bias_lsb) * IMU_GYRO_DPS_PER_LSB;

    /* while nearly still, let the offset follow slow temperature drift */
    if (fabsf(dps) < 3.0f) bias_lsb += (raw - bias_lsb) * 0.002f;
    if (fabsf(dps) < YAW_DEADZONE_DPS) dps = 0.0f;
    dps *= (float)YAW_SIGN;

    if (have_last) {
        uint32_t dt_ms = now - last_t;
        /* a long gap (menu, death screen, ...) is not integrated: the rate is unknown */
        if (dt_ms > 0 && dt_ms <= 60) {
            accum_rad += YAW_GAIN * 0.5f * (last_rate + dps) * (float)dt_ms * 0.001f * DEG2RAD;
        }
    }
    last_t = now; last_rate = dps; rate_dps = dps; have_last = 1;
}

float yaw_take_rad(void)
{
    float a = accum_rad;
    accum_rad = 0;
    return a;
}

float yaw_rate_dps(void) { return rate_dps; }
