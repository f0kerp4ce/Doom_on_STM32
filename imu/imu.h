#ifndef IMU_H
#define IMU_H

/* LSM6DSV16BX accelerometer + gyroscope driver (SPI2, polling).
 * Register addresses, bit positions and the FIFO word format come from ST's
 * lsm6dsv16bx-pid driver and ST's example code. */

#include "main.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define IMU_WHO_AM_I_EXPECTED  0x71

/* imu_init() configures: accel +-4 g, gyro +-1000 dps, both 480 Hz, high-performance mode,
 * FIFO in continuous (stream) mode batching both sensors at 480 Hz. */
#define IMU_ODR_HZ             480
#define IMU_MG_PER_LSB_X1000   122     /* 0.122 mg/LSB at +-4 g */
#define IMU_1G_LSB             8197    /* 1000 / 0.122 */
#define IMU_GYRO_DPS_PER_LSB   0.035f  /* 35 mdps/LSB at +-1000 dps */

typedef struct { int16_t x, y, z; } imu_raw_t;

/* One accelerometer sample and the gyro sample taken at the same time (1/480 s apart from the next pair) */
typedef struct { imu_raw_t acc; imu_raw_t gyr; } imu_pair_t;

enum { IMU_OK = 0, IMU_ERR_SPI = -1, IMU_ERR_ID = -2, IMU_ERR_RESET = -3 };

/* Needs: SPI2 master, 8 bit, software NSS, and a GPIO output labelled IMU_CS (idle high). */
int     imu_init(SPI_HandleTypeDef *hspi);
uint8_t imu_who_am_i(void);              /* last value read during imu_init() */

/* ---- FIFO: every sample, even while the main loop is busy drawing ---- */
int     imu_fifo_level(void);                          /* words waiting (2 per pair), or < 0 on SPI error */
int     imu_fifo_read(imu_pair_t *out, int max_pairs); /* drains up to max_pairs, returns how many */
void    imu_fifo_flush(void);                          /* throw everything away, restart cleanly */
int     imu_fifo_overflowed(void);                     /* 1 once if the FIFO overran since the last call */

/* ---- single-sample access (used by the test screens) ---- */
int     imu_data_ready(void);            /* 1 when a new accel sample is waiting */
int     imu_read_accel(imu_raw_t *a);
int     imu_gyro_data_ready(void);
int     imu_read_gyro(imu_raw_t *g);

/* ---- one pair straight from the output registers (benchmark: polling vs interrupt) ---- */
int     imu_status(void);                        /* STATUS_REG (bit0 accel ready, bit1 gyro ready), or < 0 on SPI error */
int     imu_read_pair(imu_pair_t *p);            /* gyro + accel in one 12 byte burst, clears data-ready */
int     imu_drdy_int(int on);                    /* data-ready signal on INT1 (PA12) for both sensors */

/* ---- power ---- */
int     imu_power_down(void);                    /* both sensors off, FIFO off (before STOP2) */
int     imu_resume(void);                        /* back to 480 Hz + FIFO stream (call motion_restart() afterwards) */

/* low level */
int     imu_read_reg(uint8_t reg, uint8_t *buf, uint8_t len);
int     imu_write_reg(uint8_t reg, uint8_t val);

#ifdef __cplusplus
}
#endif

#endif
