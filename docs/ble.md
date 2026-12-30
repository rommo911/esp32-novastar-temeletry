# Setup over Bluetooth LE

A build option, **off in releases**: a build with it does not update itself.
It takes the commands of [mqtt-api.md](mqtt-api.md), so a phone app needs no
second protocol. `tools/ble_client.py` is a working client for a Windows PC.

```bash
B="build/ble"
idf.py -B $B -D SDKCONFIG=$B/sdkconfig -D IDF_TARGET=esp32s3 \
  -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;boards/waveshare-s3-sim7670g.defaults;ble.defaults" \
  -p /dev/ttyACM0 build flash
```

## When it is offered

| Board | Advertises |
|---|---|
| Without a modem | always |
| With a modem | after a minute offline: no broker over Wi-Fi nor mobile data |

It hides again after a minute online; a phone already connected stays. Without a
broker set, a working link counts as online. Bluetooth and Wi-Fi run together.

## Pairing

The station advertises as `station-xxxx` (end of its ID). Pairing asks for the
6-digit code in setting `ble_pin`, **123456 from the factory: change it**.
Phones bond once; changing the code forgets them all. Without pairing nothing can
be read or written.

A code that never changes is weaker than one shown on a screen: someone in range
can guess it. After 5 tries the station stops advertising for 5 minutes, and a
connection that does not pair within a minute is dropped.

## Protocol

| | UUID |
|---|---|
| Service (Nordic UART) | `6e400001-b5a3-f393-e0a9-e50e24dcca9e` |
| Commands, write with response | `6e400002-…` |
| Replies, notify | `6e400003-…` |

- One command per line: the JSON (or plain word) of the MQTT `cmd` topic, ended
  by `\n`, at most 3000 bytes. Split it into writes of at most MTU − 3.
- One reply per line, in as many notifications as it takes:
  `{"leaf":"config","data":{…}}`. `leaf` is the MQTT topic it would have had.
- Nothing is sent unasked: poll `{"cmd":"status"}` for live values.
- One phone at a time.

Differences from MQTT: `cfg_set` is saved at once, without the ten-minute trial
(whoever is beside the station can fix a mistake), and the station restarts.

## The Android app

`app/` is one: live readings, brightness, settings, calibration and log. Releases carry it as
`station-setup.apk`. How it works, or how to write another:

With [`flutter_blue_plus`](https://pub.dev/packages/flutter_blue_plus):

1. Scan for the service UUID and connect.
2. Pair: Android `device.createBond()`; iOS asks by itself at the first write.
   The phone shows the system's code prompt, so the app never handles the code.
3. Ask for a larger MTU, subscribe to replies, collect bytes until `\n`.
4. Settings screen: build the form from `cfg_get` (every field has `label`,
   `type`, `min`, `max`, `value`), send changes with `cfg_set`.
5. Live screen: `status` every few seconds. Also `cal_get`/`cal_set`,
   `brightness`, `auto`, `log_get`.
