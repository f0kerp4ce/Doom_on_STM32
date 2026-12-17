#include "imu.h"

/* Register map (LSM6DSV16BX) */
#define REG_IF_CFG       0x03
#define REG_WHO_AM_I     0x0F
#define REG_CTRL1        0x10   /* [3:0] ODR_XL, [6:4] OP_MODE_XL */
#define REG_CTRL2        0x11   /* [3:0] ODR_G, [6:4] OP_MODE_G */
#define REG_CTRL3        0x12   /* bit0 SW_RESET, bit2 IF_INC, bit6 BDU */
#define REG_CTRL6        0x15   /* [3:0] FS_G: 0=125 1=250 2=500 3=1000 4=2000 dps */
#define REG_CTRL8        0x17   /* [1:0] FS_XL: 0=2g 1=4g 2=8g 3=16g */
#define REG_STATUS       0x1E   /* bit0 XLDA, bit1 GDA */
#define REG_OUTX_L_G     0x22   /* gyro order is the normal X, Y, Z (unlike the accel) */
/* Accel output order on this part is Z, Y, X (reverse of older ST IMUs):
 *   0x28/29 = Z   0x2A/2B = Y   0x2C/2D = X   (little endian) */
#define REG_OUTZ_L_A     0x28

static SPI_HandleTypeDef *h_spi;
static uint8_t who;

static inline void cs_low(void)  { HAL_GPIO_WritePin(IMU_CS_GPIO_Port, IMU_CS_Pin, GPIO_PIN_RESET); }
static inline void cs_high(void) { HAL_GPIO_WritePin(IMU_CS_GPIO_Port, IMU_CS_Pin, GPIO_PIN_SET); }

/* One full-duplex transfer: [addr|0x80, dummy...] out, [x, data...] in.
 * The register address auto-increments (IF_INC = 1). */
int imu_read_reg(uint8_t reg, uint8_t *buf, uint8_t len)
{
    uint8_t tx[13] = { (uint8_t)(reg | 0x80) };
    uint8_t rx[13];
    if (len == 0 || len > 12) return IMU_ERR_SPI;

    cs_low();
    HAL_StatusTypeDef st = HAL_SPI_TransmitReceive(h_spi, tx, rx, (uint16_t)(len + 1), 10);
    cs_high();
    if (st != HAL_OK) return IMU_ERR_SPI;

    for (uint8_t i = 0; i < len; i++) buf[i] = rx[i + 1];
    return IMU_OK;
}

int imu_write_reg(uint8_t reg, uint8_t val)
{
    uint8_t tx[2] = { (uint8_t)(reg & 0x7F), val };
    cs_low();
    HAL_StatusTypeDef st = HAL_SPI_Transmit(h_spi, tx, 2, 10);
    cs_high();
    return st == HAL_OK ? IMU_OK : IMU_ERR_SPI;
}

uint8_t imu_who_am_i(void) { return who; }

int imu_init(SPI_HandleTypeDef *hspi)
{
    h_spi = hspi;
    cs_high();
    HAL_Delay(20);                          /* power-up / boot time */

    uint8_t id = 0;
    for (int attempt = 0; attempt < 3; attempt++) {
        if (imu_read_reg(REG_WHO_AM_I, &id, 1) != IMU_OK) return IMU_ERR_SPI;
        who = id;
        if (id == IMU_WHO_AM_I_EXPECTED) break;
        HAL_Delay(5);
    }
    if (id != IMU_WHO_AM_I_EXPECTED) return IMU_ERR_ID;

    /* software reset, wait for the bit to self-clear */
    if (imu_write_reg(REG_CTRL3, 0x01) != IMU_OK) return IMU_ERR_SPI;
    uint8_t c3 = 1;
    for (int i = 0; i < 50 && (c3 & 0x01); i++) {
        HAL_Delay(1);
        if (imu_read_reg(REG_CTRL3, &c3, 1) != IMU_OK) return IMU_ERR_SPI;
    }
    if (c3 & 0x01) return IMU_ERR_RESET;

    int r = 0;
    r |= imu_write_reg(REG_CTRL3, 0x44);    /* BDU = 1 (no torn samples), IF_INC = 1 */
    r |= imu_write_reg(REG_IF_CFG, 0x01);   /* disable I2C/I3C, we are on SPI */
    r |= imu_write_reg(REG_CTRL8, 0x01);    /* +-4 g */
    r |= imu_write_reg(REG_CTRL6, 0x03);    /* gyro +-1000 dps */
    r |= imu_write_reg(REG_CTRL2, 0x06);    /* gyro 120 Hz, high-performance mode */
    r |= imu_write_reg(REG_CTRL1, 0x06);    /* accel 120 Hz, high-performance mode: starts sampling */
    return r == IMU_OK ? IMU_OK : IMU_ERR_SPI;
}

int imu_data_ready(void)
{
    uint8_t s = 0;
    if (imu_read_reg(REG_STATUS, &s, 1) != IMU_OK) return 0;
    return s & 0x01;
}

int imu_read_accel(imu_raw_t *a)
{
    uint8_t b[6];
    int r = imu_read_reg(REG_OUTZ_L_A, b, 6);      /* one burst: Z, Y, X */
    if (r != IMU_OK) return r;
    a->z = (int16_t)((uint16_t)b[1] << 8 | b[0]);
    a->y = (int16_t)((uint16_t)b[3] << 8 | b[2]);
    a->x = (int16_t)((uint16_t)b[5] << 8 | b[4]);
    return IMU_OK;
}

int imu_gyro_data_ready(void)
{
    uint8_t s = 0;
    if (imu_read_reg(REG_STATUS, &s, 1) != IMU_OK) return 0;
    return (s >> 1) & 0x01;
}

int imu_read_gyro(imu_raw_t *g)
{
    uint8_t b[6];
    int r = imu_read_reg(REG_OUTX_L_G, b, 6);      /* X, Y, Z little endian */
    if (r != IMU_OK) return r;
    g->x = (int16_t)((uint16_t)b[1] << 8 | b[0]);
    g->y = (int16_t)((uint16_t)b[3] << 8 | b[2]);
    g->z = (int16_t)((uint16_t)b[5] << 8 | b[4]);
    return IMU_OK;
}
