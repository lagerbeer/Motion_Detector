#include "settings.h"
#include <Preferences.h>
#include <WiFi.h>
#include <WiFiManager.h>

static const char *NVS_NAMESPACE = "motioncfg";

void loadSettings(Settings &s) {
  Preferences prefs;
  prefs.begin(NVS_NAMESPACE, true); // read-only
  s.deviceName  = prefs.getString("name", s.deviceName);
  s.mqttId      = prefs.getString("mid", s.mqttId);
  s.mqttHost    = prefs.getString("mhost", s.mqttHost);
  s.mqttPort    = prefs.getUShort("mport", s.mqttPort);
  s.mqttUser    = prefs.getString("muser", s.mqttUser);
  s.mqttPass    = prefs.getString("mpass", s.mqttPass);
  s.extraHoldMs = prefs.getULong("hold", s.extraHoldMs);
  s.webUser     = prefs.getString("wuser", s.webUser);
  s.webPass     = prefs.getString("wpass", s.webPass);
  s.utcOffsetHours = (int8_t)prefs.getChar("tzoff", s.utcOffsetHours);
  s.sensLevel      = prefs.getUChar("slevel", s.sensLevel);
  s.minPulseMs     = prefs.getUShort("sminp", s.minPulseMs);
  s.pulsesRequired = prefs.getUChar("spulse", s.pulsesRequired);
  s.pulseWindowS   = prefs.getUShort("swin", s.pulseWindowS);
  s.warmupS        = prefs.getUShort("swarm", s.warmupS);
  prefs.end();
  sanitizeFilter(s);
}

void saveSettings(const Settings &s) {
  Preferences prefs;
  prefs.begin(NVS_NAMESPACE, false); // read-write
  prefs.putString("name", s.deviceName);
  prefs.putString("mid", s.mqttId);
  prefs.putString("mhost", s.mqttHost);
  prefs.putUShort("mport", s.mqttPort);
  prefs.putString("muser", s.mqttUser);
  prefs.putString("mpass", s.mqttPass);
  prefs.putULong("hold", s.extraHoldMs);
  prefs.putString("wuser", s.webUser);
  prefs.putString("wpass", s.webPass);
  prefs.putChar("tzoff", (int8_t)s.utcOffsetHours);
  prefs.putUChar("slevel", s.sensLevel);
  prefs.putUShort("sminp", s.minPulseMs);
  prefs.putUChar("spulse", s.pulsesRequired);
  prefs.putUShort("swin", s.pulseWindowS);
  prefs.putUShort("swarm", s.warmupS);
  prefs.end();
}

bool applySensitivityLevel(Settings &s, int level) {
  if (level < 1 || level > SENS_LEVELS) return false;
  const SensPreset &p = SENS_PRESETS[level - 1];
  s.sensLevel = (uint8_t)level;
  s.minPulseMs = p.minPulseMs;
  s.pulsesRequired = p.pulses;
  s.pulseWindowS = p.windowS;
  return true;
}

void sanitizeFilter(Settings &s) {
  if (s.sensLevel > SENS_LEVELS) s.sensLevel = 0;
  if (s.sensLevel >= 1) applySensitivityLevel(s, s.sensLevel); // presets always win
  if (s.minPulseMs > 10000) s.minPulseMs = 10000;
  if (s.pulsesRequired < 1) s.pulsesRequired = 1;
  if (s.pulsesRequired > MAX_PULSES_REQUIRED) s.pulsesRequired = MAX_PULSES_REQUIRED;
  if (s.pulseWindowS > 600) s.pulseWindowS = 600;
  if (s.warmupS > 600) s.warmupS = 600;
}

void factoryReset() {
  Preferences prefs;
  prefs.begin(NVS_NAMESPACE, false);
  prefs.clear();
  prefs.end();

  WiFiManager wm;
  wm.resetSettings();

  delay(200);
  ESP.restart();
}
