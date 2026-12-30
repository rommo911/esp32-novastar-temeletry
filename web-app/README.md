# Station manager

Web app to manage the screen stations over MQTT: live readings, brightness,
every setting, calibration and the event log. The protocol is in
[../docs/mqtt-api.md](../docs/mqtt-api.md).

The server keeps the broker login; the browser only talks to the server.

## Run

```bash
cp .env.example .env    # broker, topic prefix, and a login for this app
npm install
npm start               # http://localhost:8080
```

On the homelab: `docker compose up -d --build`. Put it behind your reverse proxy
for HTTPS; the login is sent with every request. Without `APP_PASS` it only
listens on this computer.

Give the app its own broker login, limited to `<prefix>/#`.

## Last 24 hours

The Screen tab graphs brightness, light, temperature and humidity over the last
day. The app records what the stations report (one reading per minute at most)
in `data/history.jsonl`, or the folder named by `DATA_DIR`; in Docker that is the
`station-data` volume. Nothing is recorded while the app is not running. A
station reports when the light or temperature changes, and at least hourly
("Telemetry at least every, seconds"), so a steady night has few points.

## Groups

`TOPIC_PREFIX` may be a pattern. With `stations/#`, give each station a `topic`
setting such as `stations/paris` or `stations/lyon/north`; the list is grouped by
it. `stations/+` allows exactly one level.

## Test

`npm test` runs the app against a local `mosquitto` and a simulated station.
