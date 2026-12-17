#include "arduino_compat.h"
#include "input.h"
#include "imu.h"
#include "gyro_yaw.h"

/* The shield buttons are active low with external pull-ups and an RC filter,
 * so reading the pin level directly is clean. Pins are configured in CubeMX. */
static bool gyro_ok = false;

void input_setup(SPI_HandleTypeDef *imu_spi) {
  /* If the IMU is missing or fails to start the game still works with the buttons */
  if (imu_spi != NULL && imu_init(imu_spi) == IMU_OK) {
    gyro_ok = (yaw_init() == 0);      // ~1 s: keep the board still while it starts
  }
}

void input_poll()      { if (gyro_ok) yaw_poll(); }
float input_turn_rad() { return gyro_ok ? yaw_take_rad() : 0.0f; }

bool input_up()    { return HAL_GPIO_ReadPin(BTN_UP_GPIO_Port,   BTN_UP_Pin)   == GPIO_PIN_RESET; }
bool input_down()  { return HAL_GPIO_ReadPin(BTN_DWN_GPIO_Port,  BTN_DWN_Pin)  == GPIO_PIN_RESET; }
bool input_left()  { return HAL_GPIO_ReadPin(BTN_L_GPIO_Port,    BTN_L_Pin)    == GPIO_PIN_RESET; }
bool input_right() { return HAL_GPIO_ReadPin(BTN_R_GPIO_Port,    BTN_R_Pin)    == GPIO_PIN_RESET; }
bool input_fire()  { return HAL_GPIO_ReadPin(BTN_ENTR_GPIO_Port, BTN_ENTR_Pin) == GPIO_PIN_RESET; }
