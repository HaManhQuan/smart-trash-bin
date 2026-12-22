#include "lid_controller.h"

#include "config.h"

void LidController::begin() {
  pinMode(PIN_LID_SWITCH, INPUT_PULLUP);
  ESP32PWM::allocateTimer(0);
  servo_.setPeriodHertz(50);
  servo_.attach(PIN_SERVO, 500, 2400);
  angle_ = SERVO_CLOSED_DEG;
  servo_.write(angle_);
  attached_ = true;
  state_ = CLOSED;
  closedAt_ = stateSince_ = millis();
}

bool LidController::switchClosed() const {
#if USE_LID_SWITCH
  return digitalRead(PIN_LID_SWITCH) == LOW;
#else
  return state_ == CLOSED || (state_ == CLOSING && reachedClosed_);
#endif
}

const char* LidController::stateName() const {
  switch (state_) {
    case OPENING: return "opening";
    case OPEN: return "open";
    case CLOSING: return "closing";
    case JAMMED: return "jammed";
    default: return "closed";
  }
}

void LidController::setState(State s, uint32_t now) {
  if (s != state_) changed_ = true;
  state_ = s;
  stateSince_ = now;
}

void LidController::markCycle(fill::LidCycle why) {
  // PERSON wins over REMOTE: someone may have dropped something during a remote open.
  if (why == fill::LidCycle::PERSON || cycle_ == fill::LidCycle::NONE) cycle_ = why;
}

void LidController::startOpening(uint32_t now, fill::LidCycle why) {
  markCycle(why);
  setState(OPENING, now);
}

bool LidController::stepServo(uint32_t now, int target) {
  if (angle_ == target) return true;
  if (now - lastStep_ < SERVO_STEP_MS) return false;
  lastStep_ = now;
  if (!attached_) {
    servo_.attach(PIN_SERVO, 500, 2400);
    attached_ = true;
  }
  if (angle_ < target) angle_ = min(angle_ + SERVO_STEP_DEG, target);
  else angle_ = max(angle_ - SERVO_STEP_DEG, target);
  servo_.write(angle_);
  return angle_ == target;
}

void LidController::tick(uint32_t now, float personCm, bool fresh) {
  bool near = personCm > 0 && personCm <= PERSON_OPEN_CM;
  bool hold = personCm > 0 && personCm <= PERSON_HOLD_CM;
  if (fresh) nearCount_ = near ? (nearCount_ < 255 ? nearCount_ + 1 : 255) : 0;
  bool triggered = nearCount_ >= PERSON_DEBOUNCE;
  if (hold) lastNear_ = now;
  if (waitForLeave_ && now - lastNear_ >= LEAVE_CLEAR_MS) waitForLeave_ = false;

  switch (state_) {
    case CLOSED:
      if (remoteOpenReq_) {
        remoteHold_ = true;
        startOpening(now, fill::LidCycle::REMOTE);
      } else if (triggered && !waitForLeave_) {
        remoteHold_ = false;
        startOpening(now, fill::LidCycle::PERSON);
      } else if (!switchClosed()) {
        // Lid lifted by hand (e.g. to take the bag out): measure only after it is back down.
        manualOpen_ = true;
        closedAt_ = now;
      } else if (manualOpen_) {
        manualOpen_ = false;
        markCycle(fill::LidCycle::PERSON);
        closedAt_ = now;
      }
      break;

    case OPENING:
      if (remoteCloseReq_) {
        remoteHold_ = false;
        closeAttempts_ = 0;
        reachedClosed_ = backoff_ = false;
        setState(CLOSING, now);
      } else if (stepServo(now, SERVO_OPEN_DEG)) {
        openedAt_ = lastPresence_ = now;
        setState(OPEN, now);
      }
      break;

    case OPEN: {
      if (hold) lastPresence_ = now;
      uint32_t limit = remoteHold_ ? REMOTE_OPEN_MAX_MS : MAX_OPEN_MS;
      bool close = false;
      if (remoteCloseReq_) {
        close = true;
      } else if (now - openedAt_ >= limit) {
        waitForLeave_ = !remoteHold_;  // someone may still be standing there
        close = true;
      } else if (!remoteHold_ && now - lastPresence_ >= CLOSE_DELAY_MS) {
        close = true;
      }
      if (remoteOpenReq_) remoteHold_ = true;
      if (close) {
        remoteHold_ = false;
        closeAttempts_ = 0;
        reachedClosed_ = backoff_ = false;
        setState(CLOSING, now);
      }
      break;
    }

    case CLOSING:
      if (triggered && !waitForLeave_ && !remoteCloseReq_) {
        startOpening(now, fill::LidCycle::PERSON);  // someone came back: open again
        break;
      }
      if (backoff_) {
        // Lift a little and try again: shakes off an item resting on the rim.
        if (stepServo(now, SERVO_OPEN_DEG / 2)) backoff_ = false;
      } else if (!reachedClosed_) {
        if (stepServo(now, SERVO_CLOSED_DEG)) {
          reachedClosed_ = true;
          stateSince_ = now;
        }
      } else if (switchClosed()) {
        servo_.detach();  // the lid rests by gravity, avoid servo jitter
        attached_ = false;
        if (jammed_) {
          jammed_ = false;
          jamClearedEvt_ = true;
        }
        closedAt_ = now;
        setState(CLOSED, now);
      } else if (now - stateSince_ >= SWITCH_WAIT_MS) {
        closeAttempts_++;
        reachedClosed_ = false;
        if (closeAttempts_ >= CLOSE_RETRIES) {
          if (!jammed_) jamEvt_ = true;
          jammed_ = true;
          setState(JAMMED, now);
        } else {
          backoff_ = true;
        }
      }
      break;

    case JAMMED:
      stepServo(now, SERVO_OPEN_DEG);  // keep it open so the item can be removed
      if (remoteOpenReq_) remoteHold_ = true;
      if (remoteCloseReq_ || now - stateSince_ >= JAM_RETRY_MS) {
        closeAttempts_ = 0;
        reachedClosed_ = backoff_ = false;
        setState(CLOSING, now);
      }
      break;
  }

  remoteOpenReq_ = remoteCloseReq_ = false;
}
