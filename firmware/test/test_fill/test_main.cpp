// Native unit tests for lib/fill_logic: `pio test -e native`.
// Scenarios follow the test plan (K3-K9) in the project outline.
#include <unity.h>

#include "fill_logic.h"

using namespace fill;

// Defaults: empty = 30 cm, full = 5 cm -> 1 cm = 4 %.
static float cmFor(float pct) { return 30.0f - pct / 4.0f; }

struct Run {
  Estimator est;
  Result res{};
  Event ev[kMaxEvents];
  uint8_t n = 0;

  void measure(float pctA, float pctB, LidCycle cycle = LidCycle::NONE) {
    Measurement m{{cmFor(pctA), cmFor(pctB)}};
    n = est.update(m, cycle, res, ev);
  }
  void raw(float dA, float dB, LidCycle cycle = LidCycle::NONE) {
    Measurement m{{dA, dB}};
    n = est.update(m, cycle, res, ev);
  }
  bool has(EventType t) const {
    for (uint8_t i = 0; i < n; i++)
      if (ev[i].type == t) return true;
    return false;
  }
  const Event* get(EventType t) const {
    for (uint8_t i = 0; i < n; i++)
      if (ev[i].type == t) return &ev[i];
    return nullptr;
  }
};

void setUp() {}
void tearDown() {}

void test_point_fill_matches_outline_example() {
  // Outline 6.3: D_empty = 30, D_full = 5, d = 10 -> 80 %.
  Estimator e;
  TEST_ASSERT_FLOAT_WITHIN(0.01, 80.0, e.pointFill(0, 10.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.01, 0.0, e.pointFill(0, 40.0f));   // clamped
  TEST_ASSERT_FLOAT_WITHIN(0.01, 100.0, e.pointFill(0, 3.0f));  // clamped
}

void test_vol_combines_avg_and_peak() {
  Run r;
  r.measure(20, 60);  // avg 40, peak 60, alpha 0.5 -> 50
  TEST_ASSERT_TRUE(r.res.valid);
  TEST_ASSERT_FLOAT_WITHIN(0.01, 40.0, r.res.avg);
  TEST_ASSERT_FLOAT_WITHIN(0.01, 60.0, r.res.peak);
  TEST_ASSERT_FLOAT_WITHIN(0.01, 50.0, r.res.vol);
}

void test_K3_light_item_counts_as_deposit_without_raising_level() {
  Run r;
  r.measure(20, 20);
  r.measure(20.5, 20, LidCycle::PERSON);
  const Event* e = r.get(EventType::DEPOSIT);
  TEST_ASSERT_NOT_NULL(e);
  TEST_ASSERT_EQUAL(Size::LIGHT, e->size);
  TEST_ASSERT_EQUAL(Level::LOW_, r.res.level);
}

void test_K4_small_items_each_counted() {
  Run r;
  r.measure(0, 0);
  int deposits = 0;
  for (int i = 1; i <= 20; i++) {
    r.measure(i * 2.5f, i * 2.5f, LidCycle::PERSON);
    if (r.has(EventType::DEPOSIT)) deposits++;
  }
  TEST_ASSERT_EQUAL(20, deposits);
}

void test_K5_bulky_item_labelled_and_compress_hint() {
  Run r;
  r.measure(50, 50);
  r.measure(75, 75, LidCycle::PERSON);
  const Event* e = r.get(EventType::DEPOSIT);
  TEST_ASSERT_NOT_NULL(e);
  TEST_ASSERT_EQUAL(Size::BULKY, e->size);
  TEST_ASSERT_EQUAL(Hint::COMPRESS, r.res.hint);
}

void test_K5_bulky_item_that_sinks_is_compressible() {
  Run r;
  r.measure(30, 30);
  r.measure(50, 50, LidCycle::PERSON);  // bulky but vol < 60 -> no hint yet
  TEST_ASSERT_EQUAL(Hint::NONE, r.res.hint);
  r.measure(70, 70, LidCycle::PERSON);  // another bulky one
  r.measure(65, 65);                    // sinks with lid closed
  TEST_ASSERT_TRUE(r.has(EventType::SETTLED));
  TEST_ASSERT_EQUAL(Hint::COMPRESS, r.res.hint);
}

void test_K6_pile_under_opening_suggests_levelling_not_full() {
  Run r;
  for (int i = 0; i < 4; i++) r.measure(95, 40);  // peak 95, avg 67.5 -> vol 81.25
  TEST_ASSERT_EQUAL(Hint::LEVEL, r.res.hint);
  TEST_ASSERT_NOT_EQUAL(Level::FULL, r.res.level);  // vol >= 80 but avg < 80
  TEST_ASSERT_FLOAT_WITHIN(0.01, 95.0, r.res.peak);
  TEST_ASSERT_FLOAT_WITHIN(0.01, 67.5, r.res.avg);
}

void test_K7_slow_sinking_accumulates_into_settled_event() {
  Run r;
  r.measure(50, 50);
  r.measure(49, 49);
  TEST_ASSERT_FALSE(r.has(EventType::SETTLED));
  r.measure(48, 48);
  TEST_ASSERT_FALSE(r.has(EventType::SETTLED));
  r.measure(46.5, 46.5);  // 3.5 below the original baseline
  TEST_ASSERT_TRUE(r.has(EventType::SETTLED));
}

void test_full_needs_three_measurements_and_hysteresis() {
  Run r;
  r.measure(85, 85);
  TEST_ASSERT_EQUAL(Level::HIGH_, r.res.level);
  r.measure(85, 85);
  TEST_ASSERT_EQUAL(Level::HIGH_, r.res.level);
  r.measure(85, 85);
  TEST_ASSERT_EQUAL(Level::FULL, r.res.level);
  TEST_ASSERT_TRUE(r.has(EventType::FULL_ON));
  r.measure(75, 75);  // between 70 and 80 -> stays FULL
  TEST_ASSERT_EQUAL(Level::FULL, r.res.level);
  r.measure(69, 69);
  TEST_ASSERT_EQUAL(Level::HIGH_, r.res.level);
  TEST_ASSERT_TRUE(r.has(EventType::FULL_OFF));
}

void test_lower_levels_have_hysteresis() {
  Run r;
  r.measure(41, 41);
  TEST_ASSERT_EQUAL(Level::MEDIUM, r.res.level);
  r.measure(38.5, 38.5);  // just under 40, inside the band
  TEST_ASSERT_EQUAL(Level::MEDIUM, r.res.level);
  r.measure(36, 36);
  TEST_ASSERT_EQUAL(Level::LOW_, r.res.level);
}

void test_K9_emptied_resets_level() {
  Run r;
  for (int i = 0; i < 3; i++) r.measure(90, 90);
  TEST_ASSERT_EQUAL(Level::FULL, r.res.level);
  r.measure(2, 2, LidCycle::PERSON);
  TEST_ASSERT_TRUE(r.has(EventType::EMPTIED));
  TEST_ASSERT_FALSE(r.has(EventType::DEPOSIT));
  TEST_ASSERT_TRUE(r.has(EventType::FULL_OFF));
  TEST_ASSERT_EQUAL(Level::EMPTY, r.res.level);
}

void test_remote_open_without_change_is_not_a_deposit() {
  Run r;
  r.measure(30, 30);
  r.measure(30.5, 30, LidCycle::REMOTE);
  TEST_ASSERT_FALSE(r.has(EventType::DEPOSIT));
}

void test_sensor_fault_and_recovery_with_one_point_fallback() {
  Run r;
  r.raw(20, -1);
  r.raw(20, -1);
  TEST_ASSERT_FALSE(r.has(EventType::SENSOR_FAULT));
  r.raw(20, -1);
  const Event* e = r.get(EventType::SENSOR_FAULT);
  TEST_ASSERT_NOT_NULL(e);
  TEST_ASSERT_EQUAL(1, e->sensor);
  TEST_ASSERT_TRUE(r.res.valid);  // still measured with sensor A only
  TEST_ASSERT_FLOAT_WITHIN(0.01, 40.0, r.res.vol);
  r.raw(20, 20);
  TEST_ASSERT_TRUE(r.has(EventType::SENSOR_OK));
}

void test_both_sensors_invalid_gives_invalid_result() {
  Run r;
  r.raw(0, 99);  // 0 = timeout, 99 cm = farther than the bin
  TEST_ASSERT_FALSE(r.res.valid);
}

void test_calibrate_sets_empty_reference() {
  Run r;
  Measurement m{{28.0f, 29.0f}};
  r.est.calibrateEmpty(m);
  r.raw(28.0f, 29.0f);
  TEST_ASSERT_FLOAT_WITHIN(0.01, 0.0, r.res.vol);
  TEST_ASSERT_EQUAL(Level::EMPTY, r.res.level);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_point_fill_matches_outline_example);
  RUN_TEST(test_vol_combines_avg_and_peak);
  RUN_TEST(test_K3_light_item_counts_as_deposit_without_raising_level);
  RUN_TEST(test_K4_small_items_each_counted);
  RUN_TEST(test_K5_bulky_item_labelled_and_compress_hint);
  RUN_TEST(test_K5_bulky_item_that_sinks_is_compressible);
  RUN_TEST(test_K6_pile_under_opening_suggests_levelling_not_full);
  RUN_TEST(test_K7_slow_sinking_accumulates_into_settled_event);
  RUN_TEST(test_full_needs_three_measurements_and_hysteresis);
  RUN_TEST(test_lower_levels_have_hysteresis);
  RUN_TEST(test_K9_emptied_resets_level);
  RUN_TEST(test_remote_open_without_change_is_not_a_deposit);
  RUN_TEST(test_sensor_fault_and_recovery_with_one_point_fallback);
  RUN_TEST(test_both_sensors_invalid_gives_invalid_result);
  RUN_TEST(test_calibrate_sets_empty_reference);
  return UNITY_END();
}
