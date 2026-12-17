#include "classify.h"
#include <math.h>

#define AT(i) (&ring[(uint8_t)(start + (i)) & (CLS_WIN - 1)])

static inline int32_t iabs(int32_t v) { return v < 0 ? -v : v; }

/* ---------------- newest hop only: flat and still? ---------------- */
uint8_t cls_hop_quiet(const imu_pair_t *ring, uint8_t start)
{
    int32_t sx = 0, sy = 0, sz = 0;
    int16_t lo[6], hi[6];
    for (int k = 0; k < 6; k++) { lo[k] = 32767; hi[k] = -32768; }
    for (int i = CLS_WIN - CLS_HOP; i < CLS_WIN; i++) {
        const imu_pair_t *p = AT(i);
        int16_t v[6] = { p->acc.x, p->acc.y, p->acc.z, p->gyr.x, p->gyr.y, p->gyr.z };
        sx += v[0]; sy += v[1]; sz += v[2];
        for (int k = 0; k < 6; k++) { if (v[k] < lo[k]) lo[k] = v[k]; if (v[k] > hi[k]) hi[k] = v[k]; }
    }
    int32_t mx = sx / CLS_HOP, my = sy / CLS_HOP, mz = sz / CLS_HOP;
    for (int k = 0; k < 3; k++) if (hi[k] - lo[k] > CLS_ACC_P2P_LSB) return 0;
    for (int k = 3; k < 6; k++) if (hi[k] - lo[k] > CLS_GYR_P2P_LSB) return 0;
    return iabs(mx) < CLS_FLAT_XY_LSB && iabs(my) < CLS_FLAT_XY_LSB && iabs(mz) > CLS_FLAT_Z_LSB;
}

/* ---------------- simple: integers only ---------------- */
void cls_simple(const imu_pair_t *ring, uint8_t start, cls_t *out)
{
    int32_t sx = 0, sy = 0, sz = 0;
    int16_t lo[6], hi[6];
    for (int k = 0; k < 6; k++) { lo[k] = 32767; hi[k] = -32768; }

    for (int i = 0; i < CLS_WIN; i++) {
        const imu_pair_t *p = AT(i);
        int16_t v[6] = { p->acc.x, p->acc.y, p->acc.z, p->gyr.x, p->gyr.y, p->gyr.z };
        sx += v[0]; sy += v[1]; sz += v[2];
        for (int k = 0; k < 6; k++) { if (v[k] < lo[k]) lo[k] = v[k]; if (v[k] > hi[k]) hi[k] = v[k]; }
    }
    int32_t mx = sx / CLS_WIN, my = sy / CLS_WIN, mz = sz / CLS_WIN;

    int still = 1;
    for (int k = 0; k < 3; k++) if (hi[k] - lo[k] > CLS_ACC_P2P_LSB) still = 0;
    for (int k = 3; k < 6; k++) if (hi[k] - lo[k] > CLS_GYR_P2P_LSB) still = 0;
    int flat = iabs(mx) < CLS_FLAT_XY_LSB && iabs(my) < CLS_FLAT_XY_LSB && iabs(mz) > CLS_FLAT_Z_LSB;

    uint32_t peak = 0;                                   /* L1 deviation from the mean, newest hop only */
    for (int i = CLS_WIN - CLS_HOP; i < CLS_WIN; i++) {
        const imu_pair_t *p = AT(i);
        uint32_t d = (uint32_t)(iabs(p->acc.x - mx) + iabs(p->acc.y - my) + iabs(p->acc.z - mz));
        if (d > peak) peak = d;
    }
    uint32_t mg = (peak * 1000u) / IMU_1G_LSB;
    out->peak_mg    = (uint16_t)(mg > 65535u ? 65535u : mg);
    out->shock      = out->peak_mg > CLS_SHOCK_MG;
    out->flat_still = (uint8_t)(flat && still);
    out->hop_quiet  = cls_hop_quiet(ring, start);
}

/* ---------------- complex: floating point ---------------- */
void cls_complex(const imu_pair_t *ring, uint8_t start, cls_t *out)
{
    float ax = 0, ay = 0, az = 0, gx = 0, gy = 0, gz = 0;
    for (int i = 0; i < CLS_WIN; i++) {
        const imu_pair_t *p = AT(i);
        ax += p->acc.x; ay += p->acc.y; az += p->acc.z;
        gx += p->gyr.x; gy += p->gyr.y; gz += p->gyr.z;
    }
    const float inv = 1.0f / CLS_WIN;
    ax *= inv; ay *= inv; az *= inv; gx *= inv; gy *= inv; gz *= inv;

    float m = sqrtf(ax * ax + ay * ay + az * az);        /* length of the mean (gravity) vector */
    float tilt_deg = 90.0f;
    if (m > 1.0f) {
        float c = fabsf(az) / m;
        tilt_deg = acosf(c > 1.0f ? 1.0f : c) * 57.29578f;   /* angle between board normal and gravity */
    }

    float s1 = 0, s2 = 0, gsq = 0;                       /* spread of |a| about |mean| and gyro energy */
    for (int i = 0; i < CLS_WIN; i++) {
        const imu_pair_t *p = AT(i);
        float x = p->acc.x, y = p->acc.y, z = p->acc.z;
        float d = sqrtf(x * x + y * y + z * z) - m;
        s1 += d; s2 += d * d;
        float dx = p->gyr.x - gx, dy = p->gyr.y - gy, dz = p->gyr.z - gz;
        gsq += dx * dx + dy * dy + dz * dz;
    }
    float var   = s2 * inv - (s1 * inv) * (s1 * inv);
    float grms  = sqrtf(gsq * inv);

    float peak = 0;                                      /* Euclidean deviation from the mean, newest hop */
    for (int i = CLS_WIN - CLS_HOP; i < CLS_WIN; i++) {
        const imu_pair_t *p = AT(i);
        float dx = p->acc.x - ax, dy = p->acc.y - ay, dz = p->acc.z - az;
        float d = sqrtf(dx * dx + dy * dy + dz * dz);
        if (d > peak) peak = d;
    }
    float mg = peak * (1000.0f / IMU_1G_LSB);
    out->peak_mg    = (uint16_t)(mg > 65535.0f ? 65535.0f : mg);
    out->shock      = out->peak_mg > CLS_SHOCK_MG;
    out->flat_still = (tilt_deg < CLS_CX_FLAT_DEG) && (var < CLS_CX_SIGMA_LSB * CLS_CX_SIGMA_LSB) && (grms < CLS_CX_GYR_RMS_LSB);
    out->hop_quiet  = cls_hop_quiet(ring, start);
}
