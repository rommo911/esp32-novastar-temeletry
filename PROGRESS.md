# Progress (2026-12-28)

## Done

- Firmware for Waveshare ESP32-S3-SIM7670G and generic ESP32 + SIM800C.
- Light sensor, DHT, RTC, LEDs, buzzer, with fallbacks. Aleppo sun table.
- NovaStar H2 brightness write and read-back.
- Hotspot web page; settings and calibration over MQTT with validation and
  rollback; event log (`log_get`). Updates from GitHub releases.
- Calls rejected; emergency SMS sets a fixed brightness (`sms_pass`).
- Dev container, CI and release workflows.
- Web app in `web-app/` (live state, brightness, settings, calibration, log).

## Tested on the Waveshare board

4G, NTP, MQTT over TLS, calibration, brightness commands, `cfg_get`/`cfg_set`,
bad values refused, rollback of an unreachable broker. Wi-Fi and 4G together
against `tools/fake_h2.py`: write, read-back, correction, Wi-Fi loss (MQTT stayed
on 4G). Multiplexed modem link: data, MQTT, listing and deleting texts, a 2 MB
download intact, five modem restarts in a row. Broker outage (nothing restarted)
and dead mobile internet (modem restarted), both simulated. Web app against the board:
brightness, auto, settings change with restart, calibration and log reads.

Pushed; CI passes; releases v1.0.0 and v1.1.0 published. Over-the-air update from
v1.0.0 to v1.1.0 over mobile data: settings kept, image still running after the
rollback deadline and a restart.

## Not tested

- An incoming call; a command by SMS. MQTT recovery after a long mobile outage.
- Web app: saving calibration and restart on the real board; Docker image.
- A real H2 and its sending card.
- Light sensor, DHT, strip LEDs, buzzer. SIM800C and the generic board.

## Next

1. Call and text the SIM (right password, wrong one, `auto`, text while off).
2. Release: tag `vX.Y.Z` on `main`; stations with automatic updates take it
   within a day, or send `{"cmd":"update"}`.
3. Homelab deployment of the web app: a prompt and auto-update script are in
   `~/station-manager-deploy/` on that machine; not run yet.

## Open

- Commands arrived about 20 s late in the first 90 s after two restarts; not seen
  again in 3 minutes of checks. Cause unknown.
- The device answering at I2C 0x68 does not count time, so it is ignored.
- The light sensor needs a filter for daylight (`lux_pct` corrects the reading).
- Factory web and hotspot passwords must be changed on each station.
