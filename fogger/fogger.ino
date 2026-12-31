// Fogger Wi-Fi remote: NodeMCU ESP8266 in place of the 433 MHz receiver board
// Needs the ESP8266 board package and the PubSubClient library (Nick O'Leary).
// Serial Monitor: 9600 baud (bench only, never USB while on the fogger).
//
// Wired directly:   fogger GND -> GND,  DO -> D1,  +5V -> VIN
//
// Fogger lights:
//   Blinking BLUE  connecting to Wi-Fi
//   Solid GREEN    connected, open http://fogger.local
//   Solid RED      could not connect, setup hotspot is on
//
// On RED: join the "Fogger-Setup" hotspot from a phone and open
// http://192.168.4.1/wifi to enter new Wi-Fi details.
// The fog and light buttons also work there, at http://192.168.4.1
//
// MQTT (optional, off until a broker is set here or on the /wifi page):
//   fogger/fog/set     milliseconds of fog, e.g. 2000 (5000 max), or OFF
//   fogger/light/set   a light or effect name, e.g. Red, Strobe or Rainbow
//   fogger/status      online / offline, sent by the fogger
// "fogger" is the name set on the /wifi page, so two foggers need two names.
// Home Assistant finds the fogger by itself once both use the same broker.

#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <ESP8266mDNS.h>
#include <DNSServer.h>
#include <EEPROM.h>
#include <PubSubClient.h>
#include <WiFiClientSecure.h>
#include <memory>
#include <time.h>
#include "web_pages.h"

// ---- Settings ----
// Leave the Wi-Fi name blank to set it from the hotspot instead. If you fill it
// in, don't share or commit this file.
// These are used until Wi-Fi details are saved from the web page. After that the saved
// ones win, even if you upload the sketch again.
const char *WIFI_NAME = "";
const char *WIFI_PASSWORD = "";

// Sets the web address (http://fogger.local), the hotspot (Fogger-Setup), the
// MQTT topics and the Home Assistant name
const char *DEFAULT_NAME = "Fogger";  // 24 characters or less
const char *HOTSPOT_PASSWORD = "fogger123";  // 8 characters or more

// MQTT broker, saved from the web page the same way. Blank turns MQTT off.
// Use an IP address, names ending in .local won't work here.
const char *MQTT_HOST = "";
const uint16_t MQTT_PORT = 1883;
const char *MQTT_USER = "";
const char *MQTT_PASSWORD = "";
// -----------------------

// Set to true only if you add an NPN transistor on DO
const bool INVERTED = false;

const int DO_PIN = 5;  // D1
const int NANO_PIN = 14;  // D5, serial to the optional Nano. Not D4: held low, it stops the ESP booting
const unsigned long MAX_FOG_MS = 5000;

const unsigned long CONNECT_MS = 30000;  // give up and open the hotspot
const unsigned long BLINK_MS = 1000;
const unsigned long DROP_MS = 10000;     // ignore Wi-Fi drops shorter than this
const unsigned long RETRY_MS = 60000;    // hotspot on: how often to retry Wi-Fi
const unsigned long RETRY_TRY_MS = 15000;  // and how long each retry lasts

const unsigned long MQTT_RETRY_MS = 30000;
const unsigned long TLS_RETRY_MS = 60000;  // a failed TLS try holds up the web page longer
const unsigned long INFO_MS = 60000;  // how often to send signal etc. to MQTT
const unsigned long MQTT_SETTLE_MS = 2000;  // ignore commands just after joining

const uint8_t FOG_ON = 0x01, FOG_OFF = 0x03;
const uint8_t RED = 0x04, GREEN = 0x05, BLUE = 0x06, LIGHT_OFF = 0x24;
const uint8_t DIMMER = 0x12, BRIGHTER = 0x11;

struct Button {
  uint8_t code;
  const char *name;
  const char *color;  // web page swatch, roughly matched. nullptr = not a color
};

const Button BUTTONS[] = {
  {0x04, "Red", "#ff3b30"},          {0x13, "Yellow-green", "#b8e02e"},
  {0x05, "Green", "#22c840"},        {0x18, "Green 2", "#1fd98a"},
  {0x19, "Green 3", "#17c9b4"},      {0x16, "Light blue", "#5cc8ff"},
  {0x06, "Blue", "#2f6bff"},         {0x15, "Dark blue", "#2340c9"},
  {0x20, "Dark blue 2", "#3a2fb8"},  {0x23, "Blue-violet", "#6d45f5"},
  {0x22, "Purple", "#9a3df0"},       {0x17, "Grey-purple", "#a596c4"},
  {0x21, "Magenta", "#ef35c8"},      {0x14, "Pink", "#ff8fc0"},
  {0x07, "Jump", nullptr},           {0x08, "Gradual", nullptr},
  {0x09, "Pulse", nullptr},          {0x10, "Strobe", nullptr},
  {0x12, "Dimmer", nullptr},         {0x11, "Brighter", nullptr},
  {0x24, "Light off", nullptr},
};

// ---- Effects ----
// Played by this board, by sending one color after another. Each step is a
// light code and how long to hold it in ms. Sending a code and the quiet time
// after it take about 0.45 s, so shorter steps are stretched to MIN_STEP_MS. To make your own, add a
// list of steps and a line in EFFECTS.

struct Step {
  uint8_t code;
  uint16_t ms;
};

const Step RAINBOW[] = {
  {0x04, 1200}, {0x13, 1200}, {0x05, 1200}, {0x19, 1200}, {0x16, 1200},
  {0x06, 1200}, {0x23, 1200}, {0x22, 1200}, {0x21, 1200}, {0x14, 1200},
};
const Step OCEAN[] = {
  {0x15, 2500}, {0x06, 2000}, {0x16, 1500}, {0x19, 2000}, {0x16, 1500}, {0x06, 2000},
};
const Step EMBERS[] = {
  {0x04, 1800}, {0x14, 400}, {0x04, 900}, {0x21, 500}, {0x04, 1400},
};
const Step STORM[] = {
  {0x15, 3500}, {0x16, 300}, {0x20, 2500}, {0x15, 4500}, {0x16, 300}, {0x24, 700},
};
const Step POLICE[] = {{0x04, 500}, {0x06, 500}};
const Step PARTY[] = {
  {0x04, 600}, {0x05, 600}, {0x06, 600}, {0x13, 600}, {0x21, 600}, {0x16, 600},
  {0x22, 600}, {0x14, 600},
};
const Step HALLOWEEN[] = {
  {0x22, 2200}, {0x05, 1400}, {0x22, 1600}, {0x04, 900}, {0x05, 1200},
};
const Step CHRISTMAS[] = {{0x04, 1500}, {0x05, 1500}};

struct Effect {
  const char *name;
  const Step *steps;
  uint8_t count;
  bool shuffle;  // random order and timing, for a less mechanical look
};

#define STEPS(list) list, sizeof(list) / sizeof(list[0])
const Effect EFFECTS[] = {
  {"Rainbow", STEPS(RAINBOW), false},     {"Ocean", STEPS(OCEAN), false},
  {"Embers", STEPS(EMBERS), true},        {"Storm", STEPS(STORM), true},
  {"Police", STEPS(POLICE), false},       {"Party", STEPS(PARTY), true},
  {"Halloween", STEPS(HALLOWEEN), false}, {"Christmas", STEPS(CHRISTMAS), false},
};
const int EFFECT_COUNT = sizeof(EFFECTS) / sizeof(EFFECTS[0]);
const unsigned long MIN_STEP_MS = 450;

int effect = -1;  // index in EFFECTS, -1 = none playing
int effectStep = 0;
int effectSpeed = 2;  // 1 slow, 2 normal, 3 fast
unsigned long effectStart = 0;  // when the current step began
unsigned long effectHold = 0;   // and how long it lasts

// Shown on the web page, counted since power-up
unsigned long wifiJoins = 0;
unsigned long mqttJoins = 0;
unsigned long lastDropSeconds = 0;  // uptime when Wi-Fi last dropped, 0 = never
unsigned long fogCount = 0;
unsigned long fogTotalMs = 0;
String lastCommand;

unsigned long uptimeSeconds() {
  return micros64() / 1000000;
}

// What to go back to when Home Assistant says "on"
uint8_t lastColor = GREEN;
int lastEffect = -1;

uint8_t currentLight = 0;  // last color or effect sent, shown on the web page

// ---- Saved settings ----

struct WifiInfo {
  uint32_t magic;
  char name[33];
  char password[65];
};

const uint32_t WIFI_MAGIC = 0xF0661E01;
WifiInfo wifi;

struct MqttInfo {
  uint32_t magic;
  uint16_t port;
  char host[65];
  char user[65];
  char password[65];
};

const uint32_t MQTT_MAGIC = 0xF0661E02;
const int MQTT_ADDRESS = sizeof(WifiInfo);  // stored after the Wi-Fi details
MqttInfo mqttInfo;

struct NameInfo {
  uint32_t magic;
  char name[25];
};

const uint32_t NAME_MAGIC = 0xF0661E03;
const int NAME_ADDRESS = MQTT_ADDRESS + sizeof(MqttInfo);
NameInfo nameInfo;
String slug;  // the name as used in addresses: "Porch Fogger" -> "porch-fogger"

void updateSlug() {
  slug = "";
  for (const char *c = nameInfo.name; *c; c++) {
    if (isalnum((uint8_t)*c)) slug += (char)tolower(*c);
    else if (slug.length() && !slug.endsWith("-")) slug += '-';
  }
  if (slug.endsWith("-")) slug.remove(slug.length() - 1);
  if (!slug.length()) slug = "fogger";
}

// check is a CA certificate, a SHA-1 fingerprint, or blank. It is big, so it
// stays in flash and is only read when needed.
struct TlsInfo {
  uint32_t magic;
  uint8_t on;
  char check[2401];
};

const uint32_t TLS_MAGIC = 0xF0661E04;
const int TLS_ADDRESS = NAME_ADDRESS + sizeof(NameInfo);
const int SETTINGS_SIZE = TLS_ADDRESS + sizeof(TlsInfo);
bool tlsOn = false;

String loadTls() {
  EEPROM.begin(SETTINGS_SIZE);
  String check;
  {
    const TlsInfo *saved = (const TlsInfo *)(EEPROM.getConstDataPtr() + TLS_ADDRESS);
    tlsOn = saved->magic == TLS_MAGIC && saved->on == 1;
    if (saved->magic == TLS_MAGIC) check = saved->check;
  }
  EEPROM.end();
  return check;
}

bool saveWifi(const String &name, const String &password) {
  memset(&wifi, 0, sizeof(wifi));
  wifi.magic = WIFI_MAGIC;
  strlcpy(wifi.name, name.c_str(), sizeof(wifi.name));
  strlcpy(wifi.password, password.c_str(), sizeof(wifi.password));
  EEPROM.begin(SETTINGS_SIZE);
  EEPROM.put(0, wifi);
  return EEPROM.end();
}

bool saveName(const String &name) {
  memset(&nameInfo, 0, sizeof(nameInfo));
  nameInfo.magic = NAME_MAGIC;
  strlcpy(nameInfo.name, name.c_str(), sizeof(nameInfo.name));
  updateSlug();
  EEPROM.begin(SETTINGS_SIZE);
  EEPROM.put(NAME_ADDRESS, nameInfo);
  return EEPROM.end();
}

bool saveTls(bool on, const String &check) {
  std::unique_ptr<TlsInfo> info(new TlsInfo());
  info->magic = TLS_MAGIC;
  info->on = on;
  strlcpy(info->check, check.c_str(), sizeof(info->check));
  EEPROM.begin(SETTINGS_SIZE);
  EEPROM.put(TLS_ADDRESS, *info);
  return EEPROM.end();
}

void loadSettings() {
  EEPROM.begin(SETTINGS_SIZE);
  EEPROM.get(NAME_ADDRESS, nameInfo);
  if (nameInfo.magic != NAME_MAGIC) {
    memset(&nameInfo, 0, sizeof(nameInfo));
    strlcpy(nameInfo.name, DEFAULT_NAME, sizeof(nameInfo.name));
  }
  updateSlug();
  EEPROM.get(0, wifi);
  if (wifi.magic != WIFI_MAGIC) {  // nothing saved yet
    memset(&wifi, 0, sizeof(wifi));
    strlcpy(wifi.name, WIFI_NAME, sizeof(wifi.name));
    strlcpy(wifi.password, WIFI_PASSWORD, sizeof(wifi.password));
  }
  EEPROM.get(MQTT_ADDRESS, mqttInfo);
  if (mqttInfo.magic != MQTT_MAGIC) {
    memset(&mqttInfo, 0, sizeof(mqttInfo));
    mqttInfo.port = MQTT_PORT;
    strlcpy(mqttInfo.host, MQTT_HOST, sizeof(mqttInfo.host));
    strlcpy(mqttInfo.user, MQTT_USER, sizeof(mqttInfo.user));
    strlcpy(mqttInfo.password, MQTT_PASSWORD, sizeof(mqttInfo.password));
  }
  EEPROM.end();
}

bool saveMqtt(const String &host, uint16_t port, const String &user,
              const String &password) {
  memset(&mqttInfo, 0, sizeof(mqttInfo));
  mqttInfo.magic = MQTT_MAGIC;
  mqttInfo.port = port;
  strlcpy(mqttInfo.host, host.c_str(), sizeof(mqttInfo.host));
  strlcpy(mqttInfo.user, user.c_str(), sizeof(mqttInfo.user));
  strlcpy(mqttInfo.password, password.c_str(), sizeof(mqttInfo.password));
  EEPROM.begin(SETTINGS_SIZE);
  EEPROM.put(MQTT_ADDRESS, mqttInfo);
  return EEPROM.end();
}

// ---- Fogger signal ----

// The fogger can freeze until it is unplugged if different codes arrive with no
// pause between them
const unsigned long QUIET_MS = 250;
// How many times to send each light code. Raise it if some presses are missed.
const int LIGHT_REPEATS = 3;
uint8_t lastCode = 0;
unsigned long lastCodeEnd = 0;

void setLine(bool on) {
  digitalWrite(DO_PIN, on != INVERTED ? HIGH : LOW);
}

// Wi-Fi interrupts could stretch a pulse and garble the code, so they are held
// off except early in the low part, which leaves time to catch up
void pulse(unsigned int highUs, unsigned int lowUs) {
  noInterrupts();
  setLine(true);
  delayMicroseconds(highUs);
  setLine(false);
  unsigned long lowStart = micros();
  interrupts();
  delayMicroseconds(lowUs - 250);
  noInterrupts();
  while (micros() - lowStart < lowUs) {}
  interrupts();
}

void endPulse() {
  noInterrupts();
  setLine(true);
  delayMicroseconds(400);
  setLine(false);
  interrupts();
  delay(12);  // also lets Wi-Fi run
}

// One byte at 9600 baud
void sendToNano(uint8_t value) {
  unsigned int bits = 0x200 | (value << 1);  // start bit, 8 data bits, stop bit
  noInterrupts();
  unsigned long start = micros();
  for (int i = 0; i < 10; i++) {
    digitalWrite(NANO_PIN, (bits >> i) & 1);
    while (micros() - start < (i + 1) * 104UL) {}
  }
  interrupts();
}

// Each repeat takes about 64 ms
void sendButton(uint8_t button, int repeats) {
  if (button != FOG_ON && button != FOG_OFF && button != DIMMER && button != BRIGHTER) {
    currentLight = button;
  }
  if (button != lastCode) {
    unsigned long quiet = millis() - lastCodeEnd;
    if (quiet < QUIET_MS) delay(QUIET_MS - quiet);
  }
  lastCode = button;
  uint8_t check = ~button;
  uint32_t code = 0xA7FC0000UL | ((uint32_t)button << 8) | check;
  // The same command for an Arduino Nano on D5, if one is connected. See fogger_nano
  const uint8_t message[] = {0xA5, button, (uint8_t)repeats,
                             (uint8_t)(0xA5 ^ button ^ repeats ^ 0xFF)};
  for (uint8_t b : message) sendToNano(b);
  endPulse();  // sync
  for (int n = 0; n < repeats; n++) {
    for (int i = 31; i >= 0; i--) {
      if ((code >> i) & 1) pulse(1200, 400);
      else                 pulse(400, 1200);
    }
    endPulse();
  }
  endPulse();  // a second ending, in case the fogger missed the first
  lastCodeEnd = millis();
}

void fogOff() {
  // Sent three times so one missed code can't leave the fog on
  for (int n = 0; n < 3; n++) {
    sendButton(FOG_OFF, 8);
    delay(100);
  }
}

// Runs start to finish here, so a Wi-Fi drop can't leave the fog on
void fogBurst(unsigned long ms) {
  if (ms > MAX_FOG_MS) ms = MAX_FOG_MS;
  fogCount++;
  fogTotalMs += ms;
  unsigned long start = millis();
  sendButton(FOG_ON, 4);
  while (millis() - start < ms) {
    if (ms - (millis() - start) > 500) sendButton(FOG_ON, 2);
    delay(5);
  }
  fogOff();
}

// ---- Playing effects ----

// Light presses wait here until loop() sends them. Quick presses replace each
// other, so only the last color is sent.
uint8_t nextLight = 0;  // 0 = nothing waiting
unsigned long pressedAt = 0;
const unsigned long SETTLE_MS = 100;  // let the web reply finish before sending
int nextDim = 0;        // presses waiting: below 0 dimmer, above 0 brighter

void startEffect(int index) {
  nextLight = 0;
  effect = index;
  lastEffect = index;
  effectStep = -1;
  effectHold = 0;  // first step right away
}

// A plain color or built-in effect replaces whatever is playing
void pressLight(uint8_t code) {
  pressedAt = millis();
  if (code == DIMMER || code == BRIGHTER) {
    nextDim = constrain(nextDim + (code == BRIGHTER ? 1 : -1), -10, 10);
    return;
  }
  effect = -1;
  nextLight = code;
  currentLight = code;
  if (code != LIGHT_OFF) {
    lastColor = code;
    lastEffect = -1;
  }
}

// Sends at most one press, once the fogger has had its quiet time
void sendPresses() {
  if (millis() - lastCodeEnd < QUIET_MS || millis() - pressedAt < SETTLE_MS) return;
  if (nextLight) {
    uint8_t code = nextLight;
    nextLight = 0;
    sendButton(code, LIGHT_REPEATS);
  } else if (nextDim) {
    uint8_t code = nextDim > 0 ? BRIGHTER : DIMMER;
    nextDim += nextDim > 0 ? -1 : 1;
    sendButton(code, LIGHT_REPEATS);
  }
}

bool lightIsOn() {
  return effect >= 0 || (currentLight != 0 && currentLight != LIGHT_OFF);
}

void lightOn() {
  if (lightIsOn()) return;
  if (lastEffect >= 0) startEffect(lastEffect);
  else pressLight(lastColor);
}

const char *lightName() {
  if (effect >= 0) return EFFECTS[effect].name;
  for (const Button &b : BUTTONS) {
    if (b.code == currentLight) return b.name;
  }
  return "Light off";
}

void updateEffect() {
  if (effect < 0 || millis() - effectStart < effectHold) return;
  const Effect &e = EFFECTS[effect];
  unsigned long percent = effectSpeed == 1 ? 200 : effectSpeed == 3 ? 60 : 100;
  if (e.shuffle) {
    // Any step but the one just shown
    if (effectStep < 0) effectStep = random(e.count);
    else effectStep = (effectStep + random(1, e.count)) % e.count;
    percent = percent * random(60, 141) / 100;
  } else {
    effectStep = (effectStep + 1) % e.count;
  }
  effectStart = millis();
  effectHold = max(e.steps[effectStep].ms * percent / 100, MIN_STEP_MS);
  sendButton(e.steps[effectStep].code, LIGHT_REPEATS);
}

// ---- MQTT ----

WiFiClient mqttNet;
PubSubClient mqtt(mqttNet);
unsigned long lastInfo = 0;
String sentLight;  // light state last sent to MQTT
unsigned long mqttLastTry = 0;
unsigned long mqttJoined = 0;
bool mqttTryNow = true;
String mqttProblem;  // why the last try failed, for the web page

// Only created while TLS is on, it needs a lot of memory
BearSSL::WiFiClientSecure *tlsNet = nullptr;
BearSSL::X509List *tlsCa = nullptr;
bool tlsChecked = false;    // is the broker's identity checked?
bool tlsSizeKnown = false;  // has the broker been asked for small packets?

// Certificates have dates, so checking one needs the time from the internet
bool waitingForClock() {
  return tlsCa && time(nullptr) < 1700000000;
}

const char *mqttStatus() {
  if (mqtt.connected()) return "connected";
  if (mqttInfo.host[0] == 0) return "off";
  if (waitingForClock()) return "waiting for the time";
  return "not connected";
}


String escapeJson(const char *text) {
  String out;
  for (; *text; text++) {
    if (*text == '"' || *text == '\\') out += '\\';
    if ((uint8_t)*text >= 0x20) out += *text;
  }
  return out;
}

String topicFor(const char *what) {
  return slug + "/" + what;
}

// ---- Home Assistant ----
// Describes each control to Home Assistant's MQTT discovery. The ids come from
// the chip, so renaming the fogger keeps the same devices and history.

void announce(const char *type, const char *id, const String &settings) {
  String device = "fogger_" + String(ESP.getChipId(), HEX);
  String json = "{" + settings;
  json += ",\"unique_id\":\"" + device + "_" + id;
  json += "\",\"availability_topic\":\"" + topicFor("status");
  json += "\",\"device\":{\"identifiers\":[\"" + device;
  json += "\"],\"name\":\"" + escapeJson(nameInfo.name);
  json += "\",\"model\":\"Fogger Wi-Fi remote\",\"configuration_url\":\"http://";
  json += WiFi.localIP().toString() + "/\"}}";
  String topic = "homeassistant/" + String(type) + "/" + device + "/" + id + "/config";
  // Sent in pieces, it is bigger than the library's message buffer
  if (!mqtt.beginPublish(topic.c_str(), json.length(), true)) return;
  mqtt.print(json);
  mqtt.endPublish();
}

void announceButton(const char *id, const char *name, const char *topic, const char *payload) {
  announce("button", id, "\"name\":\"" + String(name) + "\",\"command_topic\":\"" +
           topicFor(topic) + "\",\"payload_press\":\"" + payload + "\"");
}

void announceSensor(const char *id, const char *name, const char *extra) {
  announce("sensor", id, "\"name\":\"" + String(name) + "\",\"state_topic\":\"" +
           topicFor("info") + "\",\"value_template\":\"{{ value_json." + id +
           " }}\",\"entity_category\":\"diagnostic\"" + extra);
}

void announceAll() {
  // Colors and effects both go in the light's effect list
  String light = "\"name\":null,\"command_topic\":\"" + topicFor("light/switch");
  light += "\",\"state_topic\":\"" + topicFor("light/on");
  light += "\",\"effect_command_topic\":\"" + topicFor("light/set");
  light += "\",\"effect_state_topic\":\"" + topicFor("light/state");
  light += "\",\"effect_list\":[";
  for (const Button &b : BUTTONS) {
    if (b.code == DIMMER || b.code == BRIGHTER || b.code == LIGHT_OFF) continue;
    light += "\"" + String(b.name) + "\",";
  }
  for (int i = 0; i < EFFECT_COUNT; i++) {
    if (i) light += ",";
    light += "\"" + String(EFFECTS[i].name) + "\"";
  }
  light += "]";
  announce("light", "light", light);
  announceButton("fog1", "Fog 1 second", "fog/set", "1000");
  announceButton("fog2", "Fog 2 seconds", "fog/set", "2000");
  announceButton("fog5", "Fog 5 seconds", "fog/set", "5000");
  announceButton("fogoff", "Fog off", "fog/set", "OFF");
  announceButton("dimmer", "Dimmer", "light/set", "Dimmer");
  announceButton("brighter", "Brighter", "light/set", "Brighter");
  announceSensor("signal", "Wi-Fi signal", ",\"device_class\":\"signal_strength\","
                 "\"unit_of_measurement\":\"dBm\",\"state_class\":\"measurement\"");
  announceSensor("ip", "IP address", "");
  announceSensor("reconnects", "Wi-Fi reconnects", "");
  announceSensor("bursts", "Fog bursts", "");
}

void sendInfo() {
  String json = "{\"signal\":" + String(WiFi.RSSI());
  json += ",\"ip\":\"" + WiFi.localIP().toString();
  json += "\",\"reconnects\":" + String(wifiJoins ? wifiJoins - 1 : 0);
  json += ",\"bursts\":" + String(fogCount) + "}";
  mqtt.publish(topicFor("info").c_str(), json.c_str(), true);
  lastInfo = millis();
}

void sendLightState() {
  String now = lightName();
  if (now == sentLight) return;
  sentLight = now;
  mqtt.publish(topicFor("light/state").c_str(), now.c_str(), true);
  mqtt.publish(topicFor("light/on").c_str(), lightIsOn() ? "ON" : "OFF", true);
}

// ---- MQTT commands and connection ----

void onMqtt(char *topicChars, byte *payload, unsigned int length) {
  // Copy first, the library reuses this memory
  String topic = topicChars;
  String value;
  for (unsigned int i = 0; i < length && i < 32; i++) value += (char)payload[i];
  value.trim();

  // The broker replays "retained" messages on every join. Without this, a
  // retained fog command would fire the fogger each time it reconnects.
  if (millis() - mqttJoined < MQTT_SETTLE_MS) {
    Serial.println("MQTT: ignored a command sent while joining");
    return;
  }
  Serial.printf("MQTT: %s = %s\n", topic.c_str(), value.c_str());

  lastCommand = topic.substring(slug.length() + 1) + " = " + value;

  if (topic == topicFor("fog/set")) {
    long ms = value.toInt();
    if (ms > 0) fogBurst(ms < 300 ? 500 : ms);
    else if (value == "0" || value.equalsIgnoreCase("off")) fogOff();
  } else if (topic == topicFor("light/switch")) {
    if (value.equalsIgnoreCase("on")) lightOn();
    else if (value.equalsIgnoreCase("off")) pressLight(LIGHT_OFF);
  } else if (topic == topicFor("light/set")) {
    for (const Button &b : BUTTONS) {
      if (value.equalsIgnoreCase(b.name)) {
        pressLight(b.code);
        return;
      }
    }
    for (int i = 0; i < EFFECT_COUNT; i++) {
      if (value.equalsIgnoreCase(EFFECTS[i].name)) startEffect(i);
    }
  }
}

// Run at power-up and after the MQTT settings change
void setupMqtt() {
  mqtt.setClient(mqttNet);
  delete tlsNet;
  delete tlsCa;
  tlsNet = nullptr;
  tlsCa = nullptr;
  tlsSizeKnown = false;
  mqttProblem = "";
  mqttNet.setTimeout(2000);  // a missing broker must not stall the web page
  mqtt.setSocketTimeout(tlsOn ? 5 : 2);
  mqtt.setKeepAlive(30);
  mqtt.setCallback(onMqtt);

  String check = loadTls();
  if (!tlsOn) return;
  tlsNet = new BearSSL::WiFiClientSecure();
  tlsChecked = check.length() > 0;
  if (check.startsWith("-----BEGIN")) {
    tlsCa = new BearSSL::X509List(check.c_str());
    tlsNet->setTrustAnchors(tlsCa);
    configTime(0, 0, "pool.ntp.org", "time.nist.gov");
  } else if (check.length()) {
    tlsNet->setFingerprint(check.c_str());
  } else {
    tlsNet->setInsecure();
  }
  mqtt.setClient(*tlsNet);
}


// Called only while Wi-Fi is up
void updateMqtt() {
  if (mqtt.connected()) {
    mqtt.loop();
    sendLightState();
    if (millis() - lastInfo > INFO_MS) sendInfo();
    return;
  }
  if (mqttInfo.host[0] == 0) return;  // MQTT is off
  if (waitingForClock()) return;
  if (!mqttTryNow && millis() - mqttLastTry < (tlsOn ? TLS_RETRY_MS : MQTT_RETRY_MS)) return;
  mqttTryNow = false;

  String id = "fogger-" + String(ESP.getChipId(), HEX);
  const char *user = mqttInfo.user[0] ? mqttInfo.user : nullptr;
  const char *password = user ? mqttInfo.password : nullptr;
  mqtt.setServer(mqttInfo.host, mqttInfo.port);
  if (tlsNet) {
    tlsNet->setTimeout(5000);
    if (!tlsSizeKnown) {
      // Small packets save about 15 KB of memory, if the broker agrees to them
      bool small = tlsNet->probeMaxFragmentLength(mqttInfo.host, mqttInfo.port, 1024);
      tlsNet->setBufferSizes(small ? 1024 : 16384, 512);
    }
  }
  // The broker announces "offline" for us if the fogger disappears
  String status = topicFor("status");
  if (mqtt.connect(id.c_str(), user, password, status.c_str(), 0, true, "offline")) {
    Serial.println("MQTT: connected");
    mqttProblem = "";
    tlsSizeKnown = true;
    mqttJoins++;
    mqtt.publish(status.c_str(), "online", true);
    mqtt.subscribe(topicFor("fog/set").c_str());
    mqtt.subscribe(topicFor("light/set").c_str());
    mqtt.subscribe(topicFor("light/switch").c_str());
    announceAll();
    sendInfo();
    sentLight = "";
    mqttJoined = millis();
  } else {
    char tlsError[100] = "";
    int code = mqtt.state();
    if (tlsNet && tlsNet->getLastSSLError(tlsError, sizeof(tlsError))) mqttProblem = tlsError;
    else if (code == 4 || code == 5) mqttProblem = "Wrong user or password";
    else if (code == -2) mqttProblem = "No answer from the broker";
    else mqttProblem = "MQTT code " + String(code);
    Serial.printf("MQTT: failed, %s\n", mqttProblem.c_str());
  }
  mqttLastTry = millis();
}

void stopMqtt() {
  if (mqtt.connected()) {
    mqtt.publish(topicFor("status").c_str(), "offline", true);
    mqtt.disconnect();
  }
  mqttTryNow = true;
}

// ---- Wi-Fi status ----

enum State { CONNECTING, ONLINE, HOTSPOT };

ESP8266WebServer server(80);
DNSServer dns;
State state = CONNECTING;
unsigned long stateStart = 0;  // when the current state began
unsigned long lastBlink = 0;
unsigned long lastOnline = 0;
unsigned long lastRetry = 0;
bool blinkOn = false;
bool retrying = false;
bool wasConnected = false;
bool newWifi = false;  // set by the web page, acted on in loop()

void startHotspot() {
  // Stop searching for the router, it makes the hotspot hard to join
  WiFi.disconnect();
  WiFi.mode(WIFI_AP_STA);
  String hotspot = String(nameInfo.name) + "-Setup";
  WiFi.softAP(hotspot, HOTSPOT_PASSWORD);
  dns.start(53, "*", WiFi.softAPIP());  // makes phones offer the setup page
  Serial.printf("No Wi-Fi. Join %s, open http://", hotspot.c_str());
  Serial.print(WiFi.softAPIP());
  Serial.println("/wifi");
  state = HOTSPOT;
  retrying = false;
  lastRetry = millis();
  effect = -1;  // keep the red visible
  sendButton(RED, LIGHT_REPEATS);
}

void startConnecting() {
  stopMqtt();
  if (wifi.name[0] == 0) {  // nothing set yet
    startHotspot();
    return;
  }
  Serial.printf("Connecting to %s\n", wifi.name);
  dns.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  WiFi.begin(wifi.name, wifi.password);
  state = CONNECTING;
  stateStart = millis();
  blinkOn = true;
  sendButton(BLUE, LIGHT_REPEATS);
  lastBlink = millis();
}

void startMdns() {
  MDNS.close();
  MDNS.begin(slug);
  MDNS.addService("http", "tcp", 80);
}

void startOnline() {
  dns.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  startMdns();
  Serial.print("Connected, open http://");
  Serial.println(WiFi.localIP());
  state = ONLINE;
  lastOnline = millis();
  sendButton(GREEN, LIGHT_REPEATS);
  // After a dropout, show green for a moment before the effect carries on
  effectStart = millis();
  effectHold = 1500;
}

void updateWifi() {
  unsigned long now = millis();
  bool connected = WiFi.status() == WL_CONNECTED;

  if (connected && !wasConnected) wifiJoins++;
  if (!connected && wasConnected) lastDropSeconds = uptimeSeconds();
  wasConnected = connected;

  if (newWifi) {
    newWifi = false;
    delay(500);  // let the "Saved" page reach the phone
    startConnecting();
    return;
  }

  switch (state) {
    case CONNECTING:
      if (connected) {
        startOnline();
      } else if (now - stateStart > CONNECT_MS) {
        startHotspot();
      } else if (now - lastBlink > BLINK_MS) {
        lastBlink = now;
        blinkOn = !blinkOn;
        sendButton(blinkOn ? BLUE : LIGHT_OFF, LIGHT_REPEATS);
      }
      break;

    case ONLINE:
      if (connected) lastOnline = now;
      else if (now - lastOnline > DROP_MS) startConnecting();
      break;

    case HOTSPOT:
      // Keep trying the router, in case it was only slow to start.
      // Paused while a phone is on the hotspot.
      if (connected) {
        startOnline();
      } else if (retrying) {
        if (now - lastRetry > RETRY_TRY_MS) {
          WiFi.disconnect();
          retrying = false;
        }
      } else if (wifi.name[0] == 0 || WiFi.softAPgetStationNum() > 0) {
        lastRetry = now;
      } else if (now - lastRetry > RETRY_MS) {
        WiFi.begin(wifi.name, wifi.password);
        retrying = true;
        lastRetry = now;
      }
      break;
  }
}

// ---- Web pages ----

String escapeHtml(String s) {
  s.replace("&", "&amp;");
  s.replace("<", "&lt;");
  s.replace("'", "&#39;");
  s.replace("\"", "&quot;");
  return s;
}

void sendMessage(int code, const __FlashStringHelper *title, const String &body) {
  String page = FPSTR(PAGE_HEAD);
  page += F("<section><h2>");
  page += title;
  page += F("</h2><p>");
  page += body;
  page += F("</p><a href='/wifi'>Back to settings</a></section></main></body></html>");
  server.send(code, "text/html", page);
}

String lightButton(int i) {
  const Button &b = BUTTONS[i];
  String html = "<button data-code='" + String(b.code) + "' data-name='" + b.name + "'";
  if (b.code == DIMMER || b.code == BRIGHTER) html += " data-step='1'";
  if (b.color) {
    html += " style='--c:" + String(b.color) + "' title='" + b.name;
    html += "' aria-label='" + String(b.name) + "'></button>";
  } else {
    html += ">" + String(b.name) + "</button>";
  }
  return html;
}

// The strip under the name shows the effect's colors
String effectButton(int i) {
  const Effect &e = EFFECTS[i];
  String colors;
  for (int n = 0; n < e.count; n++) {
    for (const Button &b : BUTTONS) {
      if (b.code == e.steps[n].code && b.color) colors += "," + String(b.color);
    }
  }
  return "<button data-effect='" + String(i) + "' data-name='" + e.name +
         "' style='--g:linear-gradient(90deg" + colors + ")'>" + e.name + "</button>";
}

// Sent in pieces to save memory
void handlePage() {
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, "text/html", "");
  server.sendContent_P(PAGE_HEAD);
  server.sendContent("<header><h1>" + escapeHtml(nameInfo.name) +
                     "</h1>");
  server.sendContent_P(HOME_TOP);
  const int count = sizeof(BUTTONS) / sizeof(BUTTONS[0]);
  String html = F("<div class='swatches'>");
  for (int i = 0; i < count; i++) {
    if (BUTTONS[i].color) html += lightButton(i);
  }
  html += F("</div><div class='row'>");
  for (int i = 0; i < count; i++) {
    if (!BUTTONS[i].color && BUTTONS[i].code != LIGHT_OFF) html += lightButton(i);
  }
  html += F("</div>");
  for (int i = 0; i < count; i++) {
    if (BUTTONS[i].code == LIGHT_OFF) html += lightButton(i);
  }
  html.replace("data-code='36'", "class='wide' data-code='36'");  // Light off
  server.sendContent(html);
  server.sendContent_P(HOME_EFFECTS);
  html = "";
  for (int i = 0; i < EFFECT_COUNT; i++) html += effectButton(i);
  server.sendContent(html);
  server.sendContent_P(HOME_END);
  server.sendContent("");
}

void handleStatus() {
  String json = F("{\"wifi\":\"");
  json += state == ONLINE ? F("online") : state == HOTSPOT ? F("hotspot") : F("connecting");
  json += F("\",\"network\":\"");
  json += escapeJson(wifi.name);
  json += F("\",\"rssi\":");
  json += String(state == ONLINE ? WiFi.RSSI() : 0);
  json += F(",\"mqtt\":\"");
  json += mqttStatus();
  json += F("\",\"light\":");
  json += String(currentLight);
  json += ",\"effect\":" + String(effect);
  json += ",\"speed\":" + String(effectSpeed);
  json += ",\"host\":\"" + slug + ".local\"";
  json += ",\"ip\":\"" + (state == HOTSPOT ? WiFi.softAPIP() : WiFi.localIP()).toString();
  json += "\",\"mac\":\"" + WiFi.macAddress();
  json += "\",\"channel\":" + String(WiFi.channel());
  json += ",\"uptime\":" + String(uptimeSeconds());
  json += ",\"wifiJoins\":" + String(wifiJoins);
  json += ",\"lastDrop\":" + String(lastDropSeconds);
  json += ",\"broker\":\"" + escapeJson(mqttInfo.host);
  json += "\",\"security\":\"";
  json += !tlsOn ? "not encrypted" : tlsChecked ? "TLS, broker checked" : "TLS, broker not checked";
  json += "\",\"problem\":\"" + escapeJson(mqttProblem.c_str());
  json += "\",\"mqttJoins\":" + String(mqttJoins);
  json += ",\"lastCommand\":\"" + escapeJson(lastCommand.c_str());
  json += "\",\"fogCount\":" + String(fogCount);
  json += ",\"fogMs\":" + String(fogTotalMs);
  json += ",\"memory\":" + String(ESP.getFreeHeap());
  json += ",\"restart\":\"" + escapeJson(ESP.getResetReason().c_str());
  json += "\",\"built\":\"" __DATE__ " " __TIME__ "\"}";
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", json);
}

void handleWifiPage() {
  // Sent in pieces, TLS leaves little memory
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, "text/html", "");
  server.sendContent_P(PAGE_HEAD);
  String page = F("<header><h1>Settings</h1><a href='/'>Back to fogger</a></header>"
            "<div class='cols'><section><h2>Name</h2><form method='post' action='/name'>"
            "<label class='f'>Give each fogger its own<input name='name' maxlength='24' "
            "required autocorrect='off' value='");
  page += escapeHtml(nameInfo.name);
  page += F("'></label><p class='dim'>Web address: http://");
  page += slug;
  page += F(".local<br>MQTT topics start with: ");
  page += slug;
  page += F("/</p><button class='go'>Save name</button></form></section>"
            "<section><h2>Wi-Fi</h2><form method='post' action='/wifi'>"
            "<label class='f'>Network name (2.4 GHz)<input name='name' maxlength='32' "
            "required autocapitalize='none' autocorrect='off' value='");
  page += escapeHtml(wifi.name);
  page += F("'></label><label class='f'>Password (blank if none)<input name='password' "
            "maxlength='63' autocapitalize='none' autocorrect='off'></label>"
            "<button class='go'>Save and connect</button></form></section>"
            "<section><h2>MQTT <span class='dim'>");
  page += mqttStatus();
  page += F("</span></h2><form method='post' action='/mqtt'>"
            "<label class='f'>Broker address (blank turns MQTT off)<input name='host' "
            "maxlength='64' autocapitalize='none' autocorrect='off' value='");
  page += escapeHtml(mqttInfo.host);
  server.sendContent(page);
  page = F("'></label><label class='f'>Port<input id='port' name='port' type='number' min='1' "
            "max='65535' value='");
  page += String(mqttInfo.port);
  page += F("'></label><label class='f'>User (blank if none)<input name='user' "
            "maxlength='64' autocapitalize='none' autocorrect='off' value='");
  page += escapeHtml(mqttInfo.user);
  page += F("'></label><label class='f'>Password (type it again on every save)"
            "<input name='password' type='password' maxlength='64'></label>"
            "<label class='check'><input type='checkbox' name='tls' value='1' onchange=\""
            "let p=document.getElementById('port');"
            "if(this.checked&&p.value=='1883')p.value=8883;"
            "else if(!this.checked&&p.value=='8883')p.value=1883\"");
  String check = loadTls();
  if (tlsOn) page += F(" checked");
  page += F(">Use TLS encryption</label><label class='f'>Broker's CA certificate or SHA-1 "
            "fingerprint (blank: encrypted, but the broker isn't checked)"
            "<textarea name='check' rows='5' maxlength='2400' spellcheck='false' "
            "autocapitalize='none'>");
  server.sendContent(page);
  if (check.length()) server.sendContent(escapeHtml(check));
  server.sendContent(F("</textarea></label><button class='go'>Save MQTT</button></form>"
                       "</section></div></main></body></html>"));
  server.sendContent("");
}

void handleWifiSave() {
  String name = server.arg("name");
  String password = server.arg("password");
  if (name.length() < 1 || name.length() > 32) {
    sendMessage(400, F("Not saved"), F("Network name must be 1 to 32 characters"));
    return;
  }
  if (password.length() > 63 || (password.length() > 0 && password.length() < 8)) {
    sendMessage(400, F("Not saved"), F("Password must be 8 to 63 characters, or blank"));
    return;
  }
  if (!saveWifi(name, password)) {
    sendMessage(500, F("Not saved"), F("Could not save, try again"));
    return;
  }
  sendMessage(200, F("Saved. Watch the fogger lights"),
              "Green: connected. Go back to your normal Wi-Fi and open "
              "<a href='http://" + slug + ".local'>http://" + slug + ".local</a></p>" +
              F("<p>Red: it didn't work. Join the hotspot again and check the "
                "name and password."));
  newWifi = true;
}

void handleNameSave() {
  String name = server.arg("name");
  name.trim();
  if (name.length() < 1 || name.length() > 24) {
    sendMessage(400, F("Not saved"), F("Name must be 1 to 24 characters"));
    return;
  }
  stopMqtt();  // also makes loop() rejoin with the new name
  if (!saveName(name)) {
    sendMessage(500, F("Not saved"), F("Could not save, try again"));
    return;
  }
  WiFi.hostname(slug);
  if (state == ONLINE) startMdns();
  sendMessage(200, F("Saved"), "The new address is <a href='http://" + slug +
              ".local'>http://" + slug + ".local</a>. It can take a minute to work.");
}

void handleMqttSave() {
  String host = server.arg("host");
  String user = server.arg("user");
  String password = server.arg("password");
  long port = server.arg("port").toInt();
  bool tls = server.arg("tls") == "1";
  String check = server.arg("check");
  host.trim();
  check.replace("\r", "");
  check.trim();
  if (check.startsWith("-----BEGIN")) {
    if (check.length() > 2400 || BearSSL::X509List(check.c_str()).getCount() == 0) {
      sendMessage(400, F("Not saved"), F("That certificate can't be read. Paste all of it, up "
                                         "to 2400 characters, with its BEGIN and END lines."));
      return;
    }
  } else if (check.length()) {
    check.remove(0, check.indexOf('=') + 1);  // openssl prints "Fingerprint=" first
    check.replace(":", "");
    check.replace(" ", "");
    bool valid = check.length() == 40;
    for (char c : check) valid = valid && isxdigit((uint8_t)c);
    if (!valid) {
      sendMessage(400, F("Not saved"), F("A SHA-1 fingerprint has 40 digits, 0-9 and A-F."));
      return;
    }
  }
  if (host.length() > 64 || user.length() > 64 || password.length() > 64 ||
      port < 1 || port > 65535) {
    sendMessage(400, F("Not saved"), F("Port must be 1 to 65535, the rest 64 characters or less"));
    return;
  }
  stopMqtt();  // also makes loop() join the new broker right away
  if (!saveMqtt(host, port, user, password) || !saveTls(tls, check)) {
    sendMessage(500, F("Not saved"), F("Could not save, try again"));
    return;
  }
  setupMqtt();
  sendMessage(200, F("Saved"), F("The Details panel on the main page shows whether MQTT connected."));
}

// Sends a phone's "is there internet?" check to the setup page
void handleNotFound() {
  if (state == HOTSPOT) {
    server.sendHeader("Location", "http://" + WiFi.softAPIP().toString() + "/wifi");
    server.send(302, "text/plain", "");
  } else {
    server.send(404, "text/plain", "Not found");
  }
}

void handleLight() {
  int code = server.arg("code").toInt();
  for (const Button &b : BUTTONS) {
    if (b.code == code) {
      server.send(200, "text/plain", b.name);
      Serial.println(b.name);
      pressLight(b.code);
      return;
    }
  }
  server.send(400, "text/plain", "Unknown button");
}

void handleEffect() {
  int index = server.hasArg("n") ? server.arg("n").toInt() : -1;
  if (index < 0 || index >= EFFECT_COUNT) {
    server.send(400, "text/plain", "Unknown effect");
    return;
  }
  server.send(200, "text/plain", EFFECTS[index].name);
  startEffect(index);
}

void handleSpeed() {
  effectSpeed = constrain(server.arg("v").toInt(), 1, 3);
  server.send(200, "text/plain", "Speed");
}

void handleFog() {
  long ms = server.arg("ms").toInt();
  if (ms < 300) ms = 500;
  server.send(200, "text/plain", "Fog");
  Serial.println("Fog burst");
  fogBurst(ms);
}

void handleFogOff() {
  server.send(200, "text/plain", "Fog off");
  Serial.println("Fog off");
  fogOff();
}

void setup() {
  digitalWrite(NANO_PIN, HIGH);  // idle
  pinMode(NANO_PIN, OUTPUT);
  setLine(false);
  pinMode(DO_PIN, OUTPUT);
  setLine(false);
  Serial.begin(9600);
  delay(2000);  // let the fogger's board start up
  Serial.println();
  fogOff();

  loadSettings();
  setupMqtt();
  WiFi.persistent(false);  // we save the details ourselves
  WiFi.mode(WIFI_STA);
  WiFi.setSleepMode(WIFI_NONE_SLEEP);
  WiFi.setAutoReconnect(true);
  WiFi.hostname(slug);

  server.on("/", HTTP_GET, handlePage);
  server.on("/wifi", HTTP_GET, handleWifiPage);
  server.on("/wifi", HTTP_POST, handleWifiSave);
  server.on("/status", HTTP_GET, handleStatus);
  server.on("/name", HTTP_POST, handleNameSave);
  server.on("/mqtt", HTTP_POST, handleMqttSave);
  server.on("/light", HTTP_POST, handleLight);
  server.on("/effect", HTTP_POST, handleEffect);
  server.on("/speed", HTTP_POST, handleSpeed);
  server.on("/fog", HTTP_POST, handleFog);
  server.on("/fogoff", HTTP_POST, handleFogOff);
  server.onNotFound(handleNotFound);

  startConnecting();
  server.begin();
}

void loop() {
  updateWifi();
  if (state == ONLINE) {
    MDNS.update();
    if (WiFi.status() == WL_CONNECTED) updateMqtt();
  }
  if (state == HOTSPOT) dns.processNextRequest();
  server.handleClient();
  sendPresses();
  if (state != CONNECTING) updateEffect();
  delay(2);
}
