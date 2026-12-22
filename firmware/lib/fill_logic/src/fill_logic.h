// Fill-level logic for the smart trash bin.
// Pure C++ (no Arduino headers) so it runs on the ESP32 and in native unit tests.
// The Python reference implementation in tools/fill_algorithm.py mirrors this file.
#pragma once

#include <stdint.h>

namespace fill {

enum class Level : uint8_t { UNKNOWN, EMPTY, LOW_, MEDIUM, HIGH_, FULL };
enum class Size : uint8_t { LIGHT, SMALL, MEDIUM, BULKY };
enum class Hint : uint8_t { NONE, LEVEL, COMPRESS };

enum class EventType : uint8_t {
  DEPOSIT,       // one item dropped in (value = delta %, size)
  EMPTIED,       // bin emptied / bag replaced
  SETTLED,       // level sank while the lid stayed closed (value = delta %)
  FULL_ON,       // bin became FULL
  FULL_OFF,      // bin no longer FULL
  SENSOR_FAULT,  // a level sensor stopped returning valid readings (sensor = 0 or 1)
  SENSOR_OK      // a faulty level sensor recovered
};

struct Config {
  float emptyCm[2] = {30.0f, 30.0f};  // distance sensor -> bottom (per sensor, calibrated)
  float fullCm = 5.0f;                // distance sensor -> surface when "full"
  float maxValidCm = 45.0f;           // readings farther than this are rejected
  float alpha = 0.5f;                 // f_vol = alpha * avg + (1 - alpha) * peak

  float fullOn = 80.0f;               // FULL when f_vol >= fullOn ...
  uint8_t fullConfirm = 3;            // ... for this many consecutive measurements
  float fullOff = 70.0f;              // leave FULL when f_vol <= fullOff
  float levelBounds[3] = {10.0f, 40.0f, 65.0f};  // EMPTY < 10 <= LOW < 40 <= MEDIUM < 65 <= HIGH
  float levelHyst = 3.0f;             // hysteresis for the lower levels

  float depositMin = 2.0f;            // delta below this = light item
  float depositMedium = 6.0f;         // delta >= this = medium
  float depositBulky = 15.0f;         // delta >= this = bulky
  float settleMin = 3.0f;             // drop >= this with the lid closed = settling
  float emptiedDrop = 25.0f;          // drop >= this ...
  float emptiedMax = 15.0f;           // ... down to <= this = emptied
  float unevenDiff = 15.0f;           // peak - avg >= this ...
  float unevenMinPeak = 50.0f;        // ... while peak >= this = suggest levelling
  float compressMinVol = 60.0f;       // bulky item while f_vol >= this = suggest compressing
  uint8_t faultAfter = 3;             // consecutive invalid measurements before SENSOR_FAULT
};

// Raw input of one measurement: median distance of each level sensor (cm), <= 0 if no valid sample.
struct Measurement {
  float distanceCm[2];
};

// Why the lid was opened since the previous measurement.
enum class LidCycle : uint8_t { NONE, PERSON, REMOTE };

struct Event {
  EventType type;
  float value;   // delta % for DEPOSIT / SETTLED, f_vol otherwise
  Size size;     // DEPOSIT only
  uint8_t sensor;  // SENSOR_FAULT / SENSOR_OK only
};

struct Result {
  bool valid;      // false when both sensors are faulty
  float fill[2];   // per-point fill %, -1 if that point is invalid
  float avg;
  float peak;
  float vol;
  Level level;
  Hint hint;
};

static const uint8_t kMaxEvents = 6;

class Estimator {
 public:
  explicit Estimator(const Config& cfg = Config());

  // Feed one measurement taken with the lid closed and the trash settled.
  // Returns the number of events written to `events` (at most kMaxEvents).
  uint8_t update(const Measurement& m, LidCycle cycle, Result& out, Event* events);

  // Use the current distances as the "empty" reference (calibration from the dashboard).
  void calibrateEmpty(const Measurement& m);

  const Config& config() const { return cfg_; }
  Config& config() { return cfg_; }
  bool hasBaseline() const { return hasBaseline_; }
  float baseline() const { return baseline_; }
  Level level() const { return level_; }

  // Percentage for one point; exposed for tests.
  float pointFill(uint8_t i, float d) const;

 private:
  Level classify(float vol);

  Config cfg_;
  bool hasBaseline_ = false;
  float baseline_ = 0;          // f_vol of the previous measurement
  Level level_ = Level::UNKNOWN;
  uint8_t fullCount_ = 0;
  uint8_t invalidCount_[2] = {0, 0};
  bool faulty_[2] = {false, false};
  Hint hint_ = Hint::NONE;
  bool lastWasBulky_ = false;   // last deposit was bulky and nothing changed since
};

const char* levelName(Level l);
const char* sizeName(Size s);
const char* hintName(Hint h);
const char* eventName(EventType t);

}  // namespace fill
