/*
 * CO3060 Smart Parcel Drop-Box — Benchtop Test #3 (EP-10)
 * 2.0" ST7789 IPS Display (SPI2) & Real Phone COD QR Scan Verification
 *
 * Wiring (Frozen SPI2 Map):
 *   SCK=21, MOSI=14, CS=47, DC=48, RST=-1 (board reset)
 *
 * Pass Criteria:
 *   1. Crisp 240x320 IPS portrait UI with white quiet-zone QR card
 *   2. Real smartphone camera decodes the signed /pay/claim URL in < 1 second
 */

#include <Arduino.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <HMACBuilder.h>
#include <SHA2Builder.h>

extern "C" {
  #include <qrcodegen.h>
}

#define PIN_TFT_MOSI 14
#define PIN_TFT_SCK  21
#define PIN_TFT_CS   47
#define PIN_TFT_DC   48
#define PIN_TFT_RST  -1

// Replace with your PC's LAN IP from GET /api/pay/lan-info for live phone scan test
static const char* TEST_PAY_HOST = "192.168.1.10:8000";
static const char* TEST_SECRET   = "CO3060-BOX14-DEV-SECRET-2026";

Adafruit_ST7789 tft(&SPI, PIN_TFT_CS, PIN_TFT_DC, PIN_TFT_RST);

void setup() {
  Serial.begin(115200);
  delay(400);
  Serial.println("\n=== [TEST 03] ST7789 IPS + Real Smartphone QR Scan Test ===");

  SPI.begin(PIN_TFT_SCK, -1, PIN_TFT_MOSI, PIN_TFT_CS);
  tft.init(240, 320);
  tft.setRotation(0);

  const char* msg = "BOX-14|DEX-LK-884199|12500|1150|1760000000|ab12cd34";
  char fullHex[65] = {0};
  SHA256Builder sha;
  HMACBuilder hmac(&sha);
  hmac.setKey(TEST_SECRET);
  hmac.begin();
  hmac.add(reinterpret_cast<const uint8_t*>(msg), strlen(msg));
  hmac.calculate();
  hmac.getChars(fullHex);
  char sig16[17] = {0};
  memcpy(sig16, fullHex, 16);

  char url[220];
  snprintf(url, sizeof(url),
           "http://%s/pay/claim?b=BOX-14&o=DEX-LK-884199&a=12500&w=1150&t=1760000000&n=ab12cd34&s=%s",
           TEST_PAY_HOST, sig16);

  static uint8_t qrcode[qrcodegen_BUFFER_LEN_FOR_VERSION(10)];
  static uint8_t tempBuf[qrcodegen_BUFFER_LEN_FOR_VERSION(10)];
  bool ok = qrcodegen_encodeText(url, tempBuf, qrcode, qrcodegen_Ecc_MEDIUM, 1, 10, qrcodegen_Mask_AUTO, true);
  if (!ok) {
    Serial.println("[FAIL] QR encoding failed!");
    return;
  }

  int qrSize   = qrcodegen_getSize(qrcode);
  int modulePx = max(2, min(5, 196 / qrSize));
  int qrDrawPx = qrSize * modulePx;
  int cardSize = min(224, qrDrawPx + modulePx * 6);
  int cardX    = (240 - cardSize) / 2;
  int cardY    = 44;
  int qrX      = (240 - qrDrawPx) / 2;
  int qrY      = cardY + (cardSize - qrDrawPx) / 2;

  tft.fillScreen(0xF7BE);
  tft.fillRect(0, 0, 240, 38, 0x1568);
  tft.setTextColor(0xFFFF);
  tft.setTextSize(1);
  tft.setCursor(22, 14);
  tft.print("ST7789 BENCHTOP QR SCAN TEST");

  tft.fillRoundRect(cardX, cardY, cardSize, cardSize, 4, 0xFFFF);
  for (int y = 0; y < qrSize; y++) {
    for (int x = 0; x < qrSize; x++) {
      if (qrcodegen_getModule(qrcode, x, y)) {
        tft.fillRect(qrX + x * modulePx, qrY + y * modulePx, modulePx, modulePx, 0x0000);
      }
    }
  }

  Serial.printf("[PASS] Rendered %dx%d QR on ST7789. Scan with phone:\n  %s\n", qrSize, qrSize, url);
}

void loop() {
  delay(5000);
}
