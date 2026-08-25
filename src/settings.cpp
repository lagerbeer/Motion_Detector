#include "settings.h"
#include <Preferences.h>
#include <WiFi.h>
#include <WiFiManager.h>

static const char *NVS_NAMESPACE = "motioncfg";

void loadSettings(Settings &s) {
  Preferences prefs;
  prefs.begin(NVS_NAMESPACE, true); // read-only
  s.deviceName  = prefs.getString("name", s.deviceName);
  s.mqttHost    = prefs.getString("mhost", s.mqttHost);
  s.mqttPort    = prefs.getUShort("mport", s.mqttPort);
  s.mqttUser    = prefs.getString("muser", s.mqttUser);
  s.mqttPass    = prefs.getString("mpass", s.mqttPass);
  s.extraHoldMs = prefs.getULong("hold", s.extraHoldMs);
  s.webUser     = prefs.getString("wuser", s.webUser);
  s.webPass     = prefs.getString("wpass", s.webPass);
  s.utcOffsetHours = (int8_t)prefs.getChar("tzoff", s.utcOffsetHours);
  prefs.end();
}

void saveSettings(const Settings &s) {
  Preferences prefs;
  prefs.begin(NVS_NAMESPACE, false); // read-write
  prefs.putString("name", s.deviceName);
  prefs.putString("mhost", s.mqttHost);
  prefs.putUShort("mport", s.mqttPort);
  prefs.putString("muser", s.mqttUser);
  prefs.putString("mpass", s.mqttPass);
  prefs.putULong("hold", s.extraHoldMs);
  prefs.putString("wuser", s.webUser);
  prefs.putString("wpass", s.webPass);
  prefs.putChar("tzoff", (int8_t)s.utcOffsetHours);
  prefs.end();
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
