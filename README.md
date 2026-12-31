# esp32-novastar-temeletry

A station for large outdoor LED screens driven by a NovaStar H2. It measures
ambient light and sets the screen brightness through the H2's OpenAPI, to save
power, and reports light, temperature and humidity over MQTT.

**Tested on the Waveshare board against a stand-in for the H2; not yet on a real H2.**

## Boards

| Board (release file name) | Modem | Flash used | Tested |
|---------------------------|-------|-----------|--------|
| `waveshare-s3-sim7670g`: Waveshare ESP32-S3-SIM7670G-4G | on board, 4G | 16 MB | yes |
| `esp32s3-sim800c`: ESP32-S3 DevKit and a SIM800C module | 2G | 4 MB | built only |
| `esp32s3-wifi`: ESP32-S3 DevKit | none, Wi-Fi only | 4 MB | built only |
| `esp32-sim800c`: classic ESP32 DevKit and a SIM800C module | 2G | 4 MB | built only |
| `esp32-wifi`: classic ESP32 DevKit | none, Wi-Fi only | 4 MB | built only |

For your own wiring use menuconfig > Station
hardware > Custom; such builds do not install releases, which would replace
your pins.

## Wiring

Released firmware reads an SHT3x. For a DHT22 or DHT11 build it yourself and
pick the sensor in menuconfig > Station hardware; such a build does not install
releases.

| Part | Waveshare | ESP32-S3 DevKit | Classic ESP32 |
|------|-----------|-----------------|---------------|
| APDS-9900, SHT3x and DS1307: SDA, SCL | 39, 41 | 8, 9 | 21, 22 |
| DHT22 data, instead of the SHT3x (menuconfig > Station hardware; 10k pull-up) | 42 | 10 | 27 |
| Passive buzzer, through a transistor | 21 | none | none |
| Status LED | NeoPixel on board (38), two more on 14 | NeoPixel on board | plain LED on board (2) |
| SIM800C: its RXD, its TXD | | 17, 18 | 17, 16 |
| SIM800C PWRKEY, through an NPN transistor | | 4 | 4 |

The DevKitC-1 has its own pixel on GPIO48 (version 1.0) or 38 (version 1.1);
both are driven, so no external pixel is needed. No buzzer on the DevKit builds.
The Wi-Fi only builds leave the SIM800C pins unused.

**SIM800C:** feed it its own supply of about 4 V that can deliver 2 A bursts,
with a large capacitor close to it and a common ground. Its logic is 2.8 V, so
use a module with level shifting. It works only where 2G is still on air.

**Clock:** released firmware expects a DS1307; DS3231 is a build choice
(menuconfig > Station hardware). A DS1307 needs **5 V** and does not work on 3.3 V,
but the usual "Tiny RTC" module pulls SDA and SCL up to its supply, which would
put 5 V on the ESP32. Remove those two resistors (R2, R3) before powering it
from 5 V; the sensors' 3.3 V pull-ups are enough. The same module charges its
coin cell: use a rechargeable LIR2032.

**Light range:** the APDS-9900 saturates at a few thousand lux, far below direct
sun, so as it stands it cannot tell bright cloud from sun. Put a filter over
it, set `SENSOR_WINDOW_FACTOR` in `components/platform/settings.hpp`, and send
calibration tables that reach daylight values.

## Build and flash

A new board needs only its `weather-station-<board>-first-flash.bin` from the
latest release, written at address 0:

```sh
esptool --port /dev/ttyACM0 write-flash 0x0 weather-station-<board>-first-flash.bin
```

From source, in the dev container or any ESP-IDF 6.1 shell:

```sh
tools/build.sh esp32s3-wifi    # a board from boards/; none: all released ones
idf.py -B build/esp32s3-wifi -p /dev/ttyACM0 flash monitor
```

Host tests:

```sh
g++ -std=c++17 -Wall -Imain -Icomponents/platform test/host/test_logic.cpp -o /tmp/t && /tmp/t
```

## First setup

Nothing secret is built into the firmware. A new unit opens the Wi-Fi hotspot
`station-<id>` (password `station-setup`). Join it; the page opens by itself, or
go to `http://192.168.4.1`. Log in as `admin` / `admin-setup`.

Set new web and hotspot passwords (required), the Wi-Fi of the H2's access
point, the H2 address and project ID, the SIM APN and PIN, and the MQTT broker.
Saving restarts the station. The same page is available later at the station's
address on the Wi-Fi network, and has a button to set the clock.

To erase all settings: `idf.py erase-flash`, then flash again.

On the H2, turn encryption off under OpenAPI management. Test it first from a
laptop on the same network:

```sh
python3 tools/h2_brightness.py --host <H2 address> --pid <ID> --brightness 40
```

## MQTT

Every unit is identified by its chip ID (12 hex digits, shown on the web page
and in the hotspot name). Topics are under `stations/<id>/`:

| Topic | Direction | Content |
|-------|-----------|---------|
| `status` | from station, retained | online or offline, name, board, version |
| `telemetry` | from station | light, brightness, temperature, humidity, health |
| `cmd` | to station | see below |
| `response`, `calibration` | from station | answers to commands |

Settings can be read and changed over MQTT too, with rollback if the station
cannot get back to the broker. See [docs/mqtt-api.md](docs/mqtt-api.md).

Subscribe to `stations/+/status` to list every unit. Use an `mqtts://` broker
with a publicly trusted certificate, and limit each login to its own topics.
Do not publish commands as retained.

| Send to `cmd` | Effect |
|---------------|--------|
| `status` | Telemetry now, including the current lux and the brightness read from the H2 |
| `auto`, `brightness 40` | Automatic, or a fixed manual value |
| `update` | Look for a new release now |
| `{"cmd":"cal_get"}` | Publishes all three profiles; add `"profile":2` for one |
| `{"cmd":"cal_activate","profile":2}` | Selects the profile in use |
| `{"cmd":"cal_set",...}` | Replaces a profile (below) |

```json
{"cmd":"cal_set","profile":1,"hysteresis_pct":10,"debounce_s":30,
 "rows":[[0,10,10],[10,100,20],[100,1000,35],[1000,5000,70],[5000,200000,100]]}
```

Each row is `[from lux, to lux, brightness %]`. Rows start at 0 and join without
gaps, 16 at most. The brightness changes only when the light has passed a range
edge by `hysteresis_pct` and stayed there for `debounce_s` seconds. Profiles
survive restarts and updates. A saturated sensor counts as the last row.

## Releases and updates

```sh
git tag v1.0.0 && git push origin v1.0.0
```

GitHub Actions builds the three released boards and publishes one release. Each station checks
about two minutes after start and then daily, and installs a higher version of
its own board's file. A new image that cannot get back to MQTT within ten
minutes is rolled back and not tried again. Flash `*-first-flash.bin` at address
0 only on a new board: it erases the stored settings.

Automatic updates need a station flashed from a release file or built from a
tagged commit; other builds report "development build" and stay as they are.

The repository set on the web page must be public. Anyone who can publish a
release there can change the firmware of every station, so protect that account
with two-factor authentication.

A 2G download can take ten minutes or more and uses about 1.5 MB of data.
Brightness control keeps running meanwhile; MQTT pauses.

## Bluetooth setup

Experimental, not in release firmware: [docs/ble.md](docs/ble.md). The Android app
for it is in [app/](app/).

## When something fails

| Failure | Behaviour |
|---------|-----------|
| Light sensor | Fixed day or night value, by the Aleppo 2027 sunrise table |
| No NTP | Time comes from the DS1307; NTP updates the DS1307 when it returns |
| No RTC and no internet time, light sensor working | No change: the saved lux table sets the brightness |
| No RTC and no internet time, no light sensor | 50 % |
| H2 unreachable | Retried every 15 s |
| Wi-Fi | Retried every 30 s, every 10 min while a phone is on the setup hotspot |
| Mobile link | Modem restarted |
| SIM PIN refused | Not sent again until the setting changes |
| SHT3x or DHT | Temperature and humidity left out of telemetry |
| Firmware hangs | Watchdog restart after 60 s |

LED: green fine, yellow running on a fallback, red no H2, blinking blue no
Wi-Fi. A plain LED (classic ESP32) says the same with rhythms: slow breathing fine,
double flash on a fallback, fast blink no H2, one blink a second no Wi-Fi.
Buzzer (Waveshare board only): one beep at start, two when the light sensor fails, three when
the H2 is lost.

## Web app

[web-app/](web-app/README.md) manages the stations over MQTT from a browser.
