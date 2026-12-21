#include "security_auth.h"
#include <LittleFS.h>
#include <ArduinoJson.h>
#include <SHA2Builder.h>
#include <esp_system.h>
#include <string.h>

static const char*    AUTH_FILE           = "/auth.json";
static const char*    DEFAULT_TEST_PIN    = "258036"; // Hashed on first boot; never stored in plaintext!
static const uint8_t  MAX_FAILED_ATTEMPTS = 5;
static const uint32_t LOCKOUT_DURATION_MS = 60000UL;  // 60-second brute-force lockout

static char     s_saltHex[33]       = {0}; // 16 random bytes -> 32 hex chars
static char     s_pinHashHex[65]    = {0}; // SHA-256 -> 64 hex chars
static uint8_t  s_failedAttempts    = 0;
static bool     s_lockedOut         = false;
static uint32_t s_lockoutEndMs      = 0;

static void bytesToHex(const uint8_t* src, size_t len, char* dst) {
  static const char HEX_CHARS[] = "0123456789abcdef";
  for (size_t i = 0; i < len; i++) {
    dst[i * 2]     = HEX_CHARS[(src[i] >> 4) & 0x0F];
    dst[i * 2 + 1] = HEX_CHARS[src[i] & 0x0F];
  }
  dst[len * 2] = '\0';
}

// Compute SHA-256(saltHex + ":" + pin) using ESP32-S3 SHA256Builder
static void computeSaltedSha256Hex(const char* saltHex, const char* pin, char* outHex65) {
  char input[96];
  snprintf(input, sizeof(input), "%s:%s", saltHex, pin);

  SHA256Builder sha;
  sha.begin();
  sha.add(reinterpret_cast<const uint8_t*>(input), strlen(input));
  sha.calculate();
  sha.getChars(outHex65);
  outHex65[64] = '\0';
}

// Constant-time string comparison (prevents timing side-channel leaks)
static bool timingSafeEqual64(const char* a, const char* b) {
  uint8_t diff = 0;
  for (size_t i = 0; i < 64; i++) {
    diff |= static_cast<uint8_t>(a[i] ^ b[i]);
  }
  return (diff == 0);
}

static bool saveAuthFile() {
  JsonDocument doc;
  doc["salt_hex"]        = s_saltHex;
  doc["pin_hash_hex"]    = s_pinHashHex;
  doc["failed_attempts"] = s_failedAttempts;

  File f = LittleFS.open(AUTH_FILE, "w");
  if (!f) return false;
  serializeJson(doc, f);
  f.close();
  return true;
}

static bool loadAuthFile() {
  if (!LittleFS.exists(AUTH_FILE)) return false;
  File f = LittleFS.open(AUTH_FILE, "r");
  if (!f) return false;

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, f);
  f.close();
  if (err != DeserializationError::Ok) return false;

  const char* salt = doc["salt_hex"] | "";
  const char* hash = doc["pin_hash_hex"] | "";
  if (strlen(salt) < 8 || strlen(hash) != 64) return false;

  strncpy(s_saltHex, salt, sizeof(s_saltHex) - 1);
  strncpy(s_pinHashHex, hash, sizeof(s_pinHashHex) - 1);
  s_failedAttempts = doc["failed_attempts"] | 0;
  // Security fix: restore active 60s lockout across power-cycle / RST button!
  if (s_failedAttempts >= MAX_FAILED_ATTEMPTS) {
    s_lockedOut    = true;
    s_lockoutEndMs = millis() + LOCKOUT_DURATION_MS;
  } else {
    s_lockedOut    = false;
    s_lockoutEndMs = 0;
  }
  return true;
}

bool authSetPlaintextPin(const char* newPin) {
  if (!newPin || strlen(newPin) < 4) return false;

  uint8_t saltBytes[16];
  for (size_t i = 0; i < sizeof(saltBytes); i += 4) {
    uint32_t r = esp_random();
    memcpy(&saltBytes[i], &r, 4);
  }
  bytesToHex(saltBytes, sizeof(saltBytes), s_saltHex);
  computeSaltedSha256Hex(s_saltHex, newPin, s_pinHashHex);
  s_failedAttempts = 0;
  s_lockedOut      = false;
  s_lockoutEndMs   = 0;
  return saveAuthFile();
}

bool authSetSaltedHash(const char* saltHex, const char* hashHex) {
  if (!saltHex || !hashHex || strlen(hashHex) != 64) return false;
  strncpy(s_saltHex, saltHex, sizeof(s_saltHex) - 1);
  strncpy(s_pinHashHex, hashHex, sizeof(s_pinHashHex) - 1);
  s_failedAttempts = 0;
  s_lockedOut      = false;
  s_lockoutEndMs   = 0;
  return saveAuthFile();
}

bool authInit() {
  if (!loadAuthFile()) {
    Serial.println("[AUTH] First boot: hashing default homeowner PIN (258036) with hardware SHA-256 + random salt");
    if (!authSetPlaintextPin(DEFAULT_TEST_PIN)) {
      Serial.println("[AUTH] ERROR: Failed to write /auth.json!");
      return false;
    }
  } else {
    Serial.printf("[AUTH] Loaded salted SHA-256 PIN hash from /auth.json (failed_attempts=%u)\n",
                  s_failedAttempts);
  }
  return true;
}

bool authIsLockedOut() {
  if (!s_lockedOut) return false;
  if (static_cast<int32_t>(millis() - s_lockoutEndMs) >= 0) {
    s_lockedOut      = false;
    s_failedAttempts = 0;
    saveAuthFile();
    return false;
  }
  return true;
}

uint32_t authLockoutRemainingSec() {
  if (!authIsLockedOut()) return 0;
  uint32_t remMs = s_lockoutEndMs - millis();
  return (remMs + 999UL) / 1000UL;
}

uint8_t authGetFailedAttempts() { return s_failedAttempts; }

void authResetLockout() {
  s_lockedOut      = false;
  s_lockoutEndMs   = 0;
  s_failedAttempts = 0;
  saveAuthFile();
}

PinAuthResult authVerifyHomeownerPin(const char* pin, uint32_t* outVerifyTimeUs) {
  if (authIsLockedOut()) {
    if (outVerifyTimeUs) *outVerifyTimeUs = 0;
    return PinAuthResult::LOCKED_OUT;
  }

  uint32_t t0 = micros();
  char candidateHex[65];
  computeSaltedSha256Hex(s_saltHex, pin ? pin : "", candidateHex);
  bool match = timingSafeEqual64(candidateHex, s_pinHashHex);
  uint32_t elapsedUs = micros() - t0;
  if (outVerifyTimeUs) *outVerifyTimeUs = elapsedUs;

  if (match) {
    s_failedAttempts = 0;
    saveAuthFile();
    return PinAuthResult::OK;
  }

  s_failedAttempts++;
  if (s_failedAttempts >= MAX_FAILED_ATTEMPTS) {
    s_lockedOut    = true;
    s_lockoutEndMs = millis() + LOCKOUT_DURATION_MS;
    saveAuthFile();
    return PinAuthResult::TRIGGERED_LOCKOUT;
  }

  saveAuthFile();
  return PinAuthResult::INVALID;
}

void authPrintStatusToSerial() {
  Serial.println("--- LittleFS /auth.json (NO PLAINTEXT PIN STORED!) ---");
  Serial.printf("  salt_hex        : %s\n", s_saltHex);
  Serial.printf("  pin_hash_hex    : %.16s... (64 hex chars)\n", s_pinHashHex);
  Serial.printf("  failed_attempts : %u / %u\n", s_failedAttempts, MAX_FAILED_ATTEMPTS);
  Serial.printf("  locked_out      : %s (%lus remaining)\n",
                authIsLockedOut() ? "YES" : "NO",
                (unsigned long)authLockoutRemainingSec());
}
