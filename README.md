# Fogger Wi-Fi remote

Control a color-changing fog machine from a phone or over MQTT. A NodeMCU
ESP8266 replaces the fogger's 433 MHz receiver board and sends the same codes
the original remote did.

![Dashboard](docs/dashboard.png)

- Web dashboard for fog bursts, colors, effects and brightness
- Extra light effects, such as Rainbow, Storm and Halloween, with three speeds
- Connection details: IP address, signal, reconnects, uptime and more
- Wi-Fi status shown on the fogger's own lights
- Setup hotspot when it can't reach your Wi-Fi
- Optional MQTT, with automatic Home Assistant setup
- A name for each fogger, so you can run several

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

### With an Arduino Nano

If the fogger misses codes, a Nano can send them at 5V with steadier timing.
Upload `fogger_nano/fogger_nano.ino` to it, and wire:

| From | To |
|---|---|
| ESP D5 | Nano D2 |
| ESP GND | Nano GND |
| Nano D3 | Fogger DO |
| Nano 5V | Fogger +5V |
| Nano GND | Fogger GND |

Power the ESP from its own USB charger, with nothing on D1 or VIN.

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

## Effects

Jump, Gradual, Pulse and Strobe are built into the fogger. Rainbow, Ocean,
Embers, Storm, Police, Party, Halloween and Christmas are played by the NodeMCU,
which sends one color after another. Some of them flash.

To add your own, write a list of steps in `fogger/fogger.ino` and add it to
`EFFECTS`. It appears on the dashboard and in MQTT by itself. The
fogger can freeze if codes arrive too quickly, so 0.45 seconds is the shortest
step. Effects hold still
during a fog burst.

## Name

Set a name on the Settings page, such as `Porch Fogger`. It sets the web address
(`http://porch-fogger.local`), the setup hotspot (`Porch Fogger-Setup`), the MQTT
topics (`porch-fogger/...`) and the name in Home Assistant. **Give every fogger a
different name**: two with the same name both react to the same MQTT commands.

## Home Assistant

1. Set up the MQTT integration in Home Assistant with your broker.
2. Enter the same broker on the fogger's Settings page.
3. The fogger appears under **Settings > Devices & services > MQTT**.

It adds a light (colors and effects are in its effect list), fog buttons,
Dimmer, Brighter, and sensors for signal, IP address, reconnects and fog bursts.
Renaming the fogger later keeps the same device.

## MQTT

Set the broker's IP address on the Settings page. With the default name, the
topics are:

| Topic | Message |
|---|---|
| `fogger/fog/set` | Milliseconds of fog, up to `5000`, or `OFF` |
| `fogger/light/set` | A light or effect name, such as `Red`, `Strobe` or `Rainbow` |
| `fogger/light/switch` | `ON` or `OFF`. `ON` brings back the last color or effect |
| `fogger/status` | `online` or `offline`, sent by the fogger |
| `fogger/light/state` | The current color or effect, sent by the fogger |
| `fogger/light/on` | `ON` or `OFF`, sent by the fogger |
| `fogger/info` | Signal, IP address, reconnects and fog bursts, sent every minute |

A burst always runs to its end, so `OFF` can't cut one short. Commands that
arrive within 2 seconds of joining the broker are ignored, so a retained message
can't set off the fog.

There is no login on the web page. Anyone on the same network can run the fogger,
so don't expose it to the internet.

### TLS

Tick **Use TLS encryption** on the Settings page. The port changes to 8883. Then
choose how the fogger checks that it is talking to your broker:

- **CA certificate:** paste the certificate that signed your broker's. The broker
  field must hold the host name that is in the broker's certificate, and the
  fogger needs internet access to get the time.
- **SHA-1 fingerprint:** works with an IP address and without internet, but must be
  updated whenever the broker's certificate changes. To get it:

  ```bash
  openssl s_client -connect BROKER:8883 </dev/null | openssl x509 -noout -fingerprint -sha1
  ```
- **Blank:** encrypted, but anyone who can impersonate the broker could read the
  password and send commands.

Client certificates are not supported. The web page itself has no TLS, so set this
up on a network you trust: the MQTT password is sent to the fogger unencrypted.
