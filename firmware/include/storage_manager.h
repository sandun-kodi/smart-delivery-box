#pragma once
#include <Arduino.h>

// ============================================================================
// EP-03: Persistent LittleFS Storage Manager (Order Cache + Offline Ring Buffer)
// ============================================================================

struct CachedOrder {
  char     order_id[32];
  char     label[40];
  float    w_min_g;
  float    w_max_g;
  bool     is_cod;
  uint32_t cod_amount_lkr;
  char     otp_pin[12];
  bool     consumed; // false = PENDING, true = CONSUMED (blocks replay attacks)
};

struct QueuedEvent {
  char     event_uuid[40];
  uint32_t seq;
  uint32_t ts_ms;
  char     type[32];       // e.g., "HOMEOWNER_PIN_UNLOCK", "PIN_LOCKOUT_TAMPER", "BARCODE_MATCH"
  char     order_ids[64];
  int32_t  delta_w_g;
  uint32_t cod_amount_lkr;
  char     detail[64];
};

// Lifecycle
bool     storageInit();
bool     storageIsReady();

// Order Cache (/orders.json)
uint8_t  storageGetOrderCount();
uint8_t  storageCountPendingOrders();
bool     storageFindByBarcode(const char* scannedCode, CachedOrder* outOrder, bool* outAlreadyConsumed = nullptr);
bool     storageFindPendingByOtp(const char* otpPin, CachedOrder* outOrder);
bool     storageMarkOrderConsumed(const char* orderId);
bool     storageUpsertOrder(const CachedOrder& order);
bool     storageResetSeedOrders();
void     storagePrintOrdersToSerial();

// Offline Store-and-Forward Event Ring Buffer (/queue.jsonl + /meta.json)
bool     storageEnqueueEvent(const char* type,
                             const char* orderIds = "",
                             int32_t deltaWG = 0,
                             uint32_t codLkr = 0,
                             const char* detail = "",
                             char* outUuid = nullptr,
                             size_t outUuidLen = 0);
uint16_t storageGetQueueCount();
bool     storagePeekNextEvent(QueuedEvent* outEvt);
bool     storagePopEventByUuid(const char* eventUuid);
void     storagePrintQueueToSerial();
bool     storageClearQueue();
