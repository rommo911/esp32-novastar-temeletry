# Weather station for an LED screen

ESP32 node that measures light and weather and sets the brightness of a large
outdoor LED screen on a NovaStar H2. Public repository.

Read [PROGRESS.md](PROGRESS.md) first: what is tested, what is next. Update it
when that changes.

## Rules

- **Never push, tag or publish a release unless the user says so.**
- **Pull from GitHub before starting a change** (`git pull --rebase`): other
  agents push here too.
- Push as **one commit**: squash local work onto `origin/main` first.
- Nothing private in the tree: no passwords, broker or network names, chip IDs.
  Check with `git grep` before pushing.
- Say what was tested on hardware and what was only built.

## Build and test

```bash
g++ -std=c++17 -Wall -Werror -Imain -Icomponents/platform test/host/test_logic.cpp -o /tmp/t && /tmp/t
. ~/esp/esp-idf/export.sh            # ESP-IDF 6.1.1, or use .devcontainer
tools/build.sh                       # released boards (boards/), binaries in dist/
B=build/waveshare-s3-sim7670g
idf.py -B $B -D SDKCONFIG=$B/sdkconfig -p /dev/ttyACM0 flash   # keeps settings
```

After changing `sdkconfig.defaults*`, delete `build/*/sdkconfig`. On WSL attach
the board with `usbipd attach --wsl --busid <id>`, and close serial readers
before flashing.

## Layout

`main/` application, `components/platform/` settings, modem, network and web
page. `docs/mqtt-api.md` is the contract for the web app; keep it current.
Settings are in NVS and listed once, in `FIELDS` in `components/platform/config.cpp`.
`tools/fake_h2.py` stands in for the H2.
`web-app/` manages stations over MQTT: `npm test` there needs `mosquitto`, and
`node test/demo.js` shows it with a simulated station. Its `.env` is never committed.
