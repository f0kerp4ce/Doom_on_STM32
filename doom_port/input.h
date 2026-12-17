#ifndef _input_h
#define _input_h

#include "arduino_compat.h"

/* Shield buttons + gyroscope -> doom-nano controls
 *   UP / DWN : walk forward / backward
 *   L / R    : turn left / right at a fixed speed (both together = back to intro screen)
 *   ENTR     : fire / confirm
 *   gyro     : turning the controller turns the view by the same angle ("look around")
 */
void  input_setup(SPI_HandleTypeDef *imu_spi);  /* imu_spi may be NULL: buttons only */
void  input_poll();                             /* read pending gyro samples, call often */
float input_turn_rad();                         /* angle turned since last call, + = right */
bool  input_up();
bool  input_down();
bool  input_left();
bool  input_right();
bool  input_fire();

#endif
