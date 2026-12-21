#include "hal_sensors.h"
#include "pins.h"
#include <Wire.h>
#include <math.h>
#if !WOKWI_SIM
#include <Adafruit_VL53L0X.h>
static Adafruit_VL53L0X s_tof;
static bool             s_tofOk = false;
#endif

static bool s_mpuOk = false;
static uint8_t s_lastFillPct = 0;
static float   s_lastDistCm  = 30.0f;

// Parcel bay interior height is 30 cm (empty floor = 30 cm -> 0% full; <= 3 cm -> 100% full)
static const float BAY_EMPTY_CM = 30.0f;
static const float BAY_FULL_CM  = 3.0f;

static void mpuWriteReg(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(I2C_ADDR_MPU6050);
  Wire.write(reg);
  Wire.write(val);
  Wire.endTransmission();
}

void sensorsInit() {
  // Start shared I2C bus on GPIO 1 (SDA) and GPIO 2 (SCL)
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 400000);

  // Wake MPU6050 (PWR_MGMT_1 = 0x6B -> 0x00) and set +/-8g range (ACCEL_CONFIG = 0x1C -> 0x10)
  // Using +/-8g (4096 LSB/g) prevents clipping at 2.0g so shocks > 2.2g read accurately!
  Wire.beginTransmission(I2C_ADDR_MPU6050);
  s_mpuOk = (Wire.endTransmission() == 0);
  if (s_mpuOk) {
    mpuWriteReg(0x6B, 0x00);
    mpuWriteReg(0x1C, 0x10);
  }

#if WOKWI_SIM
  pinMode(PIN_SIM_TRIG, OUTPUT);
  pinMode(PIN_SIM_ECHO, INPUT);
  digitalWrite(PIN_SIM_TRIG, LOW);
#else
  s_tofOk = s_tof.begin(I2C_ADDR_VL53L0X, false, &Wire);
  Serial.printf("[SENSORS] VL53L0X Laser ToF (0x29): %s\n", s_tofOk ? "OK" : "NOT FOUND");
#endif
}

ImuStatus sensorsReadImu(float shockThresholdG) {
  ImuStatus st = {1.0f, false, s_mpuOk};
  if (!s_mpuOk) return st;

  Wire.beginTransmission(I2C_ADDR_MPU6050);
  Wire.write(0x3B); // ACCEL_XOUT_H
  if (Wire.endTransmission(false) != 0) {
    st.sensor_ok = false;
    return st;
  }

  if (Wire.requestFrom((uint8_t)I2C_ADDR_MPU6050, (uint8_t)6) != 6) {
    st.sensor_ok = false;
    return st;
  }

  int16_t rawX = (Wire.read() << 8) | Wire.read();
  int16_t rawY = (Wire.read() << 8) | Wire.read();
  int16_t rawZ = (Wire.read() << 8) | Wire.read();

  // At +/-8g full scale, sensitivity is 4096.0 LSB/g
  float ax = rawX / 4096.0f;
  float ay = rawY / 4096.0f;
  float az = rawZ / 4096.0f;

  st.accel_g = sqrtf(ax * ax + ay * ay + az * az);
  st.shock_detected = (st.accel_g > shockThresholdG);
  return st;
}

uint8_t sensorsReadBayFillPercent(float* outDistanceCm) {
#if WOKWI_SIM
  digitalWrite(PIN_SIM_TRIG, LOW);
  delayMicroseconds(2);
  digitalWrite(PIN_SIM_TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(PIN_SIM_TRIG, LOW);

  unsigned long durUs = pulseIn(PIN_SIM_ECHO, HIGH, 18000UL);
  if (durUs > 0) {
    s_lastDistCm = (durUs * 0.0343f) * 0.5f;
  }
#else
  if (s_tofOk) {
    VL53L0X_RangingMeasurementData_t measure;
    s_tof.rangingTest(&measure, false);
    if (measure.RangeStatus != 4 && measure.RangeMilliMeter > 0) {
      s_lastDistCm = measure.RangeMilliMeter / 10.0f;
    }
  }
#endif

  float clamped = s_lastDistCm;
  if (clamped >= BAY_EMPTY_CM) {
    s_lastFillPct = 0;
  } else if (clamped <= BAY_FULL_CM) {
    s_lastFillPct = 100;
  } else {
    float ratio = (BAY_EMPTY_CM - clamped) / (BAY_EMPTY_CM - BAY_FULL_CM);
    s_lastFillPct = static_cast<uint8_t>(ratio * 100.0f + 0.5f);
  }

  if (outDistanceCm) {
    *outDistanceCm = s_lastDistCm;
  }
  return s_lastFillPct;
}
