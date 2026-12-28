# Progress (2026-12-28)

## Done

- Firmware for Waveshare ESP32-S3-SIM7670G, ESP32-S3 DevKit + SIM800C and
  ESP32-S3 DevKit Wi-Fi only (`boards/`). Classic ESP32 + SIM800C still builds
  but is not released.
- Light sensor, DHT, RTC, LEDs, buzzer, with fallbacks. Aleppo sun table.
- NovaStar H2 brightness write and read-back.
- Hotspot web page; settings and calibration over MQTT with validation and
  rollback; event log (`log_get`). Updates from GitHub releases.
- Calls rejected; emergency SMS sets a fixed brightness (`sms_pass`).
- Dev container, CI and release workflows.
- Web app in `web-app/` (live state, brightness, settings, calibration, log,
  24-hour graphs: tested with a simulated day, and with the board for
  brightness; its light and temperature graphs stay empty without sensors);
  deployed on the homelab.
- The screen's Wi-Fi is used when it has internet, mobile data as backup
  (`prefer_wifi`).

## Tested on the Waveshare board

4G, NTP, MQTT over TLS, calibration, brightness commands, `cfg_get`/`cfg_set`,
bad values refused, rollback of an unreachable broker. Wi-Fi and 4G together
against `tools/fake_h2.py`: write, read-back, correction, Wi-Fi loss (MQTT stayed
on 4G). Multiplexed modem link: data, MQTT, listing and deleting texts, a 2 MB
download intact, five modem restarts in a row. Broker outage (nothing restarted)
and dead mobile internet (modem restarted), both simulated. Web app against the board:
brightness, auto, settings change with restart, calibration and log reads.

Pushed; CI passes; releases up to v1.2.0 published (v1.2.0: the three boards in
`boards/`). Over-the-air v1.1.0 to v1.2.0 on the Waveshare board: settings kept,
new image accepted. Over-the-air update from
v1.0.0 to v1.1.0 over mobile data: settings kept, image still running after the
rollback deadline and a restart.

Wi-Fi first: with the Wi-Fi internet cut behind the router, MQTT was on mobile
data after about 3.5 min and back on Wi-Fi 2 min after it returned; H2 control
stayed up. The station's web page answers on its Wi-Fi address. With mobile
data dead as well, it still returned to Wi-Fi when that recovered.

## Not tested

- An incoming call; a command by SMS. MQTT recovery after a long mobile outage.
- Leaving Wi-Fi because it is gone, or because only the broker is blocked there:
  host tests only.
- A station with no SIM card: not tested.
- Web app: saving calibration and restart on the real board; Docker image.
- A real H2 and its sending card.
- Light sensor, DHT, strip LEDs, buzzer.
- Both dev kit builds and anything on a SIM800C: built only.

## Next

1. Call and text the SIM (right password, wrong one, `auto`, text while off).
2. Try the two dev kit builds on real boards.

## Open

- Commands arrived about 20 s late in the first 90 s after two restarts; not seen
  again in 3 minutes of checks. Cause unknown.
- The device answering at I2C 0x68 does not count time, so it is ignored.
- The light sensor needs a filter for daylight (`lux_pct` corrects the reading).
- Factory web and hotspot passwords must be changed on each station.
