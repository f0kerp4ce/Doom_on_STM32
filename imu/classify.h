#ifndef CLASSIFY_H
#define CLASSIFY_H
/* Orientation + shock classifier on a 64-sample window (133 ms at 480 Hz).
 * Two algorithms with the same interface, so they can be profiled against each other:
 *   cls_simple   integer only: means, peak-to-peak, L1 deviation
 *   cls_complex  float: sqrtf magnitude, acosf tilt angle, variance, Euclidean deviation
 * The window is a ring buffer of 64 pairs; `start` is the index of the oldest sample.
 * The shock test only looks at the newest CLS_HOP samples, so one bump is reported by
 * exactly one window (windows overlap by 50 %). */
#include "imu.h"

#define CLS_WIN   64            /* samples per window, must be a power of two */
#define CLS_HOP   32            /* new samples between two classifier runs */

/* ---- thresholds (raw LSB: accel 8197 = 1 g, gyro 1 LSB = 0.035 dps). Tune on the real board. ---- */
#define CLS_SHOCK_MG        2200   /* deviation from the window mean that counts as a shock */
#define CLS_FLAT_XY_LSB     2050   /* |mean x|, |mean y| below 0.25 g ... */
#define CLS_FLAT_Z_LSB      7000   /* ... and |mean z| above 0.85 g: lying on a table, either side up */
#define CLS_ACC_P2P_LSB      150   /* simple: still = accel peak-to-peak below 0.018 g on every axis ... */
#define CLS_GYR_P2P_LSB       60   /* ... and gyro peak-to-peak below 2.1 dps on every axis */
#define CLS_CX_FLAT_DEG     20.0f  /* complex: flat = tilt of the mean vector below 20 degrees */
#define CLS_CX_SIGMA_LSB    40.0f  /* complex: still = std-dev of |a| below 40 LSB (5 mg) ... */
#define CLS_CX_GYR_RMS_LSB  20.0f  /* ... and gyro rms about its mean below 20 LSB (0.7 dps) */

typedef struct {
    uint8_t  flat_still;   /* 1: lying flat and not moving (hand held never gets here) */
    uint8_t  shock;        /* 1: a shock happened in the newest CLS_HOP samples */
    uint16_t peak_mg;      /* size of the biggest deviation in the newest hop, in mg */
    uint8_t  hop_quiet;    /* 1: the newest CLS_HOP samples alone are flat and still (board came to rest) */
} cls_t;

/* shared by both algorithms: is the newest hop flat and still? Used to tell "set down on the table" from "shaken" */
uint8_t cls_hop_quiet(const imu_pair_t *ring, uint8_t start);

void cls_simple (const imu_pair_t *ring, uint8_t start, cls_t *out);
void cls_complex(const imu_pair_t *ring, uint8_t start, cls_t *out);

#endif
