#include "imu_demo.h"
#include "imu.h"
#include "link.h"
#include "gyro_yaw.h"
#include <math.h>

static int imu_status;
static imu_raw_t acc;
static int screen;            /* 0 = bubble level, 1 = gyro compass (ENTR toggles) */
static float heading;         /* integrated yaw, radians, positive = clockwise */

void imu_demo_init(SPI_HandleTypeDef *hspi)
{
    imu_status = imu_init(hspi);
    if (imu_status == IMU_OK) yaw_init();     /* ~1 s, keep the board still */
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

static void draw_compass(uint32_t now)
{
    const int cx = 64, cy = 37;
    const float R = 21.0f;

    /* ring with a fixed mark at 12 o'clock */
    for (int i = 0; i < 72; i++) {
        float a = (float)i * 6.2831853f / 72.0f;
        fb_pixel(cx + (int)lroundf(R * sinf(a)), cy - (int)lroundf(R * cosf(a)), 1);
    }
    fb_rect(cx - 1, cy - (int)R - 5, 3, 4, 1);    /* 12 o'clock mark */

    /* needle: turns clockwise when you turn the board clockwise */
    for (int r = 0; r <= 18; r++) {
        int x = cx + (int)lroundf((float)r * sinf(heading));
        int y = cy - (int)lroundf((float)r * cosf(heading));
        fb_pixel(x, y, 1);
        fb_pixel(x + 1, y, 1);
    }
    fb_rect(cx - 2, cy - 2, 5, 5, 1);

    /* yaw rate bar along the bottom: +-200 dps = +-50 px, positive = right */
    int w = clampi((int)(yaw_rate_dps() * 50.0f / 200.0f), -50, 50);
    fb_rect(cx, 60, 1, 3, 1);
    if (w > 0)      fb_rect(cx + 1, 60, w, 3, 1);
    else if (w < 0) fb_rect(cx + w, 60, -w, 3, 1);
    (void)now;
}

static void draw_bubble(uint32_t now)
{
    /* bubble level: +-1 g maps to +-20 px */
    const int cx = 64, cy = 36;
    fb_rect(cx - 24, cy - 24, 49, 49, 0);
    for (int i = -24; i <= 24; i += 2) {               /* dotted crosshair */
        fb_pixel(cx + i, cy, 1);
        fb_pixel(cx, cy + i, 1);
    }
    int dx = clampi((int)((int32_t)acc.x * 20 / IMU_1G_LSB), -22, 22);
    int dy = clampi((int)((int32_t)acc.y * 20 / IMU_1G_LSB), -22, 22);
    fb_rect(cx + dx - 2, cy - dy - 2, 5, 5, 1);

    /* right bar: deviation of |a| from 1 g (shake) */
    float mag = sqrtf((float)acc.x * acc.x + (float)acc.y * acc.y + (float)acc.z * acc.z);
    int dev = clampi((int)(fabsf(mag - IMU_1G_LSB) * 40.0f / IMU_1G_LSB), 0, 40);
    fb_rect(112, 54 - dev, 8, dev + 1, 1);
    fb_rect(111, 13, 10, 42, 0);

    /* left bar: z axis, centre = 0 g */
    int zh = clampi((int)((int32_t)acc.z * 20 / IMU_1G_LSB), -20, 20);
    fb_rect(8, 34, 8, 1, 1);
    if (zh > 0)      fb_rect(8, 34 - zh, 8, zh, 1);
    else if (zh < 0) fb_rect(8, 35, 8, -zh, 1);
    fb_rect(7, 13, 10, 42, 0);

}

void imu_demo_step(void)
{
    static uint32_t next = 0;
    static uint8_t prev_btn;

    yaw_poll();                                        /* every pass: never miss a gyro sample */

    uint32_t now = HAL_GetTick();
    if (!link_ready() || now < next) return;
    next = now + 33;                                   /* ~30 fps */

    uint8_t btn = buttons_read();
    if ((btn & BTN_BIT_ENTR) && !(prev_btn & BTN_BIT_ENTR)) screen ^= 1;
    prev_btn = btn;

    heading += yaw_take_rad();

    if (imu_status == IMU_OK && imu_data_ready()) {
        imu_read_accel(&acc);
    }

    fb_clear();
    fb_rect(0, 0, FB_W, FB_H, 0);

    /* WHO_AM_I bits and status box */
    uint8_t id = imu_who_am_i();
    for (int i = 0; i < 8; i++) {
        fb_rect(4 + i * 8, 4, 6, 6, (id >> (7 - i)) & 1);
    }
    int blink = (now / 250) & 1;
    fb_rect(80, 4, 6, 6, imu_status == IMU_OK ? 1 : blink);
    fb_rect(100 + screen * 8, 4, 6, 6, 1);             /* which page is showing */
    fb_rect(100, 4, 6, 6, 0);
    fb_rect(108, 4, 6, 6, 0);

    if (screen == 0) draw_bubble(now);
    else             draw_compass(now);

    link_send_frame(btn);
}
