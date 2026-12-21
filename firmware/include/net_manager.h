#pragma once
#include <Arduino.h>
#include "storage_manager.h"

// ============================================================================
// EP-07: Core 0 Network Manager (Wi-Fi, MQTT, Presigned PoD Upload & Offline Flush)
// ============================================================================

enum class DownlinkAction : uint8_t {
  NONE = 0,
  SYNC_ORDERS,
  SET_PIN_HASH,
  REMOTE_UNLOCK,
  REMOTE_COD_OVERRIDE,
  REMOTE_REOPEN,
  COD_PAID
};

struct DownlinkCommand {
  DownlinkAction action;
  CachedOrder    order;         // Used when action == SYNC_ORDERS
  char           salt_hex[36];  // Used when action == SET_PIN_HASH
  char           hash_hex[68];  // Used when action == SET_PIN_HASH
};

struct TelemetrySnapshot {
  char     state[24];
  float    weight_g;
  uint8_t  fill_pct;
  bool     hatch_closed;
  float    batt_v;
};

// Lifecycle & Core 0 loop
void netInitQueues(); // Call once in setup() before spawning pinned FreeRTOS tasks
void netInit();
void netLoopCore0(); // Called continuously by TaskCore0_Net (pinned to Core 0)

// Thread-safe Cross-Core Bridges (Core 1 <-> Core 0)
bool netPopDownlinkCommand(DownlinkCommand* outCmd);
void netUpdateTelemetrySnapshot(const TelemetrySnapshot& snap);

// Simulated Power-Cut / Wi-Fi Outage Toggle ("WIFI OFF" / "WIFI ON")
void netSetOfflineMode(bool offline);
bool netIsOfflineMode();
bool netIsWifiConnected();
bool netIsMqttConnected();
