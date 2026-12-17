#include "arduino_compat.h"
#include "input.h"
#include "motion.h"

/* The shield buttons are active low with external pull-ups and an RC filter,
 * so reading the pin level directly is clean. Pins are configured in CubeMX. */
static bool gyro_ok = false;

void input_setup(SPI_HandleTypeDef *imu_spi) {
  /* If the IMU is missing or fails to start the game still works with the buttons */
  if (imu_spi != NULL) gyro_ok = (motion_init(imu_spi) == IMU_OK);   // 0.4 s: keep the board still
}

void  input_poll()        { if (gyro_ok) motion_poll(); }
float input_turn_rad()    { return gyro_ok ? motion_take_yaw_rad() : 0.0f; }
bool  input_imu_ok()      { return gyro_ok; }
void  input_resume()      { if (gyro_ok) motion_restart(); }
bool  input_laid_down()   { return gyro_ok && motion_laid_down(); }
bool  input_take_shock()  { return gyro_ok && motion_take_shock(); }
void  input_flush()       { if (gyro_ok) motion_flush(); }
bool  input_calibrate()   { return gyro_ok && motion_calibrate(); }
void  input_set_complex(bool on) { if (gyro_ok) motion_set_complex(on); }
bool  input_is_complex()  { return gyro_ok && motion_is_complex(); }
uint32_t input_cycles()   { return gyro_ok ? motion_last_cycles() : 0; }
uint16_t input_peak_mg()  { return gyro_ok ? motion_last_peak_mg() : 0; }

bool input_up()    { return HAL_GPIO_ReadPin(BTN_UP_GPIO_Port,   BTN_UP_Pin)   == GPIO_PIN_RESET; }
bool input_down()  { return HAL_GPIO_ReadPin(BTN_DWN_GPIO_Port,  BTN_DWN_Pin)  == GPIO_PIN_RESET; }
bool input_left()  { return HAL_GPIO_ReadPin(BTN_L_GPIO_Port,    BTN_L_Pin)    == GPIO_PIN_RESET; }
bool input_right() { return HAL_GPIO_ReadPin(BTN_R_GPIO_Port,    BTN_R_Pin)    == GPIO_PIN_RESET; }
bool input_fire()  { return HAL_GPIO_ReadPin(BTN_ENTR_GPIO_Port, BTN_ENTR_Pin) == GPIO_PIN_RESET; }
