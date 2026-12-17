# Gyro look-around

New / changed files
  imu/imu.c, imu.h        gyro enabled (+-1000 dps, 120 Hz) and imu_read_gyro()
  imu/gyro_yaw.c, .h      NEW: zero-offset calibration + integration -> "angle turned since last call"
  imu/imu_demo.c          now has a second page: gyro compass (ENTR switches pages)
  doom_port/input.cpp, input.h, display.h, doom_nano.cpp, doom_main.h   gyro turning in the game
  (firmware/link.c and link.h are unchanged)

Build changes
  - add imu/imu.c, imu/gyro_yaw.c (and imu/imu_demo.c if you still want the test screens) to target_sources
  - add the imu folder to the include directories (doom_port now includes imu.h and gyro_yaw.h)
  - doom_init() now takes the SPI handle:   doom_init(&hspi2);      (NULL = buttons only)
  - the board must lie STILL for about 1 s after reset while the gyro zero offset is measured

Step 1: test with the demo first (imu_demo_init / imu_demo_step as before)
  Press ENTR: the page changes to the gyro compass.
  Hold the board flat like a tray and turn it clockwise (seen from above): the needle must turn
  clockwise by the same angle. 90 degrees of board = 90 degrees of needle. The bar at the bottom shows
  the turning speed (right = clockwise).
  Needle turns the wrong way          -> gyro_yaw.h: YAW_SIGN to +1
  Needle does not move when flat      -> gyro_yaw.h: YAW_AXIS (flat board = 2; try 0 or 1 if you hold it differently)
  Needle slowly creeps at rest        -> raise YAW_DEADZONE_DPS a little (0.6 -> 1.0)

Step 2: Doom
  Same controller motion turns the view by the same angle. L / R buttons still turn at the fixed speed,
  both together still go back to the title screen.
  YAW_GAIN in gyro_yaw.h: 1.0 = exact, try 1.5 if you want to turn less far with your wrist.
