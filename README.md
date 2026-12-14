# doom-nano on the STM32L476 + PBL shield

Layout
  firmware/link.c, link.h   UART frame link + button reading (updated: double-buffered, invert flag)
  doom_port/                doom-nano ported to the STM32 (C++)
  viewer.py                 PC viewer (updated: handles the invert/damage flash)

Controls
  UP / DWN   walk forward / backward
  L / R      turn   (L + R together = back to the title screen)
  ENTR       fire / start

Integration (CubeMX + VS Code)
 1. Copy firmware/*.c,*.h and doom_port/*.cpp,*.h into your project's Core/Src and Core/Inc
    (or add the folders as sources + include paths in CMakeLists.txt).
 2. C++ must be enabled: project(<name> C CXX ASM) in CMakeLists.txt, and the four .cpp files
    (doom_nano.cpp, types.cpp, entities.cpp, input.cpp) must be in the target's sources.
    Use -std=gnu++14; -fno-exceptions -fno-rtti are fine. Link with -lm.
 3. main.c:
      USER CODE Includes : #include "link.h"
                           #include "doom_main.h"
      USER CODE 2        : link_init(&huart2);
                           doom_init();
      inside while(1)    : doom_loop();      // replaces the demo_draw block, never returns normally
 4. Same CubeMX settings as before (USART2 921600 + TX DMA + USART2 IRQ, BTN_* labels on PC13, PC9, PB0, PC1, PH0).
 5. PC: python viewer.py <port>

Changes vs. upstream doom-nano (daveruiz/doom-nano, no license file: fine for a course project, check before redistributing)
  - SSD1306/I2C driver replaced by display_hw.h (draws into the link framebuffer, display() sends it over UART)
  - input.cpp reads the shield buttons, sound is stubbed (no buzzer on the shield)
  - `double` is mapped to float (as on the AVR) so the Cortex-M4 FPU is used
  - sortEntities() returned nothing although declared uint8_t (undefined behaviour) -> now void
  - a few uninitialized locals given initial values
