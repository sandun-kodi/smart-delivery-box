#include "hal_camera.h"
#include "pins.h"
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <string.h>

static SemaphoreHandle_t s_camMutex = nullptr;

#if WOKWI_SIM
static uint8_t s_stubJpeg[4096];
static bool    s_stubInitialized = false;
#else
#include <esp_camera.h>
#include <esp_heap_caps.h>

static bool     s_camReady       = false;
static uint8_t* s_cachedJpegBuf  = nullptr;
static size_t   s_cachedJpegSize = 0;
static size_t   s_cachedCapacity = 0;
#endif

bool cameraLockCachedJpeg(uint32_t timeoutMs) {
  if (!s_camMutex) return true;
  return xSemaphoreTake(s_camMutex, pdMS_TO_TICKS(timeoutMs)) == pdTRUE;
}

void cameraUnlockCachedJpeg() {
  if (s_camMutex) {
    xSemaphoreGive(s_camMutex);
  }
}

void cameraInit() {
  if (!s_camMutex) {
    s_camMutex = xSemaphoreCreateMutex();
  }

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
#else
  camera_config_t config;
  memset(&config, 0, sizeof(config));
  config.ledc_channel  = LEDC_CHANNEL_0;
  config.ledc_timer    = LEDC_TIMER_0;
  config.pin_d0        = PIN_CAM_Y2;
  config.pin_d1        = PIN_CAM_Y3;
  config.pin_d2        = PIN_CAM_Y4;
  config.pin_d3        = PIN_CAM_Y5;
  config.pin_d4        = PIN_CAM_Y6;
  config.pin_d5        = PIN_CAM_Y7;
  config.pin_d6        = PIN_CAM_Y8;
  config.pin_d7        = PIN_CAM_Y9;
  config.pin_xclk      = PIN_CAM_XCLK;
  config.pin_pclk      = PIN_CAM_PCLK;
  config.pin_vsync     = PIN_CAM_VSYNC;
  config.pin_href      = PIN_CAM_HREF;
  // Reuse already-initialized I2C_NUM_0 (GPIO 1/2 from sensorsInit) to avoid driver conflict!
  config.pin_sccb_sda  = -1;
  config.pin_sccb_scl  = -1;
  config.sccb_i2c_port = 0;
  config.pin_pwdn      = PIN_CAM_PWDN;
  config.pin_reset     = PIN_CAM_RESET;
  config.xclk_freq_hz  = 20000000;
  config.pixel_format  = PIXFORMAT_JPEG;
  config.grab_mode     = CAMERA_GRAB_LATEST;

  if (psramFound()) {
    config.frame_size   = FRAMESIZE_SVGA; // 800x600 crisp PoD JPEG in 8MB Octal PSRAM
    config.jpeg_quality = 12;
    config.fb_count     = 2;
    config.fb_location  = CAMERA_FB_IN_PSRAM;
  } else {
    config.frame_size   = FRAMESIZE_VGA;
    config.jpeg_quality = 16;
    config.fb_count     = 1;
    config.fb_location  = CAMERA_FB_IN_DRAM;
  }

  esp_err_t err = esp_camera_init(&config);
  s_camReady = (err == ESP_OK);
  if (s_camReady) {
    Serial.printf("[CAM] OV2640 DVP initialized on shared I2C0 (PSRAM=%s)\n", psramFound() ? "YES" : "NO");
  } else {
    Serial.printf("[CAM] OV2640 init failed (err=0x%x)\n", (unsigned)err);
  }
#endif
}

const uint8_t* cameraCapturePoDJpeg(size_t* outJpegSize) {
  // Fire internal white LED flash during exposure
  digitalWrite(PIN_CAMERA_FLASH, HIGH);
  delay(80);

#if !WOKWI_SIM
  if (s_camReady) {
    // Discard 1 stale pre-flash frame from the 2-buffer queue so the fresh frame is well-lit
    camera_fb_t* stale = esp_camera_fb_get();
    if (stale) esp_camera_fb_return(stale);

    camera_fb_t* fb = esp_camera_fb_get();
    digitalWrite(PIN_CAMERA_FLASH, LOW);

    if (fb) {
      if (fb->buf && fb->len > 0 && cameraLockCachedJpeg(3000)) {
        if (fb->len > s_cachedCapacity) {
          if (s_cachedJpegBuf) {
            free(s_cachedJpegBuf);
            s_cachedJpegBuf  = nullptr;
            s_cachedCapacity = 0;
          }
          s_cachedJpegBuf = static_cast<uint8_t*>(
            psramFound() ? ps_malloc(fb->len) : malloc(fb->len)
          );
          s_cachedCapacity = s_cachedJpegBuf ? fb->len : 0;
        }
        if (s_cachedJpegBuf && fb->len <= s_cachedCapacity) {
          memcpy(s_cachedJpegBuf, fb->buf, fb->len);
          s_cachedJpegSize = fb->len;
        } else {
          s_cachedJpegSize = 0;
        }
        cameraUnlockCachedJpeg();
      }
      esp_camera_fb_return(fb);
    }
    return cameraGetCachedPoDJpeg(outJpegSize);
  }
#endif

  digitalWrite(PIN_CAMERA_FLASH, LOW);
  return cameraGetCachedPoDJpeg(outJpegSize);
}

const uint8_t* cameraGetCachedPoDJpeg(size_t* outJpegSize) {
#if WOKWI_SIM
  if (outJpegSize) {
    *outJpegSize = sizeof(s_stubJpeg);
  }
  return s_stubJpeg;
#else
  if (outJpegSize) {
    *outJpegSize = s_cachedJpegSize;
  }
  return s_cachedJpegBuf;
#endif
}
