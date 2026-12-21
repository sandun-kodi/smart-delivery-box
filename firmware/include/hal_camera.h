#pragma once
#include <Arduino.h>

// Internal Proof-of-Delivery (PoD) Camera HAL
// - Wokwi Sim: Pulses white flash LED for 80 ms and returns a valid 4 KB JPEG stub in RAM
// - Real Box (EP-10): Uses OV2640 DVP + Octal PSRAM with mutex-guarded cache for Core 0 upload
void           cameraInit();
const uint8_t* cameraCapturePoDJpeg(size_t* outJpegSize);
const uint8_t* cameraGetCachedPoDJpeg(size_t* outJpegSize); // Non-flashing read-only getter for Core 0 upload
bool           cameraLockCachedJpeg(uint32_t timeoutMs = 5000);
void           cameraUnlockCachedJpeg();
