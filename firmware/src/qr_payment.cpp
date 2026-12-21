#include "qr_payment.h"
#include <SHA2Builder.h>
#include <HMACBuilder.h>
#include <esp_system.h>
#include <string.h>

extern "C" {
  #include <qrcodegen.h>
}

// Device Identity & Provisioned Secret Key (shared with EP-06 Backend /pay/claim)
static const char* BOX_ID_STR         = "BOX-14";
static const char* DEVICE_HMAC_SECRET = "CO3060-BOX14-DEV-SECRET-2026";
static char        s_payHost[64]      = "pay.smartbox.lk";
static int         s_lastFooterY      = 266;

// UI Colors
#define QR_GREEN     0x1568
#define QR_NAVY      0x08A5
#define QR_SLATE     0x2188
#define QR_WHITE     0xFFFF
#define QR_BLACK     0x0000
#define QR_BG        0xF7BE

void qrSetPaymentHost(const char* host) {
  if (host && host[0] != '\0') {
    strncpy(s_payHost, host, sizeof(s_payHost) - 1);
    s_payHost[sizeof(s_payHost) - 1] = '\0';
  }
}

const char* qrGetPaymentHost() {
  return s_payHost;
}

bool qrBuildSignedCodToken(const char* batchRef,
                           uint32_t codLkr,
                           int32_t deltaWG,
                           CodPaymentToken* outToken) {
  if (!outToken || !batchRef || batchRef[0] == '\0') return false;
  memset(outToken, 0, sizeof(CodPaymentToken));

  strncpy(outToken->box_id, BOX_ID_STR, sizeof(outToken->box_id) - 1);
  strncpy(outToken->batch_ref, batchRef, sizeof(outToken->batch_ref) - 1);
  outToken->cod_lkr   = codLkr;
  outToken->delta_w_g = deltaWG;
  outToken->ts        = millis() / 1000UL; // Replaced with NTP unix epoch once online in EP-07

  // Hardware-TRNG 32-bit nonce (8 hex chars) to prevent QR screenshot double-claim replay
  uint32_t r = esp_random();
  snprintf(outToken->nonce, sizeof(outToken->nonce), "%08lx", (unsigned long)r);

  // Canonical message signed with HMAC-SHA256: "b|o|a|w|t|n"
  char canonical[128];
  snprintf(canonical, sizeof(canonical), "%s|%s|%lu|%ld|%lu|%s",
           outToken->box_id,
           outToken->batch_ref,
           (unsigned long)outToken->cod_lkr,
           (long)outToken->delta_w_g,
           (unsigned long)outToken->ts,
           outToken->nonce);

  SHA256Builder sha;
  HMACBuilder hmac(&sha);
  hmac.setKey(DEVICE_HMAC_SECRET);
  hmac.begin();
  hmac.add(reinterpret_cast<const uint8_t*>(canonical), strlen(canonical));
  hmac.calculate();

  char fullHex[65] = {0};
  hmac.getChars(fullHex);
  // Truncate to 16 hex chars (64-bit MAC) so URL stays compact (~108 chars -> QR Version 6)
  memcpy(outToken->hmac_hex, fullHex, 16);
  outToken->hmac_hex[16] = '\0';

  int written = snprintf(outToken->url, sizeof(outToken->url),
                         "http://%s/pay/claim?b=%s&o=%s&a=%lu&w=%ld&t=%lu&n=%s&s=%s",
                         s_payHost,
                         outToken->box_id,
                         outToken->batch_ref,
                         (unsigned long)outToken->cod_lkr,
                         (long)outToken->delta_w_g,
                         (unsigned long)outToken->ts,
                         outToken->nonce,
                         outToken->hmac_hex);

  if (written < 0 || static_cast<size_t>(written) >= sizeof(outToken->url)) {
    return false;
  }
  return true;
}

bool qrRenderCodScreen(Adafruit_ILI9341& tft,
                       const CodPaymentToken& token,
                       uint32_t remainingSec) {
  // Static buffers keep ~3 KB off the task stack (safe for FreeRTOS tasks!)
  static uint8_t qrcode[qrcodegen_BUFFER_LEN_FOR_VERSION(10)];
  static uint8_t tempBuf[qrcodegen_BUFFER_LEN_FOR_VERSION(10)];

  bool ok = qrcodegen_encodeText(token.url,
                                 tempBuf,
                                 qrcode,
                                 qrcodegen_Ecc_MEDIUM,
                                 qrcodegen_VERSION_MIN,
                                 10,
                                 qrcodegen_Mask_AUTO,
                                 true);
  if (!ok) {
    Serial.println("[QR] ERROR: Failed to encode COD Payment QR!");
    return false;
  }

  int qrSize = qrcodegen_getSize(qrcode);
  // Fit QR + generous white quiet zone inside 220x210 area on 240x320 display
  int modulePx = 196 / qrSize;
  if (modulePx < 2) modulePx = 2;
  if (modulePx > 5) modulePx = 5;

  int qrDrawPx = qrSize * modulePx;
  int quietPx  = modulePx * 3;
  int cardSize = qrDrawPx + (quietPx * 2);
  if (cardSize > 224) cardSize = 224;

  int cardX = (240 - cardSize) / 2;
  int cardY = 44;
  int qrX   = (240 - qrDrawPx) / 2;
  int qrY   = cardY + (cardSize - qrDrawPx) / 2;

  // 1. Clean background + Green Verified Header
  tft.fillScreen(QR_BG);
  tft.fillRect(0, 0, 240, 38, QR_GREEN);
  tft.setTextColor(QR_WHITE);
  tft.setTextSize(1);
  tft.setCursor(24, 8);
  tft.print("DELIVERY VERIFIED - COD QR");
  tft.setCursor(34, 22);
  tft.print("SCAN WITH PHONE TO SETTLE");

  // 2. Pure white quiet-zone card + sharp black QR modules
  tft.fillRoundRect(cardX, cardY, cardSize, cardSize, 4, QR_WHITE);
  tft.drawRoundRect(cardX, cardY, cardSize, cardSize, 4, QR_GREEN);

  for (int y = 0; y < qrSize; y++) {
    for (int x = 0; x < qrSize; x++) {
      if (qrcodegen_getModule(qrcode, x, y)) {
        tft.fillRect(qrX + (x * modulePx),
                     qrY + (y * modulePx),
                     modulePx,
                     modulePx,
                     QR_BLACK);
      }
    }
  }

  // 3. Bottom Payment Summary & Countdown Bar
  int footerY = cardY + cardSize + 6;
  if (footerY > 266) footerY = 266;
  s_lastFooterY = footerY;
  tft.fillRect(0, footerY, 240, 320 - footerY, QR_SLATE);

  tft.setTextColor(QR_WHITE);
  tft.setTextSize(2);
  tft.setCursor(10, footerY + 6);
  tft.printf("COD: %lu LKR", (unsigned long)token.cod_lkr);

  qrUpdateCodCountdown(tft, token, remainingSec);

  Serial.printf("[QR] Rendered %dx%d QR (scale=%dpx) | URL (%u chars):\n  %s\n",
                qrSize, qrSize, modulePx, (unsigned)strlen(token.url), token.url);
  return true;
}

void qrUpdateCodCountdown(Adafruit_ILI9341& tft,
                          const CodPaymentToken& token,
                          uint32_t remainingSec) {
  tft.fillRect(0, s_lastFooterY + 24, 240, 22, QR_SLATE);
  tft.setTextSize(1);
  tft.setTextColor(0xBDF7);
  tft.setCursor(10, s_lastFooterY + 28);
  tft.printf("Weight: %+ldg | # Done (%lus)",
             (long)token.delta_w_g, (unsigned long)remainingSec);
}
