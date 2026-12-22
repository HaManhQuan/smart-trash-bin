#pragma once

#include <Arduino.h>

#include "config.h"
#include "fill_logic.h"
#include "ultrasonic.h"

// Non-blocking measurement of the two level sensors (outline 6.3): LEVEL_SAMPLES pings per sensor,
// sensors pinged alternately with LEVEL_SAMPLE_GAP_MS between pings, median of valid samples.
class LevelSampler {
 public:
  LevelSampler(Ultrasonic& a, Ultrasonic& b) : sensors_{&a, &b} {}

  void start(uint32_t now) {
    running_ = true;
    index_ = 0;
    count_[0] = count_[1] = 0;
    lastPing_ = now - LEVEL_SAMPLE_GAP_MS;
  }
  void abort() { running_ = false; }
  bool running() const { return running_; }

  // Returns true once, when the measurement is complete; `out` then holds the medians.
  bool tick(uint32_t now, fill::Measurement& out) {
    if (!running_ || now - lastPing_ < LEVEL_SAMPLE_GAP_MS) return false;
    lastPing_ = now;
    uint8_t s = index_ % 2;
    float d = sensors_[s]->readCm(ULTRASONIC_TIMEOUT_US);
    if (d > 0) samples_[s][count_[s]++] = d;
    if (++index_ < 2 * LEVEL_SAMPLES) return false;
    running_ = false;
    for (uint8_t i = 0; i < 2; i++) out.distanceCm[i] = median(samples_[i], count_[i]);
    return true;
  }

 private:
  static float median(float* v, uint8_t n) {
    if (n < LEVEL_MIN_VALID) return -1;
    for (uint8_t i = 1; i < n; i++)  // insertion sort, n <= 5
      for (uint8_t j = i; j > 0 && v[j - 1] > v[j]; j--) {
        float t = v[j];
        v[j] = v[j - 1];
        v[j - 1] = t;
      }
    return (n % 2) ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2.0f;
  }

  Ultrasonic* sensors_[2];
  float samples_[2][LEVEL_SAMPLES];
  uint8_t count_[2] = {0, 0};
  uint8_t index_ = 0;
  bool running_ = false;
  uint32_t lastPing_ = 0;
};
