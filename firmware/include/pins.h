#pragma once
// ============================================================================
// Smart Parcel Drop-Box (CO3060 / 3YP) — Master Wire Pinbook (pins.h)
// ============================================================================
// Think of this file as the "phonebook of wire numbers" on the ESP32-S3 chip.
// Every pin number below is permanently reserved so we NEVER have to re-wire
// anything when we move from Wokwi simulation to the real physical hardware
// (Camera pins 4-13 & 15-18, Memory pins 35-37, and USB pins 19-20 stay free!).

// 1. FRONT COLOR SCREEN (Shows Instructions & Scannable COD Payment QR)
#define PIN_TFT_MOSI        14   // Screen data wire (SPI2 MOSI)
#define PIN_TFT_SCK         21   // Screen clock wire (SPI2 SCLK)
#define PIN_TFT_CS          47   // Screen chip-select wire
#define PIN_TFT_DC          48   // Screen data/command wire
#define PIN_TFT_RST         -1   // Tied to board reset

// 2. SHARED 2-WIRE SENSOR BUS (Used in EP-02 for Keypad, Motion & Laser Fill)
#define PIN_I2C_SDA          1   // Shared I2C Data line
#define PIN_I2C_SCL          2   // Shared I2C Clock line

// 3. PARCEL DOOR SENSOR (Magnetic Reed Switch)
//    LOW (0) = Door is physically shut; HIGH (1) = Door is open
#define PIN_HATCH_REED       3

// 4. WEIGHING SCALE (10 kg Load Cell + HX711 — activated in EP-02)
#define PIN_HX711_DOUT      38
#define PIN_HX711_SCK       39

// 5. LOCK, CAMERA FLASH & ALARM OUTPUTS (Switched via MOSFETs on real box)
#define PIN_SOLENOID_LOCK   40   // HIGH = Unlocks front parcel door (Green LED)
#define PIN_CAMERA_FLASH    41   // HIGH = Turns on inside white camera light (White LED)
#define PIN_TAMPER_SIREN    42   // HIGH = Fires 100 dB security siren (Red LED)

// 6. BARCODE SCANNER (GM65 Optical Scanner — activated in EP-02)
#define PIN_SCANNER_TX      43
#define PIN_SCANNER_RX      44

// 7. USER GUIDANCE LIGHTS & SOUND
#define PIN_BUZZER          45   // Plays friendly beeps and warning tones
#define PIN_RGB_RING        46   // 16-LED Glowing Status Ring on front panel
#define RGB_RING_PIXELS     16
