#include "hal_camera.h"
#include "pins.h"
#include <string.h>

#if WOKWI_SIM
static uint8_t s_stubJpeg[4096];
static bool    s_stubInitialized = false;
#endif

void cameraInit() {
  pinMode(PIN_CAMERA_FLASH, OUTPUT);
  digitalWrite(PIN_CAMERA_FLASH, LOW);

#if WOKWI_SIM
  if (!s_stubInitialized) {
    memset(s_stubJpeg, 0x55, sizeof(s_stubJpeg));
    // Standard JFIF JPEG SOI + APP0 header markers and EOI trailer (FFD8 ... FFD9)
    const uint8_t header[] = {
      0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x10, 'J', 'F', 'I', 'F', 0x00,
      0x01, 0x01, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00
    };
    memcpy(s_stubJpeg, header, sizeof(header));
    s_stubJpeg[sizeof(s_stubJpeg) - 2] = 0xFF;
    s_stubJpeg[sizeof(s_stubJpeg) - 1] = 0xD9;
    s_stubInitialized = true;
  }
#endif
}

const uint8_t* cameraCapturePoDJpeg(size_t* outJpegSize) {
  // Fire internal white LED flash during exposure (80 ms)
  digitalWrite(PIN_CAMERA_FLASH, HIGH);
  delay(80);
  digitalWrite(PIN_CAMERA_FLASH, LOW);

#if WOKWI_SIM
  if (outJpegSize) {
    *outJpegSize = sizeof(s_stubJpeg);
  }
  return s_stubJpeg;
#else
  if (outJpegSize) *outJpegSize = 0;
  return nullptr;
#endif
}
