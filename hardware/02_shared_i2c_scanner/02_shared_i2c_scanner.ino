/*
 * CO3060 Smart Parcel Drop-Box — Benchtop Test #2 (EP-10)
 * Shared Hardware I2C0 Bus Scanner (GPIO 1 SDA / GPIO 2 SCL @ 400 kHz)
 *
 * Expected Devices on Shared I2C Bus:
 *   - 0x20 : PCF8574  (4x4 Weather-Sealed PIN Keypad Expander)
 *   - 0x29 : VL53L0X  (Laser Time-of-Flight Bay Fill Sensor)
 *   - 0x30 : OV2640   (Camera SCCB Control Interface — when XCLK active)
 *   - 0x68 : MPU6050  (6-Axis Tamper Shock / Pry Accelerometer)
 */

#include <Arduino.h>
#include <Wire.h>

#define PIN_I2C_SDA 1
#define PIN_I2C_SCL 2

static const char* identifyDevice(uint8_t addr) {
  switch (addr) {
    case 0x20: return "PCF8574 (4x4 Keypad Expander)";
    case 0x29: return "VL53L0X (Laser ToF Fill Sensor)";
    case 0x30: return "OV2640  (Camera SCCB)";
    case 0x68: return "MPU6050 (Tamper IMU)";
    default:   return "Unknown I2C Device";
  }
}

void setup() {
  Serial.begin(115200);
  delay(400);
  Serial.println("\n=== [TEST 02] Shared I2C0 Bus Scanner (GPIO 1/2) ===");
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 400000);
}

void loop() {
  int found = 0;
  bool hasPcf = false, hasTof = false, hasMpu = false;

  Serial.println("\nScanning I2C0 (0x08..0x77)...");
  for (uint8_t addr = 0x08; addr <= 0x77; addr++) {
    Wire.beginTransmission(addr);
    if (Wire.endTransmission() == 0) {
      Serial.printf("  [FOUND] 0x%02X -> %s\n", addr, identifyDevice(addr));
      found++;
      if (addr == 0x20) hasPcf = true;
      if (addr == 0x29) hasTof = true;
      if (addr == 0x68) hasMpu = true;
    }
  }

  Serial.printf("Total devices: %d | PCF8574=%s VL53L0X=%s MPU6050=%s\n",
                found,
                hasPcf ? "OK" : "MISSING",
                hasTof ? "OK" : "MISSING",
                hasMpu ? "OK" : "MISSING");
  delay(3000);
}
