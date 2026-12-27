# Progress (2026-12-27)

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

## Not tested

- An incoming call; a command by SMS. MQTT recovery after a long mobile outage.
- Web app: saving calibration and restart on the real board; Docker image.
- A real H2 and its sending card.
- Light sensor, DHT, strip LEDs, buzzer. SIM800C and the generic board.
- GitHub Actions and over-the-air update: nothing has been pushed.

## Next

1. Call and text the SIM (right password, wrong one, `auto`, text while off).
2. When the user says so: squash to one commit and push; check CI.
3. Over-the-air test: flash a build made with `FW_VERSION=v0.0.1` (a `-dirty` or
   hash version never updates), then tag `v0.0.2`, send `{"cmd":"update"}` and
   check the new version, the rollback confirm after 10 minutes and the settings.
4. Deploy the web app on the homelab behind HTTPS with its own broker login.

## Open

- Commands arrived about 20 s late in the first 90 s after two restarts; not seen
  again in 3 minutes of checks. Cause unknown.
- The device answering at I2C 0x68 does not count time, so it is ignored.
- The light sensor needs a filter for daylight (`lux_pct` corrects the reading).
- Factory web and hotspot passwords must be changed on each station.
