# Fogger Wi-Fi remote

Control a color-changing fog machine from a phone or over MQTT. A NodeMCU
ESP8266 replaces the fogger's 433 MHz receiver board and sends the same codes
the original remote did.

![Dashboard](docs/dashboard.png)

- Web dashboard for fog bursts, colors, effects and brightness
- Wi-Fi status shown on the fogger's own lights
- Setup hotspot when it can't reach your Wi-Fi
- Optional MQTT

The button codes (`0xA7FC` prefix) came from one particular remote. Another
fogger will probably need its own codes in `fogger/fogger.ino`.

## Safety

Fog machines contain mains voltage and a hot heater. Unplug the fogger and let
it cool before opening it. Never connect USB while the board is wired to the
fogger. Don't leave it running unattended.

## Wiring

| Fogger receiver socket | NodeMCU |
|---|---|
| GND | GND |
| DO | D1 |
| +5V | VIN |

## Install

1. In the Arduino IDE, install the **esp8266** board package.
2. In Library Manager, install **PubSubClient** by Nick O'Leary.
3. Open `fogger/fogger.ino`, select **NodeMCU 1.0** and upload with the board
   disconnected from the fogger.
4. Wire the board to the fogger and power it up. The lights turn red.
5. Join the `Fogger-Setup` hotspot (password `fogger123`) and open
   <http://192.168.4.1/wifi>. Enter your Wi-Fi details.
6. When the lights turn green, open <http://fogger.local> on your normal Wi-Fi.

Change the hotspot password at the top of the sketch: the default is public.

## Lights

| Lights | Meaning |
|---|---|
| Blinking blue | Connecting to Wi-Fi |
| Solid green | Connected |
| Solid red | Not connected, setup hotspot is on |

## MQTT

Set the broker's IP address on the Settings page.

| Topic | Message |
|---|---|
| `fogger/fog/set` | Milliseconds of fog, up to `5000`, or `OFF` |
| `fogger/light/set` | A light button name, such as `Red` or `Strobe` |
| `fogger/status` | `online` or `offline`, sent by the fogger |

A burst always runs to its end, so `OFF` can't cut one short. Commands that
arrive within 2 seconds of joining the broker are ignored, so a retained message
can't set off the fog.

There is no login on the web page. Anyone on the same network can run the fogger,
so don't expose it to the internet.
