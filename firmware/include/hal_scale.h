#pragma once
#include <Arduino.h>

// Result of a 15-sample metrological weight check (trimmed mean + stability gate)
struct ScaleMeasurement {
  float weight_g;       // Trimmed mean of middle 9 samples (in grams)
  float spread_g;       // Spread across middle 9 samples (max - min in grams)
  bool  stable;         // True when spread_g <= 5.0 g
  bool  sensor_ok;      // False if HX711 timed out / disconnected
};

void  scaleInit();
void  scaleTare();
float scaleReadLiveGrams();
ScaleMeasurement scaleMeasureSettled(uint8_t totalSamples = 15);
float scaleComputeDelta(float baselineGrams, float afterGrams);
