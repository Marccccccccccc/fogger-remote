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
//   fogger/light/set   a light button's name, e.g. Red or Strobe
//   fogger/status      online / offline, sent by the fogger

#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <ESP8266mDNS.h>
#include <DNSServer.h>
#include <EEPROM.h>
#include <PubSubClient.h>
#include "web_pages.h"

// ---- Settings ----
// Leave the Wi-Fi name blank to set it from the hotspot instead. If you fill it
// in, don't share or commit this file.
// These are used until Wi-Fi details are saved from the web page. After that the saved
// ones win, even if you upload the sketch again.
const char *WIFI_NAME = "";
const char *WIFI_PASSWORD = "";

const char *HOTSPOT_NAME = "Fogger-Setup";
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
const unsigned long MAX_FOG_MS = 5000;

const unsigned long CONNECT_MS = 30000;  // give up and open the hotspot
const unsigned long BLINK_MS = 1000;
const unsigned long DROP_MS = 10000;     // ignore Wi-Fi drops shorter than this
const unsigned long RETRY_MS = 60000;    // hotspot on: how often to retry Wi-Fi
const unsigned long RETRY_TRY_MS = 15000;  // and how long each retry lasts

const unsigned long MQTT_RETRY_MS = 30000;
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

void loadSettings() {
  EEPROM.begin(sizeof(WifiInfo) + sizeof(MqttInfo));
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
}

bool saveWifi(const String &name, const String &password) {
  memset(&wifi, 0, sizeof(wifi));
  wifi.magic = WIFI_MAGIC;
  strlcpy(wifi.name, name.c_str(), sizeof(wifi.name));
  strlcpy(wifi.password, password.c_str(), sizeof(wifi.password));
  EEPROM.put(0, wifi);
  return EEPROM.commit();
}

bool saveMqtt(const String &host, uint16_t port, const String &user,
              const String &password) {
  memset(&mqttInfo, 0, sizeof(mqttInfo));
  mqttInfo.magic = MQTT_MAGIC;
  mqttInfo.port = port;
  strlcpy(mqttInfo.host, host.c_str(), sizeof(mqttInfo.host));
  strlcpy(mqttInfo.user, user.c_str(), sizeof(mqttInfo.user));
  strlcpy(mqttInfo.password, password.c_str(), sizeof(mqttInfo.password));
  EEPROM.put(MQTT_ADDRESS, mqttInfo);
  return EEPROM.commit();
}

// ---- Fogger signal ----

void setLine(bool on) {
  digitalWrite(DO_PIN, on != INVERTED ? HIGH : LOW);
}

void pulse(unsigned int highUs, unsigned int lowUs) {
  setLine(true);
  delayMicroseconds(highUs);
  setLine(false);
  delayMicroseconds(lowUs);
}

void endPulse() {
  setLine(true);
  delayMicroseconds(400);
  setLine(false);
  delay(12);  // also lets Wi-Fi run
}

// Each repeat takes about 64 ms
void sendButton(uint8_t button, int repeats) {
  if (button != FOG_ON && button != FOG_OFF && button != DIMMER && button != BRIGHTER) {
    currentLight = button;
  }
  uint8_t check = ~button;
  uint32_t code = 0xA7FC0000UL | ((uint32_t)button << 8) | check;
  endPulse();  // sync
  for (int n = 0; n < repeats; n++) {
    for (int i = 31; i >= 0; i--) {
      if ((code >> i) & 1) pulse(1200, 400);
      else                 pulse(400, 1200);
    }
    endPulse();
  }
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
  unsigned long start = millis();
  sendButton(FOG_ON, 4);
  while (millis() - start < ms) {
    if (ms - (millis() - start) > 500) sendButton(FOG_ON, 2);
    delay(5);
  }
  fogOff();
}

// ---- MQTT ----

WiFiClient mqttNet;
PubSubClient mqtt(mqttNet);
unsigned long mqttLastTry = 0;
unsigned long mqttJoined = 0;
bool mqttTryNow = true;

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

  if (topic == "fogger/fog/set") {
    long ms = value.toInt();
    if (ms > 0) fogBurst(ms < 300 ? 500 : ms);
    else if (value == "0" || value.equalsIgnoreCase("off")) fogOff();
  } else if (topic == "fogger/light/set") {
    for (const Button &b : BUTTONS) {
      if (value.equalsIgnoreCase(b.name)) {
        sendButton(b.code, 8);
        return;
      }
    }
  }
}

void setupMqtt() {
  mqttNet.setTimeout(2000);  // a missing broker must not stall the web page
  mqtt.setSocketTimeout(2);
  mqtt.setKeepAlive(30);
  mqtt.setCallback(onMqtt);
}

// Called only while Wi-Fi is up
void updateMqtt() {
  if (mqtt.connected()) {
    mqtt.loop();
    return;
  }
  if (mqttInfo.host[0] == 0) return;  // MQTT is off
  if (!mqttTryNow && millis() - mqttLastTry < MQTT_RETRY_MS) return;
  mqttTryNow = false;

  String id = "fogger-" + String(ESP.getChipId(), HEX);
  const char *user = mqttInfo.user[0] ? mqttInfo.user : nullptr;
  const char *password = user ? mqttInfo.password : nullptr;
  mqtt.setServer(mqttInfo.host, mqttInfo.port);
  // The broker announces "offline" for us if the fogger disappears
  if (mqtt.connect(id.c_str(), user, password, "fogger/status", 0, true, "offline")) {
    Serial.println("MQTT: connected");
    mqttJoined = millis();
    mqtt.publish("fogger/status", "online", true);
    mqtt.subscribe("fogger/fog/set");
    mqtt.subscribe("fogger/light/set");
  } else {
    Serial.printf("MQTT: failed, code %d\n", mqtt.state());
  }
  mqttLastTry = millis();
}

void stopMqtt() {
  if (mqtt.connected()) {
    mqtt.publish("fogger/status", "offline", true);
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
bool newWifi = false;  // set by the web page, acted on in loop()

void startHotspot() {
  // Stop searching for the router, it makes the hotspot hard to join
  WiFi.disconnect();
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(HOTSPOT_NAME, HOTSPOT_PASSWORD);
  dns.start(53, "*", WiFi.softAPIP());  // makes phones offer the setup page
  Serial.printf("No Wi-Fi. Join %s, open http://", HOTSPOT_NAME);
  Serial.print(WiFi.softAPIP());
  Serial.println("/wifi");
  state = HOTSPOT;
  retrying = false;
  lastRetry = millis();
  sendButton(RED, 8);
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
  sendButton(BLUE, 8);
  lastBlink = millis();
}

void startOnline() {
  dns.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  MDNS.close();
  MDNS.begin("fogger");
  MDNS.addService("http", "tcp", 80);
  Serial.print("Connected, open http://");
  Serial.println(WiFi.localIP());
  state = ONLINE;
  lastOnline = millis();
  sendButton(GREEN, 8);
}

void updateWifi() {
  unsigned long now = millis();
  bool connected = WiFi.status() == WL_CONNECTED;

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
        sendButton(blinkOn ? BLUE : LIGHT_OFF, 3);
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

String escapeJson(const char *text) {
  String out;
  for (; *text; text++) {
    if (*text == '"' || *text == '\\') out += '\\';
    if ((uint8_t)*text >= 0x20) out += *text;
  }
  return out;
}

void sendMessage(int code, const __FlashStringHelper *title, const __FlashStringHelper *body) {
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

// Sent in pieces to save memory
void handlePage() {
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, "text/html", "");
  server.sendContent_P(PAGE_HEAD);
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
  json += mqtt.connected() ? F("connected") : mqttInfo.host[0] ? F("not connected") : F("off");
  json += F("\",\"light\":");
  json += String(currentLight);
  json += "}";
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", json);
}

void handleWifiPage() {
  String page;
  page.reserve(7000);
  page = FPSTR(PAGE_HEAD);
  page += F("<header><h1>Settings</h1><a href='/'>Back to fogger</a></header>"
            "<div class='cols'><section><h2>Wi-Fi</h2><form method='post' action='/wifi'>"
            "<label class='f'>Network name (2.4 GHz)<input name='name' maxlength='32' "
            "required autocapitalize='none' autocorrect='off' value='");
  page += escapeHtml(wifi.name);
  page += F("'></label><label class='f'>Password (blank if none)<input name='password' "
            "maxlength='63' autocapitalize='none' autocorrect='off'></label>"
            "<button class='go'>Save and connect</button></form></section>"
            "<section><h2>MQTT <span class='dim'>");
  page += mqtt.connected() ? F("connected")
          : mqttInfo.host[0] ? F("not connected") : F("off");
  page += F("</span></h2><form method='post' action='/mqtt'>"
            "<label class='f'>Broker IP address (blank turns MQTT off)<input name='host' "
            "maxlength='64' autocapitalize='none' autocorrect='off' value='");
  page += escapeHtml(mqttInfo.host);
  page += F("'></label><label class='f'>Port<input name='port' type='number' min='1' "
            "max='65535' value='");
  page += String(mqttInfo.port);
  page += F("'></label><label class='f'>User (blank if none)<input name='user' "
            "maxlength='64' autocapitalize='none' autocorrect='off' value='");
  page += escapeHtml(mqttInfo.user);
  page += F("'></label><label class='f'>Password (type it again on every save)"
            "<input name='password' type='password' maxlength='64'></label>"
            "<button class='go'>Save MQTT</button></form></section></div></main></body></html>");
  server.send(200, "text/html", page);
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
              F("Green: connected. Go back to your normal Wi-Fi and open "
                "<a href='http://fogger.local'>http://fogger.local</a></p>"
                "<p>Red: it didn't work. Join the hotspot again and check the "
                "name and password."));
  newWifi = true;
}

void handleMqttSave() {
  String host = server.arg("host");
  String user = server.arg("user");
  String password = server.arg("password");
  long port = server.arg("port").toInt();
  host.trim();
  if (host.length() > 64 || user.length() > 64 || password.length() > 64 ||
      port < 1 || port > 65535) {
    sendMessage(400, F("Not saved"), F("Port must be 1 to 65535, the rest 64 characters or less"));
    return;
  }
  stopMqtt();  // also makes loop() join the new broker right away
  if (!saveMqtt(host, port, user, password)) {
    sendMessage(500, F("Not saved"), F("Could not save, try again"));
    return;
  }
  sendMessage(200, F("Saved"), F("The settings page shows whether MQTT connected."));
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
      sendButton(b.code, 8);
      return;
    }
  }
  server.send(400, "text/plain", "Unknown button");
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
  WiFi.hostname("fogger");

  server.on("/", HTTP_GET, handlePage);
  server.on("/wifi", HTTP_GET, handleWifiPage);
  server.on("/wifi", HTTP_POST, handleWifiSave);
  server.on("/status", HTTP_GET, handleStatus);
  server.on("/mqtt", HTTP_POST, handleMqttSave);
  server.on("/light", HTTP_POST, handleLight);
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
  delay(2);
}
