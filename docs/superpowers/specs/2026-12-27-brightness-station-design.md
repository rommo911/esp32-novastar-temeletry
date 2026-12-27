# Brightness station, first version

## Intent
Set the brightness of a street LED screen (NovaStar H2) from measured ambient
light, to save power at night and under cloud.

## Decided by the owner
- H2 control port on a Wi-Fi access point; the station joins over Wi-Fi.
- Direct control over the local network (H2 OpenAPI). Sensor: CJMCU APDS-9900.
- All credentials and settings as `static const` values, edited later.
- Setup hotspot and web page, 4G when needed, MQTT, HTTPS OTA.

## Approaches considered
ESPHome (less work; captive portal cannot be combined with its modem) against
custom firmware on the kept stacks (chosen). Cloud-side control and
telemetry-only were the other ways to drive the screen.

## Behaviour
- Lux from APDS-9900, auto-ranged and smoothed.
- Three calibration profiles (lux range to fixed brightness, hysteresis,
  debounce), set, selected and read over MQTT, stored in NVS.
- Sensor failure: fixed day or night brightness from a hardcoded Aleppo 2027
  sunrise table; 50% without any clock.
- Internet (MQTT, NTP, OTA) over 4G by default; the H2 stays on Wi-Fi.
- Wi-Fi retries never stop; every 10 minutes while the hotspot is in use.

## Added on the owner's request
Onboard LED, PWM buzzer, DHT sensor, RTC, and a fallback for every failure.
Builder's choices: DS3231 (not the DS1302 used before), DHT22 by default,
watchdog.

## Later requests (same day)
- ESP-IDF 6.1.1 with arduino-esp32 4.0.0; dev container and CI on the same image.
- Second board: generic ESP32 with SIM800C. Unused libraries removed.
- Credentials entered on the setup hotspot and kept in NVS; none in the build.
- MQTT topics carry the chip ID; several stations can share a broker.
- Releases on GitHub; stations install newer ones themselves.
Where this differs from the text above, this section and the README apply.

## Not in this version
saving brightness into H2 flash, secure boot, per-device
provisioning.

## Unverified
Whether this H2 and its sending card accept the brightness call.
