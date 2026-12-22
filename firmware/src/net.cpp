#include "net.h"

#include <ArduinoOTA.h>
#include <MQTT.h>
#include <WiFi.h>

#include "config.h"
#include "secrets.h"

#if MQTT_TLS
#include <WiFiClientSecure.h>
#endif

namespace net {

namespace {

struct OutMsg {
  char subtopic[12];
  char payload[256];
  uint8_t qos;
};

QueueHandle_t outQueue;
QueueHandle_t cmdQueue;
volatile bool mqttUp = false;
volatile int lastRssi = 0;

#if MQTT_TLS
WiFiClientSecure netClient;
#else
WiFiClient netClient;
#endif
MQTTClient mqtt(512);

const char* kStatusTopic = TOPIC_PREFIX "/status";
const char* kCmdTopic = TOPIC_PREFIX "/cmd";

void onMessage(String& topic, String& payload) {
  Command c;
  strlcpy(c.payload, payload.c_str(), sizeof(c.payload));
  xQueueSend(cmdQueue, &c, 0);
}

bool connectMqtt() {
  // LWT: the broker publishes "offline" (retained) if the bin disappears without a goodbye.
  mqtt.setWill(kStatusTopic, "offline", true, 1);
  if (!mqtt.connect("smartbin-" DEVICE_ID, MQTT_USER, MQTT_PASSWORD)) return false;
  mqtt.publish(kStatusTopic, "online", true, 1);
  mqtt.subscribe(kCmdTopic, 1);
  return true;
}

void flushQueue() {
  OutMsg m;
  char topic[48];
  while (mqtt.connected() && xQueueReceive(outQueue, &m, 0) == pdTRUE) {
    snprintf(topic, sizeof(topic), TOPIC_PREFIX "/%s", m.subtopic);
    if (!mqtt.publish(topic, m.payload, false, m.qos)) {
      xQueueSendToFront(outQueue, &m, 0);  // keep it for the next try
      break;
    }
  }
}

void netTask(void*) {
  WiFi.mode(WIFI_STA);
  WiFi.setHostname("smartbin-" DEVICE_ID);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
#if MQTT_TLS
  netClient.setCACert(MQTT_CA_CERT);
#endif
  mqtt.begin(MQTT_HOST, MQTT_PORT, netClient);
  mqtt.setOptions(MQTT_KEEPALIVE_S, true, 2000);
  mqtt.onMessage(onMessage);

  bool otaReady = false;
  uint32_t lastTry = 0;
  for (;;) {
    if (WiFi.status() == WL_CONNECTED) {
      lastRssi = WiFi.RSSI();
      if (!otaReady) {
        ArduinoOTA.setHostname("smartbin-" DEVICE_ID);
        ArduinoOTA.setPassword(OTA_PASSWORD);
        ArduinoOTA.begin();
        otaReady = true;
        Serial.printf("[net] WiFi up, IP %s\n", WiFi.localIP().toString().c_str());
      }
      ArduinoOTA.handle();
      if (!mqtt.connected() && millis() - lastTry >= MQTT_RETRY_MS) {
        lastTry = millis();
        bool ok = connectMqtt();
        Serial.printf("[net] MQTT connect %s (err %d)\n", ok ? "ok" : "failed", (int)mqtt.lastError());
      }
      mqtt.loop();
      mqttUp = mqtt.connected();
      flushQueue();
    } else {
      mqttUp = false;
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

}  // namespace

void begin() {
  outQueue = xQueueCreate(OUT_QUEUE_LEN, sizeof(OutMsg));
  cmdQueue = xQueueCreate(CMD_QUEUE_LEN, sizeof(Command));
  xTaskCreatePinnedToCore(netTask, "net", 8192, nullptr, 1, nullptr, 0);
}

bool connected() { return mqttUp; }
int rssi() { return lastRssi; }

void publish(const char* subtopic, const char* payload, uint8_t qos) {
  OutMsg m;
  strlcpy(m.subtopic, subtopic, sizeof(m.subtopic));
  strlcpy(m.payload, payload, sizeof(m.payload));
  m.qos = qos;
  if (xQueueSend(outQueue, &m, 0) != pdTRUE) {
    OutMsg dropped;
    xQueueReceive(outQueue, &dropped, 0);
    xQueueSend(outQueue, &m, 0);
  }
}

bool nextCommand(Command& cmd) { return xQueueReceive(cmdQueue, &cmd, 0) == pdTRUE; }

}  // namespace net
