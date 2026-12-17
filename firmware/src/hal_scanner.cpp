#include "hal_scanner.h"
#include "pins.h"
#include <string.h>

static char     s_lineBuf[64];
static uint8_t  s_lineLen       = 0;
static uint32_t s_lastCharMs    = 0;
static char     s_readyBarcode[64] = {0};
static bool     s_hasBarcode    = false;
static char     s_pendingCmd    = '\0';

static void finalizeLine() {
  if (s_lineLen == 0) return;
  s_lineBuf[s_lineLen] = '\0';

  // Trim leading/trailing spaces
  char* start = s_lineBuf;
  while (*start == ' ' || *start == '\t') start++;
  size_t len = strlen(start);
  while (len > 0 && (start[len - 1] == ' ' || start[len - 1] == '\t')) {
    start[--len] = '\0';
  }

  if (len == 1) {
    // Single-character diagnostic command ('0','1','2','3','w','p')
    s_pendingCmd = start[0];
  } else if (len >= 3) {
    strncpy(s_readyBarcode, start, sizeof(s_readyBarcode) - 1);
    s_readyBarcode[sizeof(s_readyBarcode) - 1] = '\0';
    s_hasBarcode = true;
  }
  s_lineLen = 0;
}

static void consumeStream(Stream& port) {
  while (port.available() > 0) {
    char c = static_cast<char>(port.read());
    s_lastCharMs = millis();
    if (c == '\r' || c == '\n') {
      finalizeLine();
    } else if (c >= 32 && c <= 126) {
      if (s_lineLen < sizeof(s_lineBuf) - 1) {
        s_lineBuf[s_lineLen++] = c;
      }
    }
  }
}

void scannerInit(uint32_t baudRate) {
  Serial1.begin(baudRate, SERIAL_8N1, PIN_SCANNER_RX, PIN_SCANNER_TX);
  s_lineLen = 0;
  s_hasBarcode = false;
  s_pendingCmd = '\0';
}

static void pumpScannerStreams() {
  consumeStream(Serial1);
#if WOKWI_SIM
  consumeStream(Serial);
#endif
  // Also auto-flush if user typed in a terminal without newline after 120 ms idle
  if (s_lineLen > 0 && (millis() - s_lastCharMs > 120)) {
    finalizeLine();
  }
}

bool scannerPollBarcode(char* outBarcode, size_t maxLen) {
  pumpScannerStreams();
  if (!s_hasBarcode) return false;

  strncpy(outBarcode, s_readyBarcode, maxLen - 1);
  outBarcode[maxLen - 1] = '\0';
  s_hasBarcode = false;
  return true;
}

char scannerPollTestCommand() {
  pumpScannerStreams();
  char cmd = s_pendingCmd;
  s_pendingCmd = '\0';
  return cmd;
}
