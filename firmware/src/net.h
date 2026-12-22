#pragma once

#include <Arduino.h>

// WiFi + MQTT + OTA run in their own FreeRTOS task on core 0, so a slow (re)connect never
// blocks the lid: the lid keeps working without network (outline 4.2, 6.6).
// The main loop talks to it through two queues.
namespace net {

struct Command {
  char payload[128];
};

void begin();
bool connected();
int rssi();

// subtopic: "telemetry", "event", "alert". Events/alerts use QoS 1; when the queue is full the
// oldest message is dropped so the most recent events are sent after a reconnect.
void publish(const char* subtopic, const char* payload, uint8_t qos);

// Pops one command received on <prefix>/cmd. Returns false if none.
bool nextCommand(Command& cmd);

}  // namespace net
