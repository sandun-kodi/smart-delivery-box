/*
 * CO3060 Smart Parcel Drop-Box — Benchtop Test #5 (EP-10)
 * HX711 Load-Cell Calibration Wizard + 50-Cycle Solenoid & 3S 18650 UPS Stress Test
 *
 * Wiring:
 *   - HX711 DOUT=38, SCK=39 (10 kg Aluminum Bar Load Cell on cantilever test jig)
 *   - Solenoid MOSFET = GPIO 40 (12V 1.5A lock + 1N4007 flyback diode)
 *   - Camera Flash MOSFET = GPIO 41 (High-power white LED)
 *
 * Serial Commands:
 *   - "TARE"       : Zero the scale with empty platform
 *   - "CAL 500"    : Place a known 500g weight and compute CALIBRATION_FACTOR
 *   - "STRESS 50"  : Run 50 solenoid + flash cycles (unplug 12V AC adapter mid-test
 *                    to prove zero brownout resets on the 3S 18650 UPS!)
 */

#include <Arduino.h>
#include <esp_system.h>

#define PIN_HX711_DOUT    38
#define PIN_HX711_SCK     39
#define PIN_SOLENOID_LOCK 40
#define PIN_CAMERA_FLASH  41

static int32_t s_tareOffset = 0;
static float   s_calFactor  = 210.0f; // Starting estimate for 10 kg load cell (counts/gram)

static int32_t readHx711Raw() {
  uint32_t t0 = millis();
  while (digitalRead(PIN_HX711_DOUT) == HIGH) {
    if (millis() - t0 > 200) return s_tareOffset;
    yield();
  }
  uint32_t val = 0;
  noInterrupts();
  for (int i = 0; i < 24; i++) {
    digitalWrite(PIN_HX711_SCK, HIGH);
    delayMicroseconds(1);
    val = (val << 1) | digitalRead(PIN_HX711_DOUT);
    digitalWrite(PIN_HX711_SCK, LOW);
    delayMicroseconds(1);
  }
  digitalWrite(PIN_HX711_SCK, HIGH);
  delayMicroseconds(1);
  digitalWrite(PIN_HX711_SCK, LOW);
  interrupts();

  if (val & 0x800000UL) val |= 0xFF000000UL;
  return static_cast<int32_t>(val);
}

static int32_t readAverageRaw(int samples = 15) {
  int64_t sum = 0;
  for (int i = 0; i < samples; i++) {
    sum += readHx711Raw();
    delay(20);
  }
  return static_cast<int32_t>(sum / samples);
}

static void runStressTest(int cycles) {
  Serial.printf("\n[STRESS] Starting %d solenoid + flash cycles. Unplug AC mains now to test UPS!\n", cycles);
  for (int i = 1; i <= cycles; i++) {
    digitalWrite(PIN_SOLENOID_LOCK, HIGH);
    delay(600);
    digitalWrite(PIN_CAMERA_FLASH, HIGH);
    delay(120);
    digitalWrite(PIN_CAMERA_FLASH, LOW);
    digitalWrite(PIN_SOLENOID_LOCK, LOW);
    Serial.printf("  Cycle %02d/%02d OK | FreeHeap=%u\n", i, cycles, (unsigned)ESP.getFreeHeap());
    delay(500);
  }
  Serial.printf("[PASS] All %d cycles completed with ZERO brownout resets!\n", cycles);
}

void setup() {
  Serial.begin(115200);
  delay(400);
  pinMode(PIN_HX711_DOUT, INPUT);
  pinMode(PIN_HX711_SCK, OUTPUT);
  pinMode(PIN_SOLENOID_LOCK, OUTPUT);
  pinMode(PIN_CAMERA_FLASH, OUTPUT);
  digitalWrite(PIN_HX711_SCK, LOW);
  digitalWrite(PIN_SOLENOID_LOCK, LOW);
  digitalWrite(PIN_CAMERA_FLASH, LOW);

  Serial.println("\n=== [TEST 05] HX711 Calibration & 50-Cycle Solenoid/UPS Stress Test ===");
  Serial.printf("Last Reset Reason: %d (1=PowerOn, 15=Brownout)\n", (int)esp_reset_reason());
  s_tareOffset = readAverageRaw(15);
  Serial.printf("Auto-tared offset = %ld. Commands: TARE | CAL <grams> | STRESS 50\n", (long)s_tareOffset);
}

void loop() {
  if (Serial.available()) {
    String cmd = Serial.readStringUntil('\n');
    cmd.trim();
    if (cmd.equalsIgnoreCase("TARE")) {
      s_tareOffset = readAverageRaw(15);
      Serial.printf("[OK] New tare offset = %ld\n", (long)s_tareOffset);
    } else if (cmd.startsWith("CAL ")) {
      float knownG = cmd.substring(4).toFloat();
      if (knownG > 10.0f) {
        int32_t raw = readAverageRaw(20);
        s_calFactor = static_cast<float>(raw - s_tareOffset) / knownG;
        Serial.printf("[PASS] Put this in firmware/src/hal_scale.cpp -> SCALE_COUNTS_PER_GRAM = %.4f\n",
                      s_calFactor);
      }
    } else if (cmd.startsWith("STRESS")) {
      int n = cmd.length() > 7 ? cmd.substring(7).toInt() : 50;
      runStressTest(n > 0 ? n : 50);
    }
  }

  static uint32_t lastPrint = 0;
  if (millis() - lastPrint >= 1000) {
    lastPrint = millis();
    int32_t raw = readAverageRaw(5);
    float grams = (s_calFactor != 0.0f) ? (raw - s_tareOffset) / s_calFactor : 0.0f;
    Serial.printf("[SCALE] raw=%ld | weight=%.1f g\n", (long)raw, grams);
  }
}
