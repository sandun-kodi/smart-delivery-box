#pragma once
#include <Arduino.h>

// GM65 Optical Barcode Scanner HAL
// - Real hardware: reads ASCII lines from Serial1 (UART1: RX=44, TX=43)
// - Wokwi Sim: also reads ASCII lines typed into USB Serial Monitor!
void scannerInit(uint32_t baudRate = 115200);
bool scannerPollBarcode(char* outBarcode, size_t maxLen);
char scannerPollTestCommand(); // Returns single-char debug shortcuts ('0','1','2','3','w','p') or '\0'
