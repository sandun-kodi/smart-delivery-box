#pragma once
#include <Arduino.h>

// Internal Proof-of-Delivery (PoD) Camera HAL
// - Wokwi Sim: Pulses white flash LED for 80 ms and returns a valid 4 KB JPEG stub in RAM
// - Real Box (EP-10): Wakes OV2640 (PWDN=LOW), pulses flash, captures DVP GDMA JPEG
void           cameraInit();
const uint8_t* cameraCapturePoDJpeg(size_t* outJpegSize);
