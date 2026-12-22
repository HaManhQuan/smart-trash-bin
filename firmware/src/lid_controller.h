#pragma once

#include <Arduino.h>
#include <ESP32Servo.h>

#include "fill_logic.h"

// Lid state machine (outline 6.2, figure 3):
//   CLOSED --person <= 30 cm x2--> OPENING --> OPEN --nobody within 40 cm for 5 s / 30 s max--> CLOSING
//   CLOSING --switch closed--> CLOSED ; --not closed after retries--> JAMMED --retry every 20 s--> CLOSING
// A person showing up while CLOSING re-opens the lid. After a forced close (30 s) the lid stays
// closed until nobody is near, so someone standing in front of the sensor cannot keep it open.
class LidController {
 public:
  enum State : uint8_t { CLOSED, OPENING, OPEN, CLOSING, JAMMED };

  void begin();
  // fresh = personCm is a new reading (taken every PERSON_READ_MS); the servo needs every tick.
  void tick(uint32_t now, float personCm, bool fresh);

  void remoteOpen() { remoteOpenReq_ = true; }
  void remoteClose() { remoteCloseReq_ = true; }

  State state() const { return state_; }
  const char* stateName() const;
  bool switchClosed() const;

  // Closed (switch confirmed) for at least `ms`.
  bool closedFor(uint32_t now, uint32_t ms) const {
    return state_ == CLOSED && switchClosed() && now - closedAt_ >= ms;
  }
  uint32_t closedAt() const { return closedAt_; }

  // Why the lid opened since the last call; resets to NONE.
  fill::LidCycle takeCycle() {
    fill::LidCycle c = cycle_;
    cycle_ = fill::LidCycle::NONE;
    return c;
  }
  // One-shot flags for MQTT events.
  bool takeJam() { bool v = jamEvt_; jamEvt_ = false; return v; }
  bool takeJamCleared() { bool v = jamClearedEvt_; jamClearedEvt_ = false; return v; }
  bool takeStateChanged() { bool v = changed_; changed_ = false; return v; }

 private:
  void setState(State s, uint32_t now);
  void startOpening(uint32_t now, fill::LidCycle why);
  bool stepServo(uint32_t now, int target);  // true when the target angle is reached
  void markCycle(fill::LidCycle why);

  Servo servo_;
  State state_ = CLOSED;
  int angle_ = 0;
  bool attached_ = false;
  uint32_t lastStep_ = 0;
  uint32_t stateSince_ = 0;
  uint32_t openedAt_ = 0;
  uint32_t lastPresence_ = 0;
  uint32_t closedAt_ = 0;
  uint32_t lastNear_ = 0;
  uint8_t nearCount_ = 0;
  uint8_t closeAttempts_ = 0;
  bool reachedClosed_ = false;
  bool backoff_ = false;
  bool jammed_ = false;
  bool waitForLeave_ = false;
  bool remoteHold_ = false;
  bool remoteOpenReq_ = false;
  bool remoteCloseReq_ = false;
  bool manualOpen_ = false;
  fill::LidCycle cycle_ = fill::LidCycle::NONE;
  bool jamEvt_ = false, jamClearedEvt_ = false, changed_ = false;
};
