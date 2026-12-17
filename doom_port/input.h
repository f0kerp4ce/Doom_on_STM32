#ifndef _input_h
#define _input_h

#include "arduino_compat.h"

/* Shield buttons + gyroscope -> doom-nano controls
 *   UP / DWN : walk forward / backward
 *   L / R    : turn left / right at a fixed speed (both together = back to intro screen)
 *   ENTR     : fire / confirm
 *   gyro     : turning the controller turns the view by the same angle ("look around")
 *   shake    : dash backward
 *   laid down: pause (fire opens the menu from there)
 */
void  input_setup(SPI_HandleTypeDef *imu_spi);  /* imu_spi may be NULL: buttons only. Takes 0.4 s, keep the board still */
void  input_poll();                             /* drain the IMU FIFO, call often */
float input_turn_rad();                         /* angle turned since last call, + = right */
bool  input_imu_ok();                           /* the IMU was found at start-up */
void  input_resume();                           /* after the IMU was powered down and resumed (benchmark sleep) */
bool  input_laid_down();                        /* board lies still on a table (debounced, ~0.8 s) */
bool  input_take_shock();                       /* true once per shake/jerk */
void  input_flush();                            /* drop pending turning/shocks, restart the sample stream */
bool  input_calibrate();                        /* blocking 0.4 s gyro offset calibration, true = ok */
void  input_set_complex(bool on);               /* classifier: false = simple (int), true = complex (float) */
bool  input_is_complex();
uint32_t input_cycles();                        /* CPU cycles of the last classifier run */
uint16_t input_peak_mg();
bool  input_up();
bool  input_down();
bool  input_left();
bool  input_right();
bool  input_fire();

#endif
