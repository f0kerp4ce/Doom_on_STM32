# IMU step: LSM6DSV16BX over SPI2 + cycle profiler

Files (copy next to link.c / link.h, add the .c files to CMake `target_sources`):
  imu.c / imu.h        driver (WHO_AM_I check, 120 Hz, +-4 g, data-ready polling)
  imu_demo.c / .h      bubble-level test screen sent to the PC viewer
  prof.h               DWT cycle counter, PROF_MEASURE(cycles, code)

## CubeMX
SPI2
  Mode: Full-Duplex Master, Hardware NSS: Disable
  Pins: PB13 = SCK, PB14 = MISO, and MOSI on **PC3** (CubeMX proposes PB15: change it)
  Data size 8 bit, MSB first, prescaler 16 (5 MHz), CPOL/CPHA left at default (mode 0; the chip also accepts mode 3)
PB12
  GPIO_Output, user label **IMU_CS**, initial level **High**
  (do not let it become SPI2_NSS)
Leave PB11 (LED matrix latch) alone so the matrix ignores the traffic on the shared bus.

## main.c
  /* USER CODE BEGIN Includes */   #include "imu_demo.h"   #include "prof.h"
  /* USER CODE BEGIN 2 */          link_init(&huart2);  imu_demo_init(&hspi2);  prof_init();
  /* inside while (1) */           imu_demo_step();      // instead of doom_loop() for now

## What you should see in the viewer
  top row   8 boxes = WHO_AM_I.  Correct is  [ ][#][#][#][ ][ ][ ][#]  (0x71)
  box right of them: solid = init OK, blinking = error
  dot       moves with tilt;  left bar = z axis;  right bar = shake (|a| vs 1 g)

If the boxes are all empty (0x00) or all filled (0xFF) the chip is not answering:
check the pin labels first. PB12 = CS, PB13 = SCK, PB14 = POCI, PC3 = PICO. These came
from the shield netlist export, which does not show the net-to-pin mapping unambiguously.

## Profiling a function
  uint32_t cycles;
  PROF_MEASURE(cycles, my_algorithm(window, 128));
  time_us = cycles * 1e6 / HAL_RCC_GetHCLKFreq();
Interrupts are off inside the macro, so SysTick/DMA cycles are not counted.
