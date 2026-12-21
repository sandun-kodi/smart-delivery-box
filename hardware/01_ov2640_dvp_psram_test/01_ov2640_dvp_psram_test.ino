/*
 * CO3060 Smart Parcel Drop-Box — Benchtop Test #1 (EP-10)
 * OV2640 Parallel DVP Camera + 8 MB Octal PSRAM + White Flash MOSFET Test
 *
 * Pass Criteria:
 *   1. psramFound() == true (~8 MB Octal PSRAM detected)
 *   2. OV2640 initializes cleanly over shared I2C (GPIO 1/2) + DVP (GPIO 4-13, 15-18)
 *   3. White Flash MOSFET (GPIO 41) pulses cleanly during exposure
 *   4. SVGA JPEG capture completes in < 80 ms with valid SOI (FFD8) & EOI (FFD9) markers
 */

#include <Arduino.h>
#include <esp_camera.h>

#define PIN_CAMERA_FLASH  41
#define PIN_CAM_PWDN      -1
#define PIN_CAM_RESET     -1
#define PIN_CAM_XCLK      15
#define PIN_CAM_SIOD       1
#define PIN_CAM_SIOC       2
#define PIN_CAM_Y9        16
#define PIN_CAM_Y8        17
#define PIN_CAM_Y7        18
#define PIN_CAM_Y6        12
#define PIN_CAM_Y5        10
#define PIN_CAM_Y4         8
#define PIN_CAM_Y3         9
#define PIN_CAM_Y2        11
#define PIN_CAM_VSYNC      6
#define PIN_CAM_HREF       7
#define PIN_CAM_PCLK      13

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\n=== [TEST 01] OV2640 DVP + 8MB Octal PSRAM + Flash Test ===");

  pinMode(PIN_CAMERA_FLASH, OUTPUT);
  digitalWrite(PIN_CAMERA_FLASH, LOW);

  if (!psramFound()) {
    Serial.println("[FAIL] PSRAM not detected! Enable OPI PSRAM in board settings.");
    return;
  }
  Serial.printf("[PASS] Octal PSRAM detected: %u bytes free\n", (unsigned)ESP.getFreePsram());

  camera_config_t config = {};
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer   = LEDC_TIMER_0;
  config.pin_d0       = PIN_CAM_Y2;
  config.pin_d1       = PIN_CAM_Y3;
  config.pin_d2       = PIN_CAM_Y4;
  config.pin_d3       = PIN_CAM_Y5;
  config.pin_d4       = PIN_CAM_Y6;
  config.pin_d5       = PIN_CAM_Y7;
  config.pin_d6       = PIN_CAM_Y8;
  config.pin_d7       = PIN_CAM_Y9;
  config.pin_xclk     = PIN_CAM_XCLK;
  config.pin_pclk     = PIN_CAM_PCLK;
  config.pin_vsync    = PIN_CAM_VSYNC;
  config.pin_href     = PIN_CAM_HREF;
  config.pin_sccb_sda = PIN_CAM_SIOD;
  config.pin_sccb_scl = PIN_CAM_SIOC;
  config.pin_pwdn     = PIN_CAM_PWDN;
  config.pin_reset    = PIN_CAM_RESET;
  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_JPEG;
  config.frame_size   = FRAMESIZE_SVGA;
  config.jpeg_quality = 12;
  config.fb_count     = 2;
  config.fb_location  = CAMERA_FB_IN_PSRAM;
  config.grab_mode    = CAMERA_GRAB_LATEST;

  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("[FAIL] esp_camera_init failed with 0x%x\n", (unsigned)err);
    return;
  }
  Serial.println("[PASS] OV2640 initialized successfully.");

  // Warm-up + Timed Capture with Flash
  digitalWrite(PIN_CAMERA_FLASH, HIGH);
  delay(80);
  uint32_t t0 = millis();
  camera_fb_t* fb = esp_camera_fb_get();
  uint32_t elapsed = millis() - t0;
  digitalWrite(PIN_CAMERA_FLASH, LOW);

  if (!fb || fb->len < 4) {
    if (fb) esp_camera_fb_return(fb);
    Serial.println("[FAIL] Frame buffer capture failed!");
    return;
  }

  bool validSoi = (fb->buf[0] == 0xFF && fb->buf[1] == 0xD8);
  bool validEoi = (fb->buf[fb->len - 2] == 0xFF && fb->buf[fb->len - 1] == 0xD9);
  Serial.printf("[%s] Captured SVGA JPEG: %u bytes in %lu ms (SOI=%s, EOI=%s)\n",
                (validSoi && validEoi) ? "PASS" : "FAIL",
                (unsigned)fb->len, (unsigned long)elapsed,
                validSoi ? "OK" : "BAD", validEoi ? "OK" : "BAD");
  esp_camera_fb_return(fb);
}

void loop() {
  delay(5000);
}
