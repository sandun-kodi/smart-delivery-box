#include "net_manager.h"
#include "hal_camera.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <string.h>

// Network Endpoints (In Wokwi VS Code, "host.wokwi.internal" reaches your PC's localhost!)
#if WOKWI_SIM
  static const char* WIFI_SSID        = "Wokwi-GUEST";
  static const char* WIFI_PASS        = "";
  static const char* MQTT_BROKER_HOST = "host.wokwi.internal";
  static const char* API_BASE_URL     = "http://host.wokwi.internal:8000";
#else
  static const char* WIFI_SSID        = "YOUR_HOME_WIFI_SSID";
  static const char* WIFI_PASS        = "YOUR_HOME_WIFI_PASSWORD";
  static const char* MQTT_BROKER_HOST = "192.168.1.10";
  static const char* API_BASE_URL     = "http://192.168.1.10:8000";
#endif

static const uint16_t MQTT_BROKER_PORT  = 1883;
static const char*    COMPLEX_ID        = "colombo-heights";
static const char*    BOX_ID            = "BOX-14";

static const uint32_t TELEMETRY_INTERVAL_MS = 5000UL;
static const uint32_t QUEUE_FLUSH_INTERVAL_MS = 2000UL;
static const uint32_t RECONNECT_RETRY_MS    = 5000UL;

static WiFiClient   s_wifiClient;
static PubSubClient s_mqtt(s_wifiClient);

static QueueHandle_t s_cmdQueue = nullptr;
static portMUX_TYPE  s_snapMux  = portMUX_INITIALIZER_UNLOCKED;

static TelemetrySnapshot s_snap = {"IDLE", 0.0f, 0, true, 12.4f};
static volatile bool     s_offlineMode    = false;
static volatile bool     s_forceReconnect = false;
static volatile bool     s_wifiUp         = false;
static volatile bool     s_mqttUp         = false;

static uint32_t s_telemetrySeq    = 0;
static uint32_t s_lastTelemetryMs = 0;
static uint32_t s_lastFlushMs     = 0;
static uint32_t s_lastReconnectMs = 0;

static char s_topicCmd[96];
static char s_topicEvents[96];
static char s_topicTelemetry[96];

// ----------------------------------------------------------------------------
// MQTT Downlink Callback (Runs on Core 0 -> Enqueues Command for Core 1!)
// ----------------------------------------------------------------------------
static void onMqttMessage(char* topic, byte* payload, unsigned int length) {
  if (!payload || length == 0 || length > 1024) return;

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, payload, length);
  if (err != DeserializationError::Ok) {
    Serial.printf("[NET/Core0] Invalid JSON on %s\n", topic);
    return;
  }

  const char* actionStr = doc["action"] | "";
  JsonObject p = doc["payload"].as<JsonObject>();

  DownlinkCommand cmd;
  memset(&cmd, 0, sizeof(cmd));

  if (strcmp(actionStr, "SYNC_ORDERS") == 0) {
    JsonObject o = p["order"].as<JsonObject>();
    const char* oid = o["order_id"] | "";
    if (oid[0] == '\0') return;
    cmd.action = DownlinkAction::SYNC_ORDERS;
    strncpy(cmd.order.order_id, oid, sizeof(cmd.order.order_id) - 1);
    strncpy(cmd.order.label,    o["label"] | "Daraz Parcel", sizeof(cmd.order.label) - 1);
    cmd.order.w_min_g        = o["w_min_g"] | 100.0f;
    cmd.order.w_max_g        = o["w_max_g"] | 2000.0f;
    cmd.order.is_cod         = o["is_cod"]  | false;
    cmd.order.cod_amount_lkr = o["cod_amount_lkr"] | 0;
    strncpy(cmd.order.otp_pin,  o["otp_pin"] | "", sizeof(cmd.order.otp_pin) - 1);
    const char* st = o["status"] | "PENDING";
    cmd.order.consumed = (strcmp(st, "CONSUMED") == 0);
  } else if (strcmp(actionStr, "SET_PIN_HASH") == 0) {
    cmd.action = DownlinkAction::SET_PIN_HASH;
    strncpy(cmd.salt_hex, p["salt_hex"] | "", sizeof(cmd.salt_hex) - 1);
    strncpy(cmd.hash_hex, p["hash_hex"] | "", sizeof(cmd.hash_hex) - 1);
  } else if (strcmp(actionStr, "REMOTE_UNLOCK") == 0) {
    cmd.action = DownlinkAction::REMOTE_UNLOCK;
  } else if (strcmp(actionStr, "REMOTE_COD_OVERRIDE") == 0) {
    cmd.action = DownlinkAction::REMOTE_COD_OVERRIDE;
  } else if (strcmp(actionStr, "REMOTE_REOPEN") == 0) {
    cmd.action = DownlinkAction::REMOTE_REOPEN;
  } else if (strcmp(actionStr, "COD_PAID") == 0) {
    cmd.action = DownlinkAction::COD_PAID;
  } else {
    return;
  }

  if (s_cmdQueue && xQueueSend(s_cmdQueue, &cmd, pdMS_TO_TICKS(50)) == pdTRUE) {
    Serial.printf("[NET/Core0] Enqueued downlink cmd '%s' -> Core 1 FSM\n", actionStr);
  }
}

// ----------------------------------------------------------------------------
// Presigned HTTPS/HTTP PoD Photo Upload (Media Plane — Never over MQTT!)
// ----------------------------------------------------------------------------
static bool uploadPodPhotoAndGetKey(const char* orderId, char* outKey, size_t outKeyLen) {
  if (!s_wifiUp || s_offlineMode) return false;

  HTTPClient http;
  char presignUrl[160];
  snprintf(presignUrl, sizeof(presignUrl), "%s/api/media/presign", API_BASE_URL);
  http.setTimeout(3000);
  if (!http.begin(presignUrl)) return false;
  http.addHeader("Content-Type", "application/json");

  JsonDocument req;
  req["box_id"]   = BOX_ID;
  req["order_id"] = (orderId && orderId[0]) ? orderId : "BATCH";
  String body;
  serializeJson(req, body);

  int code = http.POST(body);
  if (code != 200) {
    http.end();
    return false;
  }

  JsonDocument resp;
  DeserializationError err = deserializeJson(resp, http.getString());
  http.end();
  if (err != DeserializationError::Ok) return false;

  const char* photoKey  = resp["photo_key"]  | "";
  const char* uploadUrl = resp["upload_url"] | "";
  if (photoKey[0] == '\0' || uploadUrl[0] == '\0') return false;

  // Lock cached PoD JPEG buffer across cores while streaming to HTTP PUT!
  if (!cameraLockCachedJpeg(3000)) return false;

  size_t jpegLen = 0;
  const uint8_t* jpegData = cameraGetCachedPoDJpeg(&jpegLen);
  if (!jpegData || jpegLen == 0) {
    cameraUnlockCachedJpeg();
    return false;
  }

  HTTPClient up;
  up.setTimeout(4000);
  if (!up.begin(uploadUrl)) {
    cameraUnlockCachedJpeg();
    return false;
  }
  up.addHeader("Content-Type", "image/jpeg");
  int upCode = up.PUT(const_cast<uint8_t*>(jpegData), jpegLen);
  up.end();
  cameraUnlockCachedJpeg();

  if (upCode == 200) {
    strncpy(outKey, photoKey, outKeyLen - 1);
    outKey[outKeyLen - 1] = '\0';
    Serial.printf("[MEDIA/Core0] Uploaded PoD JPEG (%u B) -> key=%s\n",
                  (unsigned)jpegLen, outKey);
    return true;
  }
  return false;
}

// ----------------------------------------------------------------------------
// Flush Oldest Offline Event from LittleFS (/queue.jsonl)
// ----------------------------------------------------------------------------
static void flushOneQueuedEvent() {
  if (!s_wifiUp || s_offlineMode) return;
  if (storageGetQueueCount() == 0) return;

  QueuedEvent evt;
  if (!storagePeekNextEvent(&evt)) return;

  // Upload PoD photo first for delivery/fraud/tamper events
  char photoKey[128] = {0};
  if (strcmp(evt.type, "BATCH_DELIVERY") == 0 ||
      strcmp(evt.type, "WEIGHT_MISMATCH") == 0 ||
      strcmp(evt.type, "TAMPER_ALERT") == 0) {
    uploadPodPhotoAndGetKey(evt.order_ids, photoKey, sizeof(photoKey));
  }

  JsonDocument doc;
  doc["event_uuid"] = evt.event_uuid;
  doc["seq"]        = evt.seq;
  doc["ts"]         = evt.ts_ms;
  doc["type"]       = evt.type;
  doc["order_ids"]  = evt.order_ids;
  doc["delta_w_g"]  = evt.delta_w_g;
  doc["cod_lkr"]    = evt.cod_amount_lkr;
  doc["photo_key"]  = photoKey;
  doc["detail"]     = evt.detail;

  String jsonStr;
  serializeJson(doc, jsonStr);

  bool delivered = false;
  if (s_mqttUp && s_mqtt.connected()) {
    delivered = s_mqtt.publish(s_topicEvents, jsonStr.c_str(), false);
  }

  // HTTP fallback if Mosquitto broker is not running locally
  if (!delivered) {
    HTTPClient http;
    char evUrl[160];
    snprintf(evUrl, sizeof(evUrl), "%s/api/boxes/%s/events", API_BASE_URL, BOX_ID);
    http.setTimeout(2500);
    if (http.begin(evUrl)) {
      http.addHeader("Content-Type", "application/json");
      int code = http.POST(jsonStr);
      http.end();
      delivered = (code == 200);
    }
  }

  if (delivered) {
    storagePopEventByUuid(evt.event_uuid);
    Serial.printf("[SYNC/Core0] Flushed queued event '%s' (seq=%lu, uuid=%s) -> remaining=%u\n",
                  evt.type, (unsigned long)evt.seq, evt.event_uuid, storageGetQueueCount());
  }
}

// ----------------------------------------------------------------------------
// Publish 5-Second Telemetry Snapshot
// ----------------------------------------------------------------------------
static void publishTelemetry() {
  if (!s_wifiUp || s_offlineMode) return;

  TelemetrySnapshot snap;
  portENTER_CRITICAL(&s_snapMux);
  snap = s_snap;
  portEXIT_CRITICAL(&s_snapMux);

  JsonDocument doc;
  doc["seq"]          = ++s_telemetrySeq;
  doc["ts"]           = millis() / 1000UL;
  doc["state"]        = snap.state;
  doc["weight_g"]     = snap.weight_g;
  doc["fill_pct"]     = snap.fill_pct;
  doc["hatch_closed"] = snap.hatch_closed;
  doc["batt_v"]       = snap.batt_v;
  doc["rssi"]         = WiFi.RSSI();

  String jsonStr;
  serializeJson(doc, jsonStr);

  if (s_mqttUp && s_mqtt.connected()) {
    s_mqtt.publish(s_topicTelemetry, jsonStr.c_str(), false);
  }
}

// ----------------------------------------------------------------------------
// Public API
// ----------------------------------------------------------------------------
void netInitQueues() {
  if (!s_cmdQueue) {
    s_cmdQueue = xQueueCreate(8, sizeof(DownlinkCommand));
  }
}

void netInit() {
  netInitQueues();
  snprintf(s_topicCmd,       sizeof(s_topicCmd),       "fleet/%s/box/%s/cmd",       COMPLEX_ID, BOX_ID);
  snprintf(s_topicEvents,    sizeof(s_topicEvents),    "fleet/%s/box/%s/events",    COMPLEX_ID, BOX_ID);
  snprintf(s_topicTelemetry, sizeof(s_topicTelemetry), "fleet/%s/box/%s/telemetry", COMPLEX_ID, BOX_ID);

  s_mqtt.setServer(MQTT_BROKER_HOST, MQTT_BROKER_PORT);
  s_mqtt.setBufferSize(1024);
  s_mqtt.setCallback(onMqttMessage);

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  if (!s_offlineMode) {
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    Serial.printf("[NET/Core0] Connecting Wi-Fi '%s' (MQTT: %s:%u)...\n",
                  WIFI_SSID, MQTT_BROKER_HOST, MQTT_BROKER_PORT);
  }
}

void netLoopCore0() {
  uint32_t now = millis();

  // 1. Handle simulated Wi-Fi outage ("WIFI OFF" / "WIFI ON")
  if (s_offlineMode) {
    if (s_mqtt.connected()) s_mqtt.disconnect();
    if (WiFi.status() == WL_CONNECTED) WiFi.disconnect(false);
    s_wifiUp = false;
    s_mqttUp = false;
    return;
  }

  // 2. Maintain Wi-Fi connection
  bool nowWifi = (WiFi.status() == WL_CONNECTED);
  if (nowWifi != s_wifiUp) {
    s_wifiUp = nowWifi;
    if (s_wifiUp) {
      Serial.printf("[NET/Core0] Wi-Fi CONNECTED (IP=%s, RSSI=%d dBm)\n",
                    WiFi.localIP().toString().c_str(), WiFi.RSSI());
    } else {
      Serial.println("[NET/Core0] Wi-Fi DISCONNECTED — buffering events locally in LittleFS");
      s_mqttUp = false;
    }
  }

  if (!s_wifiUp) {
    if (s_forceReconnect || static_cast<int32_t>(now - s_lastReconnectMs) >= 0) {
      s_forceReconnect  = false;
      s_lastReconnectMs = now + RECONNECT_RETRY_MS;
      WiFi.begin(WIFI_SSID, WIFI_PASS);
    }
    return;
  }

  // 3. Maintain MQTT connection
  if (!s_mqtt.connected()) {
    s_mqttUp = false;
    if (s_forceReconnect || static_cast<int32_t>(now - s_lastReconnectMs) >= 0) {
      s_forceReconnect  = false;
      s_lastReconnectMs = now + RECONNECT_RETRY_MS;
      char clientId[32];
      snprintf(clientId, sizeof(clientId), "smartbox-%s-%04lx",
               BOX_ID, (unsigned long)(millis() & 0xFFFF));
      if (s_mqtt.connect(clientId)) {
        s_mqttUp = true;
        s_mqtt.subscribe(s_topicCmd, 1);
        Serial.printf("[NET/Core0] MQTT CONNECTED & subscribed to %s\n", s_topicCmd);
      }
    }
  } else {
    s_mqtt.loop();
  }

  // 4. Flush LittleFS offline ring buffer chronologically
  if (static_cast<int32_t>(now - s_lastFlushMs) >= 0) {
    s_lastFlushMs = now + QUEUE_FLUSH_INTERVAL_MS;
    flushOneQueuedEvent();
  }

  // 5. Publish 5-second telemetry snapshot
  if (static_cast<int32_t>(now - s_lastTelemetryMs) >= 0) {
    s_lastTelemetryMs = now + TELEMETRY_INTERVAL_MS;
    publishTelemetry();
  }
}

bool netPopDownlinkCommand(DownlinkCommand* outCmd) {
  if (!s_cmdQueue || !outCmd) return false;
  return (xQueueReceive(s_cmdQueue, outCmd, 0) == pdTRUE);
}

void netUpdateTelemetrySnapshot(const TelemetrySnapshot& snap) {
  portENTER_CRITICAL(&s_snapMux);
  s_snap = snap;
  portEXIT_CRITICAL(&s_snapMux);
}

void netSetOfflineMode(bool offline) {
  s_offlineMode = offline;
  if (offline) {
    s_forceReconnect = false;
    Serial.println("[NET] Simulated Wi-Fi OUTAGE enabled (WIFI OFF) — operating 100% offline!");
  } else {
    s_forceReconnect = true; // Consumed safely by Core 0 without racing s_lastReconnectMs
    Serial.println("[NET] Simulated Wi-Fi RESTORED (WIFI ON) — reconnecting & flushing LittleFS...");
  }
}

bool netIsOfflineMode()   { return s_offlineMode; }
bool netIsWifiConnected() { return s_wifiUp && !s_offlineMode; }
bool netIsMqttConnected() { return s_mqttUp && !s_offlineMode; }
