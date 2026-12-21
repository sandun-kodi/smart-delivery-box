#pragma once
#include <Arduino.h>
#include <Adafruit_ILI9341.h>
#include <Adafruit_NeoPixel.h>

// ============================================================================
// EP-04: Deterministic 10-State Cyber-Physical FSM Controller
// ============================================================================

enum class BoxState : uint8_t {
  IDLE = 0,
  SESSION_BUILD,
  DROP_OPEN,
  VERIFY_WEIGHT,
  PROOF_CAPTURE,
  COD_QR_DISPLAY,
  MISMATCH_HOLD,
  USER_COLLECT,
  TAMPER_ALERT
};

void        fsmInit(Adafruit_ILI9341* tft, Adafruit_NeoPixel* ring);
void        fsmTick();
BoxState    fsmGetState();
const char* fsmGetStateName(BoxState st);

// Remote / Cloud Command Hooks (callable from Serial in EP-04 and MQTT in EP-07)
void        fsmCmdRemoteCodOverride();
void        fsmCmdRemoteReopen();
void        fsmCmdCodPaidAck();
void        fsmCmdRemoteUnlock();
void        fsmCmdResetDisarm();
