#ifndef MOTION_H
#define MOTION_H
/* Motion pipeline: FIFO drain -> yaw integration + 64-sample classifier -> debounced events.
 *
 *   motion_init(&hspi2);       once (takes ~0.4 s, board must lie still)
 *   motion_poll();             as often as possible (the game calls it while it waits for the next frame)
 *   motion_take_yaw_rad();     turned angle since the last call, positive = right (clockwise seen from above)
 *   motion_laid_down();        debounced: 1 while the board lies still on a table
 *   motion_take_shock();       1 once per shake/jerk, then silent for the cooldown
 */
#include "imu.h"
#include "classify.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- debounce knobs ---- */
#define MOTION_LAID_HOPS      12     /* flat+still for 12 hops (12 x 32 / 480 = 0.8 s) -> laid down */
#define MOTION_PICKED_HOPS     4     /* not flat+still for 4 hops (270 ms) -> picked up. A bump of up to 32 samples spoils up to 3 windows, so fewer would unpause on a table knock */
#define MOTION_SHOCK_COOLDOWN 336    /* samples (700 ms) in which further shocks are ignored */
#define MOTION_BLANK_SAMPLES  120    /* samples (250 ms) of gyro ignored after a hard jerk */
#define MOTION_BLANK_G2       2.89f  /* per-sample |a|^2 above this (1.7 g) blanks the gyro */
#define MOTION_DEADZONE_DPS   0.6f
#define MOTION_YAW_GRAVITY    0      /* 0 = turn about the board's own z axis (original behaviour), 1 = about gravity */
#define MOTION_YAW_AXIS       2      /* gyro axis used when MOTION_YAW_GRAVITY is 0: 0 = x, 1 = y, 2 = z (board held flat) */
#define MOTION_CAL_SAMPLES    192    /* gyro offset calibration: 192 / 480 = 0.4 s */

int      motion_init(SPI_HandleTypeDef *hspi);   /* IMU_OK or an IMU_ERR_* code */
int      motion_calibrate(void);                 /* blocking, 0.4 s; 1 = done, 0 = board was moving (old offsets kept) */
void     motion_poll(void);
void     motion_restart(void);                   /* restart the sample stream only, keeps laid-down state (after imu_resume) */
void     motion_flush(void);                     /* drop pending turning/shock, restart FIFO (use on resume) */

float    motion_take_yaw_rad(void);
int      motion_laid_down(void);
int      motion_take_shock(void);

void     motion_set_complex(int on);             /* 0 = cls_simple, 1 = cls_complex */
int      motion_is_complex(void);
uint32_t motion_last_cycles(void);               /* CPU cycles of the last classifier run */
uint16_t motion_last_peak_mg(void);
uint32_t motion_bumps_rejected(void);            /* shocks thrown away because the board then lay still (set down, not shaken) */
uint32_t motion_overflows(void);                 /* how often the FIFO overran (main loop stalled > ~0.5 s) */

#ifdef __cplusplus
}
#endif
#endif
