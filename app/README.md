# Station setup (Android)

Sets up and watches a weather station over Bluetooth ([protocol](../docs/ble.md)):
live readings, brightness, all settings, the three calibration tables, log. The station needs a build with Bluetooth, and shows itself only while it
is offline (a board without a modem: always).

Each GitHub release carries `station-setup.apk`: allow "install unknown apps",
and uninstall an older one first (each build is signed with a new debug key).

```bash
flutter test && flutter build apk --release
```
