#include "hal_scale.h"
#include "pins.h"

// Wokwi's 5kg HX711 outputs 0..2100 raw counts for 0..5000 g -> 0.42 counts/g.
// On real hardware (EP-10), replace with your calibrated 10 kg bar factor from Test #5 (~210.0f).
#if WOKWI_SIM
  static const float SCALE_COUNTS_PER_GRAM = 0.42f;
#else
  static const float SCALE_COUNTS_PER_GRAM = 210.0f;
#endif

static long  s_tareOffsetCounts = 0;
static float s_lastLiveGrams    = 0.0f;

// Low-level 24-bit signed two's-complement read from HX711 (Channel A, Gain 128)
static bool hx711ReadRaw(long* outRaw, uint32_t timeoutMs = 150) {
  uint32_t start = millis();
  while (digitalRead(PIN_HX711_DOUT) == HIGH) {
    if (millis() - start > timeoutMs) {
      return false;
    }
    delayMicroseconds(100);
  }

  uint32_t value = 0;
  noInterrupts();
  for (uint8_t i = 0; i < 24; i++) {
    digitalWrite(PIN_HX711_SCK, HIGH);
    delayMicroseconds(1);
    value = (value << 1) | (digitalRead(PIN_HX711_DOUT) & 0x01);
    digitalWrite(PIN_HX711_SCK, LOW);
    delayMicroseconds(1);
  }
  // 25th pulse selects Channel A with Gain 128 for the next conversion
  digitalWrite(PIN_HX711_SCK, HIGH);
  delayMicroseconds(1);
  digitalWrite(PIN_HX711_SCK, LOW);
  interrupts();

  // Sign-extend 24-bit two's complement to 32-bit signed long
  if (value & 0x800000UL) {
    value |= 0xFF000000UL;
  }
  *outRaw = static_cast<long>(value);
  return true;
}

void scaleInit() {
  pinMode(PIN_HX711_SCK, OUTPUT);
  pinMode(PIN_HX711_DOUT, INPUT);
  digitalWrite(PIN_HX711_SCK, LOW);

#if WOKWI_SIM
  // Take an initial reading; in Wokwi keep tare=0 at boot if user already set the slider
  long raw = 0;
  if (hx711ReadRaw(&raw, 200)) {
    s_lastLiveGrams = (raw - s_tareOffsetCounts) / SCALE_COUNTS_PER_GRAM;
  }
#else
  // On physical hardware, auto-tare the empty bay platform at boot
  scaleTare();
#endif
}

void scaleTare() {
  long sum = 0;
  uint8_t ok = 0;
  for (uint8_t i = 0; i < 5; i++) {
    long raw = 0;
    if (hx711ReadRaw(&raw, 150)) {
      sum += raw;
      ok++;
    }
  }
  if (ok > 0) {
    s_tareOffsetCounts = sum / ok;
    s_lastLiveGrams = 0.0f;
  }
}

float scaleReadLiveGrams() {
  if (digitalRead(PIN_HX711_DOUT) == LOW) {
    long raw = 0;
    if (hx711ReadRaw(&raw, 20)) {
      s_lastLiveGrams = (raw - s_tareOffsetCounts) / SCALE_COUNTS_PER_GRAM;
    }
  }
  return s_lastLiveGrams;
}

ScaleMeasurement scaleMeasureSettled(uint8_t totalSamples) {
  ScaleMeasurement res = {0.0f, 999.0f, false, false};
  if (totalSamples < 9) totalSamples = 9;
  if (totalSamples > 25) totalSamples = 25;

  float samples[25];
  uint8_t got = 0;
  for (uint8_t i = 0; i < totalSamples; i++) {
    long raw = 0;
    if (!hx711ReadRaw(&raw, 200)) {
      return res;
    }
    samples[got++] = (raw - s_tareOffsetCounts) / SCALE_COUNTS_PER_GRAM;
  }

  // Insertion-sort samples so we can drop the lowest 3 and highest 3 outliers
  for (uint8_t i = 1; i < got; i++) {
    float key = samples[i];
    int j = i - 1;
    while (j >= 0 && samples[j] > key) {
      samples[j + 1] = samples[j];
      j--;
    }
    samples[j + 1] = key;
  }

  uint8_t trim = (got >= 15) ? 3 : 2;
  uint8_t startIdx = trim;
  uint8_t endIdx   = got - trim; // exclusive

  float sum = 0.0f;
  for (uint8_t i = startIdx; i < endIdx; i++) {
    sum += samples[i];
  }
  res.weight_g  = sum / static_cast<float>(endIdx - startIdx);
  res.spread_g  = samples[endIdx - 1] - samples[startIdx];
  res.stable    = (res.spread_g <= 5.0f);
  res.sensor_ok = true;
  s_lastLiveGrams = res.weight_g;
  return res;
}

float scaleComputeDelta(float baselineGrams, float afterGrams) {
  return afterGrams - baselineGrams;
}
