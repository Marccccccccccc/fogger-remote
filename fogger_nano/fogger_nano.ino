// Optional Arduino Nano between the ESP8266 and the fogger.
// The ESP says which code to send, the Nano sends it with 5V and exact timing.
//
//   ESP D5  -> Nano D2   (through 1k if you have one)
//   ESP GND -> Nano GND
//   Nano D3 -> fogger DO
//   Nano 5V -> fogger +5V
//   Nano GND -> fogger GND
//
// The ESP runs from its own USB charger. Never connect USB to the Nano, or a
// laptop to either board, while they are wired to the fogger.
//
// The Nano's light flashes for every command it receives.

#include <SoftwareSerial.h>

const int ESP_PIN = 2;
const int DO_PIN = 3;
const uint8_t FOG_ON = 0x01, FOG_OFF = 0x03;
const unsigned long FOG_TIMEOUT_MS = 1500;

SoftwareSerial esp(ESP_PIN, -1);  // receive only
uint8_t message[4];               // 0xA5, code, repeats, check
uint8_t received = 0;
bool fogging = false;
unsigned long lastFogOn = 0;

void pulse(unsigned int highUs, unsigned int lowUs) {
  digitalWrite(DO_PIN, HIGH);
  delayMicroseconds(highUs);
  digitalWrite(DO_PIN, LOW);
  delayMicroseconds(lowUs);
}

void endPulse() {
  pulse(400, 0);
  delay(12);
}

void sendButton(uint8_t button, uint8_t repeats) {
  uint8_t check = ~button;
  uint32_t code = 0xA7FC0000UL | ((uint32_t)button << 8) | check;
  endPulse();
  for (uint8_t n = 0; n < repeats; n++) {
    for (int8_t i = 31; i >= 0; i--) {
      if ((code >> i) & 1) pulse(1200, 400);
      else                 pulse(400, 1200);
    }
    endPulse();
  }
  endPulse();
}

void setup() {
  pinMode(DO_PIN, OUTPUT);
  digitalWrite(DO_PIN, LOW);
  pinMode(LED_BUILTIN, OUTPUT);
  esp.begin(9600);
  delay(2000);  // let the fogger's board start up
  sendButton(FOG_OFF, 8);
}

void loop() {
  while (esp.available()) {
    uint8_t b = esp.read();
    if (received == 0 && b != 0xA5) continue;  // wait for the start of a message
    message[received++] = b;
    if (received < 4) continue;
    received = 0;
    uint8_t button = message[1], repeats = message[2];
    uint8_t check = 0xA5 ^ button ^ repeats ^ 0xFF;
    if (message[3] != check || repeats < 1 || repeats > 10) continue;
    digitalWrite(LED_BUILTIN, HIGH);
    sendButton(button, repeats);
    digitalWrite(LED_BUILTIN, LOW);
    if (button == FOG_ON) {
      fogging = true;
      lastFogOn = millis();
    } else if (button == FOG_OFF) {
      fogging = false;
    }
  }
  // If the ESP goes quiet in the middle of a burst, turn the fog off
  if (fogging && millis() - lastFogOn > FOG_TIMEOUT_MS) {
    for (uint8_t n = 0; n < 3; n++) {
      sendButton(FOG_OFF, 8);
      delay(100);
    }
    fogging = false;
  }
}
