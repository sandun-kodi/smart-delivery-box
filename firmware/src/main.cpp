// ============================================================================
// Smart Parcel Drop-Box (CO3060 / 3YP) — EP-02 Sensors & Input HAL Diagnostic
// ============================================================================
// What this program does in EP-02:
// 1. Reads the HX711 Load Cell live AND automatically runs the 15-sample
//    trimmed-mean stability check (spread <= 5.0 g) whenever weight settles!
// 2. Scans the 4x4 PIN Keypad (* = clear, # = submit PIN, A = Tare scale,
//    B = Force 15-sample weight check, C = Capture 4 KB PoD JPEG + Flash,
//    D = Disarm alarm).
// 3. Decodes incoming barcode strings (e.g. DEX-LK-884199) from UART / Serial.
// 4. Monitors the MPU6050 motion sensor for physical shock/prying (> 2.20 g).
// 5. Measures remaining parcel-bay vertical space -> 0% to 100% Fill Level.
// ============================================================================

#include <Arduino.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>
#include <Adafruit_NeoPixel.h>
#include <math.h>
#include <string.h>

#include "pins.h"
#include "hal_scale.h"
#include "hal_keypad.h"
#include "hal_scanner.h"
#include "hal_sensors.h"
#include "hal_camera.h"

// Front 240x320 Color Display & 16-LED RGB Status Ring
Adafruit_ILI9341 tft = Adafruit_ILI9341(&SPI, PIN_TFT_DC, PIN_TFT_CS, PIN_TFT_RST);
Adafruit_NeoPixel rgbRing(RGB_RING_PIXELS, PIN_RGB_RING, NEO_GRB + NEO_KHZ800);

// Clean RGB565 UI Color Palette
#define UI_NAVY       0x08A5
#define UI_SLATE      0x2188
#define UI_BG         0xF7BE
#define UI_WHITE      0xFFFF
#define UI_DARK_TEXT  0x10A2
#define UI_MUTED      0x5AEB
#define UI_BLUE       0x1C9F
#define UI_GREEN      0x1568
#define UI_AMBER      0xEAA0
#define UI_RED        0xD944

// Live Sensor & UI State
static bool     s_hatchClosed       = true;
static bool     s_lockActive        = false;
static bool     s_shockLatched      = false;
static uint32_t s_lockExpireMs      = 0;
static uint32_t s_ringRevertMs      = 0;

static int      s_dispGrams         = -99999;
static float    s_lastSettledGrams  = 0.0f;
static bool     s_weightPendingSettle = false;
static uint32_t s_weightChangeMs    = 0;

static int      s_dispFillPct       = -1;
static float    s_dispAccelG        = -1.0f;
static char     s_lastBarcode[32]   = "(none yet)";
static char     s_statusBanner[36]  = "EP-02 Sensors Ready";
static uint16_t s_bannerColor       = UI_BLUE;

// ----------------------------------------------------------------------------
// RGB Ring & Buzzer Helpers
// ----------------------------------------------------------------------------
static void setRingColor(uint8_t r, uint8_t g, uint8_t b) {
  for (int i = 0; i < RGB_RING_PIXELS; i++) {
    rgbRing.setPixelColor(i, rgbRing.Color(r, g, b));
  }
  rgbRing.show();
}

static void syncBaseRingColor() {
  if (s_shockLatched) {
    setRingColor(255, 0, 0);     // Red = Tamper Alarm
  } else if (s_lockActive) {
    setRingColor(0, 220, 80);    // Green = Unlocked
  } else if (!s_hatchClosed) {
    setRingColor(255, 150, 0);   // Amber = Door Open
  } else {
    setRingColor(0, 110, 255);   // Blue = Ready
  }
}

static void flashRingTemp(uint8_t r, uint8_t g, uint8_t b, uint32_t durMs) {
  setRingColor(r, g, b);
  s_ringRevertMs = millis() + durMs;
}

static void playStartupChime() {
  tone(PIN_BUZZER, 1047, 80); delay(95);
  tone(PIN_BUZZER, 1319, 80); delay(95);
  tone(PIN_BUZZER, 1568, 130); delay(140);
  noTone(PIN_BUZZER);
}

// ----------------------------------------------------------------------------
// Partial-Redraw Flicker-Free UI Helpers (240x320 Portrait)
// ----------------------------------------------------------------------------
static void drawHeaderDoor(bool hatchClosed) {
  tft.fillRect(0, 0, 240, 46, UI_NAVY);
  tft.setTextColor(UI_WHITE);
  tft.setTextSize(1);
  tft.setCursor(10, 7);
  tft.print("CO3060 SMART PARCEL BOX #14 (EP-02)");

  uint16_t pill = hatchClosed ? UI_GREEN : UI_AMBER;
  tft.fillRoundRect(10, 21, 220, 19, 4, pill);
  tft.setCursor(45, 26);
  tft.print(hatchClosed ? "PARCEL HATCH: CLOSED" : "PARCEL HATCH: OPEN");
}

static void drawStatusBanner(const char* msg, uint16_t color) {
  strncpy(s_statusBanner, msg, sizeof(s_statusBanner) - 1);
  s_statusBanner[sizeof(s_statusBanner) - 1] = '\0';
  s_bannerColor = color;

  tft.fillRoundRect(8, 52, 224, 24, 5, color);
  tft.setTextColor(UI_WHITE);
  tft.setTextSize(1);
  tft.setCursor(15, 60);
  tft.print(s_statusBanner);
}

static void drawStaticSensorCards() {
  // Card 1: Scale & Bay Fill
  tft.fillRoundRect(8, 82, 224, 54, 6, UI_WHITE);
  tft.drawRoundRect(8, 82, 224, 54, 6, UI_SLATE);
  tft.setTextColor(UI_MUTED);
  tft.setTextSize(1);
  tft.setCursor(16, 88);
  tft.print("PARCEL WEIGHT");
  tft.setCursor(142, 88);
  tft.print("BAY FILL");

  // Card 2: 4x4 Keypad PIN Input
  tft.fillRoundRect(8, 142, 224, 48, 6, UI_WHITE);
  tft.drawRoundRect(8, 142, 224, 48, 6, UI_SLATE);
  tft.setCursor(16, 148);
  tft.print("KEYPAD PIN (*=Clear  #=Submit)");

  // Card 3: Barcode Scanner & Tamper IMU
  tft.fillRoundRect(8, 196, 224, 62, 6, UI_WHITE);
  tft.drawRoundRect(8, 196, 224, 62, 6, UI_SLATE);
  tft.setCursor(16, 202);
  tft.print("LAST BARCODE SCAN:");
  tft.setCursor(16, 234);
  tft.print("IMU G-FORCE:");
}

static void updateWeightAndFillUI(int grams, int fillPct) {
  if (grams != s_dispGrams) {
    s_dispGrams = grams;
    tft.fillRect(14, 101, 118, 28, UI_WHITE);
    tft.setTextColor(UI_DARK_TEXT);
    tft.setTextSize(2);
    tft.setCursor(16, 105);
    tft.print(grams);
    tft.print(" g");
  }
  if (fillPct != s_dispFillPct) {
    s_dispFillPct = fillPct;
    tft.fillRect(140, 101, 84, 28, UI_WHITE);
    tft.setTextColor(fillPct >= 85 ? UI_AMBER : UI_BLUE);
    tft.setTextSize(2);
    tft.setCursor(142, 105);
    tft.print(fillPct);
    tft.print("%");
  }
}

static void updatePinUI(const char* masked, const char* hint = nullptr) {
  tft.fillRect(14, 160, 210, 24, UI_WHITE);
  tft.setTextSize(2);
  if (hint && hint[0] != '\0') {
    tft.setTextColor(UI_GREEN);
    tft.setCursor(16, 163);
    tft.print(hint);
  } else if (masked[0] == '\0') {
    tft.setTextColor(0xC618);
    tft.setCursor(16, 163);
    tft.print("_ _ _ _ _ _");
  } else {
    tft.setTextColor(UI_DARK_TEXT);
    tft.setCursor(16, 163);
    tft.print(masked);
  }
}

static void updateBarcodeUI(const char* code) {
  tft.fillRect(14, 214, 210, 16, UI_WHITE);
  tft.setTextColor(UI_BLUE);
  tft.setTextSize(1);
  tft.setCursor(16, 216);
  tft.print(code);
}

static void updateImuUI(float accelG, bool shock) {
  if (fabsf(accelG - s_dispAccelG) < 0.05f && !shock) return;
  s_dispAccelG = accelG;
  tft.fillRect(94, 232, 130, 18, UI_WHITE);
  tft.setTextColor(shock ? UI_RED : UI_GREEN);
  tft.setTextSize(1);
  tft.setCursor(96, 234);
  tft.print(accelG, 2);
  tft.print(shock ? " g [SHOCK!]" : " g [OK]");
}

static void drawBottomFooter() {
  tft.fillRect(0, 264, 240, 56, UI_SLATE);
  auto pill = [&](int x, const char* txt, bool on, uint16_t col) {
    tft.fillRoundRect(x, 270, 68, 20, 4, on ? col : 0x39E7);
    tft.setTextColor(UI_WHITE);
    tft.setTextSize(1);
    tft.setCursor(x + 8, 276);
    tft.print(txt);
  };
  pill(10,  s_lockActive   ? "LOCK:OPEN" : "LOCK:SHUT", s_lockActive,   UI_GREEN);
  pill(86,  "CAM:READY",                                false,          UI_BLUE);
  pill(162, s_shockLatched ? "SIREN:ON"  : "SIREN:OFF", s_shockLatched, UI_RED);

  tft.setTextColor(0xBDF7);
  tft.setCursor(10, 298);
  tft.print("Keys: [A]Tare [B]Weigh [C]Cam [D]Reset");
}

// ----------------------------------------------------------------------------
// Actions Triggered by Keypad or Serial Commands
// ----------------------------------------------------------------------------
static void runSettledWeightReport(const char* reason) {
  ScaleMeasurement m = scaleMeasureSettled(15);
  if (!m.sensor_ok) {
    Serial.println("[SCALE] ERROR: HX711 sensor timeout!");
    drawStatusBanner("HX711 Timeout!", UI_RED);
    return;
  }
  int roundedG = static_cast<int>(roundf(m.weight_g));
  s_lastSettledGrams = m.weight_g;
  updateWeightAndFillUI(roundedG, s_dispFillPct);

  Serial.printf("[SCALE] (%s) 15-sample trimmed mean: %d g (spread %.1f g) -> %s\n",
                reason, roundedG, m.spread_g, m.stable ? "STABLE" : "UNSTABLE");

  char msg[36];
  snprintf(msg, sizeof(msg), "Settled: %d g (spread %.1fg)", roundedG, m.spread_g);
  drawStatusBanner(msg, m.stable ? UI_GREEN : UI_AMBER);
}

static void triggerPoDCameraTest() {
  drawStatusBanner("Capturing PoD JPEG (Flash ON)...", UI_BLUE);
  tft.fillRoundRect(86, 270, 68, 20, 4, UI_BLUE);
  tft.setTextColor(UI_WHITE);
  tft.setCursor(92, 276);
  tft.print("FLASH:ON");

  size_t jpegBytes = 0;
  const uint8_t* jpg = cameraCapturePoDJpeg(&jpegBytes);
  bool validMarkers = (jpg && jpegBytes >= 4 &&
                       jpg[0] == 0xFF && jpg[1] == 0xD8 &&
                       jpg[jpegBytes - 2] == 0xFF && jpg[jpegBytes - 1] == 0xD9);

  tone(PIN_BUZZER, 2100, 60);
  flashRingTemp(0, 200, 255, 600);
  Serial.printf("[CAMERA] PoD JPEG Captured: %u bytes (Valid JPEG SOI/EOI: %s)\n",
                (unsigned)jpegBytes, validMarkers ? "YES" : "NO");
  drawStatusBanner("PoD Photo Captured (4096 B JPEG)", UI_GREEN);
  drawBottomFooter();
}

static void disarmAndReset() {
  s_shockLatched = false;
  s_lockActive   = false;
  digitalWrite(PIN_SOLENOID_LOCK, LOW);
  digitalWrite(PIN_TAMPER_SIREN, LOW);
  noTone(PIN_BUZZER);
  keypadClearBuffer();
  updatePinUI("");
  syncBaseRingColor();
  drawStatusBanner("All Alarms Cleared — Ready", UI_BLUE);
  drawBottomFooter();
  Serial.println("[RESET] Alarm/outputs cleared -> System READY");
}

// ============================================================================
// SETUP
// ============================================================================
void setup() {
  Serial.begin(115200);
  delay(150);

  Serial.println("=======================================================");
  Serial.println(" SMART PARCEL DROP-BOX #14 — EP-02 SENSORS & INPUT HAL");
  Serial.println("=======================================================");

  pinMode(PIN_HATCH_REED, INPUT_PULLUP);
  pinMode(PIN_SOLENOID_LOCK, OUTPUT);
  pinMode(PIN_TAMPER_SIREN, OUTPUT);
  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_SOLENOID_LOCK, LOW);
  digitalWrite(PIN_TAMPER_SIREN, LOW);

  // Initialize all 5 Hardware Abstraction Layer (HAL) modules
  sensorsInit();
  scaleInit();
  keypadInit();
  scannerInit(115200);
  cameraInit();

  // Initialize RGB Ring & 240x320 Front Color Display
  rgbRing.begin();
  rgbRing.setBrightness(200);

  SPI.begin(PIN_TFT_SCK, -1, PIN_TFT_MOSI, PIN_TFT_CS);
  tft.begin();
  tft.setRotation(0);
  tft.fillScreen(UI_BG);

  s_hatchClosed = (digitalRead(PIN_HATCH_REED) == LOW);
  syncBaseRingColor();

  drawHeaderDoor(s_hatchClosed);
  drawStatusBanner("EP-02 All Sensors & HALs Active", UI_BLUE);
  drawStaticSensorCards();

  int startGrams = static_cast<int>(roundf(scaleReadLiveGrams()));
  s_lastSettledGrams = startGrams;
  uint8_t startFill = sensorsReadBayFillPercent();
  ImuStatus imu = sensorsReadImu();

  updateWeightAndFillUI(startGrams, startFill);
  updatePinUI("");
  updateBarcodeUI(s_lastBarcode);
  updateImuUI(imu.accel_g, false);
  drawBottomFooter();

  playStartupChime();

  Serial.println("[OK] HX711 Scale, 4x4 Keypad, MPU6050, Fill Sensor, Scanner & Camera Stub Ready!");
  Serial.println("Try in Wokwi:");
  Serial.println("  1) Drag HX711 slider (e.g. 1.31 kg -> 1310 g settled report)");
  Serial.println("  2) Click 2 5 8 0 3 6 # on the 4x4 Keypad");
  Serial.println("  3) Type DEX-LK-884199 (+ Enter) in this Serial Monitor");
  Serial.println("  4) Drag MPU6050 Accel > 2.2g for SHOCK_DETECTED, or HC-SR04 slider for Fill %");
}

// ============================================================================
// LOOP
// ============================================================================
void loop() {
  uint32_t now = millis();

  // 1. Revert temporary RGB ring flashes when timer expires
  if (s_ringRevertMs != 0 && now > s_ringRevertMs) {
    s_ringRevertMs = 0;
    syncBaseRingColor();
  }

  // 2. Auto-relock solenoid after 3-second unlock test
  if (s_lockActive && now > s_lockExpireMs) {
    s_lockActive = false;
    digitalWrite(PIN_SOLENOID_LOCK, LOW);
    syncBaseRingColor();
    drawBottomFooter();
    drawStatusBanner("Solenoid Re-Locked", UI_BLUE);
    Serial.println("[LOCK] Door solenoid auto-relocked");
  }

  // 3. Door Reed Switch edge detection
  bool hatchClosedNow = (digitalRead(PIN_HATCH_REED) == LOW);
  if (hatchClosedNow != s_hatchClosed) {
    s_hatchClosed = hatchClosedNow;
    tone(PIN_BUZZER, s_hatchClosed ? 1400 : 880, 75);
    drawHeaderDoor(s_hatchClosed);
    drawStatusBanner(s_hatchClosed ? "Parcel Hatch Closed" : "Parcel Hatch Open",
                     s_hatchClosed ? UI_GREEN : UI_AMBER);
    syncBaseRingColor();
    Serial.printf("[DOOR] Parcel Hatch %s\n", s_hatchClosed ? "CLOSED" : "OPENED");
  }

  // 4. Non-blocking 4x4 Keypad scan
  char key = keypadPollKey();
  if (key != '\0') {
    tone(PIN_BUZZER, 1250, 45);
    if (key >= '0' && key <= '9') {
      if (keypadAppendDigit(key)) {
        updatePinUI(keypadGetMaskedBuffer());
        Serial.printf("[KEYPAD] Key '%c' -> Masked: %s\n", key, keypadGetMaskedBuffer());
      }
    } else if (key == '*') {
      keypadClearBuffer();
      updatePinUI("");
      drawStatusBanner("Keypad PIN Cleared", UI_BLUE);
      Serial.println("[KEYPAD] '*' Pressed -> Buffer cleared");
    } else if (key == '#') {
      const char* typed = keypadGetBuffer();
      if (typed[0] != '\0') {
        Serial.printf("[KEYPAD] '#' Submitted PIN: %s (masked: %s)\n",
                      typed, keypadGetMaskedBuffer());
        char msg[36];
        snprintf(msg, sizeof(msg), "PIN Submitted (%u digits)", (unsigned)strlen(typed));
        drawStatusBanner(msg, UI_GREEN);
        updatePinUI("", "PIN SENT!");
        tone(PIN_BUZZER, 1760, 120);
        flashRingTemp(0, 220, 80, 900);
        keypadClearBuffer();
      } else {
        Serial.println("[KEYPAD] '#' Pressed (Batch Confirm Key)");
        drawStatusBanner("'#' Batch Confirm Pressed", UI_BLUE);
      }
    } else if (key == 'A') {
      scaleTare();
      s_lastSettledGrams = 0.0f;
      updateWeightAndFillUI(0, s_dispFillPct);
      drawStatusBanner("Scale Tared to 0 g", UI_GREEN);
      Serial.println("[SCALE] Tared to 0 g");
    } else if (key == 'B') {
      runSettledWeightReport("Keypad 'B'");
    } else if (key == 'C') {
      triggerPoDCameraTest();
    } else if (key == 'D') {
      disarmAndReset();
    }
  }

  // 5. Poll GM65 / Serial Barcode Scanner & single-char diagnostic shortcuts
  char barcode[64];
  if (scannerPollBarcode(barcode, sizeof(barcode))) {
    strncpy(s_lastBarcode, barcode, sizeof(s_lastBarcode) - 1);
    s_lastBarcode[sizeof(s_lastBarcode) - 1] = '\0';
    updateBarcodeUI(s_lastBarcode);

    tone(PIN_BUZZER, 1850, 60);
    delay(75);
    tone(PIN_BUZZER, 2250, 80);
    flashRingTemp(0, 230, 90, 900);

    char msg[36];
    snprintf(msg, sizeof(msg), "Scanned: %.24s", s_lastBarcode);
    drawStatusBanner(msg, UI_GREEN);
    Serial.printf("[SCANNER] Valid Barcode Decoded: %s\n", s_lastBarcode);
  }

  char cmd = scannerPollTestCommand();
  if (cmd == '1') {
    s_lockActive = true;
    s_lockExpireMs = now + 3000;
    digitalWrite(PIN_SOLENOID_LOCK, HIGH);
    tone(PIN_BUZZER, 1568, 100);
    syncBaseRingColor();
    drawBottomFooter();
    drawStatusBanner("Solenoid Unlocked (3s Test)", UI_GREEN);
    Serial.println("[TEST 1] Door Solenoid UNLOCKED for 3s");
  } else if (cmd == '2' || cmd == 'p') {
    triggerPoDCameraTest();
  } else if (cmd == '3') {
    s_shockLatched = true;
    digitalWrite(PIN_TAMPER_SIREN, HIGH);
    tone(PIN_BUZZER, 2400, 500);
    syncBaseRingColor();
    drawBottomFooter();
    drawStatusBanner("TAMPER SIREN TEST ('0' to stop)", UI_RED);
    Serial.println("[TEST 3] Tamper Siren ON — press '0' or Keypad 'D' to disarm");
  } else if (cmd == 'w') {
    runSettledWeightReport("Serial 'w'");
  } else if (cmd == '0') {
    disarmAndReset();
  }

  // 6. Periodic Live Sensor Polling (every 150 ms)
  static uint32_t lastPollMs = 0;
  if (now - lastPollMs >= 150) {
    lastPollMs = now;

    // A) Live HX711 Scale + automatic 700 ms vibration-settling 15-sample report
    float liveG = scaleReadLiveGrams();
    int roundedG = static_cast<int>(roundf(liveG));
    if (abs(roundedG - s_dispGrams) >= 2) {
      updateWeightAndFillUI(roundedG, s_dispFillPct);
      s_weightPendingSettle = true;
      s_weightChangeMs = now;
    }
    if (s_weightPendingSettle && (now - s_weightChangeMs >= 700)) {
      s_weightPendingSettle = false;
      if (fabsf(liveG - s_lastSettledGrams) >= 3.0f) {
        runSettledWeightReport("Auto-Settled 700ms");
      }
    }

    // B) Bay Fill % (HC-SR04 distance slider in Sim / VL53L0X on real hardware)
    float distCm = 0.0f;
    uint8_t fillPct = sensorsReadBayFillPercent(&distCm);
    if (abs((int)fillPct - s_dispFillPct) >= 2) {
      int prevFill = s_dispFillPct;
      updateWeightAndFillUI(s_dispGrams, fillPct);
      if (prevFill >= 0) {
        Serial.printf("[FILL] Clearance %.1f cm -> Fill: %u%%\n", distCm, fillPct);
      }
    }

    // C) MPU6050 Shock / Prying Detection (> 2.20 g)
    ImuStatus imu = sensorsReadImu(2.20f);
    updateImuUI(imu.accel_g, imu.shock_detected || s_shockLatched);
    if (imu.shock_detected && !s_shockLatched) {
      s_shockLatched = true;
      digitalWrite(PIN_TAMPER_SIREN, HIGH);
      tone(PIN_BUZZER, 2500, 700);
      syncBaseRingColor();
      drawBottomFooter();
      drawStatusBanner("SHOCK_DETECTED! Siren ON", UI_RED);
      Serial.printf("[TAMPER] SHOCK_DETECTED! Accel = %.2f g (> 2.20 g) — press 'D' or '0' to disarm\n",
                    imu.accel_g);
    }
  }

  delay(15);
}
