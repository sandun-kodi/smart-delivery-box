#pragma once
#include <Arduino.h>

// Tamper IMU (MPU6050 0x68) & Bay Clearance Fill % Sensor (HC-SR04 in Sim / VL53L0X on real box)
struct ImuStatus {
  float accel_g;        // Total 3D acceleration vector magnitude (1.00 g at rest)
  bool  shock_detected; // True when accel_g > 2.20 g
  bool  sensor_ok;
};

void      sensorsInit();
ImuStatus sensorsReadImu(float shockThresholdG = 2.20f);
uint8_t   sensorsReadBayFillPercent(float* outDistanceCm = nullptr);
