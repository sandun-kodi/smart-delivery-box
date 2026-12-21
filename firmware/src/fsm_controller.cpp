#include "fsm_controller.h"
#include "pins.h"
#include "hal_scale.h"
#include "hal_keypad.h"
#include "hal_scanner.h"
#include "hal_sensors.h"
#include "hal_camera.h"
#include "storage_manager.h"
#include "security_auth.h"
#include "qr_payment.h"
#include "net_manager.h"
#include <math.h>
#include <string.h>

// UI Colors (RGB565)
#define UI_NAVY       0x08A5
#define UI_SLATE      0x2188
#define UI_BG         0xF7BE
#define UI_WHITE      0xFFFF
#define UI_DARK_TEXT  0x10A2
#define UI_MUTED      0x5AEB
#define UI_BLUE       0x1C9F
#define UI_GREEN      0x1568
#define UI_AMBER      0xEAA0
#define UI_RED        0xD944

static const uint8_t  MAX_BATCH_ORDERS       = 6;
static const uint32_t SESSION_BUILD_MS       = 4000UL;   // 4s multi-parcel scan window
static const uint32_t WEIGHT_SETTLE_MS       = 700UL;    // 700ms mechanical settling
static const uint32_t COD_QR_TIMEOUT_MS      = 60000UL;  // 60s COD QR display window
static const uint32_t MISMATCH_TIMEOUT_MS    = 60000UL;  // 60s homeowner override window
static const uint32_t TAMPER_TIMEOUT_MS      = 60000UL;  // 60s siren / lockout window
static const uint32_t OPEN_REMINDER_MS       = 45000UL;  // 45s open-door reminder

static BoxDisplay*        s_tft  = nullptr;
static Adafruit_NeoPixel* s_ring = nullptr;

static BoxState s_state          = BoxState::IDLE;
static uint32_t s_stateEnterMs   = 0;
static uint32_t s_stateDeadline  = 0;
static uint32_t s_lastCountdown  = 999;

// Multi-Parcel Session State
static CachedOrder s_batch[MAX_BATCH_ORDERS];
static uint8_t     s_batchCount      = 0;
static float       s_wBeforeG        = 0.0f;
static float       s_wMinTotalG      = 0.0f;
static float       s_wMaxTotalG      = 0.0f;
static float       s_lastDeltaWG     = 0.0f;
static bool        s_batchHasCod     = false;
static uint32_t    s_batchCodTotal   = 0;
static char        s_batchIdsCsv[80] = {0};

static bool        s_hatchClosed     = true;
static bool        s_sawHatchOpen    = false;
static bool        s_openReminderSent = false;
static uint32_t    s_ringRevertMs    = 0;

static int         s_dispGrams       = -99999;
static int         s_dispFillPct     = -1;
static char        s_tamperReason[40] = "Security Breach!";
static CodPaymentToken s_activeQr;

// ----------------------------------------------------------------------------
// Helpers: Wrap-safe timer, RGB Ring, Audio, Batch Aggregation
// ----------------------------------------------------------------------------
static bool deadlineReached(uint32_t now, uint32_t deadline) {
  return static_cast<int32_t>(now - deadline) >= 0;
}

static uint32_t remainingSeconds(uint32_t now, uint32_t deadline) {
  if (deadlineReached(now, deadline)) return 0;
  return ((deadline - now) + 999UL) / 1000UL;
}

static void setRing(uint8_t r, uint8_t g, uint8_t b) {
  if (!s_ring) return;
  for (int i = 0; i < RGB_RING_PIXELS; i++) {
    s_ring->setPixelColor(i, s_ring->Color(r, g, b));
  }
  s_ring->show();
}

static void setStateBaseRing() {
  switch (s_state) {
    case BoxState::IDLE:           setRing(0, 110, 255); break; // Blue
    case BoxState::SESSION_BUILD:  setRing(255, 150, 0); break; // Amber
    case BoxState::DROP_OPEN:      setRing(0, 220, 80);  break; // Green
    case BoxState::VERIFY_WEIGHT:  setRing(0, 180, 255); break; // Cyan
    case BoxState::PROOF_CAPTURE:  setRing(255, 255, 255); break; // White
    case BoxState::COD_QR_DISPLAY: setRing(0, 230, 80);  break; // Bright Green
    case BoxState::MISMATCH_HOLD:  setRing(255, 0, 0);   break; // Red
    case BoxState::USER_COLLECT:   setRing(0, 220, 80);  break; // Green
    case BoxState::TAMPER_ALERT:   setRing(255, 0, 0);   break; // Red
  }
}

static void flashRing(uint8_t r, uint8_t g, uint8_t b, uint32_t ms) {
  setRing(r, g, b);
  s_ringRevertMs = millis() + ms;
}

static void beepOk() {
  tone(PIN_BUZZER, 1568, 80); delay(90);
  tone(PIN_BUZZER, 2093, 110); delay(120);
  noTone(PIN_BUZZER);
}

static void beepReject() {
  tone(PIN_BUZZER, 320, 140); delay(155);
  tone(PIN_BUZZER, 240, 180); delay(190);
  noTone(PIN_BUZZER);
}

static void clearBatch() {
  s_batchCount    = 0;
  s_wMinTotalG    = 0.0f;
  s_wMaxTotalG    = 0.0f;
  s_lastDeltaWG   = 0.0f;
  s_batchHasCod   = false;
  s_batchCodTotal = 0;
  s_batchIdsCsv[0] = '\0';
}

static bool addOrderToBatch(const CachedOrder& ord) {
  // Ignore duplicate scans of the same tracking ID inside one session
  for (uint8_t i = 0; i < s_batchCount; i++) {
    if (strcmp(s_batch[i].order_id, ord.order_id) == 0) {
      return false;
    }
  }
  if (s_batchCount >= MAX_BATCH_ORDERS) return false;

  s_batch[s_batchCount++] = ord;
  s_wMinTotalG += ord.w_min_g;
  s_wMaxTotalG += ord.w_max_g;
  if (ord.is_cod) {
    s_batchHasCod = true;
    s_batchCodTotal += ord.cod_amount_lkr;
  }

  // Build CSV list of order IDs (e.g. "DEX-LK-884102,DEX-LK-884199")
  s_batchIdsCsv[0] = '\0';
  for (uint8_t i = 0; i < s_batchCount; i++) {
    if (i > 0) strncat(s_batchIdsCsv, ",", sizeof(s_batchIdsCsv) - strlen(s_batchIdsCsv) - 1);
    strncat(s_batchIdsCsv, s_batch[i].order_id, sizeof(s_batchIdsCsv) - strlen(s_batchIdsCsv) - 1);
  }
  return true;
}

static const char* getPrimaryCodOrderId() {
  for (uint8_t i = 0; i < s_batchCount; i++) {
    if (s_batch[i].is_cod) return s_batch[i].order_id;
  }
  return (s_batchCount > 0) ? s_batch[0].order_id : "BATCH";
}

// ----------------------------------------------------------------------------
// Clean ASCII Portrait UI Renderers (240x320)
// ----------------------------------------------------------------------------
static void drawHeader(const char* subtitle, uint16_t badgeColor) {
  s_tft->fillRect(0, 0, 240, 44, UI_NAVY);
  s_tft->setTextColor(UI_WHITE);
  s_tft->setTextSize(1);
  s_tft->setCursor(10, 6);
  s_tft->print("CO3060 SMART PARCEL BOX #14");

  s_tft->fillRoundRect(10, 20, 220, 18, 4, badgeColor);
  s_tft->setCursor(18, 25);
  s_tft->print(subtitle);
}

static void drawCard(uint16_t accent, const char* title,
                     const char* line1, const char* line2,
                     const char* line3 = "", const char* line4 = "") {
  s_tft->fillRect(0, 44, 240, 218, UI_BG);
  s_tft->fillRoundRect(8, 52, 224, 202, 7, UI_WHITE);
  s_tft->drawRoundRect(8, 52, 224, 202, 7, accent);

  s_tft->fillRoundRect(8, 52, 224, 30, 7, accent);
  s_tft->fillRect(8, 72, 224, 10, accent);
  s_tft->setTextColor(UI_WHITE);
  s_tft->setTextSize(1);
  s_tft->setCursor(16, 63);
  s_tft->print(title);

  s_tft->setTextColor(UI_DARK_TEXT);
  s_tft->setTextSize(2);
  s_tft->setCursor(16, 94);
  s_tft->print(line1);

  s_tft->setTextColor(UI_MUTED);
  s_tft->setTextSize(1);
  s_tft->setCursor(16, 128);
  s_tft->print(line2);
  s_tft->setCursor(16, 146);
  s_tft->print(line3);
  s_tft->setCursor(16, 166);
  s_tft->print(line4);
}

static void drawIdleFooter(int grams, int fillPct) {
  s_dispGrams = grams;
  s_dispFillPct = fillPct;
  s_tft->fillRect(0, 262, 240, 58, UI_SLATE);
  s_tft->setTextColor(UI_WHITE);
  s_tft->setTextSize(1);
  s_tft->setCursor(10, 270);
  s_tft->printf("Scale:%dg  Fill:%d%%  Hatch:%s",
                grams, fillPct, s_hatchClosed ? "SHUT" : "OPEN");
  s_tft->setTextColor(0xBDF7);
  s_tft->setCursor(10, 286);
  const char* netLbl = netIsOfflineMode() ? "OFF" : (netIsMqttConnected() ? "MQTT" : (netIsWifiConnected() ? "WIFI" : "..."));
  s_tft->printf("Ord:%u | Q:%u | Net:%s",
                storageCountPendingOrders(), storageGetQueueCount(), netLbl);
  s_tft->setCursor(10, 302);
  s_tft->print("PIN:258036# | WIFI OFF/ON");
}

static void drawIdlePinField(const char* masked) {
  if (s_state != BoxState::IDLE) return;
  s_tft->fillRoundRect(16, 198, 208, 38, 5, UI_BG);
  s_tft->drawRoundRect(16, 198, 208, 38, 5, UI_BLUE);
  s_tft->setTextSize(2);
  if (masked[0] == '\0') {
    s_tft->setTextColor(0xAD55);
    s_tft->setCursor(28, 210);
    s_tft->print("PIN: _ _ _ _");
  } else {
    s_tft->setTextColor(UI_DARK_TEXT);
    s_tft->setCursor(28, 210);
    s_tft->print("PIN: ");
    s_tft->print(masked);
  }
}

static void drawIdleScreen() {
  drawHeader("STATE: IDLE - READY", UI_BLUE);
  drawCard(UI_BLUE,
           "SMART DROP-BOX READY",
           "SCAN OR PIN",
           "Courier: Scan Daraz Barcode",
           "   or enter 6-digit OTP + #",
           "Owner: Enter 6-digit PIN + #");
  drawIdlePinField(keypadGetMaskedBuffer());
  drawIdleFooter(static_cast<int>(roundf(scaleReadLiveGrams())),
                 sensorsReadBayFillPercent());
}

static void drawSessionBuildScreen(uint32_t remSec) {
  char hdr[40], l1[24], l2[36], l3[36], l4[44];
  snprintf(hdr, sizeof(hdr), "STATE: SESSION_BUILD (%lus)", (unsigned long)remSec);
  snprintf(l1, sizeof(l1), "%u QUEUED", s_batchCount);
  snprintf(l2, sizeof(l2), "Expected: %.0f - %.0f g", s_wMinTotalG, s_wMaxTotalG);
  if (s_batchHasCod) {
    snprintf(l3, sizeof(l3), "COD QR Total: %lu LKR", (unsigned long)s_batchCodTotal);
  } else {
    snprintf(l3, sizeof(l3), "Payment: PREPAID");
  }
  snprintf(l4, sizeof(l4), "Scan next or press # (%lus)", (unsigned long)remSec);
  drawHeader(hdr, UI_AMBER);
  drawCard(UI_AMBER, "MULTI-PARCEL BATCH", l1, l2, l3, l4);
  drawIdleFooter(static_cast<int>(roundf(scaleReadLiveGrams())),
                 sensorsReadBayFillPercent());
}

static void drawDropOpenScreen() {
  char l1[24], l2[36], l3[36];
  snprintf(l1, sizeof(l1), "PLACE %u PKG", s_batchCount);
  snprintf(l2, sizeof(l2), "1. Slide Hatch OPEN (Right)");
  snprintf(l3, sizeof(l3), "2. Set scale %.0f-%.0fg & CLOSE", s_wMinTotalG, s_wMaxTotalG);
  drawHeader("STATE: DROP_OPEN (UNLOCKED)", UI_GREEN);
  drawCard(UI_GREEN, "DOOR SOLENOID UNLOCKED", l1, l2, l3,
           s_sawHatchOpen ? "Hatch OPEN -> Close to verify!" : "Waiting for hatch to open...");
  drawIdleFooter(static_cast<int>(roundf(scaleReadLiveGrams())),
                 sensorsReadBayFillPercent());
}

static void drawMismatchScreen(uint32_t remSec) {
  char hdr[40], l2[36], l3[36], l4[36];
  snprintf(hdr, sizeof(hdr), "MISMATCH_HOLD (%lus)", (unsigned long)remSec);
  snprintf(l2, sizeof(l2), "Expected: %.0f - %.0f g", s_wMinTotalG, s_wMaxTotalG);
  snprintf(l3, sizeof(l3), "Measured dW: %.0f g", s_lastDeltaWG);
  snprintf(l4, sizeof(l4), "COD QR WITHHELD! Serial: OVERRIDE");
  drawHeader(hdr, UI_RED);
  drawCard(UI_RED, "WEIGHT MISMATCH - FRAUD GUARD", "QR BLOCKED", l2, l3, l4);
  drawIdleFooter(static_cast<int>(roundf(scaleReadLiveGrams())),
                 sensorsReadBayFillPercent());
}

static void drawUserCollectScreen() {
  drawHeader("STATE: USER_COLLECT (OWNER)", UI_GREEN);
  drawCard(UI_GREEN,
           "HOMEOWNER PIN VERIFIED",
           "COLLECT PKG",
           "1. Open Front Access Hatch",
           "2. Remove parcels (scale -> 0g)",
           "3. Close hatch to lock & reset");
  drawIdleFooter(static_cast<int>(roundf(scaleReadLiveGrams())),
                 sensorsReadBayFillPercent());
}

static void drawTamperScreen(const char* reason, uint32_t remSec) {
  char hdr[40], l3[36];
  snprintf(hdr, sizeof(hdr), "STATE: TAMPER_ALERT (%lus)", (unsigned long)remSec);
  snprintf(l3, sizeof(l3), "Press Keypad 'D' or '0' to disarm");
  drawHeader(hdr, UI_RED);
  drawCard(UI_RED, "SECURITY ALARM ACTIVE", "SIREN ON!", reason, "COD QR & Keypad Locked Out", l3);
  drawIdleFooter(static_cast<int>(roundf(scaleReadLiveGrams())),
                 sensorsReadBayFillPercent());
}

// ----------------------------------------------------------------------------
// State Transitions
// ----------------------------------------------------------------------------
static void enterState(BoxState next, const char* reason = "") {
  BoxState prev = s_state;
  s_state = next;
  s_stateEnterMs = millis();
  s_lastCountdown = 999;

  Serial.printf("[FSM] %s -> %s%s%s\n",
                fsmGetStateName(prev),
                fsmGetStateName(next),
                (reason && reason[0]) ? " | " : "",
                reason ? reason : "");

  // Safe actuator defaults per state
  digitalWrite(PIN_SOLENOID_LOCK, (next == BoxState::DROP_OPEN || next == BoxState::USER_COLLECT) ? HIGH : LOW);
  digitalWrite(PIN_TAMPER_SIREN,  (next == BoxState::TAMPER_ALERT) ? HIGH : LOW);
  setStateBaseRing();

  switch (next) {
    case BoxState::IDLE:
      clearBatch();
      keypadClearBuffer();
      s_sawHatchOpen = false;
      drawIdleScreen();
      break;

    case BoxState::SESSION_BUILD:
      s_stateDeadline = s_stateEnterMs + SESSION_BUILD_MS;
      s_lastCountdown = 4;
      drawSessionBuildScreen(4);
      break;

    case BoxState::DROP_OPEN:
      s_sawHatchOpen = !s_hatchClosed;
      s_openReminderSent = false;
      s_stateDeadline = s_stateEnterMs + OPEN_REMINDER_MS;
      beepOk();
      drawDropOpenScreen();
      break;

    case BoxState::VERIFY_WEIGHT:
      s_stateDeadline = s_stateEnterMs + WEIGHT_SETTLE_MS;
      drawHeader("STATE: VERIFY_WEIGHT", UI_BLUE);
      drawCard(UI_BLUE, "METROLOGICAL CHECK", "WEIGHING...",
               "700ms vibration settling...",
               "Taking 15-sample trimmed mean", "");
      break;

    case BoxState::PROOF_CAPTURE: {
      drawHeader("STATE: PROOF_CAPTURE", UI_BLUE);
      drawCard(UI_BLUE, "WEIGHT VERIFIED!", "SNAP PHOTO",
               "Firing inside white LED flash",
               "Saving PoD JPEG to queue...", "");
      size_t jpegSz = 0;
      cameraCapturePoDJpeg(&jpegSz);
      tone(PIN_BUZZER, 2100, 60);

      // Mark every order in batch CONSUMED in LittleFS (blocks replay attacks!)
      for (uint8_t i = 0; i < s_batchCount; i++) {
        storageMarkOrderConsumed(s_batch[i].order_id);
      }

      char uuid[40] = {0};
      storageEnqueueEvent("BATCH_DELIVERY",
                          s_batchIdsCsv,
                          static_cast<int32_t>(roundf(s_lastDeltaWG)),
                          s_batchCodTotal,
                          "Weight verified + PoD JPEG captured",
                          uuid, sizeof(uuid));
      Serial.printf("[PROOF] Captured %u B PoD JPEG | Marked [%s] CONSUMED | dW=%.0fg | uuid=%s\n",
                    (unsigned)jpegSz, s_batchIdsCsv, s_lastDeltaWG, uuid);

      if (s_batchHasCod && s_batchCodTotal > 0) {
        enterState(BoxState::COD_QR_DISPLAY, "COD order verified -> rendering scannable Payment QR");
      } else {
        beepOk();
        Serial.println("[DELIVERY] Prepaid parcel(s) verified! Returning to IDLE.");
        enterState(BoxState::IDLE, "Prepaid delivery complete");
      }
      break;
    }

    case BoxState::COD_QR_DISPLAY: {
      s_stateDeadline = s_stateEnterMs + COD_QR_TIMEOUT_MS;
      s_lastCountdown = 60;
      qrBuildSignedCodToken(getPrimaryCodOrderId(),
                            s_batchCodTotal,
                            static_cast<int32_t>(roundf(s_lastDeltaWG)),
                            &s_activeQr);
      qrRenderCodScreen(*s_tft, s_activeQr, 60);
      beepOk();

      char uuid[40] = {0};
      storageEnqueueEvent("COD_QR_ISSUED",
                          s_batchIdsCsv,
                          static_cast<int32_t>(roundf(s_lastDeltaWG)),
                          s_batchCodTotal,
                          s_activeQr.nonce,
                          uuid, sizeof(uuid));
      Serial.printf("[COD QR] Displaying scannable QR for %lu LKR! Press '#' or send 'PAID' when settled.\n",
                    (unsigned long)s_batchCodTotal);
      break;
    }

    case BoxState::MISMATCH_HOLD: {
      s_stateDeadline = s_stateEnterMs + MISMATCH_TIMEOUT_MS;
      s_lastCountdown = 60;
      beepReject();
      size_t jpegSz = 0;
      cameraCapturePoDJpeg(&jpegSz); // Evidence photo

      char detail[64];
      snprintf(detail, sizeof(detail), "Expected %.0f-%.0fg, got %.0fg",
               s_wMinTotalG, s_wMaxTotalG, s_lastDeltaWG);
      storageEnqueueEvent("WEIGHT_MISMATCH",
                          s_batchIdsCsv,
                          static_cast<int32_t>(roundf(s_lastDeltaWG)),
                          s_batchCodTotal,
                          detail);
      drawMismatchScreen(60);
      Serial.printf("[FRAUD GUARD] MISMATCH_HOLD (%s) -> COD QR SUPPRESSED! Type OVERRIDE or REOPEN.\n", detail);
      break;
    }

    case BoxState::USER_COLLECT:
      s_sawHatchOpen = !s_hatchClosed;
      beepOk();
      drawUserCollectScreen();
      break;

    case BoxState::TAMPER_ALERT: {
      s_stateDeadline = s_stateEnterMs + TAMPER_TIMEOUT_MS;
      s_lastCountdown = 60;
      strncpy(s_tamperReason, (reason && reason[0]) ? reason : "Security Breach!",
              sizeof(s_tamperReason) - 1);
      s_tamperReason[sizeof(s_tamperReason) - 1] = '\0';
      tone(PIN_BUZZER, 2500, 700);
      size_t jpegSz = 0;
      cameraCapturePoDJpeg(&jpegSz); // Evidence photo
      storageEnqueueEvent("TAMPER_ALERT", s_batchIdsCsv,
                          static_cast<int32_t>(roundf(s_lastDeltaWG)),
                          0, s_tamperReason);
      drawTamperScreen(s_tamperReason, 60);
      break;
    }
  }
}

// ----------------------------------------------------------------------------
// Input Event Handlers
// ----------------------------------------------------------------------------
static void handleBarcodeInput(const char* scanned) {
  // Check Serial text commands first (for testing remote cloud commands & Wi-Fi outage!)
  if (strcasecmp(scanned, "OVERRIDE") == 0) { fsmCmdRemoteCodOverride(); return; }
  if (strcasecmp(scanned, "REOPEN")   == 0) { fsmCmdRemoteReopen();      return; }
  if (strcasecmp(scanned, "PAID")     == 0) { fsmCmdCodPaidAck();        return; }
  if (strcasecmp(scanned, "UNLOCK")   == 0) { fsmCmdRemoteUnlock();      return; }
  if (strcasecmp(scanned, "WIFI OFF") == 0) {
    netSetOfflineMode(true);
    if (s_state == BoxState::IDLE) drawIdleFooter(s_dispGrams, s_dispFillPct);
    return;
  }
  if (strcasecmp(scanned, "WIFI ON")  == 0) {
    netSetOfflineMode(false);
    if (s_state == BoxState::IDLE) drawIdleFooter(s_dispGrams, s_dispFillPct);
    return;
  }

  if (s_state != BoxState::IDLE && s_state != BoxState::SESSION_BUILD) {
    Serial.printf("[SCANNER] Ignored '%s' while in state %s\n", scanned, fsmGetStateName(s_state));
    return;
  }

  CachedOrder ord;
  bool alreadyConsumed = false;
  if (!storageFindByBarcode(scanned, &ord, &alreadyConsumed)) {
    beepReject();
    flashRing(255, 0, 0, 800);
    if (alreadyConsumed) {
      Serial.printf("[SECURITY] REPLAY BLOCKED: %s is already CONSUMED!\n", scanned);
      if (s_state == BoxState::IDLE) {
        drawHeader("REPLAY BLOCKED: CONSUMED!", UI_RED);
      }
    } else {
      Serial.printf("[SCANNER] Unknown tracking ID: %s\n", scanned);
      if (s_state == BoxState::IDLE) {
        drawHeader("UNKNOWN TRACKING ID", UI_AMBER);
      }
    }
    return;
  }

  tone(PIN_BUZZER, 1850, 60);

  if (s_state == BoxState::IDLE) {
    clearBatch();
    s_wBeforeG = scaleReadLiveGrams();
    addOrderToBatch(ord);
    Serial.printf("[SCAN] Queued %s (baseline W_before=%.0fg, bounds=%.0f-%.0fg, %s %lu LKR)\n",
                  ord.order_id, s_wBeforeG, ord.w_min_g, ord.w_max_g,
                  ord.is_cod ? "COD" : "PREPAID", (unsigned long)ord.cod_amount_lkr);

    if (storageCountPendingOrders() >= 2) {
      enterState(BoxState::SESSION_BUILD, "Multiple pending orders -> 4s batch window");
    } else {
      enterState(BoxState::DROP_OPEN, "Single pending order -> unlocking hatch");
    }
  } else if (s_state == BoxState::SESSION_BUILD) {
    if (addOrderToBatch(ord)) {
      s_stateDeadline = millis() + SESSION_BUILD_MS; // Reset 4s timer
      s_lastCountdown = 999;
      Serial.printf("[SCAN] Added %s to batch (%u total, bounds=%.0f-%.0fg, COD=%lu LKR)\n",
                    ord.order_id, s_batchCount, s_wMinTotalG, s_wMaxTotalG,
                    (unsigned long)s_batchCodTotal);
      drawSessionBuildScreen(4);
    } else {
      Serial.printf("[SCAN] Ignored duplicate scan of %s in current batch\n", ord.order_id);
    }
  }
}

static void handleKeypadPinSubmission(const char* pin) {
  if (authIsLockedOut()) {
    beepReject();
    Serial.printf("[AUTH] Blocked: keypad locked out (%lus left)\n",
                  (unsigned long)authLockoutRemainingSec());
    return;
  }

  // 1. Check Courier One-Time Delivery PIN first
  CachedOrder otpOrd;
  if (storageFindPendingByOtp(pin, &otpOrd)) {
    clearBatch();
    s_wBeforeG = scaleReadLiveGrams();
    addOrderToBatch(otpOrd);
    Serial.printf("[OTP] Courier OTP matched %s -> unlocking hatch\n", otpOrd.order_id);
    enterState(BoxState::DROP_OPEN, "Courier One-Time PIN matched");
    return;
  }

  // 2. Verify Homeowner Salted SHA-256 PIN
  uint32_t verifyUs = 0;
  PinAuthResult res = authVerifyHomeownerPin(pin, &verifyUs);
  if (res == PinAuthResult::OK) {
    storageEnqueueEvent("HOMEOWNER_PIN_UNLOCK", "", 0, 0, "Salted SHA-256 OK");
    Serial.printf("[AUTH] Homeowner PIN VERIFIED in %lu us -> USER_COLLECT\n",
                  (unsigned long)verifyUs);
    enterState(BoxState::USER_COLLECT, "Homeowner PIN verified");
  } else if (res == PinAuthResult::TRIGGERED_LOCKOUT) {
    enterState(BoxState::TAMPER_ALERT, "5 consecutive invalid PINs");
  } else {
    beepReject();
    flashRing(255, 60, 0, 700);
    char hdr[40];
    snprintf(hdr, sizeof(hdr), "WRONG PIN (%u/5 fails)", authGetFailedAttempts());
    drawHeader(hdr, UI_AMBER);
    drawIdlePinField("");
    Serial.printf("[AUTH] Wrong PIN (%u/5)\n", authGetFailedAttempts());
  }
}

// ----------------------------------------------------------------------------
// Public FSM API & Tick
// ----------------------------------------------------------------------------
void fsmInit(BoxDisplay* tft, Adafruit_NeoPixel* ring) {
  s_tft  = tft;
  s_ring = ring;
  s_hatchClosed = (digitalRead(PIN_HATCH_REED) == LOW);

  if (authIsLockedOut()) {
    enterState(BoxState::TAMPER_ALERT, "Lockout restored after reboot");
  } else {
    enterState(BoxState::IDLE, "System boot ready");
  }
}

BoxState fsmGetState() { return s_state; }

const char* fsmGetStateName(BoxState st) {
  switch (st) {
    case BoxState::IDLE:           return "IDLE";
    case BoxState::SESSION_BUILD:  return "SESSION_BUILD";
    case BoxState::DROP_OPEN:      return "DROP_OPEN";
    case BoxState::VERIFY_WEIGHT:  return "VERIFY_WEIGHT";
    case BoxState::PROOF_CAPTURE:  return "PROOF_CAPTURE";
    case BoxState::COD_QR_DISPLAY: return "COD_QR_DISPLAY";
    case BoxState::MISMATCH_HOLD:  return "MISMATCH_HOLD";
    case BoxState::USER_COLLECT:   return "USER_COLLECT";
    case BoxState::TAMPER_ALERT:   return "TAMPER_ALERT";
  }
  return "UNKNOWN";
}

void fsmCmdRemoteCodOverride() {
  if (s_state != BoxState::MISMATCH_HOLD) {
    Serial.println("[CMD] OVERRIDE ignored (not in MISMATCH_HOLD)");
    return;
  }
  for (uint8_t i = 0; i < s_batchCount; i++) {
    storageMarkOrderConsumed(s_batch[i].order_id);
  }
  storageEnqueueEvent("REMOTE_COD_OVERRIDE", s_batchIdsCsv,
                      static_cast<int32_t>(roundf(s_lastDeltaWG)),
                      s_batchCodTotal, "Homeowner approved mismatch");
  if (s_batchHasCod && s_batchCodTotal > 0) {
    enterState(BoxState::COD_QR_DISPLAY, "Homeowner REMOTE_COD_OVERRIDE");
  } else {
    enterState(BoxState::IDLE, "Homeowner approved prepaid override");
  }
}

void fsmCmdRemoteReopen() {
  if (s_state != BoxState::MISMATCH_HOLD) return;
  enterState(BoxState::DROP_OPEN, "Homeowner REMOTE_REOPEN");
}

void fsmCmdCodPaidAck() {
  if (s_state != BoxState::COD_QR_DISPLAY) return;
  storageEnqueueEvent("COD_PAID", s_batchIdsCsv,
                      static_cast<int32_t>(roundf(s_lastDeltaWG)),
                      s_batchCodTotal, "Digital COD settled via QR");
  beepOk();
  Serial.println("[COD QR] Payment settled confirmation received -> IDLE");
  enterState(BoxState::IDLE, "COD_PAID confirmed");
}

void fsmCmdRemoteUnlock() {
  if (s_state == BoxState::IDLE) {
    storageEnqueueEvent("REMOTE_UNLOCK", "", 0, 0, "Remote homeowner unlock");
    enterState(BoxState::USER_COLLECT, "REMOTE_UNLOCK command");
  }
}

void fsmCmdResetDisarm() {
  authResetLockout();
  noTone(PIN_BUZZER);
  enterState(BoxState::IDLE, "Manual disarm/reset");
}

void fsmTick() {
  uint32_t now = millis();

  // 0. Process thread-safe downlink commands pushed by Core 0 (MQTT -> Core 1 FSM)
  DownlinkCommand dlCmd;
  while (netPopDownlinkCommand(&dlCmd)) {
    switch (dlCmd.action) {
      case DownlinkAction::SYNC_ORDERS:
        storageUpsertOrder(dlCmd.order);
        Serial.printf("[FSM/Core1] Synced order %s (%s) into LittleFS!\n",
                      dlCmd.order.order_id, dlCmd.order.label);
        if (s_state == BoxState::IDLE) drawIdleFooter(s_dispGrams, s_dispFillPct);
        break;
      case DownlinkAction::SET_PIN_HASH:
        if (authSetSaltedHash(dlCmd.salt_hex, dlCmd.hash_hex)) {
          Serial.println("[FSM/Core1] Updated salted Homeowner PIN hash via MQTT!");
        }
        break;
      case DownlinkAction::REMOTE_UNLOCK:       fsmCmdRemoteUnlock();      break;
      case DownlinkAction::REMOTE_COD_OVERRIDE: fsmCmdRemoteCodOverride(); break;
      case DownlinkAction::REMOTE_REOPEN:       fsmCmdRemoteReopen();      break;
      case DownlinkAction::COD_PAID:            fsmCmdCodPaidAck();        break;
      default: break;
    }
  }

  // 1. Revert temporary RGB flashes
  if (s_ringRevertMs != 0 && deadlineReached(now, s_ringRevertMs)) {
    s_ringRevertMs = 0;
    setStateBaseRing();
  }

  // 2. Hatch Reed Switch edge detection
  bool hatchClosedNow = (digitalRead(PIN_HATCH_REED) == LOW);
  if (hatchClosedNow != s_hatchClosed) {
    s_hatchClosed = hatchClosedNow;
    tone(PIN_BUZZER, s_hatchClosed ? 1400 : 880, 70);
    Serial.printf("[DOOR] Hatch %s (state=%s)\n",
                  s_hatchClosed ? "CLOSED" : "OPENED", fsmGetStateName(s_state));

    if (s_state == BoxState::DROP_OPEN) {
      if (!s_hatchClosed) {
        s_sawHatchOpen = true;
        drawDropOpenScreen();
      } else if (s_sawHatchOpen) {
        enterState(BoxState::VERIFY_WEIGHT, "Hatch closed after parcel drop");
      }
    } else if (s_state == BoxState::USER_COLLECT) {
      if (!s_hatchClosed) {
        s_sawHatchOpen = true;
      } else if (s_sawHatchOpen) {
        float remG = scaleReadLiveGrams();
        uint8_t fill = sensorsReadBayFillPercent();
        bool empty = (remG < 30.0f);
        storageEnqueueEvent("PARCELS_COLLECTED", "", static_cast<int32_t>(roundf(remG)),
                            0, empty ? "Bay AVAILABLE (0g)" : "Bay still OCCUPIED");
        Serial.printf("[COLLECT] Homeowner closed hatch -> remaining=%.0fg, fill=%u%% -> %s\n",
                      remG, fill, empty ? "AVAILABLE" : "OCCUPIED");
        beepOk();
        enterState(BoxState::IDLE, "Homeowner parcel collection complete");
      }
    } else if (s_state == BoxState::IDLE) {
      drawIdleFooter(static_cast<int>(roundf(scaleReadLiveGrams())),
                     sensorsReadBayFillPercent());
    }
  }

  // 3. Keypad polling
  char key = keypadPollKey();
  if (key != '\0') {
    tone(PIN_BUZZER, 1250, 40);
    if (key == 'D') {
      fsmCmdResetDisarm();
      return;
    }

    if (s_state == BoxState::IDLE) {
      if (key >= '0' && key <= '9') {
        if (keypadAppendDigit(key)) drawIdlePinField(keypadGetMaskedBuffer());
      } else if (key == '*') {
        keypadClearBuffer();
        drawIdlePinField("");
      } else if (key == '#') {
        char pin[12];
        strncpy(pin, keypadGetBuffer(), sizeof(pin) - 1);
        pin[sizeof(pin) - 1] = '\0';
        keypadClearBuffer();
        if (pin[0] != '\0') handleKeypadPinSubmission(pin);
      } else if (key == 'A') {
        scaleTare();
        drawIdleFooter(0, sensorsReadBayFillPercent());
        Serial.println("[SCALE] Tared to 0g");
      }
    } else if (s_state == BoxState::SESSION_BUILD && key == '#') {
      enterState(BoxState::DROP_OPEN, "Courier pressed '#' to lock batch");
      return;
    } else if (s_state == BoxState::COD_QR_DISPLAY && key == '#') {
      Serial.println("[COD QR] Courier pressed '#' after scanning QR -> IDLE");
      enterState(BoxState::IDLE, "Courier dismissed COD QR");
      return;
    } else if (s_state == BoxState::MISMATCH_HOLD && key == '*') {
      storageEnqueueEvent("DELIVERY_DISPUTED", s_batchIdsCsv,
                          static_cast<int32_t>(roundf(s_lastDeltaWG)),
                          s_batchCodTotal, "Cancelled at keypad");
      enterState(BoxState::IDLE, "Mismatch cancelled (DISPUTED)");
      return;
    }
  }

  // 4. Barcode scanner & Serial shortcuts
  char barcode[64];
  if (scannerPollBarcode(barcode, sizeof(barcode))) {
    handleBarcodeInput(barcode);
  }

  char cmd = scannerPollTestCommand();
  if (cmd == 's') {
    storagePrintOrdersToSerial();
    authPrintStatusToSerial();
    storagePrintQueueToSerial();
  } else if (cmd == 'r') {
    storageResetSeedOrders();
    storageClearQueue();
    authResetLockout();
    Serial.println("[STORAGE] Restored Kasun's 2 default orders & cleared queue!");
    enterState(BoxState::IDLE, "Seed orders restored");
  } else if (cmd == '0') {
    fsmCmdResetDisarm();
  }

  // 5. State-specific timers & metrological execution
  switch (s_state) {
    case BoxState::SESSION_BUILD: {
      uint32_t rem = remainingSeconds(now, s_stateDeadline);
      if (rem != s_lastCountdown) {
        s_lastCountdown = rem;
        drawSessionBuildScreen(rem);
      }
      if (deadlineReached(now, s_stateDeadline)) {
        enterState(BoxState::DROP_OPEN, "4s batch timer expired");
      }
      break;
    }

    case BoxState::DROP_OPEN:
      if (!s_openReminderSent && deadlineReached(now, s_stateDeadline)) {
        s_openReminderSent = true;
        tone(PIN_BUZZER, 1000, 300);
        Serial.println("[REMINDER] Hatch has been open > 45s — please close hatch!");
      }
      break;

    case BoxState::VERIFY_WEIGHT:
      if (deadlineReached(now, s_stateDeadline)) {
        ScaleMeasurement m = scaleMeasureSettled(15);
        if (!m.sensor_ok || !m.stable) {
          Serial.printf("[SCALE] Unstable (spread=%.1fg) -> extending settle 500ms\n", m.spread_g);
          s_stateDeadline = now + 500UL;
          break;
        }
        s_lastDeltaWG = scaleComputeDelta(s_wBeforeG, m.weight_g);
        Serial.printf("[VERIFY] W_before=%.0fg, W_after=%.0fg -> dW=%.0fg (spread=%.1fg) vs [%.0f, %.0f]g\n",
                      s_wBeforeG, m.weight_g, s_lastDeltaWG, m.spread_g, s_wMinTotalG, s_wMaxTotalG);

        if (s_lastDeltaWG < -20.0f) {
          enterState(BoxState::TAMPER_ALERT, "Parcel theft detected (dW < -20g)!");
        } else if (s_lastDeltaWG >= s_wMinTotalG && s_lastDeltaWG <= s_wMaxTotalG) {
          enterState(BoxState::PROOF_CAPTURE, "Delta-weight PASSED metrological bounds");
        } else {
          enterState(BoxState::MISMATCH_HOLD, "Delta-weight OUT OF BOUNDS");
        }
      }
      break;

    case BoxState::COD_QR_DISPLAY: {
      uint32_t rem = remainingSeconds(now, s_stateDeadline);
      if (rem != s_lastCountdown) {
        s_lastCountdown = rem;
        qrUpdateCodCountdown(*s_tft, s_activeQr, rem);
      }
      if (deadlineReached(now, s_stateDeadline)) {
        enterState(BoxState::IDLE, "60s COD QR timeout");
      }
      break;
    }

    case BoxState::MISMATCH_HOLD: {
      uint32_t rem = remainingSeconds(now, s_stateDeadline);
      if (rem != s_lastCountdown && (rem % 5 == 0 || rem <= 5)) {
        s_lastCountdown = rem;
        drawMismatchScreen(rem);
      }
      if (deadlineReached(now, s_stateDeadline)) {
        storageEnqueueEvent("DELIVERY_DISPUTED", s_batchIdsCsv,
                            static_cast<int32_t>(roundf(s_lastDeltaWG)),
                            s_batchCodTotal, "60s mismatch timeout");
        enterState(BoxState::IDLE, "Mismatch timeout (DISPUTED)");
      }
      break;
    }

    case BoxState::TAMPER_ALERT: {
      uint32_t rem = remainingSeconds(now, s_stateDeadline);
      if (rem != s_lastCountdown && (rem % 5 == 0 || rem <= 5)) {
        s_lastCountdown = rem;
        drawTamperScreen(s_tamperReason, rem);
      }
      if (deadlineReached(now, s_stateDeadline)) {
        authResetLockout();
        enterState(BoxState::IDLE, "Tamper / lockout timeout expired");
      }
      break;
    }

    default:
      break;
  }

  // 6. Periodic background sensor refresh & Core 0 telemetry snapshot (every 200 ms)
  static uint32_t lastPollMs = 0;
  static uint16_t lastQueueShown = 0xFFFF;
  static bool     lastNetShown   = false;
  if (now - lastPollMs >= 200) {
    lastPollMs = now;

    int g = static_cast<int>(roundf(scaleReadLiveGrams()));
    uint8_t fill = sensorsReadBayFillPercent();

    TelemetrySnapshot snap;
    strncpy(snap.state, fsmGetStateName(s_state), sizeof(snap.state) - 1);
    snap.state[sizeof(snap.state) - 1] = '\0';
    snap.weight_g     = static_cast<float>(g);
    snap.fill_pct     = fill;
    snap.hatch_closed = s_hatchClosed;
    snap.batt_v       = netIsOfflineMode() ? 11.8f : 12.4f; // Reflects 3S UPS battery discharge during outage
    netUpdateTelemetrySnapshot(snap);

    uint16_t qNow = storageGetQueueCount();
    bool netNow   = netIsWifiConnected() || netIsMqttConnected();
    if (s_state == BoxState::IDLE || s_state == BoxState::DROP_OPEN || s_state == BoxState::USER_COLLECT) {
      if (abs(g - s_dispGrams) >= 3 || abs((int)fill - s_dispFillPct) >= 2 ||
          qNow != lastQueueShown || netNow != lastNetShown) {
        lastQueueShown = qNow;
        lastNetShown   = netNow;
        drawIdleFooter(g, fill);
      }
    }

    if (s_state != BoxState::TAMPER_ALERT) {
      ImuStatus imu = sensorsReadImu(2.20f);
      if (imu.shock_detected) {
        char msg[40];
        snprintf(msg, sizeof(msg), "MPU6050 Shock (%.2fg)", imu.accel_g);
        enterState(BoxState::TAMPER_ALERT, msg);
      }
    }
  }
}
