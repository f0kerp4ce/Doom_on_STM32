#include "arduino_compat.h"
#include "input.h"

/* The shield buttons are active low with external pull-ups and an RC filter,
 * so reading the pin level directly is clean. Pins are configured in CubeMX. */
void input_setup() { }

bool input_up()    { return HAL_GPIO_ReadPin(BTN_UP_GPIO_Port,   BTN_UP_Pin)   == GPIO_PIN_RESET; }
bool input_down()  { return HAL_GPIO_ReadPin(BTN_DWN_GPIO_Port,  BTN_DWN_Pin)  == GPIO_PIN_RESET; }
bool input_left()  { return HAL_GPIO_ReadPin(BTN_L_GPIO_Port,    BTN_L_Pin)    == GPIO_PIN_RESET; }
bool input_right() { return HAL_GPIO_ReadPin(BTN_R_GPIO_Port,    BTN_R_Pin)    == GPIO_PIN_RESET; }
bool input_fire()  { return HAL_GPIO_ReadPin(BTN_ENTR_GPIO_Port, BTN_ENTR_Pin) == GPIO_PIN_RESET; }
