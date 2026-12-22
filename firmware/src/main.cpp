// Smart trash bin - ESP32 firmware entry point.
// Core 1 (this loop): person sensor, lid state machine, level measurement, fill logic, LEDs.
// Core 0 (net.cpp):   WiFi, MQTT, OTA.
#include <Arduino.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <esp_task_wdt.h>
#include <math.h>

#include "config.h"
#include "fill_logic.h"
#include "level_sampler.h"
#include "lid_controller.h"
#include "net.h"
#include "ultrasonic.h"

namespace {

Ultrasonic personSensor(PIN_PERSON_TRIG, PIN_PERSON_ECHO);
Ultrasonic levelA(PIN_LEVEL_A_TRIG, PIN_LEVEL_A_ECHO);
Ultrasonic levelB(PIN_LEVEL_B_TRIG, PIN_LEVEL_B_ECHO);
LevelSampler sampler(levelA, levelB);
LidController lid;
fill::Estimator estimator;
fill::Result result{};
Preferences prefs;

float personCm = -1;
uint32_t lastPersonRead = 0;
uint32_t lastMeasureAt = 0;
bool measuredOnce = false;
bool calibratePending = false;
bool forceMeasure = false;
uint32_t deposits = 0;
uint32_t lastTelemetry = 0;
float lastPublishedVol = -100;
bool jamActive = false;
bool sensorFault[2] = {false, false};

const char* kSensorName[2] = {"A", "B"};

int roundPct(float v) { return (int)lroundf(v); }

void publishJson(const char* subtopic, JsonDocument& doc, uint8_t qos) {
  char buf[256];
  doc["id"] = DEVICE_ID;
  serializeJson(doc, buf, sizeof(buf));
  net::publish(subtopic, buf, qos);
  Serial.printf("[pub] %s %s\n", subtopic, buf);
}

void publishSimple(const char* subtopic, const char* type) {
  JsonDocument doc;
  doc["type"] = type;
  publishJson(subtopic, doc, 1);
}

void publishTelemetry(uint32_t now) {
  if (!net::connected()) return;  // telemetry is not buffered offline, events are
  JsonDocument doc;
  if (result.valid) {
    doc["fill_vol"] = roundPct(result.vol);
    doc["fill_avg"] = roundPct(result.avg);
    doc["fill_peak"] = roundPct(result.peak);
    for (uint8_t i = 0; i < 2; i++) {
      if (result.fill[i] >= 0) doc[i == 0 ? "fill_a" : "fill_b"] = roundPct(result.fill[i]);
      else doc[i == 0 ? "fill_a" : "fill_b"] = nullptr;
    }
  } else {
    doc["fill_vol"] = nullptr;
  }
  doc["state"] = fill::levelName(result.level);
  doc["lid"] = lid.stateName();
  doc["hint"] = fill::hintName(result.hint);
  doc["deposits"] = deposits;
  doc["rssi"] = net::rssi();
  doc["uptime"] = now / 1000;
  publishJson("telemetry", doc, 0);
  lastTelemetry = now;
  if (result.valid) lastPublishedVol = result.vol;
}

void handleFillEvent(const fill::Event& e) {
  JsonDocument doc;
  doc["type"] = fill::eventName(e.type);
  switch (e.type) {
    case fill::EventType::DEPOSIT:
      deposits++;
      doc["delta"] = roundf(e.value * 10) / 10;
      doc["size"] = fill::sizeName(e.size);
      doc["fill_vol"] = roundPct(result.vol);
      publishJson("event", doc, 1);
      break;
    case fill::EventType::SETTLED:
      doc["delta"] = roundf(e.value * 10) / 10;
      doc["fill_vol"] = roundPct(result.vol);
      publishJson("event", doc, 1);
      break;
    case fill::EventType::EMPTIED:
      doc["fill_vol"] = roundPct(e.value);
      publishJson("event", doc, 1);
      break;
    case fill::EventType::FULL_ON:
    case fill::EventType::FULL_OFF:
      doc["fill_vol"] = roundPct(e.value);
      publishJson("alert", doc, 1);
      break;
    case fill::EventType::SENSOR_FAULT:
    case fill::EventType::SENSOR_OK:
      sensorFault[e.sensor] = (e.type == fill::EventType::SENSOR_FAULT);
      doc["sensor"] = kSensorName[e.sensor];
      publishJson("alert", doc, 1);
      break;
  }
}

void saveCalibration() {
  const fill::Config& c = estimator.config();
  prefs.putFloat("emptyA", c.emptyCm[0]);
  prefs.putFloat("emptyB", c.emptyCm[1]);
}

void onMeasurement(uint32_t now, const fill::Measurement& m) {
  Serial.printf("[level] A=%.1f cm B=%.1f cm\n", m.distanceCm[0], m.distanceCm[1]);
  lastMeasureAt = now;
  measuredOnce = true;
  if (calibratePending) {
    calibratePending = false;
    estimator.calibrateEmpty(m);
    saveCalibration();
    JsonDocument doc;
    doc["type"] = "calibrated";
    doc["empty_a"] = estimator.config().emptyCm[0];
    doc["empty_b"] = estimator.config().emptyCm[1];
    publishJson("event", doc, 1);
  }
  fill::Event events[fill::kMaxEvents];
  uint8_t n = estimator.update(m, lid.takeCycle(), result, events);
  for (uint8_t i = 0; i < n; i++) handleFillEvent(events[i]);
  publishTelemetry(now);
}

void handleCommand(const net::Command& c) {
  JsonDocument doc;
  const char* cmd = c.payload;  // plain text "open" also accepted
  if (deserializeJson(doc, c.payload) == DeserializationError::Ok && doc["cmd"].is<const char*>()) {
    cmd = doc["cmd"];
  }
  Serial.printf("[cmd] %s\n", cmd);
  if (strcmp(cmd, "open") == 0) lid.remoteOpen();
  else if (strcmp(cmd, "close") == 0) lid.remoteClose();
  else if (strcmp(cmd, "calibrate") == 0) calibratePending = true;  // runs on the next measurement
  else if (strcmp(cmd, "measure") == 0) forceMeasure = true;
  else if (strcmp(cmd, "reboot") == 0) ESP.restart();
}

void scheduleMeasurement(uint32_t now) {
  if (lid.state() != LidController::CLOSED) {
    sampler.abort();  // lid moved during a measurement: discard it
    return;
  }
  if (sampler.running() || !lid.closedFor(now, SETTLE_MS)) return;
  bool closedSinceLast = !measuredOnce || (int32_t)(lid.closedAt() - lastMeasureAt) > 0;
  if (closedSinceLast || calibratePending || forceMeasure || now - lastMeasureAt >= REMEASURE_MS) {
    forceMeasure = false;
    sampler.start(now);
  }
}

void updateLeds(uint32_t now) {
  bool blink = (now / 300) % 2;
  bool fault = jamActive || (sensorFault[0] && sensorFault[1]);
  bool full = result.level == fill::Level::FULL;
  digitalWrite(PIN_LED_RED, fault ? blink : full);
  digitalWrite(PIN_LED_GREEN, !fault && !full);
}

}  // namespace

void setup() {
  Serial.begin(115200);
  pinMode(PIN_LED_GREEN, OUTPUT);
  pinMode(PIN_LED_RED, OUTPUT);
  personSensor.begin();
  levelA.begin();
  levelB.begin();
  lid.begin();

  fill::Config& cfg = estimator.config();
  prefs.begin("smartbin", false);
  cfg.emptyCm[0] = prefs.getFloat("emptyA", DEFAULT_EMPTY_CM);
  cfg.emptyCm[1] = prefs.getFloat("emptyB", DEFAULT_EMPTY_CM);
  cfg.fullCm = DEFAULT_FULL_CM;
  cfg.alpha = FILL_ALPHA;
  result.level = fill::Level::UNKNOWN;

  net::begin();

  esp_task_wdt_init(WDT_TIMEOUT_S, true);
  esp_task_wdt_add(nullptr);
  Serial.printf("[boot] %s empty=%.1f/%.1f cm\n", DEVICE_ID, cfg.emptyCm[0], cfg.emptyCm[1]);
}

void loop() {
  uint32_t now = millis();

  bool fresh = false;
  if (now - lastPersonRead >= PERSON_READ_MS) {
    lastPersonRead = now;
    personCm = personSensor.readCm(ULTRASONIC_TIMEOUT_US);
    fresh = true;
  }
  lid.tick(now, personCm, fresh);

  if (lid.takeJam()) {
    jamActive = true;
    publishSimple("event", "lid_jam");
  }
  if (lid.takeJamCleared()) {
    jamActive = false;
    publishSimple("event", "lid_jam_cleared");
  }

  net::Command cmd;
  while (net::nextCommand(cmd)) handleCommand(cmd);

  scheduleMeasurement(now);
  fill::Measurement m;
  if (sampler.tick(now, m)) onMeasurement(now, m);

  bool lidChanged = lid.takeStateChanged();
  bool volChanged = result.valid && fabsf(result.vol - lastPublishedVol) >= TELEMETRY_DELTA;
  if (net::connected() && (lidChanged || volChanged || now - lastTelemetry >= TELEMETRY_MS)) {
    publishTelemetry(now);
  }

  updateLeds(now);
  esp_task_wdt_reset();
  delay(1);
}
