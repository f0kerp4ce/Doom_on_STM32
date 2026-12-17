#ifndef DOOM_MAIN_H
#define DOOM_MAIN_H
#include "main.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Call once after link_init(). Pass &hspi2 for gyro look-around (the board must lie still
 * for ~1 s at start-up), or NULL to play with the buttons only. */
void doom_init(SPI_HandleTypeDef *imu_spi);
void doom_loop(void);  /* call repeatedly from the main while(1) */
#ifdef __cplusplus
}
#endif
#endif
