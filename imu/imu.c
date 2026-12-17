#include "imu.h"

/* Register map (LSM6DSV16BX) */
#define REG_IF_CFG          0x03
#define REG_INT1_CTRL       0x0D   /* bit0 INT1_DRDY_XL, bit1 INT1_DRDY_G (latched until the output registers are read) */
#define REG_FIFO_CTRL3      0x09   /* [3:0] BDR_XL, [7:4] BDR_GY (0x8 = 480 Hz) */
#define REG_FIFO_CTRL4      0x0A   /* [2:0] FIFO_MODE: 0 = bypass, 6 = stream (continuous) */
#define REG_WHO_AM_I        0x0F
#define REG_CTRL1           0x10   /* [3:0] ODR_XL, [6:4] OP_MODE_XL */
#define REG_CTRL2           0x11   /* [3:0] ODR_G,  [6:4] OP_MODE_G  */
#define REG_CTRL3           0x12   /* bit0 SW_RESET, bit2 IF_INC, bit6 BDU */
#define REG_CTRL6           0x15   /* [3:0] FS_G: 0=125 1=250 2=500 3=1000 4=2000 dps */
#define REG_CTRL8           0x17   /* [1:0] FS_XL: 0=2g 1=4g 2=8g 3=16g */
#define REG_FIFO_STATUS1    0x1B   /* DIFF_FIFO[7:0] */
#define REG_FIFO_STATUS2    0x1C   /* bit0 DIFF_FIFO[8], bit3 FIFO_OVR_LATCHED, bit6 FIFO_OVR_IA */
#define REG_STATUS          0x1E   /* bit0 XLDA, bit1 GDA */
#define REG_OUTX_L_G        0x22   /* gyro output order: X, Y, Z */
/* Accel output order on this part is Z, Y, X (reverse of older ST IMUs):
 *   0x28/29 = Z   0x2A/2B = Y   0x2C/2D = X   (little endian) */
#define REG_OUTZ_L_A        0x28
#define REG_FIFO_DATA_TAG   0x78   /* one FIFO word = 7 bytes: tag, then 6 data bytes */

#define TAG_GY_NC           0x01
#define TAG_XL_NC           0x02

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
static int configure(void);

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

    return configure();
}

/* everything after the reset: also used by imu_resume() */
static int configure(void)
{
    int r = 0;
    r |= imu_write_reg(REG_CTRL3, 0x44);        /* BDU = 1 (no torn samples), IF_INC = 1 */
    r |= imu_write_reg(REG_IF_CFG, 0x01);       /* disable I2C/I3C, we are on SPI */
    r |= imu_write_reg(REG_CTRL8, 0x01);        /* accel +-4 g */
    r |= imu_write_reg(REG_CTRL6, 0x03);        /* gyro +-1000 dps */
    r |= imu_write_reg(REG_FIFO_CTRL3, 0x88);   /* batch accel and gyro at 480 Hz */
    r |= imu_write_reg(REG_FIFO_CTRL4, 0x06);   /* FIFO mode: stream (continuous, overwrites oldest) */
    r |= imu_write_reg(REG_CTRL2, 0x08);        /* gyro 480 Hz, high-performance mode */
    r |= imu_write_reg(REG_CTRL1, 0x08);        /* accel 480 Hz, high-performance mode: starts sampling */
    return r == IMU_OK ? IMU_OK : IMU_ERR_SPI;
}

/* ---------------- FIFO ---------------- */

static int      have_xl, have_gy;
static imu_raw_t pend_acc, pend_gyr;
static int      ovr_seen;

int imu_fifo_level(void)
{
    uint8_t s[2];
    if (imu_read_reg(REG_FIFO_STATUS1, s, 2) != IMU_OK) return IMU_ERR_SPI;
    /* DIFF_FIFO is 9 bits: STATUS1[7:0] plus STATUS2[0].
     * (ST's fifo_status_get() masks the value with 0x1F, which would cap it at 31: do not copy that.) */
    if (s[1] & 0x48) ovr_seen = 1;              /* FIFO_OVR_LATCHED (bit 3) or FIFO_OVR_IA (bit 6) */
    return (int)s[0] | ((int)(s[1] & 0x01) << 8);
}

int imu_fifo_overflowed(void)
{
    int o = ovr_seen;
    ovr_seen = 0;
    return o;
}

void imu_fifo_flush(void)
{
    imu_write_reg(REG_FIFO_CTRL4, 0x00);        /* bypass: empties the FIFO */
    imu_write_reg(REG_FIFO_CTRL4, 0x06);        /* back to stream mode */
    have_xl = have_gy = 0;
    ovr_seen = 0;
}

int imu_fifo_read(imu_pair_t *out, int max_pairs)
{
    int level = imu_fifo_level();
    if (level <= 0) return 0;
    if (level > 2 * max_pairs + 2) level = 2 * max_pairs + 2;

    int n = 0;
    while (level-- > 0 && n < max_pairs) {
        uint8_t w[7];
        if (imu_read_reg(REG_FIFO_DATA_TAG, w, 7) != IMU_OK) break;
        uint8_t tag = w[0] >> 3;                /* TAG_SENSOR is bits [7:3] */
        int16_t a = (int16_t)((uint16_t)w[2] << 8 | w[1]);
        int16_t b = (int16_t)((uint16_t)w[4] << 8 | w[3]);
        int16_t c = (int16_t)((uint16_t)w[6] << 8 | w[5]);
        if (tag == TAG_XL_NC) {                 /* accel words are stored Z, Y, X */
            pend_acc.z = a; pend_acc.y = b; pend_acc.x = c;
            have_xl = 1;
        } else if (tag == TAG_GY_NC) {          /* gyro words are stored X, Y, Z */
            pend_gyr.x = a; pend_gyr.y = b; pend_gyr.z = c;
            have_gy = 1;
        }                                       /* any other tag: discard */
        if (have_xl && have_gy) {
            out[n].acc = pend_acc;
            out[n].gyr = pend_gyr;
            n++;
            have_xl = have_gy = 0;
        }
    }
    return n;
}

/* ---------------- single samples ---------------- */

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

/* ---------------- one gyro + accel pair straight from the output registers ---------------- */

int imu_status(void)
{
    uint8_t s;
    if (imu_read_reg(REG_STATUS, &s, 1) != IMU_OK) return IMU_ERR_SPI;
    return s;
}

/* Gyro X,Y,Z (0x22..0x27) and accel Z,Y,X (0x28..0x2D) are contiguous: one 12 byte burst gets both. */
int imu_read_pair(imu_pair_t *p)
{
    uint8_t b[12];
    int r = imu_read_reg(REG_OUTX_L_G, b, 12);
    if (r != IMU_OK) return r;
    p->gyr.x = (int16_t)((uint16_t)b[1]  << 8 | b[0]);
    p->gyr.y = (int16_t)((uint16_t)b[3]  << 8 | b[2]);
    p->gyr.z = (int16_t)((uint16_t)b[5]  << 8 | b[4]);
    p->acc.z = (int16_t)((uint16_t)b[7]  << 8 | b[6]);
    p->acc.y = (int16_t)((uint16_t)b[9]  << 8 | b[8]);
    p->acc.x = (int16_t)((uint16_t)b[11] << 8 | b[10]);
    return IMU_OK;
}

/* Data-ready signal on the INT1 pin (PA12), both sensors. The line goes high when a new pair is ready
 * and stays high until imu_read_pair() has read it. */
int imu_drdy_int(int on) { return imu_write_reg(REG_INT1_CTRL, on ? 0x03 : 0x00); }

/* ---------------- power ---------------- */

int imu_power_down(void)
{
    int r = 0;
    r |= imu_write_reg(REG_INT1_CTRL, 0x00);
    r |= imu_write_reg(REG_CTRL1, 0x00);        /* ODR 0 = accel power-down */
    r |= imu_write_reg(REG_CTRL2, 0x00);        /* gyro power-down */
    r |= imu_write_reg(REG_FIFO_CTRL4, 0x00);   /* FIFO bypass */
    return r == IMU_OK ? IMU_OK : IMU_ERR_SPI;
}

/* Registers keep their values in power-down, so writing the config again is enough (no reset needed) */
int imu_resume(void) { return configure(); }
