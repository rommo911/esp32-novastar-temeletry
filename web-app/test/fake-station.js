// A station that only exists on the broker, for tests and for trying the app.
import mqtt from 'mqtt';

export function fakeStation({ url, username, password, prefix, id = 'aabbccddeeff' }) {
  const client = mqtt.connect(url, {
    username, password,
    will: { topic: `${prefix}/${id}/status`, payload: JSON.stringify({ online: false, id }), qos: 1, retain: true },
  });
  const state = { brightness: 40, basis: 'sensor', profile: 1, commands: [], name: 'Test screen', silent: false };
  const calibration = { 1: [[0, 100, 20], [100, 1000, 60], [1000, 10000, 100]], 2: [[0, 500, 30]], 3: [[0, 500, 80]] };
  const fields = [
    { key: 'name', label: 'Screen or site name', type: 'text', min: 0, max: 40, value: 'Test screen' },
    { key: 'wifi_ssid', label: 'Wi-Fi network', type: 'text', min: 0, max: 32, value: 'site-ap' },
    { key: 'wifi_pass', label: 'Wi-Fi password', type: 'secret', min: 8, max: 63, set: true },
    { key: 'h2_host', label: 'H2 address', type: 'text', min: 0, max: 63, value: '192.168.1.60' },
    { key: 'use_sim', label: 'Use the SIM for internet', type: 'flag', min: 0, max: 1, value: true },
    { key: 'prefer_wifi', label: 'Use Wi-Fi internet when it works', type: 'flag', min: 0, max: 1, value: true },
    { key: 'mqtt_uri', label: 'MQTT broker', type: 'text', min: 0, max: 128, value: 'mqtts://broker.example.com:8883' },
    { key: 'upd_repo', label: 'Firmware updates from GitHub', type: 'text', min: 0, max: 100, value: 'owner/name', read_only: true },
    { key: 'tele_s', label: 'Telemetry at least every, seconds', type: 'number', min: 30, max: 86400, value: 3600 },
    { key: 'smooth_s', label: 'Light smoothing, seconds (0: none)', type: 'number', min: 0, max: 600, value: 9 },
    { key: 'fade_auto', label: 'Fade to a new brightness at 1 % per second', type: 'flag', min: 0, max: 1, value: true },
    { key: 'fade_s', label: 'Otherwise fade over this many seconds (0: at once)', type: 'number', min: 0, max: 600, value: 0 },
  ];
  const publish = (leaf, data, retain = false) => client.publish(`${prefix}/${id}/${leaf}`, JSON.stringify(data), { qos: 1, retain });
  const telemetry = () => publish('telemetry', {
    id, brightness: state.brightness, h2_brightness: state.brightness, h2_confirmed: true, h2_ok: true, basis: state.basis,
    lux: 850.5, sensor_ok: true, saturated: false, dht_ok: true, rtc_ok: true, temperature_c: 24.5, humidity_pct: 40, wifi_rssi: -58,
    clock: 'ntp', internet: 'wifi', wifi_ip: '192.168.1.77', profile: state.profile, sms_ready: false, uptime_s: 5400, update: 'up to date',
    config_trial: false, config_rolled_back: false,
  });

  function handle(message) {
    state.commands.push(message);
    const { cmd, req } = message;
    const respond = (ok = true, error, field) => publish('response', { id, cmd, req, ok, error, field });
    if (state.silent) return;
    if (cmd === 'status') telemetry();
    else if (cmd === 'brightness') { state.brightness = message.value; state.basis = 'manual'; respond(); }
    else if (cmd === 'auto') { state.brightness = 40; state.basis = 'sensor'; respond(); }
    else if (cmd === 'cfg_get') publish('config', { id, req, factory_passwords: true, rolled_back: false, fields });
    else if (cmd === 'cfg_set') {
      if (message.values.h2_host === 'bad host') return respond(false, 'use an IP address or a host name', 'h2_host');
      for (const f of fields) if (f.key in message.values && 'value' in f) f.value = message.values[f.key];
      respond();
    } else if (cmd === 'cal_get') publish('calibration', { id, req, profile: message.profile, rows: calibration[message.profile], hysteresis_pct: 10, debounce_s: 30, active: message.profile === state.profile });
    else if (cmd === 'cal_set') { calibration[message.profile] = message.rows; respond(); }
    else if (cmd === 'cal_activate') { state.profile = message.profile; respond(); }
    else if (cmd === 'log_get') publish('log', { id, req, lines: ['+0s boot: power on', '+14s mobile data up', '+19s mqtt connected', '<img src=x onerror=alert(1)>'] });
    else respond(true);
  }

  const ready = new Promise((resolve) => {
    client.on('connect', () => client.subscribe(`${prefix}/${id}/cmd`, { qos: 1 }, () => {
      publish('status', { online: true, id, name: state.name, board: 'waveshare-s3-sim7670g', version: 'v0.0.1' }, true);
      resolve();
    }));
  });
  client.on('message', (_topic, payload) => handle(JSON.parse(payload.toString())));
  return { id, state, ready, close: () => client.endAsync(true) };
}
