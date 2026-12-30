#include <Arduino.h>
#include <WiFi.h>
#include <WiFiManager.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <Update.h>
#include <Preferences.h>
#include <functional>
#include <time.h>

#include "settings.h"
#include "web_pages.h"

// ---------------------------------------------------------------------------
// Hardware
// ---------------------------------------------------------------------------
// HC-SR501 PIR module
//   VCC -> 5V  (the module's regulator wants 4.5-20 V; on 3V3 it false-triggers.
//               Its OUT pin is still 3.3 V, so it is safe for the ESP32-C3.)
//   GND -> GND
//   OUT -> GPIO4 (RTC-capable pin; also usable as a plain digital input here.
//                 Kept on GPIO4 so this project can be switched to a
//                 deep-sleep / ext0 RTC wake design later without rewiring.)
static const uint8_t PIR_PIN = 4;

static const char *FW_VERSION = "1.1.4";
static const char *AP_NAME_PREFIX = "MotionSensor-Setup";
static const char *AP_PASSWORD = "motionsetup"; // portal Wi-Fi password (min 8 chars)

// Onboard status LED: solid while motion is active, slow blink while Wi-Fi is
// down. GPIO8 is the onboard LED on many ESP32-C3 dev boards; change if yours
// differs (or wire an external LED here).
static const uint8_t STATUS_LED_PIN = 8;
static const bool STATUS_LED_ACTIVE_LOW = true;

// Reboot automatically if Wi-Fi or MQTT stays down for this long, so the
// device recovers from a wedged state without manual intervention.
static const uint32_t WATCHDOG_TIMEOUT_MS = 5UL * 60UL * 1000UL;

static const int MOTION_HISTORY_SIZE = 20;

// ---------------------------------------------------------------------------
// Globals
// ---------------------------------------------------------------------------
Settings settings;
String deviceSlug; // e.g. motion-sensor-a1b2c3, used for MQTT topics and Home Assistant IDs

WebServer server(80);
WiFiClient wifiClient;
PubSubClient mqttClient(wifiClient);

bool motionActive = false;
bool pirRawLast = false;
bool pirRawNow = false;
uint32_t motionCount = 0;
uint32_t filteredCount = 0;   // PIR pulses rejected by the sensitivity filter
uint32_t filteredToday = 0;
int64_t lastMotionStartMs = -1;   // millis() timestamp of last rising edge, -1 = never
uint32_t pendingClearAtMs = 0;    // when we're allowed to clear motionActive (extra hold)
bool clearPending = false;

uint32_t lastMqttAttemptMs = 0;
uint32_t lastMqttPublishMs = 0;
uint32_t mqttConnects = 0;        // successful connections since boot; more than 1 means drops

uint32_t motionHistory[MOTION_HISTORY_SIZE]; // millis() at each motion start, ring buffer
int motionHistoryCount = 0;
int motionHistoryHead = 0;

uint32_t dailyMotionCount = 0;
int32_t lastResetDayNum = -1;

uint32_t wifiDownSinceMs = 0;
uint32_t wifiJoinTries = 0;       // attempts needed to join Wi-Fi at boot
uint32_t mqttDownSinceMs = 0;

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------
String makeSlug(const String &name) {
  String s = name;
  s.toLowerCase();
  String out;
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (isalnum((unsigned char)c)) out += c;
    else if (out.length() && out[out.length() - 1] != '-') out += '-';
  }
  while (out.length() && out[out.length() - 1] == '-') out.remove(out.length() - 1);
  if (out.length() == 0) out = "motion-sensor";

  uint8_t mac[6];
  WiFi.macAddress(mac);
  char suffix[7];
  snprintf(suffix, sizeof(suffix), "%02x%02x%02x", mac[3], mac[4], mac[5]);
  out += "-";
  out += suffix;
  return out;
}

String htmlPage(const char *pageProgmem) {
  String page = FPSTR(pageProgmem);
  page.replace("%STYLE%", FPSTR(PAGE_STYLE));
  return page;
}

bool ensureAuth() {
  if (settings.webUser.length() == 0) return true;
  if (!server.authenticate(settings.webUser.c_str(), settings.webPass.c_str())) {
    server.requestAuthentication();
    return false;
  }
  return true;
}

// ---------------------------------------------------------------------------
// MQTT / Home Assistant
// ---------------------------------------------------------------------------
String topicAvailability() { return deviceSlug + "/status"; }
String topicMotionState()  { return deviceSlug + "/motion/state"; }
String topicRssiState()    { return deviceSlug + "/rssi/state"; }
String topicUptimeState()  { return deviceSlug + "/uptime/state"; }
String topicCountState()   { return deviceSlug + "/count/state"; }
String topicCountTodayState() { return deviceSlug + "/count_today/state"; }
String topicRestartCmd()   { return deviceSlug + "/restart/set"; }
String topicSensState()    { return deviceSlug + "/sensitivity/state"; }
String topicSensCmd()      { return deviceSlug + "/sensitivity/set"; }
String topicFilteredTodayState() { return deviceSlug + "/filtered_today/state"; }

void publishOneDiscovery(const String &component, const String &objectId,
                          std::function<void(JsonDocument &)> fill) {
  JsonDocument doc;
  doc["unique_id"] = deviceSlug + "_" + objectId;
  doc["availability_topic"] = topicAvailability();
  doc["payload_available"] = "online";
  doc["payload_not_available"] = "offline";

  JsonObject dev = doc["device"].to<JsonObject>();
  JsonArray ids = dev["identifiers"].to<JsonArray>();
  ids.add(deviceSlug);
  dev["name"] = settings.deviceName;
  dev["manufacturer"] = "DIY";
  dev["model"] = "HC-SR501 + ESP32-C3";
  dev["sw_version"] = FW_VERSION;

  fill(doc);

  String topic = String("homeassistant/") + component + "/" + deviceSlug + "/" + objectId + "/config";
  String payload;
  serializeJson(doc, payload);
  mqttClient.publish(topic.c_str(), payload.c_str(), true);
}

void publishDiscovery() {
  if (!mqttClient.connected()) return;

  publishOneDiscovery("binary_sensor", "motion", [&](JsonDocument &d) {
    d["name"] = "Motion";
    d["device_class"] = "motion";
    d["state_topic"] = topicMotionState();
    d["payload_on"] = "ON";
    d["payload_off"] = "OFF";
  });

  publishOneDiscovery("sensor", "rssi", [&](JsonDocument &d) {
    d["name"] = "Wi-Fi Signal";
    d["device_class"] = "signal_strength";
    d["unit_of_measurement"] = "dBm";
    d["state_topic"] = topicRssiState();
    d["entity_category"] = "diagnostic";
  });

  publishOneDiscovery("sensor", "uptime", [&](JsonDocument &d) {
    d["name"] = "Uptime";
    d["device_class"] = "duration";
    d["unit_of_measurement"] = "s";
    d["state_topic"] = topicUptimeState();
    d["entity_category"] = "diagnostic";
  });

  publishOneDiscovery("sensor", "count", [&](JsonDocument &d) {
    d["name"] = "Motion Count";
    d["state_topic"] = topicCountState();
    d["icon"] = "mdi:motion-sensor";
    d["state_class"] = "total_increasing";
  });

  publishOneDiscovery("sensor", "count_today", [&](JsonDocument &d) {
    d["name"] = "Motion Count Today";
    d["state_topic"] = topicCountTodayState();
    d["icon"] = "mdi:motion-sensor";
    d["state_class"] = "total_increasing";
  });

  publishOneDiscovery("number", "sensitivity", [&](JsonDocument &d) {
    d["name"] = "Sensitivity";
    d["icon"] = "mdi:tune-vertical";
    d["state_topic"] = topicSensState();
    d["command_topic"] = topicSensCmd();
    d["min"] = 1;
    d["max"] = SENS_LEVELS;
    d["step"] = 1;
    d["mode"] = "slider";
    d["entity_category"] = "config";
  });

  publishOneDiscovery("sensor", "filtered_today", [&](JsonDocument &d) {
    d["name"] = "Filtered Triggers Today";
    d["state_topic"] = topicFilteredTodayState();
    d["icon"] = "mdi:filter-outline";
    d["state_class"] = "total_increasing";
    d["entity_category"] = "diagnostic";
  });

  publishOneDiscovery("button", "restart", [&](JsonDocument &d) {
    d["name"] = "Restart";
    d["command_topic"] = topicRestartCmd();
    d["payload_press"] = "PRESS";
    d["entity_category"] = "config";
    d["device_class"] = "restart";
  });
}

// Lowercase letters, digits and single dashes, as used in topics and entity IDs.
String cleanMqttId(const String &in) {
  String out;
  for (size_t i = 0; i < in.length() && out.length() < 48; i++) {
    char c = tolower((unsigned char)in[i]);
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) out += c;
    else if (out.length() && !out.endsWith("-")) out += '-';
  }
  while (out.endsWith("-")) out.remove(out.length() - 1);
  return out;
}

// Moves the device to a new MQTT ID. Home Assistant sees that as a new device,
// so the old one's retained messages are removed first. The caller saves the
// settings and drops the connection, which then reopens under the new ID.
void changeMqttId(const String &newId) {
  if (mqttClient.connected()) {
    static const char *const ENTITIES[] = {
      "binary_sensor/%s/motion", "sensor/%s/rssi", "sensor/%s/uptime", "sensor/%s/count",
      "sensor/%s/count_today", "sensor/%s/filtered_today", "number/%s/sensitivity", "button/%s/restart"};
    for (const char *entity : ENTITIES) {
      String topic = String("homeassistant/") + entity + "/config";
      topic.replace("%s", deviceSlug);
      mqttClient.publish(topic.c_str(), "", true);
    }
    for (const String &topic : {topicMotionState(), topicRssiState(), topicUptimeState(), topicCountState(),
                                topicCountTodayState(), topicFilteredTodayState(), topicSensState(),
                                topicAvailability()}) {
      mqttClient.publish(topic.c_str(), "", true);
    }
  }
  Serial.printf("[MQTT] ID changed from %s to %s\n", deviceSlug.c_str(), newId.c_str());
  settings.mqttId = newId;
  deviceSlug = newId;
}

void publishMotionState() {
  if (!mqttClient.connected()) return;
  mqttClient.publish(topicMotionState().c_str(), motionActive ? "ON" : "OFF", true);
}

void publishPeriodic() {
  if (!mqttClient.connected()) return;
  mqttClient.publish(topicRssiState().c_str(), String(WiFi.RSSI()).c_str(), true);
  mqttClient.publish(topicUptimeState().c_str(), String(millis() / 1000).c_str(), true);
  mqttClient.publish(topicCountState().c_str(), String(motionCount).c_str(), true);
  mqttClient.publish(topicCountTodayState().c_str(), String(dailyMotionCount).c_str(), true);
  mqttClient.publish(topicFilteredTodayState().c_str(), String(filteredToday).c_str(), true);
}

void publishSensitivity() {
  if (!mqttClient.connected() || settings.sensLevel == 0) return; // custom has no slider value
  mqttClient.publish(topicSensState().c_str(), String(settings.sensLevel).c_str(), true);
}

void onMqttMessage(char *topic, byte *payload, unsigned int length) {
  String t(topic);
  String msg;
  msg.reserve(length);
  for (unsigned int i = 0; i < length; i++) msg += (char)payload[i];

  if (t == topicRestartCmd() && msg == "PRESS") {
    ESP.restart();
  } else if (t == topicSensCmd()) {
    if (applySensitivityLevel(settings, (int)lroundf(msg.toFloat()))) {
      saveSettings(settings);
      Serial.printf("[MQTT] sensitivity set to %u\n", settings.sensLevel);
    }
    publishSensitivity();
  }
}

void mqttReconnect() {
  if (settings.mqttHost.length() == 0) return;
  if (mqttClient.connected()) return;
  if (millis() - lastMqttAttemptMs < 5000) return;
  lastMqttAttemptMs = millis();

  mqttClient.setServer(settings.mqttHost.c_str(), settings.mqttPort);

  String willTopic = topicAvailability();
  bool ok;
  if (settings.mqttUser.length()) {
    ok = mqttClient.connect(deviceSlug.c_str(), settings.mqttUser.c_str(), settings.mqttPass.c_str(),
                             willTopic.c_str(), 0, true, "offline");
  } else {
    ok = mqttClient.connect(deviceSlug.c_str(), willTopic.c_str(), 0, true, "offline");
  }

  if (ok) {
    mqttConnects++;
    mqttClient.publish(willTopic.c_str(), "online", true);
    mqttClient.subscribe(topicRestartCmd().c_str());
    mqttClient.subscribe(topicSensCmd().c_str());
    publishDiscovery();
    publishSensitivity();
    publishMotionState();
    publishPeriodic();
    Serial.println("[MQTT] connected");
  } else {
    Serial.printf("[MQTT] connect failed, rc=%d\n", mqttClient.state());
  }
}

// ---------------------------------------------------------------------------
// PIR handling (polled each loop; state changes are on the order of seconds,
// so no interrupt is needed)
// ---------------------------------------------------------------------------
// False-trigger filter: a PIR pulse only "counts" once the output has stayed
// HIGH for minPulseMs, and motion only starts once pulsesRequired counted
// pulses have been seen within pulseWindowS. Once motion is active, every
// counted pulse keeps it active. Pulses that don't lead to motion are tallied
// as "filtered" so the setting can be tuned from the dashboard.
uint32_t pulseStartMs = 0;
bool pulseQualified = false;   // current HIGH pulse has passed the min-length test
bool pulseCounted = false;     // current HIGH pulse started or extended motion
bool pulseInWarmup = true;     // current pulse began during the post-boot warm-up
bool warmedUp = false;
uint32_t recentPulses[MAX_PULSES_REQUIRED];
int recentPulseHead = 0;

int pulsesWithinWindow(uint32_t now) {
  uint32_t windowMs = (uint32_t)settings.pulseWindowS * 1000UL;
  int n = 0;
  for (int i = 0; i < MAX_PULSES_REQUIRED; i++) {
    uint32_t t = recentPulses[i];
    if (t != 0 && now - t <= windowMs) n++;
  }
  return n;
}

void handlePir() {
  bool raw = digitalRead(PIR_PIN) == HIGH;
  uint32_t now = millis();
  pirRawNow = raw;
  if (!warmedUp && now >= (uint32_t)settings.warmupS * 1000UL) warmedUp = true;

  if (raw && !pirRawLast) {
    // rising edge: a PIR pulse begins (not yet trusted)
    pulseStartMs = now;
    pulseQualified = false;
    pulseCounted = false;
    pulseInWarmup = !warmedUp;
    if (motionActive) clearPending = false;
  }

  // Pulses that began during the post-boot warm-up are never trusted.
  if (raw && !pulseQualified && !pulseInWarmup && now - pulseStartMs >= settings.minPulseMs) {
    pulseQualified = true;
    recentPulses[recentPulseHead] = now ? now : 1; // 0 = empty slot; must never be later than now
    recentPulseHead = (recentPulseHead + 1) % MAX_PULSES_REQUIRED;

    if (motionActive || settings.pulsesRequired <= 1 ||
        pulsesWithinWindow(now) >= settings.pulsesRequired) {
      pulseCounted = true;
      motionCount++;
      dailyMotionCount++;
      lastMotionStartMs = now;
      motionHistory[motionHistoryHead] = now;
      motionHistoryHead = (motionHistoryHead + 1) % MOTION_HISTORY_SIZE;
      if (motionHistoryCount < MOTION_HISTORY_SIZE) motionHistoryCount++;
      clearPending = false;
      if (!motionActive) {
        motionActive = true;
        publishMotionState();
        Serial.println("[PIR] motion START");
      }
    }
  }

  if (!raw && pirRawLast) {
    // falling edge
    if (!pulseCounted) {
      filteredCount++;
      filteredToday++;
      Serial.printf("[PIR] pulse filtered (%lu ms)\n", (unsigned long)(now - pulseStartMs));
    }
    if (motionActive) {
      // schedule clearing after the extra hold
      pendingClearAtMs = now + settings.extraHoldMs;
      clearPending = true;
    }
  }

  if (clearPending && !raw && (int32_t)(millis() - pendingClearAtMs) >= 0) {
    clearPending = false;
    if (motionActive) {
      motionActive = false;
      publishMotionState();
      Serial.println("[PIR] motion CLEAR");
    }
  }

  pirRawLast = raw;
}

// ---------------------------------------------------------------------------
// Status LED
// ---------------------------------------------------------------------------
void setLed(bool on) {
  bool level = STATUS_LED_ACTIVE_LOW ? !on : on;
  digitalWrite(STATUS_LED_PIN, level ? HIGH : LOW);
}

void updateLed() {
  static uint32_t lastBlinkMs = 0;
  static bool blinkState = false;
  if (WiFi.status() != WL_CONNECTED) {
    if (millis() - lastBlinkMs > 500) {
      lastBlinkMs = millis();
      blinkState = !blinkState;
      setLed(blinkState);
    }
  } else {
    setLed(motionActive);
  }
}

// ---------------------------------------------------------------------------
// Wi-Fi / MQTT watchdog: reboot if either stays down too long, so the device
// self-recovers from a wedged connection without manual intervention.
// ---------------------------------------------------------------------------
void checkWatchdog() {
  if (WiFi.status() != WL_CONNECTED) {
    if (wifiDownSinceMs == 0) wifiDownSinceMs = millis();
    else if (millis() - wifiDownSinceMs > WATCHDOG_TIMEOUT_MS) {
      Serial.println("[Watchdog] Wi-Fi down too long, restarting");
      ESP.restart();
    }
  } else {
    wifiDownSinceMs = 0;
  }

  if (settings.mqttHost.length() > 0) {
    if (!mqttClient.connected()) {
      if (mqttDownSinceMs == 0) mqttDownSinceMs = millis();
      else if (millis() - mqttDownSinceMs > WATCHDOG_TIMEOUT_MS) {
        Serial.println("[Watchdog] MQTT down too long, restarting");
        ESP.restart();
      }
    } else {
      mqttDownSinceMs = 0;
    }
  } else {
    mqttDownSinceMs = 0;
  }
}

// ---------------------------------------------------------------------------
// Daily motion counter (resets at local midnight, once NTP time is known)
// ---------------------------------------------------------------------------
bool timeSynced() {
  return time(nullptr) > 1700000000; // sanity check that NTP has synced
}

void checkDailyReset() {
  if (!timeSynced()) return;
  time_t local = time(nullptr) + (int32_t)settings.utcOffsetHours * 3600;
  int32_t dayNum = local / 86400;
  if (lastResetDayNum == -1) {
    lastResetDayNum = dayNum; // first sync after boot: don't reset, count is already 0
  } else if (dayNum != lastResetDayNum) {
    lastResetDayNum = dayNum;
    dailyMotionCount = 0;
    filteredToday = 0;
    if (mqttClient.connected()) {
      mqttClient.publish(topicCountTodayState().c_str(), "0", true);
    }
    Serial.println("[Daily] motion counter reset");
  }
}

// ---------------------------------------------------------------------------
// Web server: API
// ---------------------------------------------------------------------------
void handleApiStatus() {
  JsonDocument doc;
  doc["device"] = deviceSlug;
  doc["fw"] = FW_VERSION;
  doc["motion"] = motionActive;
  doc["lastMotionAgoMs"] = lastMotionStartMs < 0 ? -1 : (int64_t)millis() - lastMotionStartMs;
  doc["uptimeMs"] = (uint32_t)millis();
  doc["wifiJoinTries"] = wifiJoinTries;
  doc["mqttDrops"] = mqttConnects ? mqttConnects - 1 : 0;
  doc["rssi"] = WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : 0;
  doc["ip"] = WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString() : "";
  doc["mqttConfigured"] = settings.mqttHost.length() > 0;
  doc["mqttConnected"] = mqttClient.connected();
  doc["motionCount"] = motionCount;
  doc["motionCountToday"] = dailyMotionCount;
  doc["pirRaw"] = pirRawNow;
  doc["filteredCount"] = filteredCount;
  doc["filteredToday"] = filteredToday;
  doc["sensLevel"] = settings.sensLevel;
  doc["warmupLeftS"] = !warmedUp && millis() < (uint32_t)settings.warmupS * 1000UL
                         ? ((uint32_t)settings.warmupS * 1000UL - millis()) / 1000 + 1 : 0;
  doc["freeHeap"] = ESP.getFreeHeap();

  String out;
  serializeJson(doc, out);
  server.send(200, "application/json", out);
}

void handleApiHistory() {
  JsonDocument doc;
  JsonArray arr = doc["agoMs"].to<JsonArray>();
  uint32_t now = millis();
  for (int i = 0; i < motionHistoryCount; i++) {
    int idx = (motionHistoryHead - 1 - i + MOTION_HISTORY_SIZE) % MOTION_HISTORY_SIZE;
    arr.add(now - motionHistory[idx]);
  }
  String out;
  serializeJson(doc, out);
  server.send(200, "application/json", out);
}

void addFilterJson(JsonDocument &doc) {
  doc["sensLevel"] = settings.sensLevel;
  doc["minPulseMs"] = settings.minPulseMs;
  doc["pulsesRequired"] = settings.pulsesRequired;
  doc["pulseWindowS"] = settings.pulseWindowS;
  doc["warmupS"] = settings.warmupS;
}

// Reads the sensitivity filter fields from a settings/import body. A level of
// 1..10 applies that preset; 0 means custom and takes the explicit values.
void readFilterJson(JsonDocument &doc) {
  if (doc["minPulseMs"].is<int>())     settings.minPulseMs = constrain(doc["minPulseMs"].as<int>(), 0, 10000);
  if (doc["pulsesRequired"].is<int>()) settings.pulsesRequired = constrain(doc["pulsesRequired"].as<int>(), 1, MAX_PULSES_REQUIRED);
  if (doc["pulseWindowS"].is<int>())   settings.pulseWindowS = constrain(doc["pulseWindowS"].as<int>(), 0, 600);
  if (doc["warmupS"].is<int>())        settings.warmupS = constrain(doc["warmupS"].as<int>(), 0, 600);
  if (doc["sensLevel"].is<int>()) {
    int lvl = doc["sensLevel"].as<int>();
    if (!applySensitivityLevel(settings, lvl)) settings.sensLevel = 0;
  }
  sanitizeFilter(settings);
}

void handleApiGetSettings() {
  if (!ensureAuth()) return;
  JsonDocument doc;
  JsonArray presets = doc["presets"].to<JsonArray>();
  for (int i = 0; i < SENS_LEVELS; i++) {
    JsonArray p = presets.add<JsonArray>();
    p.add(SENS_PRESETS[i].minPulseMs);
    p.add(SENS_PRESETS[i].pulses);
    p.add(SENS_PRESETS[i].windowS);
  }
  doc["deviceName"] = settings.deviceName;
  doc["mqttId"] = settings.mqttId;
  doc["extraHoldMs"] = settings.extraHoldMs;
  doc["mqttHost"] = settings.mqttHost;
  doc["mqttPort"] = settings.mqttPort;
  doc["mqttUser"] = settings.mqttUser;
  doc["webUser"] = settings.webUser;
  doc["utcOffsetHours"] = settings.utcOffsetHours;
  addFilterJson(doc);
  String out;
  serializeJson(doc, out);
  server.send(200, "application/json", out);
}

void handleApiPostSettings() {
  if (!ensureAuth()) return;
  if (!server.hasArg("plain")) {
    server.send(400, "text/plain", "missing body");
    return;
  }

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, server.arg("plain"));
  if (err) {
    server.send(400, "text/plain", "bad json");
    return;
  }

  // Not part of export/import: a copied ID would make two devices collide.
  if (doc["mqttId"].is<const char*>()) {
    String id = cleanMqttId(doc["mqttId"].as<String>());
    if (id.length() && id != deviceSlug) changeMqttId(id);
  }
  if (doc["deviceName"].is<const char*>() && strlen(doc["deviceName"]) > 0)
    settings.deviceName = doc["deviceName"].as<String>();
  if (doc["extraHoldMs"].is<uint32_t>())
    settings.extraHoldMs = doc["extraHoldMs"].as<uint32_t>();
  if (doc["mqttHost"].is<const char*>())
    settings.mqttHost = doc["mqttHost"].as<String>();
  if (doc["mqttPort"].is<uint16_t>() && doc["mqttPort"].as<int>() > 0)
    settings.mqttPort = doc["mqttPort"].as<uint16_t>();
  if (doc["mqttUser"].is<const char*>())
    settings.mqttUser = doc["mqttUser"].as<String>();
  if (doc["mqttPass"].is<const char*>() && strlen(doc["mqttPass"]) > 0)
    settings.mqttPass = doc["mqttPass"].as<String>();
  if (doc["webUser"].is<const char*>())
    settings.webUser = doc["webUser"].as<String>();
  if (doc["webPass"].is<const char*>() && strlen(doc["webPass"]) > 0)
    settings.webPass = doc["webPass"].as<String>();
  if (doc["utcOffsetHours"].is<int8_t>())
    settings.utcOffsetHours = doc["utcOffsetHours"].as<int8_t>();
  readFilterJson(doc);

  saveSettings(settings);
  publishSensitivity();

  // Re-apply MQTT connection with new settings.
  if (mqttClient.connected()) mqttClient.disconnect();
  lastMqttAttemptMs = 0;

  server.send(200, "application/json", "{\"ok\":true}");
}

void handleApiSettingsExport() {
  if (!ensureAuth()) return;
  JsonDocument doc;
  doc["deviceName"] = settings.deviceName;
  doc["extraHoldMs"] = settings.extraHoldMs;
  doc["mqttHost"] = settings.mqttHost;
  doc["mqttPort"] = settings.mqttPort;
  doc["mqttUser"] = settings.mqttUser;
  doc["mqttPass"] = settings.mqttPass;
  doc["webUser"] = settings.webUser;
  doc["webPass"] = settings.webPass;
  doc["utcOffsetHours"] = settings.utcOffsetHours;
  addFilterJson(doc);
  String out;
  serializeJson(doc, out);
  server.sendHeader("Content-Disposition", "attachment; filename=\"" + deviceSlug + "-settings.json\"");
  server.send(200, "application/json", out);
}

void handleApiSettingsImport() {
  if (!ensureAuth()) return;
  if (!server.hasArg("plain")) {
    server.send(400, "text/plain", "missing body");
    return;
  }

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, server.arg("plain"));
  if (err) {
    server.send(400, "text/plain", "bad json");
    return;
  }

  if (doc["deviceName"].is<const char*>()) settings.deviceName = doc["deviceName"].as<String>();
  if (doc["extraHoldMs"].is<uint32_t>()) settings.extraHoldMs = doc["extraHoldMs"].as<uint32_t>();
  if (doc["mqttHost"].is<const char*>()) settings.mqttHost = doc["mqttHost"].as<String>();
  if (doc["mqttPort"].is<uint16_t>()) settings.mqttPort = doc["mqttPort"].as<uint16_t>();
  if (doc["mqttUser"].is<const char*>()) settings.mqttUser = doc["mqttUser"].as<String>();
  if (doc["mqttPass"].is<const char*>()) settings.mqttPass = doc["mqttPass"].as<String>();
  if (doc["webUser"].is<const char*>()) settings.webUser = doc["webUser"].as<String>();
  if (doc["webPass"].is<const char*>()) settings.webPass = doc["webPass"].as<String>();
  if (doc["utcOffsetHours"].is<int8_t>()) settings.utcOffsetHours = doc["utcOffsetHours"].as<int8_t>();
  readFilterJson(doc);

  saveSettings(settings);
  if (mqttClient.connected()) mqttClient.disconnect();
  lastMqttAttemptMs = 0;

  server.send(200, "application/json", "{\"ok\":true}");
}

void handleApiRestart() {
  if (!ensureAuth()) return;
  server.send(200, "application/json", "{\"ok\":true}");
  delay(300);
  ESP.restart();
}

void handleApiResetWifi() {
  if (!ensureAuth()) return;
  server.send(200, "application/json", "{\"ok\":true}");
  delay(300);
  factoryReset();
}

// Firmware upload (OTA)
void handleUpdateUpload() {
  HTTPUpload &upload = server.upload();
  if (upload.status == UPLOAD_FILE_START) {
    Serial.printf("[OTA] start: %s\n", upload.filename.c_str());
    if (!Update.begin(UPDATE_SIZE_UNKNOWN)) {
      Update.printError(Serial);
    }
  } else if (upload.status == UPLOAD_FILE_WRITE) {
    if (Update.write(upload.buf, upload.currentSize) != upload.currentSize) {
      Update.printError(Serial);
    }
  } else if (upload.status == UPLOAD_FILE_END) {
    if (Update.end(true)) {
      Serial.printf("[OTA] success: %u bytes\n", upload.totalSize);
    } else {
      Update.printError(Serial);
    }
  }
}

void handleUpdateResult() {
  if (!ensureAuth()) return;
  bool ok = !Update.hasError();
  server.send(ok ? 200 : 500, "text/plain", ok ? "OK" : "Update failed");
  if (ok) {
    delay(500);
    ESP.restart();
  }
}

// ---------------------------------------------------------------------------
// Web server: pages
// ---------------------------------------------------------------------------
void setupWebServer() {
  server.on("/", HTTP_GET, []() {
    server.send(200, "text/html", htmlPage(DASHBOARD_HTML));
  });

  server.on("/settings", HTTP_GET, []() {
    if (!ensureAuth()) return;
    server.send(200, "text/html", htmlPage(SETTINGS_HTML));
  });

  server.on("/update", HTTP_GET, []() {
    if (!ensureAuth()) return;
    server.send(200, "text/html", htmlPage(UPDATE_HTML));
  });

  server.on("/api/status", HTTP_GET, handleApiStatus);
  server.on("/api/history", HTTP_GET, handleApiHistory);
  server.on("/api/settings", HTTP_GET, handleApiGetSettings);
  server.on("/api/settings", HTTP_POST, handleApiPostSettings);
  server.on("/api/settings/export", HTTP_GET, handleApiSettingsExport);
  server.on("/api/settings/import", HTTP_POST, handleApiSettingsImport);
  server.on("/api/restart", HTTP_POST, handleApiRestart);
  server.on("/api/reset-wifi", HTTP_POST, handleApiResetWifi);

  server.on("/update", HTTP_POST, handleUpdateResult, handleUpdateUpload);

  server.onNotFound([]() {
    server.send(404, "text/plain", "Not found");
  });

  server.begin();
}

// ---------------------------------------------------------------------------
// Wi-Fi provisioning
// ---------------------------------------------------------------------------
bool shouldSaveWifiConfig = false;
void saveWifiConfigCallback() { shouldSaveWifiConfig = true; }

// Keeps trying the saved network. A single attempt often fails right after a
// restart, and going straight to the portal would take the sensor offline.
static const uint32_t WIFI_JOIN_TOTAL_MS = 5UL * 60UL * 1000UL;
static const uint32_t WIFI_JOIN_TRY_MS = 15000;

bool joinSavedWifi() {
  uint32_t startMs = millis();
  while (millis() - startMs < WIFI_JOIN_TOTAL_MS) {
    wifiJoinTries++;
    Serial.printf("[WiFi] joining saved network, try %lu\n", (unsigned long)wifiJoinTries);
    WiFi.begin(); // no arguments = saved credentials
    uint32_t tryMs = millis();
    while (millis() - tryMs < WIFI_JOIN_TRY_MS) {
      if (WiFi.status() == WL_CONNECTED) return true;
      updateLed();
      delay(50);
    }
    WiFi.disconnect();
    delay(500);
  }
  return false;
}

void setupWifi() {
  char nameBuf[40];
  char hostBuf[64];
  char portBuf[6];
  char userBuf[40];
  char passBuf[40];

  settings.deviceName.toCharArray(nameBuf, sizeof(nameBuf));
  settings.mqttHost.toCharArray(hostBuf, sizeof(hostBuf));
  snprintf(portBuf, sizeof(portBuf), "%u", settings.mqttPort);
  settings.mqttUser.toCharArray(userBuf, sizeof(userBuf));
  settings.mqttPass.toCharArray(passBuf, sizeof(passBuf));

  WiFiManagerParameter p_name("name", "Device name", nameBuf, sizeof(nameBuf));
  WiFiManagerParameter p_host("mhost", "MQTT broker host", hostBuf, sizeof(hostBuf));
  WiFiManagerParameter p_port("mport", "MQTT broker port", portBuf, sizeof(portBuf));
  WiFiManagerParameter p_user("muser", "MQTT username", userBuf, sizeof(userBuf));
  WiFiManagerParameter p_pass("mpass", "MQTT password", passBuf, sizeof(passBuf));

  WiFiManager wm;
  wm.setSaveConfigCallback(saveWifiConfigCallback);
  wm.addParameter(&p_name);
  wm.addParameter(&p_host);
  wm.addParameter(&p_port);
  wm.addParameter(&p_user);
  wm.addParameter(&p_pass);

  uint8_t mac[6];
  WiFi.macAddress(mac);
  char apName[40];
  snprintf(apName, sizeof(apName), "%s-%02X%02X", AP_NAME_PREFIX, mac[4], mac[5]);

  // The portal opens when no network is saved, or when the saved one can't be
  // joined (e.g. its password changed). After it times out we restart and retry.
  WiFi.mode(WIFI_STA);
  bool saved = wm.getWiFiIsSaved();
  bool ok = saved && joinSavedWifi();
  if (!ok) {
    Serial.printf("[WiFi] starting portal AP: %s\n", apName);
    wm.setConfigPortalTimeout(saved ? 120 : 300);
    ok = wm.startConfigPortal(apName, AP_PASSWORD);
  }
  if (!ok) {
    Serial.println("[WiFi] failed to connect / portal timed out, restarting");
    ESP.restart();
  }

  if (shouldSaveWifiConfig) {
    settings.deviceName = String(p_name.getValue());
    settings.mqttHost = String(p_host.getValue());
    settings.mqttPort = (uint16_t)String(p_port.getValue()).toInt();
    if (settings.mqttPort == 0) settings.mqttPort = 1883;
    settings.mqttUser = String(p_user.getValue());
    String newPass = String(p_pass.getValue());
    if (newPass.length()) settings.mqttPass = newPass;
    saveSettings(settings);
  }

  Serial.print("[WiFi] connected, IP: ");
  Serial.println(WiFi.localIP());
}

// ---------------------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\n[Boot] Motion sensor starting");

  pinMode(PIR_PIN, INPUT);
  pirRawLast = digitalRead(PIR_PIN) == HIGH;

  pinMode(STATUS_LED_PIN, OUTPUT);
  setLed(false);

  loadSettings(settings);

  setupWifi();
  // Mains powered: power saving delays traffic by up to seconds and drops MQTT.
  WiFi.setSleep(false);
  configTime(0, 0, "pool.ntp.org", "time.nist.gov");

  if (settings.mqttId.length() == 0) {
    settings.mqttId = makeSlug(settings.deviceName);
    saveSettings(settings);
  }
  deviceSlug = settings.mqttId;
  Serial.printf("[Boot] device slug: %s\n", deviceSlug.c_str());

  String hostname = makeSlug(settings.deviceName);
  if (MDNS.begin(hostname.c_str())) {
    MDNS.addService("http", "tcp", 80);
    Serial.printf("[mDNS] http://%s.local/\n", hostname.c_str());
  }

  mqttClient.setBufferSize(1024);
  mqttClient.setKeepAlive(30);     // ride out short WiFi interruptions
  mqttClient.setSocketTimeout(5);  // the sensor is not read while this waits
  mqttClient.setCallback(onMqttMessage);

  setupWebServer();
  Serial.println("[Boot] web server ready");
}

void loop() {
  server.handleClient();

  if (settings.mqttHost.length() > 0) {
    if (!mqttClient.connected()) {
      mqttReconnect();
    } else {
      mqttClient.loop();
    }
  }

  handlePir();
  updateLed();
  checkWatchdog();
  checkDailyReset();

  if (mqttClient.connected() && millis() - lastMqttPublishMs > 30000) {
    lastMqttPublishMs = millis();
    publishPeriodic();
  }
}
