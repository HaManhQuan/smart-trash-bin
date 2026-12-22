#include "fill_logic.h"

namespace fill {

namespace {

float clampPct(float v) {
  if (v < 0) return 0;
  if (v > 100) return 100;
  return v;
}

Level rawLevel(const Config& c, float vol) {
  if (vol < c.levelBounds[0]) return Level::EMPTY;
  if (vol < c.levelBounds[1]) return Level::LOW_;
  if (vol < c.levelBounds[2]) return Level::MEDIUM;
  return Level::HIGH_;
}

// Lower bound (in %) of a non-FULL level.
float lowerBound(const Config& c, Level l) {
  switch (l) {
    case Level::LOW_: return c.levelBounds[0];
    case Level::MEDIUM: return c.levelBounds[1];
    case Level::HIGH_: return c.levelBounds[2];
    default: return 0;
  }
}

Size sizeOf(const Config& c, float delta) {
  if (delta >= c.depositBulky) return Size::BULKY;
  if (delta >= c.depositMedium) return Size::MEDIUM;
  if (delta >= c.depositMin) return Size::SMALL;
  return Size::LIGHT;
}

}  // namespace

Estimator::Estimator(const Config& cfg) : cfg_(cfg) {}

float Estimator::pointFill(uint8_t i, float d) const {
  float span = cfg_.emptyCm[i] - cfg_.fullCm;
  if (span <= 0) return 0;
  return clampPct((cfg_.emptyCm[i] - d) / span * 100.0f);
}

Level Estimator::classify(float vol) {
  Level raw = rawLevel(cfg_, vol);
  if (level_ == Level::UNKNOWN || level_ == Level::FULL || raw >= level_) return raw;
  // Going down: only when clearly below the current level's lower bound.
  if (vol < lowerBound(cfg_, level_) - cfg_.levelHyst) return raw;
  return level_;
}

void Estimator::calibrateEmpty(const Measurement& m) {
  for (uint8_t i = 0; i < 2; i++) {
    float d = m.distanceCm[i];
    if (d > cfg_.fullCm && d <= cfg_.maxValidCm) cfg_.emptyCm[i] = d;
  }
  hasBaseline_ = false;
  hint_ = Hint::NONE;
  lastWasBulky_ = false;
  fullCount_ = 0;
  level_ = Level::UNKNOWN;
}

uint8_t Estimator::update(const Measurement& m, LidCycle cycle, Result& out, Event* events) {
  uint8_t n = 0;
  auto push = [&](EventType t, float value, Size s = Size::LIGHT, uint8_t sensor = 0) {
    if (n < kMaxEvents) events[n++] = Event{t, value, s, sensor};
  };

  // 1. Per-point fill and sensor health.
  float sum = 0, peak = -1;
  uint8_t count = 0;
  for (uint8_t i = 0; i < 2; i++) {
    float d = m.distanceCm[i];
    bool ok = d > 0 && d <= cfg_.maxValidCm;
    if (ok) {
      invalidCount_[i] = 0;
      if (faulty_[i]) {
        faulty_[i] = false;
        push(EventType::SENSOR_OK, 0, Size::LIGHT, i);
      }
      out.fill[i] = pointFill(i, d);
      sum += out.fill[i];
      if (out.fill[i] > peak) peak = out.fill[i];
      count++;
    } else {
      out.fill[i] = -1;
      if (invalidCount_[i] < 255) invalidCount_[i]++;
      if (!faulty_[i] && invalidCount_[i] >= cfg_.faultAfter) {
        faulty_[i] = true;
        push(EventType::SENSOR_FAULT, 0, Size::LIGHT, i);
      }
    }
  }

  if (count == 0) {
    out.valid = false;
    out.avg = out.peak = out.vol = 0;
    out.level = level_;
    out.hint = hint_;
    return n;
  }

  out.valid = true;
  out.avg = sum / count;
  out.peak = peak;
  out.vol = cfg_.alpha * out.avg + (1.0f - cfg_.alpha) * out.peak;
  float vol = out.vol;

  // 2. Events from the change since the previous measurement.
  if (!hasBaseline_) {
    hasBaseline_ = true;
    baseline_ = vol;
  } else {
    float delta = vol - baseline_;
    if (-delta >= cfg_.emptiedDrop && vol <= cfg_.emptiedMax) {
      push(EventType::EMPTIED, vol);
      hint_ = Hint::NONE;
      lastWasBulky_ = false;
      baseline_ = vol;
    } else if (cycle == LidCycle::PERSON || (cycle == LidCycle::REMOTE && delta >= cfg_.depositMin)) {
      float d = delta > 0 ? delta : 0;
      Size s = sizeOf(cfg_, d);
      push(EventType::DEPOSIT, d, s);
      lastWasBulky_ = (s == Size::BULKY);
      if (lastWasBulky_ && vol >= cfg_.compressMinVol) hint_ = Hint::COMPRESS;
      baseline_ = vol;
    } else if (cycle == LidCycle::NONE) {
      // Lid stayed closed: keep the old baseline so slow sinking accumulates.
      if (-delta >= cfg_.settleMin) {
        push(EventType::SETTLED, -delta);
        // A bulky item that keeps sinking is compressible.
        if (lastWasBulky_ && vol >= cfg_.compressMinVol) hint_ = Hint::COMPRESS;
        baseline_ = vol;
      } else if (delta >= cfg_.settleMin) {
        baseline_ = vol;  // bag shifted / noise; re-anchor silently
      }
    } else {
      baseline_ = vol;  // remote open with no visible change
    }
  }

  // 3. Hint: uneven pile wins, compress stays while the bin is still quite full.
  if (out.peak - out.avg >= cfg_.unevenDiff && out.peak >= cfg_.unevenMinPeak) {
    hint_ = Hint::LEVEL;
  } else if (hint_ == Hint::LEVEL || vol < cfg_.compressMinVol) {
    hint_ = Hint::NONE;
  }

  // 4. Level with FULL confirmation and hysteresis.
  // An uneven pile is a "level it" hint, not FULL: then FULL is decided on the average only.
  float fullMetric = (hint_ == Hint::LEVEL) ? out.avg : vol;
  fullCount_ = (fullMetric >= cfg_.fullOn) ? (fullCount_ < 255 ? fullCount_ + 1 : 255) : 0;
  if (level_ == Level::FULL) {
    if (fullMetric <= cfg_.fullOff) {
      level_ = rawLevel(cfg_, vol);
      push(EventType::FULL_OFF, vol);
    }
  } else if (fullCount_ >= cfg_.fullConfirm) {
    level_ = Level::FULL;
    push(EventType::FULL_ON, vol);
  } else {
    level_ = classify(vol);
  }

  out.level = level_;
  out.hint = hint_;
  return n;
}

const char* levelName(Level l) {
  switch (l) {
    case Level::EMPTY: return "EMPTY";
    case Level::LOW_: return "LOW";
    case Level::MEDIUM: return "MEDIUM";
    case Level::HIGH_: return "HIGH";
    case Level::FULL: return "FULL";
    default: return "UNKNOWN";
  }
}

const char* sizeName(Size s) {
  switch (s) {
    case Size::SMALL: return "small";
    case Size::MEDIUM: return "medium";
    case Size::BULKY: return "bulky";
    default: return "light";
  }
}

const char* hintName(Hint h) {
  switch (h) {
    case Hint::LEVEL: return "level";
    case Hint::COMPRESS: return "compress";
    default: return "none";
  }
}

const char* eventName(EventType t) {
  switch (t) {
    case EventType::DEPOSIT: return "deposit";
    case EventType::EMPTIED: return "emptied";
    case EventType::SETTLED: return "settled";
    case EventType::FULL_ON: return "full";
    case EventType::FULL_OFF: return "full_cleared";
    case EventType::SENSOR_FAULT: return "sensor_fault";
    case EventType::SENSOR_OK: return "sensor_ok";
  }
  return "unknown";
}

}  // namespace fill
