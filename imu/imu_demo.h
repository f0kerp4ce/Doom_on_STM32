#ifndef IMU_DEMO_H
#define IMU_DEMO_H

#include "main.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Bubble-level test screen streamed to the PC viewer.
 *   top row  : the WHO_AM_I byte as 8 boxes (MSB first, filled = 1).
 *              Expected 0x71 = [ ][#][#][#][ ][ ][ ][#]
 *              0x00 or 0xFF = SPI wiring / pin problem.
 *   box next : filled = driver initialised OK, blinking = error
 *   dot      : tilt (accelerometer x/y)
 *   right bar: how far |a| is from 1 g (shake the board)
 *   left bar : z axis (up = +1 g) */
void imu_demo_init(SPI_HandleTypeDef *hspi);
void imu_demo_step(void);   /* call from the main loop */

#ifdef __cplusplus
}
#endif

#endif
