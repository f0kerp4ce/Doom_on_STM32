#ifndef GYRO_YAW_H
#define GYRO_YAW_H

/* Turns the gyroscope into a "how far did the controller turn" value.
 *
 * Hold the board flat like a tray: the axis pointing straight up is the yaw axis.
 * Turning it clockwise (seen from above) = turning right. */

#include "main.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define YAW_AXIS          2       /* 0 = x, 1 = y, 2 = z (the axis that points up when the board is flat) */
#define YAW_SIGN          (-1)    /* flip to +1 if the view turns the wrong way */
#define YAW_GAIN          1.0f    /* 1.0 = view turns exactly as far as the controller */
#define YAW_DEADZONE_DPS  0.6f    /* rates below this are treated as "not moving" */

/* Calibrates the zero offset. Takes about 1 s: keep the board STILL. Needs imu_init() first.
 * Returns 0 on success, -1 if the gyro gave no data (yaw then always reads 0). */
int   yaw_init(void);

/* Call as often as you like (every main-loop pass). Reads a new sample if one is ready. */
void  yaw_poll(void);

/* Angle turned since the last call, in radians. Positive = turned right. Clears the counter. */
float yaw_take_rad(void);

/* Latest bias-corrected rotation rate in degrees per second, positive = turning right */
float yaw_rate_dps(void);

#ifdef __cplusplus
}
#endif

#endif
