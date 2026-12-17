#ifndef IMU_H
#define IMU_H

/* LSM6DSV16BX accelerometer driver (SPI2, polling).
 * Register addresses and values taken from ST's lsm6dsv16bx-pid driver. */

#include "main.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define IMU_WHO_AM_I_EXPECTED  0x71

/* Configuration used by imu_init(): +-4 g, 120 Hz, high-performance mode.
 * 128 samples at 120 Hz = 1.07 s, a power-of-two window that suits an FFT. */
#define IMU_ODR_HZ             120
#define IMU_MG_PER_LSB_X1000   122     /* 0.122 mg/LSB at +-4 g */
#define IMU_1G_LSB             8197    /* 1000 / 0.122 */

/* Gyroscope: +-1000 dps, 120 Hz, high-performance mode. 35 mdps per LSB. */
#define IMU_GYRO_DPS_PER_LSB   0.035f

typedef struct { int16_t x, y, z; } imu_raw_t;

enum { IMU_OK = 0, IMU_ERR_SPI = -1, IMU_ERR_ID = -2, IMU_ERR_RESET = -3 };

/* Needs: SPI2 master, 8 bit, software NSS, and a GPIO output labelled IMU_CS
 * (idle high). Returns IMU_OK or one of the errors above. */
int     imu_init(SPI_HandleTypeDef *hspi);
uint8_t imu_who_am_i(void);              /* last value read during imu_init() */

int     imu_data_ready(void);            /* 1 when a new accel sample is waiting */
int     imu_read_accel(imu_raw_t *a);    /* IMU_OK or IMU_ERR_SPI */

int     imu_gyro_data_ready(void);       /* 1 when a new gyro sample is waiting */
int     imu_read_gyro(imu_raw_t *g);     /* raw LSB, see IMU_GYRO_DPS_PER_LSB */

/* low level, exposed for experiments and for the host test */
int     imu_read_reg(uint8_t reg, uint8_t *buf, uint8_t len);
int     imu_write_reg(uint8_t reg, uint8_t val);

#ifdef __cplusplus
}
#endif

#endif
