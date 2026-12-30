# MQTT API

For the management web app. All topics are under `<prefix>/<id>/`, where `id` is
the station's chip ID (12 hex digits) and `prefix` defaults to `stations`.

| Topic | From | Content |
|-------|------|---------|
| `status` | station, retained | `{"online":true,"id","name","board","version"}`; `online:false` is the last will |
| `telemetry` | station | state: on a change, at least every `tele_s` seconds, and on request |
| `cmd` | app | commands. **Never publish retained**: retained commands are ignored |
| `response` | station | `{"id","cmd","ok","error"?,"field"?,"req"?}` |
| `config` | station | answer to `cfg_get` |
| `calibration` | station | answer to `cal_get` |
| `log` | station | answer to `log_get`: `lines`, the last 60 events, oldest first |

Find stations by subscribing to `<prefix>/+/status`. Add `"req"` (any value) to a
JSON command to match it with its answer. Commands are limited to 3000 bytes.
Anyone who can publish to `cmd` controls the screen and these settings, so give
each user its own broker login limited to its topics.

## Commands

| Payload | Effect | Answer |
|---------|--------|--------|
| `{"cmd":"status"}` or `status` | telemetry now | `telemetry` |
| `{"cmd":"brightness","value":40}` or `brightness 40` | manual value, until `auto` or restart | `response` |
| `{"cmd":"auto"}` or `auto` | automatic | `response` |
| `{"cmd":"update"}` | check for a new release | `response`, then `telemetry.update` |
| `{"cmd":"reboot"}` | restart | `response` |
| `{"cmd":"log_get"}` | recent events (kept through restarts, not power cuts) | `log` |
| `{"cmd":"cfg_get"}` | read settings | `config` |
| `{"cmd":"cfg_set","values":{...}}` | change settings | `response` |
| `{"cmd":"cal_get","profile":1}` | one profile, or all without `profile` | `calibration` |
| `{"cmd":"cal_set","profile":1,"rows":[[from,to,percent],...],"hysteresis_pct":10,"debounce_s":30}` | replace a profile | `response` |
| `{"cmd":"cal_activate","profile":2}` | select the profile in use | `response` |

Calibration rows start at 0 and join without gaps, 16 at most.

## Wi-Fi or mobile data

With `use_sim` and `prefer_wifi` on (the default) the station uses the screen's
Wi-Fi when it has internet. The modem then has no power: no data, and calls and
texts are not received until mobile data is in use again (`sms_ready` is false;
texts the network kept are then read). It moves to mobile data
when Wi-Fi is gone for 30 s, fails two internet tests, or cannot reach the
broker for 5 minutes. It returns when Wi-Fi reaches the broker three times in a
row. `prefer_wifi` off means mobile data only; `use_sim` off, Wi-Fi only.

## When the station reports

`telemetry` is sent when the brightness (at the end of a fade) or the H2
connection changes; when the
light moves by a fifth (and at least 5 lux), at most every 10 s; when the
temperature moves by 1 °C, at most once a minute; and otherwise every `tele_s` seconds (default 3600).

`lux` is the latest reading; smoothing only affects the brightness.

## Timing of brightness changes

| Setting | What it does | Default |
|---|---|---|
| `smooth_s` | smooths the light readings; after a sudden change they are about two thirds of the way there in this time (0: none) | 9 |
| `fade_auto` | move to a new brightness at 1 % per second | on |
| `fade_s` | with `fade_auto` off: time to move to a new brightness (0: at once) | 0 |

A fade moves in steps every 2 s. Levels set by command or SMS apply at once.

The margin and wait before a change (`hysteresis_pct`, `debounce_s`) belong to
each calibration profile, see `cal_set`.

## Outages

On mobile data, if the broker cannot be reached for 2 minutes the station tests the internet over
mobile data. Working internet means a broker outage: nothing is restarted and the
screen stays under control. No internet, twice, restarts the modem; further
restarts grow apart to 30 minutes. A settings change on trial still rolls back
after 10 minutes without the broker, and so does a new firmware image.

## Settings

`cfg_get` returns `fields`, each with `key`, `label`, `type` (`text`, `secret`,
`number`, `flag`), `min`, `max` (length or value) and `value`; build the form from
it. Secrets have `set: true/false` instead of a value. `read_only` fields can only
be changed on the station's web page (`upd_repo`, which decides what firmware
runs). `factory_passwords` and `rolled_back` are at the top level.

`cfg_set` takes only the keys to change:

```json
{"cmd":"cfg_set","req":7,"values":{"h2_host":"192.168.1.60","h2_pid":"abc123","wifi_pass":"secret123"}}
```

Numbers are integers, flags `true`/`false`. An empty secret removes it, except
`web_pass` and `ap_pass`. Everything is checked first; one bad value saves nothing
and the answer names it in `field`. Secrets are accepted only over `mqtts://`.

After `ok` the station restarts, unless nothing changed. The new settings are **on
trial**: if it cannot reach the broker and subscribe again within 10 minutes, it
restores the old ones, restarts and reports `config_rolled_back: true`. So wait
for `status` to come back online and `telemetry.config_trial` to be `false`. A
wrong Wi-Fi or H2 setting does not trigger this while the SIM provides internet;
watch `h2_ok` and `wifi_rssi`.

To change the broker password for a fleet, add a second login on the broker, move
the stations to it with `cfg_set`, then delete the old one.

## Telemetry

`id`, `name`, `board`, `version`, `update`, `uptime_s`, `brightness` (-1 until the
H2 has accepted one), `basis` (`sensor`, `manual`, `sms`, `sun-table`, `no-clock`),
`sms_ready`, `lux` (when the sensor works), `sensor_ok`, `saturated`, `profile`,
`temperature_c`, `humidity_pct`, `dht_ok` (the temperature and humidity sensor answers: SHT3x, or a DHT in builds
made for one), `rtc_ok`, `bluetooth` (builds with it only: `hidden while online`, `offered`,
`phone connected`), `clock` (`ntp`, `rtc`,
`manual`, `none`), `h2_ok`, `h2_brightness` and `h2_screen_brightness` (read back
from the H2), `h2_confirmed`, `wifi_rssi` (0: not connected),
`wifi_ip` (where the station's own web page answers), `internet` (`wifi`,
`mobile`, `none`), `config_trial`,
`config_rolled_back`.

## Calls and emergency SMS

The station rejects incoming calls. With `sms_pass` set (6 to 20 characters, no
spaces; empty turns it off), a text to the SIM sets the screen when the broker or
mobile data is broken:

| Text | Effect |
|------|--------|
| `<password> 40` | fixed 40%, kept through restarts |
| `<password> auto` | automatic again |

`brightness` or `auto` over MQTT also replaces an SMS level. With a password set the
station **deletes every text** on the SIM after reading it; without one it does
not touch them. It sends no reply. After five wrong passwords from one number it
ignores that number for an hour. It still has to
reach the H2 over Wi-Fi. SMS is not encrypted: use a password used nowhere else.
