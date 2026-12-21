/*
 * CO3060 Smart Parcel Drop-Box — Benchtop Test #4 (EP-10)
 * GM65 Optical Barcode Scanner (UART1 on GPIO 43 TX / GPIO 44 RX)
 *
 * Pass Criteria:
 *   1. Point GM65 (Auto-Induction mode) at any real Daraz shipping barcode
 *   2. Tracking ID prints cleanly on Serial Monitor with a confirmation beep
 *   Note: GM65 factory default baud is 9600 (can be upgraded to 115200 via config QR).
 */

#include <Arduino.h>

#define PIN_SCANNER_TX 43
#define PIN_SCANNER_RX 44
#define PIN_BUZZER     45

static const uint32_t GM65_BAUD = 9600;
static char   s_buf[80];
static size_t s_len = 0;

void setup() {
  Serial.begin(115200);
  delay(400);
  pinMode(PIN_BUZZER, OUTPUT);

  Serial1.begin(GM65_BAUD, SERIAL_8N1, PIN_SCANNER_RX, PIN_SCANNER_TX);
  Serial.println("\n=== [TEST 04] GM65 UART1 Barcode Scanner Test ===");
  Serial.printf("Listening on UART1 (RX=%d, TX=%d @ %lu baud). Scan a Daraz label...\n",
                PIN_SCANNER_RX, PIN_SCANNER_TX, (unsigned long)GM65_BAUD);
}

void loop() {
  while (Serial1.available() > 0) {
    char c = static_cast<char>(Serial1.read());
    if (c == '\r' || c == '\n') {
      if (s_len >= 3) {
        s_buf[s_len] = '\0';
        Serial.printf("[PASS] Scanned Barcode (%u chars): '%s'\n", (unsigned)s_len, s_buf);
        tone(PIN_BUZZER, 1800, 90);
      }
      s_len = 0;
    } else if (c >= 32 && c <= 126 && s_len < sizeof(s_buf) - 1) {
      s_buf[s_len++] = c;
    }
  }
}
