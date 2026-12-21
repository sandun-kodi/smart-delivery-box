#pragma once
// ============================================================================
// Smart Parcel Drop-Box (CO3060 / 3YP) — Master Wire Pinbook (pins.h)
// ============================================================================
// Every real hardware pin below is permanently locked so zero wires move
// when transitioning from Wokwi simulation to the physical ESP32-S3-CAM board.

// 1. FRONT COLOR SCREEN (Shows Instructions, Sensor Live View & COD Payment QR)
#define PIN_TFT_MOSI        14   // Screen data wire (SPI2 MOSI)
#define PIN_TFT_SCK         21   // Screen clock wire (SPI2 SCLK)
#define PIN_TFT_CS          47   // Screen chip-select wire
#define PIN_TFT_DC          48   // Screen data/command wire
#define PIN_TFT_RST         -1   // Tied to board reset

// 2. SHARED 2-WIRE I2C SENSOR BUS (PCF8574 0x20, VL53L0X 0x29, OV2640 0x30, MPU6050 0x68)
#define PIN_I2C_SDA          1   // Shared I2C Data line
#define PIN_I2C_SCL          2   // Shared I2C Clock line
#define I2C_ADDR_PCF8574  0x20   // 4x4 Keypad I2C expander (real hardware)
#define I2C_ADDR_VL53L0X  0x29   // Laser Time-of-Flight fill sensor (real hardware)
#define I2C_ADDR_MPU6050  0x68   // 6-Axis motion/tamper sensor (Wokwi & real)

// 3. PARCEL DOOR SENSOR (Magnetic Reed Switch)
//    LOW (0) = Door is physically shut; HIGH (1) = Door is open
#define PIN_HATCH_REED       3

// 4. WEIGHING SCALE (10 kg Load Cell + HX711 24-bit Amplifier)
#define PIN_HX711_DOUT      38
#define PIN_HX711_SCK       39

// 5. LOCK, CAMERA FLASH & ALARM OUTPUTS (Switched via MOSFETs on real box)
#define PIN_SOLENOID_LOCK   40   // HIGH = Unlocks front parcel door (Green LED)
#define PIN_CAMERA_FLASH    41   // HIGH = Pulses inside white camera light (White LED)
#define PIN_TAMPER_SIREN    42   // HIGH = Fires 100 dB security siren (Red LED)

// 6. BARCODE SCANNER (GM65 Optical Scanner on UART1)
#define PIN_SCANNER_TX      43
#define PIN_SCANNER_RX      44

// 7. USER GUIDANCE LIGHTS & SOUND
#define PIN_BUZZER          45   // Plays friendly beeps and warning tones
#define PIN_RGB_RING        46   // 16-LED Glowing Status Ring on front panel
#define RGB_RING_PIXELS     16

// 8. WOKWI-ONLY SIMULATION PINS (Uses camera pins 4-11 & 15-16 that sit idle
//    in Wokwi because Wokwi does not emulate a physical DVP camera or PCF8574)
#if WOKWI_SIM
  #define PIN_KP_R1          4
  #define PIN_KP_R2          5
  #define PIN_KP_R3          6
  #define PIN_KP_R4          7
  #define PIN_KP_C1          8
  #define PIN_KP_C2          9
  #define PIN_KP_C3         10
  #define PIN_KP_C4         11

  #define PIN_SIM_TRIG      15   // Ultrasonic distance mock for VL53L0X fill %
  #define PIN_SIM_ECHO      16
#else
  // 9. REAL ESP32-S3-CAM (N16R8) PARALLEL DVP OV2640 CAMERA PINS (GPIO 4-13, 15-18)
  //    Strictly isolated from SPI2 (14,21,47,48), I2C0 (1,2), HX711 (38,39), UART1 (43,44)
  #define PIN_CAM_PWDN      -1   // Software standby via sensor register (or GPIO if wired)
  #define PIN_CAM_RESET     -1
  #define PIN_CAM_XCLK      15
  #define PIN_CAM_SIOD      PIN_I2C_SDA   // Shared I2C0 SDA (GPIO 1) -> OV2640 SCCB 0x30
  #define PIN_CAM_SIOC      PIN_I2C_SCL   // Shared I2C0 SCL (GPIO 2)
  #define PIN_CAM_Y9        16
  #define PIN_CAM_Y8        17
  #define PIN_CAM_Y7        18
  #define PIN_CAM_Y6        12
  #define PIN_CAM_Y5        10
  #define PIN_CAM_Y4         8
  #define PIN_CAM_Y3         9
  #define PIN_CAM_Y2        11
  #define PIN_CAM_VSYNC      6
  #define PIN_CAM_HREF       7
  #define PIN_CAM_PCLK      13
#endif
