#pragma once
#include <Arduino.h>

// Non-blocking 4x4 Matrix Keypad HAL (Direct GPIO in Wokwi; PCF8574 I2C on real box)
void        keypadInit();
char        keypadPollKey();          // Returns '\0' if no new key press
const char* keypadGetBuffer();        // Current typed digits (e.g. "258036")
const char* keypadGetMaskedBuffer();  // Masked display string (e.g. "******")
void        keypadClearBuffer();
bool        keypadAppendDigit(char digit); // Appends '0'-'9' up to 8 digits
