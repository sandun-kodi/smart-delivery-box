#include "storage_manager.h"
#include <LittleFS.h>
#include <ArduinoJson.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <string.h>

static SemaphoreHandle_t s_fsMutex = nullptr;

struct FsLockGuard {
  FsLockGuard() {
    if (s_fsMutex) xSemaphoreTakeRecursive(s_fsMutex, portMAX_DELAY);
  }
  ~FsLockGuard() {
    if (s_fsMutex) xSemaphoreGiveRecursive(s_fsMutex);
  }
};

static const char* ORDERS_FILE = "/orders.json";
static const char* QUEUE_FILE  = "/queue.jsonl";
static const char* META_FILE   = "/meta.json";

static const uint8_t  MAX_CACHED_ORDERS = 16;
static const uint16_t MAX_QUEUE_EVENTS  = 64;

static bool        s_fsReady = false;
static CachedOrder s_orders[MAX_CACHED_ORDERS];
static uint8_t     s_orderCount = 0;
static uint32_t    s_nextSeq    = 1;

// Generate RFC-4122 Version 4 UUID using ESP32-S3 hardware TRNG (esp_random)
static void generateUuidV4(char* out, size_t len) {
  uint32_t r0 = esp_random();
  uint32_t r1 = esp_random();
  uint32_t r2 = esp_random();
  uint32_t r3 = esp_random();

  // Set version 4 and variant 10xx bits
  r1 = (r1 & 0xFFFF0FFFUL) | 0x00004000UL;
  r2 = (r2 & 0x3FFFFFFFUL) | 0x80000000UL;

  snprintf(out, len, "%08lx-%04lx-%04lx-%04lx-%04lx%08lx",
           (unsigned long)r0,
           (unsigned long)((r1 >> 16) & 0xFFFF),
           (unsigned long)(r1 & 0xFFFF),
           (unsigned long)((r2 >> 16) & 0xFFFF),
           (unsigned long)(r2 & 0xFFFF),
           (unsigned long)r3);
}

static bool saveMeta() {
  if (!s_fsReady) return false;
  JsonDocument doc;
  doc["next_seq"] = s_nextSeq;

  File f = LittleFS.open(META_FILE, "w");
  if (!f) return false;
  serializeJson(doc, f);
  f.close();
  return true;
}

static void loadMeta() {
  if (!s_fsReady || !LittleFS.exists(META_FILE)) {
    s_nextSeq = 1;
    saveMeta();
    return;
  }
  File f = LittleFS.open(META_FILE, "r");
  if (!f) return;
  JsonDocument doc;
  if (deserializeJson(doc, f) == DeserializationError::Ok) {
    s_nextSeq = doc["next_seq"] | 1;
  }
  f.close();
}

static bool saveOrders() {
  if (!s_fsReady) return false;
  JsonDocument doc;
  JsonArray arr = doc["orders"].to<JsonArray>();

  for (uint8_t i = 0; i < s_orderCount; i++) {
    JsonObject o = arr.add<JsonObject>();
    o["order_id"]       = s_orders[i].order_id;
    o["label"]          = s_orders[i].label;
    o["w_min_g"]        = s_orders[i].w_min_g;
    o["w_max_g"]        = s_orders[i].w_max_g;
    o["is_cod"]         = s_orders[i].is_cod;
    o["cod_amount_lkr"] = s_orders[i].cod_amount_lkr;
    o["otp_pin"]        = s_orders[i].otp_pin;
    o["status"]         = s_orders[i].consumed ? "CONSUMED" : "PENDING";
  }

  File f = LittleFS.open(ORDERS_FILE, "w");
  if (!f) return false;
  serializeJson(doc, f);
  f.close();
  return true;
}

static bool loadOrders() {
  if (!s_fsReady || !LittleFS.exists(ORDERS_FILE)) {
    return false;
  }
  File f = LittleFS.open(ORDERS_FILE, "r");
  if (!f) return false;

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, f);
  f.close();
  if (err != DeserializationError::Ok) return false;

  JsonArray arr = doc["orders"].as<JsonArray>();
  s_orderCount = 0;
  for (JsonObject o : arr) {
    if (s_orderCount >= MAX_CACHED_ORDERS) break;
    CachedOrder& item = s_orders[s_orderCount];
    memset(&item, 0, sizeof(CachedOrder));
    strncpy(item.order_id, o["order_id"] | "", sizeof(item.order_id) - 1);
    strncpy(item.label,    o["label"]    | "", sizeof(item.label) - 1);
    item.w_min_g        = o["w_min_g"]        | 0.0f;
    item.w_max_g        = o["w_max_g"]        | 0.0f;
    item.is_cod         = o["is_cod"]         | false;
    item.cod_amount_lkr = o["cod_amount_lkr"] | 0;
    strncpy(item.otp_pin,  o["otp_pin"]  | "", sizeof(item.otp_pin) - 1);
    const char* st = o["status"] | "PENDING";
    item.consumed = (strcmp(st, "CONSUMED") == 0);
    s_orderCount++;
  }
  return true;
}

bool storageResetSeedOrders() {
  FsLockGuard lock;
  s_orderCount = 0;

  // Parcel A: Prepaid USB-C Hub
  CachedOrder a;
  memset(&a, 0, sizeof(a));
  strncpy(a.order_id, "DEX-LK-884102", sizeof(a.order_id) - 1);
  strncpy(a.label,    "USB-C Hub (Prepaid)", sizeof(a.label) - 1);
  a.w_min_g        = 150.0f;
  a.w_max_g        = 400.0f;
  a.is_cod         = false;
  a.cod_amount_lkr = 0;
  strncpy(a.otp_pin, "441102", sizeof(a.otp_pin) - 1);
  a.consumed       = false;
  s_orders[s_orderCount++] = a;

  // Parcel B: COD Wireless Mechanical Keyboard (12,500 LKR)
  CachedOrder b;
  memset(&b, 0, sizeof(b));
  strncpy(b.order_id, "DEX-LK-884199", sizeof(b.order_id) - 1);
  strncpy(b.label,    "Mech Keyboard (COD)", sizeof(b.label) - 1);
  b.w_min_g        = 900.0f;
  b.w_max_g        = 1350.0f;
  b.is_cod         = true;
  b.cod_amount_lkr = 12500;
  strncpy(b.otp_pin, "441199", sizeof(b.otp_pin) - 1);
  b.consumed       = false;
  s_orders[s_orderCount++] = b;

  return saveOrders();
}

bool storageInit() {
  if (!s_fsMutex) {
    s_fsMutex = xSemaphoreCreateRecursiveMutex();
  }
  FsLockGuard lock;
  // formatOnFail = true formats LittleFS automatically on very first boot
  s_fsReady = LittleFS.begin(true);
  if (!s_fsReady) {
    Serial.println("[STORAGE] ERROR: Failed to mount LittleFS!");
    return false;
  }

  loadMeta();
  if (!loadOrders()) {
    Serial.println("[STORAGE] First boot: seeding default Kasun Daraz test orders into /orders.json");
    storageResetSeedOrders();
  } else {
    Serial.printf("[STORAGE] Loaded %u cached orders from LittleFS (%u PENDING)\n",
                  s_orderCount, storageCountPendingOrders());
  }

  Serial.printf("[STORAGE] Offline ring buffer has %u queued events (next_seq=%lu)\n",
                storageGetQueueCount(), (unsigned long)s_nextSeq);
  return true;
}

bool storageIsReady() { return s_fsReady; }

uint8_t storageGetOrderCount() {
  FsLockGuard lock;
  return s_orderCount;
}

uint8_t storageCountPendingOrders() {
  FsLockGuard lock;
  uint8_t count = 0;
  for (uint8_t i = 0; i < s_orderCount; i++) {
    if (!s_orders[i].consumed) count++;
  }
  return count;
}

bool storageFindByBarcode(const char* scannedCode, CachedOrder* outOrder, bool* outAlreadyConsumed) {
  FsLockGuard lock;
  if (outAlreadyConsumed) *outAlreadyConsumed = false;
  if (!scannedCode || scannedCode[0] == '\0') return false;

  // Support exact match OR carrier substring match (e.g. "00DEX-LK-88419999" contains "DEX-LK-884199")
  for (uint8_t i = 0; i < s_orderCount; i++) {
    if (strcmp(scannedCode, s_orders[i].order_id) == 0 ||
        strstr(scannedCode, s_orders[i].order_id) != nullptr) {
      if (outOrder) *outOrder = s_orders[i];
      if (s_orders[i].consumed) {
        if (outAlreadyConsumed) *outAlreadyConsumed = true;
        return false;
      }
      return true;
    }
  }
  return false;
}

bool storageFindPendingByOtp(const char* otpPin, CachedOrder* outOrder) {
  FsLockGuard lock;
  if (!otpPin || otpPin[0] == '\0') return false;
  for (uint8_t i = 0; i < s_orderCount; i++) {
    if (!s_orders[i].consumed &&
        s_orders[i].otp_pin[0] != '\0' &&
        strcmp(otpPin, s_orders[i].otp_pin) == 0) {
      if (outOrder) *outOrder = s_orders[i];
      return true;
    }
  }
  return false;
}

bool storageMarkOrderConsumed(const char* orderId) {
  FsLockGuard lock;
  if (!orderId) return false;
  for (uint8_t i = 0; i < s_orderCount; i++) {
    if (strcmp(s_orders[i].order_id, orderId) == 0) {
      s_orders[i].consumed = true;
      return saveOrders();
    }
  }
  return false;
}

bool storageUpsertOrder(const CachedOrder& order) {
  FsLockGuard lock;
  for (uint8_t i = 0; i < s_orderCount; i++) {
    if (strcmp(s_orders[i].order_id, order.order_id) == 0) {
      s_orders[i] = order;
      return saveOrders();
    }
  }
  if (s_orderCount < MAX_CACHED_ORDERS) {
    s_orders[s_orderCount++] = order;
    return saveOrders();
  }
  return false;
}

void storagePrintOrdersToSerial() {
  FsLockGuard lock;
  Serial.println("--- LittleFS /orders.json ---");
  for (uint8_t i = 0; i < s_orderCount; i++) {
    const CachedOrder& o = s_orders[i];
    Serial.printf("  [%u] %s | %s | %.0f-%.0fg | %s (%lu LKR) | OTP:%s | %s\n",
                  i + 1, o.order_id, o.label, o.w_min_g, o.w_max_g,
                  o.is_cod ? "COD" : "PREPAID", (unsigned long)o.cod_amount_lkr,
                  o.otp_pin, o.consumed ? "CONSUMED" : "PENDING");
  }
}

// ============================================================================
// Offline Store-and-Forward Event Ring Buffer (/queue.jsonl)
// ============================================================================
uint16_t storageGetQueueCount() {
  FsLockGuard lock;
  if (!s_fsReady || !LittleFS.exists(QUEUE_FILE)) return 0;
  File f = LittleFS.open(QUEUE_FILE, "r");
  if (!f) return 0;
  uint16_t lines = 0;
  while (f.available()) {
    String line = f.readStringUntil('\n');
    line.trim();
    if (line.length() > 2) lines++;
  }
  f.close();
  return lines;
}

static void pruneOldestQueueLineIfFull() {
  uint16_t count = storageGetQueueCount();
  if (count < MAX_QUEUE_EVENTS) return;

  File in = LittleFS.open(QUEUE_FILE, "r");
  if (!in) return;
  String kept;
  bool skippedFirst = false;
  while (in.available()) {
    String line = in.readStringUntil('\n');
    line.trim();
    if (line.length() <= 2) continue;
    if (!skippedFirst) {
      skippedFirst = true;
      continue;
    }
    kept += line + "\n";
  }
  in.close();

  File out = LittleFS.open(QUEUE_FILE, "w");
  if (!out) return;
  out.print(kept);
  out.close();
}

bool storageEnqueueEvent(const char* type,
                         const char* orderIds,
                         int32_t deltaWG,
                         uint32_t codLkr,
                         const char* detail,
                         char* outUuid,
                         size_t outUuidLen) {
  FsLockGuard lock;
  if (!s_fsReady) return false;
  pruneOldestQueueLineIfFull();

  char uuid[40];
  generateUuidV4(uuid, sizeof(uuid));

  JsonDocument doc;
  doc["event_uuid"] = uuid;
  doc["seq"]        = s_nextSeq++;
  doc["ts_ms"]      = millis();
  doc["type"]       = type ? type : "UNKNOWN";
  doc["order_ids"]  = orderIds ? orderIds : "";
  doc["delta_w_g"]  = deltaWG;
  doc["cod_lkr"]    = codLkr;
  doc["detail"]     = detail ? detail : "";

  saveMeta();

  File f = LittleFS.open(QUEUE_FILE, "a");
  if (!f) return false;
  serializeJson(doc, f);
  f.print('\n');
  f.close();

  if (outUuid && outUuidLen > 0) {
    strncpy(outUuid, uuid, outUuidLen - 1);
    outUuid[outUuidLen - 1] = '\0';
  }
  return true;
}

bool storagePeekNextEvent(QueuedEvent* outEvt) {
  FsLockGuard lock;
  if (!s_fsReady || !outEvt || !LittleFS.exists(QUEUE_FILE)) return false;
  File f = LittleFS.open(QUEUE_FILE, "r");
  if (!f) return false;

  bool found = false;
  while (f.available()) {
    String line = f.readStringUntil('\n');
    line.trim();
    if (line.length() <= 2) continue;

    JsonDocument doc;
    if (deserializeJson(doc, line) == DeserializationError::Ok) {
      memset(outEvt, 0, sizeof(QueuedEvent));
      strncpy(outEvt->event_uuid, doc["event_uuid"] | "", sizeof(outEvt->event_uuid) - 1);
      outEvt->seq            = doc["seq"] | 0;
      outEvt->ts_ms          = doc["ts_ms"] | 0;
      strncpy(outEvt->type,      doc["type"]      | "", sizeof(outEvt->type) - 1);
      strncpy(outEvt->order_ids, doc["order_ids"] | "", sizeof(outEvt->order_ids) - 1);
      outEvt->delta_w_g      = doc["delta_w_g"] | 0;
      outEvt->cod_amount_lkr = doc["cod_lkr"]   | 0;
      strncpy(outEvt->detail,    doc["detail"]    | "", sizeof(outEvt->detail) - 1);
      found = true;
      break;
    }
  }
  f.close();
  return found;
}

bool storagePopEventByUuid(const char* eventUuid) {
  FsLockGuard lock;
  if (!s_fsReady || !eventUuid || !LittleFS.exists(QUEUE_FILE)) return false;

  File in = LittleFS.open(QUEUE_FILE, "r");
  if (!in) return false;
  String remaining;
  bool removed = false;

  while (in.available()) {
    String line = in.readStringUntil('\n');
    line.trim();
    if (line.length() <= 2) continue;

    JsonDocument doc;
    if (!removed && deserializeJson(doc, line) == DeserializationError::Ok) {
      const char* id = doc["event_uuid"] | "";
      if (strcmp(id, eventUuid) == 0) {
        removed = true;
        continue;
      }
    }
    remaining += line + "\n";
  }
  in.close();

  File out = LittleFS.open(QUEUE_FILE, "w");
  if (!out) return false;
  out.print(remaining);
  out.close();
  return removed;
}

void storagePrintQueueToSerial() {
  FsLockGuard lock;
  Serial.printf("--- LittleFS /queue.jsonl (%u events) ---\n", storageGetQueueCount());
  if (!s_fsReady || !LittleFS.exists(QUEUE_FILE)) return;
  File f = LittleFS.open(QUEUE_FILE, "r");
  if (!f) return;
  while (f.available()) {
    String line = f.readStringUntil('\n');
    line.trim();
    if (line.length() > 2) {
      Serial.print("  ");
      Serial.println(line);
    }
  }
  f.close();
}

bool storageClearQueue() {
  FsLockGuard lock;
  if (!s_fsReady) return false;
  if (LittleFS.exists(QUEUE_FILE)) {
    return LittleFS.remove(QUEUE_FILE);
  }
  return true;
}
