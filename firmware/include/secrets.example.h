// Copy this file to secrets.h and fill in your values. secrets.h is git-ignored.
#pragma once

#define WIFI_SSID "your-hotspot"
#define WIFI_PASSWORD "your-wifi-password"

#define MQTT_HOST "192.168.1.10"  // IP of the machine running docker compose
#define MQTT_PORT 1883
#define MQTT_USER "bin01"
#define MQTT_PASSWORD "change-me"

#define OTA_PASSWORD "change-me-too"

// Optional TLS (F9). Set MQTT_TLS to 1, MQTT_PORT to 8883 and paste the broker CA.
#define MQTT_TLS 0
#define MQTT_CA_CERT ""
