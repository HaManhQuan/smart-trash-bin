// Pins, timings and thresholds. Values follow the project outline (sections 2.4, 5.3, 6.2-6.4);
// thresholds marked "tune" are meant to be adjusted with data from the test scenarios.
#pragma once

#ifndef DEVICE_ID
#define DEVICE_ID "bin01"
#endif
#define TOPIC_PREFIX "smartbin/" DEVICE_ID

// ---- Pins (outline 5.3) ----
#define PIN_PERSON_TRIG 23
#define PIN_PERSON_ECHO 22
#define PIN_LEVEL_A_TRIG 19
#define PIN_LEVEL_A_ECHO 18
#define PIN_LEVEL_B_TRIG 32
#define PIN_LEVEL_B_ECHO 33
#define PIN_SERVO 13
#define PIN_LID_SWITCH 27  // INPUT_PULLUP, LOW = lid fully closed
#define PIN_LED_GREEN 25
#define PIN_LED_RED 14

// Set to 0 if the limit switch is not mounted yet: the lid is then assumed closed
// once the servo reaches the closed angle.
#define USE_LID_SWITCH 1

// ---- Person detection / lid (outline 6.2) ----
#define PERSON_READ_MS 100
#define PERSON_OPEN_CM 30.0f    // open when closer than this ...
#define PERSON_DEBOUNCE 2       // ... for this many consecutive reads
#define PERSON_HOLD_CM 40.0f    // keep open while someone is within this distance
#define CLOSE_DELAY_MS 5000     // close 5 s after the person left
#define MAX_OPEN_MS 30000       // force close after 30 s
#define REMOTE_OPEN_MAX_MS 300000  // a remote "open" (for emptying) lasts at most 5 min
#define LEAVE_CLEAR_MS 1500     // after a forced close, wait until nobody is near for this long

#define SERVO_CLOSED_DEG 0
#define SERVO_OPEN_DEG 100
#define SERVO_STEP_DEG 3        // move in small steps so the lid does not jerk
#define SERVO_STEP_MS 15
#define SWITCH_WAIT_MS 600      // time for the switch to report closed after the servo stops
#define CLOSE_RETRIES 3         // failed closes before reporting a jam
#define JAM_RETRY_MS 20000      // retry closing a jammed lid every 20 s

// ---- Level measurement (outline 6.3) ----
#define SETTLE_MS 3000          // wait after the lid closed before measuring
#define LEVEL_SAMPLES 5         // samples per sensor, median taken
#define LEVEL_SAMPLE_GAP_MS 60  // gap between two pings (echo overlap)
#define LEVEL_MIN_VALID 3       // valid samples needed for a median
#define REMEASURE_MS 20000      // re-measure while closed to follow settling / confirm FULL
#define ULTRASONIC_TIMEOUT_US 25000

// Calibration defaults (overridden by the "calibrate" command, stored in NVS).
#define DEFAULT_EMPTY_CM 30.0f
#define DEFAULT_FULL_CM 5.0f    // blind zone is 2 cm, keep "full" ~5 cm below the sensor
#define FILL_ALPHA 0.5f         // tune

// ---- MQTT (outline 6.4) ----
#define TELEMETRY_MS 10000
#define TELEMETRY_DELTA 5.0f    // publish early when f_vol changed by this many points
#define MQTT_RETRY_MS 2000
#define MQTT_KEEPALIVE_S 15
#define OUT_QUEUE_LEN 24
#define CMD_QUEUE_LEN 4

#define WDT_TIMEOUT_S 10
