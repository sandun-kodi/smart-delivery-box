// ============================================================================
// Smart Parcel Drop-Box (CO3060 / 3YP) — EP-01 Base Circuit & UI Bring-Up
// ============================================================================
// What this program does right now (EP-01):
// 1. Turns on the front color screen and draws the Drop-Box #14 interface.
// 2. Lights up the 16-LED RGB ring (Blue = Ready, Amber = Door Open,
//    Green = Door Unlocked, Red = Tamper Alarm).
// 3. Plays friendly audio chimes on the buzzer.
// 4. Watches the Parcel Door Switch live so the screen updates immediately
//    whenever you slide the virtual door open or closed.
// 5. Lets you type '1', '2', '3', or '0' in the Serial Monitor to test the
//    Door Lock LED, Inside Camera Flash LED, and Tamper Siren LED!
// ============================================================================

#include <Arduino.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>
#include <Adafruit_NeoPixel.h>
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

// Front 240x320 Color Display (using ESP32-S3 Hardware SPI)
Adafruit_ILI9341 tft = Adafruit_ILI9341(&SPI, PIN_TFT_DC, PIN_TFT_CS, PIN_TFT_RST);

// 16-LED RGB Status Ring on the front panel
Adafruit_NeoPixel rgbRing(RGB_RING_PIXELS, PIN_RGB_RING, NEO_GRB + NEO_KHZ800);

// Easy-to-read color palette for the 240x320 TFT screen (RGB565 format)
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

// Track live door & demo states so we only redraw the screen when something changes
bool lastHatchClosed = true;
bool lockActive      = false;
bool flashActive     = false;
bool sirenActive     = false;
unsigned long actionTimerMs = 0;
uint8_t activeDemoMode = 0; // 0=Normal, 1=Unlock Test, 2=Flash Test, 3=Alarm Test

// ----------------------------------------------------------------------------
// Helper 1: Set all 16 LEDs on the front RGB Status Ring to one solid color
// ----------------------------------------------------------------------------
void setRingColor(uint8_t r, uint8_t g, uint8_t b) {
  for (int i = 0; i < RGB_RING_PIXELS; i++) {
    rgbRing.setPixelColor(i, rgbRing.Color(r, g, b));
  }
  rgbRing.show();
}

// ----------------------------------------------------------------------------
// Helper 2: Play short, friendly audio tones on the buzzer
// ----------------------------------------------------------------------------
void playStartupChime() {
  tone(PIN_BUZZER, 1047, 90);  // C6
  delay(110);
  tone(PIN_BUZZER, 1319, 90);  // E6
  delay(110);
  tone(PIN_BUZZER, 1568, 150); // G6
  delay(160);
  noTone(PIN_BUZZER);
}

void playClickBeep(int freqHz, int durationMs) {
  tone(PIN_BUZZER, freqHz, durationMs);
}

// ----------------------------------------------------------------------------
// Helper 3: Draw the top header bar and live Door Open/Closed badge
// ----------------------------------------------------------------------------
void drawHeader(bool hatchClosed) {
  tft.fillRect(0, 0, 240, 48, UI_NAVY);
  tft.setTextColor(UI_WHITE);
  tft.setTextSize(1);
  tft.setCursor(10, 8);
  tft.print("CO3060 SMART PARCEL BOX #14");

  // Door status pill badge
  uint16_t pillColor = hatchClosed ? UI_GREEN : UI_AMBER;
  tft.fillRoundRect(10, 23, 220, 19, 4, pillColor);
  tft.setTextColor(UI_WHITE);
  tft.setCursor(45, 28);
  if (hatchClosed) {
    tft.print("PARCEL HATCH: CLOSED");
  } else {
    tft.print("PARCEL HATCH: OPEN");
  }
}

// ----------------------------------------------------------------------------
// Helper 4: Draw the main center status card (what a courier/user reads)
// ----------------------------------------------------------------------------
void drawCenterCard(uint16_t bannerColor, const char* badgeText,
                    const char* mainTitle, const char* subLine1, const char* subLine2) {
  // Card background
  tft.fillRoundRect(10, 58, 220, 184, 8, UI_WHITE);
  tft.drawRoundRect(10, 58, 220, 184, 8, bannerColor);

  // Colored top strip inside card
  tft.fillRoundRect(10, 58, 220, 32, 8, bannerColor);
  tft.fillRect(10, 78, 220, 12, bannerColor);
  tft.setTextColor(UI_WHITE);
  tft.setTextSize(1);
  tft.setCursor(20, 70);
  tft.print(badgeText);

  // Main headline
  tft.setTextColor(UI_DARK_TEXT);
  tft.setTextSize(2);
  tft.setCursor(20, 108);
  tft.print(mainTitle);

  // Friendly guidance lines
  tft.setTextColor(UI_MUTED);
  tft.setTextSize(1);
  tft.setCursor(20, 152);
  tft.print(subLine1);
  tft.setCursor(20, 168);
  tft.print(subLine2);

  // EP-01 Milestone indicator
  tft.drawFastHLine(22, 200, 196, UI_BG);
  tft.setTextColor(bannerColor);
  tft.setCursor(22, 214);
  tft.print("EP-01 Self-Test: ACTIVE");
}

// ----------------------------------------------------------------------------
// Helper 5: Draw the bottom hardware output monitor bar (LOCK / FLASH / SIREN)
// ----------------------------------------------------------------------------
void drawBottomBar() {
  tft.fillRect(0, 252, 240, 68, UI_SLATE);

  auto drawPill = [&](int x, const char* label, bool on, uint16_t activeColor) {
    uint16_t fill = on ? activeColor : 0x39E7;
    tft.fillRoundRect(x, 260, 68, 24, 4, fill);
    tft.setTextColor(UI_WHITE);
    tft.setTextSize(1);
    tft.setCursor(x + 10, 268);
    tft.print(label);
  };

  drawPill(10,  lockActive  ? "LOCK:OPEN" : "LOCK:SHUT", lockActive,  UI_GREEN);
  drawPill(86,  flashActive ? "FLASH:ON"  : "FLASH:OFF", flashActive, UI_BLUE);
  drawPill(162, sirenActive ? "SIREN:ON"  : "SIREN:OFF", sirenActive, UI_RED);

  tft.setTextColor(0xBDF7);
  tft.setTextSize(1);
  tft.setCursor(12, 296);
  tft.print("Serial keys: [1]Lock [2]Flash [3]Alarm");
}

// ----------------------------------------------------------------------------
// Refresh Screen & RGB Ring to match current state
// ----------------------------------------------------------------------------
void refreshSystemUI(bool hatchClosed) {
  drawHeader(hatchClosed);

  if (activeDemoMode == 3) {
    setRingColor(255, 0, 0); // Solid Red
    drawCenterCard(UI_RED, "SECURITY ALERT (DEMO)", "TAMPER!",
                   "100 dB Siren output is ON.",
                   "Press '0' in Serial to disarm.");
  } else if (activeDemoMode == 1) {
    setRingColor(0, 220, 80); // Solid Green
    drawCenterCard(UI_GREEN, "DOOR UNLOCKED (DEMO)", "OPEN DOOR",
                   "12V Solenoid Lock energized.",
                   "Slide door switch to test!");
  } else if (activeDemoMode == 2) {
    setRingColor(0, 180, 255); // Cyan-White
    drawCenterCard(UI_BLUE, "POD CAMERA FLASH (DEMO)", "SNAP PHOTO",
                   "Inside white flash LED is ON",
                   "for Proof-of-Delivery photo.");
  } else if (!hatchClosed) {
    setRingColor(255, 150, 0); // Warm Amber
    drawCenterCard(UI_AMBER, "WAITING FOR DOOR CLOSURE", "DOOR OPEN",
                   "Place parcel on bottom tray",
                   "and slide door switch shut.");
  } else {
    setRingColor(0, 110, 255); // Calm Ready Blue
    drawCenterCard(UI_BLUE, "SMART PARCEL DROP-BOX #14", "BOX READY",
                   "Scan Daraz Barcode / QR",
                   "or enter 6-digit User PIN.");
  }

  drawBottomBar();
}

// ============================================================================
// ARDUINO SETUP — Runs Once When Power Turns On
// ============================================================================
void setup() {
  Serial.begin(115200);
  delay(150);

  Serial.println("====================================================");
  Serial.println(" SMART PARCEL DROP-BOX #14 — EP-01 STARTUP SELF-TEST");
  Serial.println("====================================================");

  // 1. Set up input and output pins from our pinbook (pins.h)
  pinMode(PIN_HATCH_REED, INPUT_PULLUP);
  pinMode(PIN_SOLENOID_LOCK, OUTPUT);
  pinMode(PIN_CAMERA_FLASH, OUTPUT);
  pinMode(PIN_TAMPER_SIREN, OUTPUT);
  pinMode(PIN_BUZZER, OUTPUT);

  // Make sure lock, flash, and siren start safely turned OFF
  digitalWrite(PIN_SOLENOID_LOCK, LOW);
  digitalWrite(PIN_CAMERA_FLASH, LOW);
  digitalWrite(PIN_TAMPER_SIREN, LOW);

  // 2. Start the 16-LED RGB Status Ring
  rgbRing.begin();
  rgbRing.setBrightness(200);
  setRingColor(0, 110, 255); // Blue = Ready

  // 3. Start the 240x320 Front Color Display over Hardware SPI
  SPI.begin(PIN_TFT_SCK, -1, PIN_TFT_MOSI, PIN_TFT_CS);
  tft.begin();
  tft.setRotation(0); // Portrait orientation (matching our 3D box design!)
  tft.fillScreen(UI_BG);

  // 4. Read initial door switch position (LOW = Closed, HIGH = Open)
  lastHatchClosed = (digitalRead(PIN_HATCH_REED) == LOW);
  refreshSystemUI(lastHatchClosed);

  // 5. Play cheerful startup chime
  playStartupChime();

  Serial.println("[OK] Front Screen, RGB Ring, Buzzer & Outputs Ready!");
  Serial.println("Try sliding the PARCEL DOOR SWITCH in Wokwi, or type:");
  Serial.println("  1 -> Test Unlock Door Solenoid (3 seconds)");
  Serial.println("  2 -> Test Inside Camera White Flash (1.5 seconds)");
  Serial.println("  3 -> Test 100dB Tamper Siren + Red Ring");
  Serial.println("  0 -> Reset all outputs back to READY");
}

// ============================================================================
// ARDUINO LOOP — Runs Continuously
// ============================================================================
void loop() {
  bool hatchClosedNow = (digitalRead(PIN_HATCH_REED) == LOW);

  // 1. Detect if the user slid the Parcel Door Switch open or closed
  if (hatchClosedNow != lastHatchClosed) {
    lastHatchClosed = hatchClosedNow;
    if (hatchClosedNow) {
      Serial.println("[EVENT] Parcel Hatch CLOSED (Reed switch engaged)");
      playClickBeep(1400, 80);
    } else {
      Serial.println("[EVENT] Parcel Hatch OPENED");
      playClickBeep(880, 80);
    }
    refreshSystemUI(lastHatchClosed);
  }

  // 2. Auto-turn off temporary Unlock (3s) or Camera Flash (1.5s) demo tests
  if ((activeDemoMode == 1 || activeDemoMode == 2) && millis() > actionTimerMs) {
    activeDemoMode = 0;
    lockActive = false;
    flashActive = false;
    digitalWrite(PIN_SOLENOID_LOCK, LOW);
    digitalWrite(PIN_CAMERA_FLASH, LOW);
    Serial.println("[AUTO] Demo output turned OFF -> Back to READY");
    refreshSystemUI(lastHatchClosed);
  }

  // 3. Check if user typed a test command (1, 2, 3, or 0) in Serial Monitor
  while (Serial.available() > 0) {
    char cmd = Serial.read();
    if (cmd == '1') {
      activeDemoMode = 1;
      lockActive = true;
      flashActive = false;
      sirenActive = false;
      noTone(PIN_BUZZER);
      digitalWrite(PIN_SOLENOID_LOCK, HIGH);
      digitalWrite(PIN_CAMERA_FLASH, LOW);
      digitalWrite(PIN_TAMPER_SIREN, LOW);
      actionTimerMs = millis() + 3000;
      playClickBeep(1568, 120);
      Serial.println("[TEST 1] Door Solenoid UNLOCKED (Green LED ON for 3s)");
      refreshSystemUI(lastHatchClosed);
    } else if (cmd == '2') {
      activeDemoMode = 2;
      lockActive = false;
      flashActive = true;
      sirenActive = false;
      noTone(PIN_BUZZER);
      digitalWrite(PIN_SOLENOID_LOCK, LOW);
      digitalWrite(PIN_CAMERA_FLASH, HIGH);
      digitalWrite(PIN_TAMPER_SIREN, LOW);
      actionTimerMs = millis() + 1500;
      playClickBeep(2000, 60);
      Serial.println("[TEST 2] Inside Camera Flash ON (White LED ON for 1.5s)");
      refreshSystemUI(lastHatchClosed);
    } else if (cmd == '3') {
      activeDemoMode = 3;
      lockActive = false;
      flashActive = false;
      sirenActive = true;
      digitalWrite(PIN_SOLENOID_LOCK, LOW);
      digitalWrite(PIN_CAMERA_FLASH, LOW);
      digitalWrite(PIN_TAMPER_SIREN, HIGH);
      tone(PIN_BUZZER, 2400, 600);
      Serial.println("[TEST 3] TAMPER ALARM! (Red Siren LED ON — send '0' to stop)");
      refreshSystemUI(lastHatchClosed);
    } else if (cmd == '0') {
      activeDemoMode = 0;
      lockActive = false;
      flashActive = false;
      sirenActive = false;
      noTone(PIN_BUZZER);
      digitalWrite(PIN_SOLENOID_LOCK, LOW);
      digitalWrite(PIN_CAMERA_FLASH, LOW);
      digitalWrite(PIN_TAMPER_SIREN, LOW);
      playClickBeep(1047, 80);
      Serial.println("[RESET] All outputs OFF -> System READY");
      refreshSystemUI(lastHatchClosed);
    }
  }

  delay(25); // Smooth 40 Hz polling without wasting CPU
}
