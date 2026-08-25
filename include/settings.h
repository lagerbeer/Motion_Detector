#pragma once
#include <Arduino.h>

// Persisted (NVS) device configuration.
struct Settings {
  String deviceName   = "motion-sensor";
  String mqttHost     = "";
  uint16_t mqttPort   = 1883;
  String mqttUser     = "";
  String mqttPass     = "";
  uint32_t extraHoldMs = 0;   // extra time to keep "motion" state after PIR drops LOW
  String webUser      = "";   // empty = no auth required on settings/update/restart
  String webPass      = "";
  int8_t utcOffsetHours = 0;  // used only to align the daily motion counter to local midnight
};

void loadSettings(Settings &s);
void saveSettings(const Settings &s);

// Erases WiFiManager's saved WiFi credentials and all app settings, then restarts
// straight into the configuration portal.
void factoryReset();
