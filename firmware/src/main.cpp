// ============================================================================
// Smart Parcel Drop-Box (CO3060 / 3YP) — EP-07 Dual-Core FreeRTOS & Cloud Sync
// ============================================================================
// Asymmetric Dual-Core Partitioning on Single ESP32-S3:
//   - Core 1 (Priority 3): Deterministic 10-state FSM, HX711 scale, 4x4 PIN
//                          keypad, TFT QR screen, solenoid & tamper alarms.
//   - Core 0 (Priority 1): Wokwi-GUEST Wi-Fi, MQTT pub/sub, presigned PoD JPEG
//                          upload, and LittleFS offline store-and-forward flush.
// ============================================================================

#include <Arduino.h>
#include <SPI.h>
#include "display_hal.h"
#include <Adafruit_NeoPixel.h>

#include "pins.h"
#include "hal_scale.h"
#include "hal_keypad.h"
#include "hal_scanner.h"
#include "hal_sensors.h"
#include "hal_camera.h"
#include "storage_manager.h"
#include "security_auth.h"
#include "fsm_controller.h"
#include "net_manager.h"

#if WOKWI_SIM
BoxDisplay        tft(&SPI, PIN_TFT_DC, PIN_TFT_CS, PIN_TFT_RST);
#else
BoxDisplay        tft(&SPI, PIN_TFT_CS, PIN_TFT_DC, PIN_TFT_RST);
#endif
Adafruit_NeoPixel rgbRing(RGB_RING_PIXELS, PIN_RGB_RING, NEO_GRB + NEO_KHZ800);

// Core 1 Task: Real-time FSM, Metrology & User Interface
static void TaskCore1_FSM(void* pvParameters) {
  (void)pvParameters;
  Serial.printf("[RTOS] TaskCore1_FSM started on Core %d\n", xPortGetCoreID());
  for (;;) {
    fsmTick();
    vTaskDelay(pdMS_TO_TICKS(15));
  }
}

// Core 0 Task: Wi-Fi, MQTT Pub/Sub, Presigned PoD Upload & Offline Queue Flush
static void TaskCore0_Net(void* pvParameters) {
  (void)pvParameters;
  Serial.printf("[RTOS] TaskCore0_Net started on Core %d\n", xPortGetCoreID());
  netInit();
  for (;;) {
    netLoopCore0();
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}

void setup() {
  Serial.begin(115200);
  delay(150);

  Serial.println("================================================================");
  Serial.println(" SMART PARCEL DROP-BOX #14 — EP-07 DUAL-CORE & CLOUD SYNC");
  Serial.println("================================================================");

  pinMode(PIN_HATCH_REED, INPUT_PULLUP);
  pinMode(PIN_SOLENOID_LOCK, OUTPUT);
  pinMode(PIN_TAMPER_SIREN, OUTPUT);
  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_SOLENOID_LOCK, LOW);
  digitalWrite(PIN_TAMPER_SIREN, LOW);

  // 1. Mutex-Protected Storage & Security
  storageInit();
  authInit();
  storagePrintOrdersToSerial();

  // 2. Sensor & Input HALs
  sensorsInit();
  scaleInit();
  keypadInit();
#if WOKWI_SIM
  scannerInit(115200);
#else
  scannerInit(9600); // GM65 optical scanner factory default UART1 baud rate
#endif
  cameraInit();

  // 3. UX Peripherals (RGB Ring + 240x320 Hardware SPI Display)
  rgbRing.begin();
  rgbRing.setBrightness(200);

  SPI.begin(PIN_TFT_SCK, -1, PIN_TFT_MOSI, PIN_TFT_CS);
#if WOKWI_SIM
  tft.begin();
#else
  tft.init(240, 320);
#endif
  tft.setRotation(0);

  tone(PIN_BUZZER, 1047, 75); delay(90);
  tone(PIN_BUZZER, 1319, 75); delay(90);
  tone(PIN_BUZZER, 1568, 120); delay(130);
  noTone(PIN_BUZZER);

  // 4. Initialize cross-core queues & FSM BEFORE launching dual-core FreeRTOS tasks
  netInitQueues();
  fsmInit(&tft, &rgbRing);

  xTaskCreatePinnedToCore(TaskCore1_FSM, "TaskCore1_FSM", 8192, nullptr, 3, nullptr, 1);
  xTaskCreatePinnedToCore(TaskCore0_Net, "TaskCore0_Net", 8192, nullptr, 1, nullptr, 0);

#if WOKWI_SIM
  Serial.println("EP-07 Commands: Type 'WIFI OFF' to simulate outage, 'WIFI ON' to restore & flush!");
#else
  Serial.println("[READY] Production ESP32-S3-CAM Hardware Booted.");
#endif
}

void loop() {
  // Work is handled cleanly by TaskCore1_FSM (Core 1) and TaskCore0_Net (Core 0)
  vTaskDelay(pdMS_TO_TICKS(1000));
}
