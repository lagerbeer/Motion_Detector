#pragma once
#include <Arduino.h>

// Persisted (NVS) device configuration.
struct Settings {
  String deviceName   = "motion-sensor";
  String mqttId       = "";   // topic prefix and Home Assistant ID, fixed at first boot so
                              // that renaming the device doesn't create a new one there
  String mqttHost     = "";
  uint16_t mqttPort   = 1883;
  String mqttUser     = "";
  String mqttPass     = "";
  uint32_t extraHoldMs = 0;   // extra time to keep "motion" state after PIR drops LOW
  String webUser      = "";   // empty = no auth required on settings/update/restart
  String webPass      = "";
  int8_t utcOffsetHours = 0;  // used only to align the daily motion counter to local midnight

  // False-trigger filter ("software sensitivity"). Level 1 = least sensitive,
  // 10 = most sensitive (every PIR pulse counts, the original behaviour),
  // 0 = custom (use the three values below as entered).
  uint8_t  sensLevel      = 10;
  uint16_t minPulseMs     = 0;  // PIR output must stay HIGH this long to count
  uint8_t  pulsesRequired = 1;  // this many counted pulses ...
  uint16_t pulseWindowS   = 0;  // ... within this many seconds to start "motion"
  uint16_t warmupS        = 60; // ignore the PIR for this long after boot (HC-SR501 settles)
};

struct SensPreset { uint16_t minPulseMs; uint8_t pulses; uint16_t windowS; };
static const uint8_t SENS_LEVELS = 10;
// Index 0 = level 1 (least sensitive) ... index 9 = level 10 (most sensitive).
static const SensPreset SENS_PRESETS[SENS_LEVELS] = {
  {1000, 4, 30}, // 1
  {1000, 3, 30}, // 2
  { 500, 3, 20}, // 3
  { 500, 2, 15}, // 4
  { 500, 2, 30}, // 5
  {1000, 1,  0}, // 6
  { 500, 1,  0}, // 7
  { 250, 1,  0}, // 8
  { 100, 1,  0}, // 9
  {   0, 1,  0}, // 10
};
static const uint8_t MAX_PULSES_REQUIRED = 8;

// Applies preset `level` (1..10) to s. Returns false (and changes nothing) for other values.
bool applySensitivityLevel(Settings &s, int level);
// Clamps the filter values to safe ranges.
void sanitizeFilter(Settings &s);

void loadSettings(Settings &s);
void saveSettings(const Settings &s);

// Erases WiFiManager's saved WiFi credentials and all app settings, then restarts
// straight into the configuration portal.
void factoryReset();
