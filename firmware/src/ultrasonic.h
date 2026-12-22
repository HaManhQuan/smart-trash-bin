#pragma once

#include <Arduino.h>

// HC-SR04: 10 us trigger pulse, echo width = round-trip time. d = v * t / 2, v = 343 m/s.
class Ultrasonic {
 public:
  Ultrasonic(uint8_t trig, uint8_t echo) : trig_(trig), echo_(echo) {}

  void begin() {
    pinMode(trig_, OUTPUT);
    digitalWrite(trig_, LOW);
    pinMode(echo_, INPUT);
  }

  // Distance in cm, or -1 when no echo came back (timeout, out of range, sensor fault).
  float readCm(uint32_t timeoutUs) {
    digitalWrite(trig_, LOW);
    delayMicroseconds(2);
    digitalWrite(trig_, HIGH);
    delayMicroseconds(10);
    digitalWrite(trig_, LOW);
    unsigned long us = pulseIn(echo_, HIGH, timeoutUs);
    if (us == 0) return -1;
    return us * 0.0343f / 2.0f;
  }

 private:
  uint8_t trig_, echo_;
};
