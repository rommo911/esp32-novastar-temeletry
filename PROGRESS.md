# Progress (2026-12-31)

## Done

- Firmware for five boards (`boards/`): Waveshare ESP32-S3-SIM7670G, ESP32-S3
  DevKit with and without SIM800C, classic ESP32 DevKit with and without
  SIM800C (one plain LED with patterns). Only the Waveshare has run on hardware.
- Light sensor, SHT3x (or a DHT), RTC, LEDs, buzzer, with fallbacks. Aleppo sun table.
- NovaStar H2 brightness write and read-back.
- Hotspot web page; settings and calibration over MQTT with validation and
  rollback; event log (`log_get`). Updates from GitHub releases.
- Light smoothing and fade settings (fade at 1 % per second by default).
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

On the bench board (v1.3.0 code): SHT3x, APDS-9900, DS1307 (read and set over
eight restarts), fade against `tools/fake_h2.py`, modem off while on Wi-Fi.

Bluetooth setup (build option, `docs/ble.md`), with a Windows PC: pairing,
refusal without or with a wrong code, lockout, reading and changing settings.
Advertising only while offline (offline pretended in a test build; a real
outage and a Wi-Fi-only board are not tested). The Android app (`app/`) builds and its protocol tests pass; it has not
run on a phone.

Released v1.3.0 and v1.4.0. Over-the-air v1.2.0 to v1.4.0 over Wi-Fi on the
bench board. Night run on v1.4.0: five hotspot off/on cycles (mobile data in
42-63 s, back on Wi-Fi in about 3 min), H2 stop and restart, a settings change
undone after 10 minutes without the broker, two hours' soak with no restart.

## Not tested

- An incoming call; a command by SMS. MQTT recovery after a long mobile outage.
- Leaving Wi-Fi because it is gone, or because only the broker is blocked there:
  host tests only.
- A station with no SIM card: not tested.
- Web app: saving calibration and restart on the real board; Docker image.
- A real H2 and its sending card.
- Light sensor in daylight (reads indoor light on the board), strip LEDs, buzzer.
- DS1307 on the bench counts (supply on 5 V). It failed while an MPU6500 was on
  the bus: both use address 0x68. A few bytes per hundred still read wrong
  (wiring). Power-cycle test not done yet.
- Both dev kit builds and anything on a SIM800C: built only.

## Next

- The Wi-Fi test now asks the Wi-Fi's DNS server for a name. On the bench: with
  a hotspot whose DNS was dead, mobile data 9 s after start instead of 5 minutes;
  with a healthy one, internet over Wi-Fi at 3 s and MQTT at 7 s. Not yet released.
- Unreachable broker set on purpose: undone after 10 minutes, as it should be.
  Night soak 03:20 to 08:00: no restarts, one unanswered status request.
- Not run: 20 minutes with no internet (needs a hotspot with working DNS).
- Two releases built at once: GitHub marked the older one "latest" and stations
  would have installed it. Fixed by hand; check after releasing.

1. Call and text the SIM (right password, wrong one, `auto`, text while off).
2. Try the two dev kit builds on real boards.

## Open

- Commands arrived about 20 s late in the first 90 s after two restarts; not seen
  again in 3 minutes of checks. Cause unknown.
- The light sensor needs a filter for daylight (`lux_pct` corrects the reading).
- Factory web and hotspot passwords must be changed on each station.
