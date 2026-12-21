#pragma once
// ============================================================================
// EP-10: Display Driver HAL Abstraction
//   - WOKWI_SIM=1 -> Adafruit_ILI9341 (240x320 Wokwi TFT)
//   - WOKWI_SIM=0 -> Adafruit_ST7789  (240x320 Physical 2.0" IPS Screen)
// ============================================================================
#include <Adafruit_GFX.h>

#if WOKWI_SIM
  #include <Adafruit_ILI9341.h>
  using BoxDisplay = Adafruit_ILI9341;
#else
  #include <Adafruit_ST7789.h>
  using BoxDisplay = Adafruit_ST7789;
#endif
