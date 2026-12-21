// ============================================================================
// Smart Parcel Drop-Box (CO3060 / 3YP) — EP-04 Full 10-State FSM & COD QR
// ============================================================================
// Complete Offline Digital Twin!
//   - Multi-parcel Daraz barcode batching (DEX-LK-884102 + DEX-LK-884199)
//   - Hardware hatch-closure + 700ms 15-sample trimmed-mean delta-weight check
//   - Internal PoD camera flash + 4 KB JPEG capture + anti-replay CONSUMED lock
//   - Cryptographically signed (HMAC-SHA256) scannable Payment-on-Delivery QR
//     rendered right on the 240x320 color TFT screen (ZERO physical cash!)
//   - Empty-box / brick fraud guard (MISMATCH_HOLD suppresses COD QR!)
//   - Homeowner 6-digit User-Known PIN (258036#) collection & tamper siren
// ============================================================================

#include <Arduino.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>
#include <Adafruit_NeoPixel.h>

#include "pins.h"
#include "hal_scale.h"
#include "hal_keypad.h"
#include "hal_scanner.h"
#include "hal_sensors.h"
#include "hal_camera.h"
#include "storage_manager.h"
#include "security_auth.h"
#include "fsm_controller.h"

Adafruit_ILI9341  tft(&SPI, PIN_TFT_DC, PIN_TFT_CS, PIN_TFT_RST);
Adafruit_NeoPixel rgbRing(RGB_RING_PIXELS, PIN_RGB_RING, NEO_GRB + NEO_KHZ800);

void setup() {
  Serial.begin(115200);
  delay(150);

  Serial.println("=============================================================");
  Serial.println(" SMART PARCEL DROP-BOX #14 — EP-04 10-STATE FSM & COD QR");
  Serial.println("=============================================================");

  pinMode(PIN_HATCH_REED, INPUT_PULLUP);
  pinMode(PIN_SOLENOID_LOCK, OUTPUT);
  pinMode(PIN_TAMPER_SIREN, OUTPUT);
  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_SOLENOID_LOCK, LOW);
  digitalWrite(PIN_TAMPER_SIREN, LOW);

  // 1. Storage & Security
  storageInit();
  authInit();
  storagePrintOrdersToSerial();

  // 2. Sensor & Input HALs
  sensorsInit();
  scaleInit();
  keypadInit();
  scannerInit(115200);
  cameraInit();

  // 3. UX Peripherals (RGB Ring + 240x320 Hardware SPI Display)
  rgbRing.begin();
  rgbRing.setBrightness(200);

  SPI.begin(PIN_TFT_SCK, -1, PIN_TFT_MOSI, PIN_TFT_CS);
  tft.begin();
  tft.setRotation(0);

  // Startup chime
  tone(PIN_BUZZER, 1047, 75); delay(90);
  tone(PIN_BUZZER, 1319, 75); delay(90);
  tone(PIN_BUZZER, 1568, 120); delay(130);
  noTone(PIN_BUZZER);

  // 4. Start the Deterministic 10-State FSM
  fsmInit(&tft, &rgbRing);

  Serial.println("EP-04 Full Scenario Tests (Zero Physical Cash - 100% Scannable COD QR!):");
  Serial.println("  Test A (Multi-Parcel + COD QR): Type DEX-LK-884102, then DEX-LK-884199, press #");
  Serial.println("          -> Open hatch, set scale to 1.31kg, close hatch -> SCAN QR WITH YOUR PHONE!");
  Serial.println("  Test B (Replay Blocked)       : Scan DEX-LK-884199 again -> REJECTED!");
  Serial.println("  Test C (Fraud Guard)          : Type 'r', scan DEX-LK-884199, drop 0.20kg -> QR BLOCKED!");
  Serial.println("                                  Type OVERRIDE in Serial to remotely approve COD QR.");
  Serial.println("  Test D (Owner PIN Pickup)     : Keypad 2 5 8 0 3 6 # -> open hatch, set 0kg, close hatch.");
}

void loop() {
  fsmTick();
  delay(15);
}
