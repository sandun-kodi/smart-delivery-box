#include "hal_keypad.h"
#include "pins.h"
#include <Wire.h>

static const char KEY_MAP[4][4] = {
  {'1', '2', '3', 'A'},
  {'4', '5', '6', 'B'},
  {'7', '8', '9', 'C'},
  {'*', '0', '#', 'D'}
};

#if WOKWI_SIM
static const uint8_t ROW_PINS[4] = {PIN_KP_R1, PIN_KP_R2, PIN_KP_R3, PIN_KP_R4};
static const uint8_t COL_PINS[4] = {PIN_KP_C1, PIN_KP_C2, PIN_KP_C3, PIN_KP_C4};
#endif

static char     s_rawLastKey   = '\0';
static bool     s_keyHeld      = false;
static uint32_t s_lastScanMs   = 0;

static char     s_pinBuf[9]    = {0};
static char     s_maskBuf[9]   = {0};
static uint8_t  s_pinLen       = 0;

static char scanMatrixOnce() {
#if WOKWI_SIM
  for (uint8_t r = 0; r < 4; r++) {
    digitalWrite(ROW_PINS[r], LOW);
    delayMicroseconds(5);
    for (uint8_t c = 0; c < 4; c++) {
      if (digitalRead(COL_PINS[c]) == LOW) {
        digitalWrite(ROW_PINS[r], HIGH);
        return KEY_MAP[r][c];
      }
    }
    digitalWrite(ROW_PINS[r], HIGH);
  }
  return '\0';
#else
  // Real hardware: scan 4x4 keypad via PCF8574 I2C expander (P0..P3=Rows, P4..P7=Cols)
  for (uint8_t r = 0; r < 4; r++) {
    uint8_t outByte = 0xFF & ~(1 << r); // Pull one row LOW, keep cols HIGH (quasi-inputs)
    Wire.beginTransmission(I2C_ADDR_PCF8574);
    Wire.write(outByte);
    if (Wire.endTransmission() != 0) return '\0';

    if (Wire.requestFrom((uint8_t)I2C_ADDR_PCF8574, (uint8_t)1) == 1) {
      uint8_t inByte = Wire.read();
      for (uint8_t c = 0; c < 4; c++) {
        if ((inByte & (1 << (c + 4))) == 0) {
          return KEY_MAP[r][c];
        }
      }
    }
  }
  return '\0';
#endif
}

void keypadInit() {
#if WOKWI_SIM
  for (uint8_t r = 0; r < 4; r++) {
    pinMode(ROW_PINS[r], OUTPUT);
    digitalWrite(ROW_PINS[r], HIGH);
  }
  for (uint8_t c = 0; c < 4; c++) {
    pinMode(COL_PINS[c], INPUT_PULLUP);
  }
#else
  Wire.beginTransmission(I2C_ADDR_PCF8574);
  Wire.write(0xFF);
  Wire.endTransmission();
#endif
  keypadClearBuffer();
}

char keypadPollKey() {
  uint32_t now = millis();
  if (now - s_lastScanMs < 25) {
    return '\0'; // 40 Hz debounce window
  }
  s_lastScanMs = now;

  char k = scanMatrixOnce();
  if (k != '\0' && !s_keyHeld) {
    s_keyHeld = true;
    s_rawLastKey = k;
    return k;
  }
  if (k == '\0') {
    s_keyHeld = false;
    s_rawLastKey = '\0';
  }
  return '\0';
}

const char* keypadGetBuffer()       { return s_pinBuf; }
const char* keypadGetMaskedBuffer() { return s_maskBuf; }

void keypadClearBuffer() {
  s_pinLen = 0;
  s_pinBuf[0] = '\0';
  s_maskBuf[0] = '\0';
}

bool keypadAppendDigit(char digit) {
  if (digit < '0' || digit > '9' || s_pinLen >= 8) {
    return false;
  }
  s_pinBuf[s_pinLen]  = digit;
  s_maskBuf[s_pinLen] = '*';
  s_pinLen++;
  s_pinBuf[s_pinLen]  = '\0';
  s_maskBuf[s_pinLen] = '\0';
  return true;
}
