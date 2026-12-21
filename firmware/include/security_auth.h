#pragma once
#include <Arduino.h>

// ============================================================================
// EP-03: Salted SHA-256 Homeowner PIN Authentication & 5-Try Lockout Security
// ============================================================================

enum class PinAuthResult : uint8_t {
  OK = 0,
  INVALID,
  LOCKED_OUT,         // Keypad is currently locked out for 60 seconds
  TRIGGERED_LOCKOUT   // This 5th wrong attempt just triggered the 60s lockout + siren!
};

bool          authInit();
PinAuthResult authVerifyHomeownerPin(const char* pin, uint32_t* outVerifyTimeUs = nullptr);
bool          authSetPlaintextPin(const char* newPin);
bool          authSetSaltedHash(const char* saltHex, const char* hashHex);
bool          authIsLockedOut();
uint32_t      authLockoutRemainingSec();
uint8_t       authGetFailedAttempts();
void          authResetLockout();
void          authPrintStatusToSerial();
