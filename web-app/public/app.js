import { historyView } from './chart.js';

const $ = (id) => document.getElementById(id);
const history24 = historyView($('history'));
let historyFor = null, historySeen = 0;
const stations = new Map();
let selected = null;
let link = { connected: false };
let tab = 'screen';
let profile = 1;
let sliderFor = null; // the slider starts at the station's level, then is the user's
const loaded = {}; // tab -> station id it was loaded for

// Station text only ever goes in as text, never as HTML.
function el(tag, props = {}, ...children) {
  const node = document.createElement(tag);
  Object.assign(node, props);
  node.append(...children);
  return node;
}

let toastTimer;
function toast(text, bad = false) {
  const box = $('toast');
  box.textContent = text;
  box.className = bad ? 'bad' : '';
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => (box.textContent = ''), bad ? 9000 : 5000);
}

async function send(cmd, extra = {}, id = selected) {
  const response = await fetch(`/api/stations/${id}/command`, {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ cmd, ...extra }),
  });
  const data = await response.json().catch(() => ({ error: 'The server did not answer properly.' }));
  if (!response.ok) throw new Error(data.error);
  return data;
}

// run a button's action: busy while it runs, and failures are shown
async function act(button, action, done) {
  if (button) button.disabled = true;
  try {
    await action();
    if (done) toast(done);
  } catch (error) {
    toast(error.message, true);
  } finally {
    if (button) button.disabled = false;
    render();
  }
}

/* ---------- list, header and readings ---------- */

const current = () => stations.get(selected);

function renderList() {
  const sorted = [...stations.values()].sort((a, b) => a.prefix.localeCompare(b.prefix) || a.id.localeCompare(b.id));
  const grouped = new Set(sorted.map((s) => s.prefix)).size > 1;
  const items = sorted.flatMap((s, i) => {
    const level = s.online && s.telemetry?.brightness >= 0 ? `${s.telemetry.brightness}%` : '';
    const button = el('button', { type: 'button', onclick: () => select(s.id) },
      el('span', { className: s.online ? 'dot on' : 'dot', title: s.online ? 'online' : 'offline' }),
      el('span', {}, s.name || s.id, el('small', { textContent: s.online ? 'online' : 'offline' })),
      el('span', { textContent: level }));
    button.setAttribute('aria-current', String(s.id === selected));
    const item = el('li', {}, button);
    if (!grouped || s.prefix === sorted[i - 1]?.prefix) return [item];
    return [el('li', { className: 'group', textContent: s.prefix }), item];
  });
  $('stations').replaceChildren(...items);
}

const BASIS = {
  sensor: 'Following the light sensor', manual: 'Fixed by you', sms: 'Fixed by SMS',
  'sun-table': 'No light sensor: following sunrise and sunset', 'no-clock': 'No sensor and no clock: default level',
  none: 'Starting up',
};

function uptime(seconds) {
  const m = Math.floor(seconds / 60);
  return m < 60 ? `${m} min` : m < 1440 ? `${Math.floor(m / 60)} h ${m % 60} min` : `${Math.floor(m / 1440)} d ${Math.floor((m % 1440) / 60)} h`;
}

function renderStation() {
  const s = current();
  $('empty').hidden = !!s;
  $('station').hidden = !s;
  if (!s) return;
  const t = s.telemetry ?? {};
  $('name').textContent = s.name || s.id;
  const age = s.telemetryAt ? `, readings from ${new Date(s.telemetryAt).toLocaleTimeString()}` : '';
  $('meta').textContent = `${s.online ? 'Online' : 'Offline'}, ${s.id}, ${s.board ?? ''}, version ${s.version ?? '?'}${age}`;

  const notices = [];
  const notice = (text, bad) => notices.push(el('p', { className: bad ? 'notice bad' : 'notice', textContent: text }));
  if (!s.online) notice('This station is offline. What you see is the last it reported; nothing can be changed now.', true);
  if (t.config_trial) notice('New settings are on trial. They are kept once the station reaches the broker again.');
  if (t.config_rolled_back) notice('The last settings change was undone: the station could not reach the broker with it.', true);
  if (s.online && s.telemetry && !t.h2_ok && t.uptime_s > 90) notice('The station cannot reach the H2 player, so it is not controlling the screen.', true);
  $('notices').replaceChildren(...notices);

  const known = t.brightness >= 0;
  if (known && sliderFor !== s.id) {
    sliderFor = s.id;
    $('slider').value = t.brightness;
    $('chosen').textContent = `${t.brightness}%`;
  }
  $('level').textContent = known ? `${t.brightness}%` : '–';
  $('panel').style.setProperty('--lit', known ? t.brightness / 100 : 0);
  $('basis').textContent = !s.telemetry ? 'Waiting for readings'
    : known ? `${BASIS[t.basis] ?? t.basis}${t.h2_confirmed ? ', confirmed by the H2' : ', not confirmed by the H2'}`
      : 'The H2 has not accepted a brightness yet';

  const rows = [];
  const row = (label, value, bad) => rows.push(el('div', {}, el('dt', { textContent: label }), el('dd', { textContent: value, className: bad ? 'bad' : '' })));
  if (s.telemetry) {
    row('H2 player', t.h2_ok ? (t.h2_brightness >= 0 ? `reports ${t.h2_brightness}%` : 'reachable') : 'not reachable', !t.h2_ok);
    row('Light', t.sensor_ok ? `${t.lux} lux${t.saturated ? ', more than the sensor can measure' : ''}` : 'sensor not available', !t.sensor_ok);
    row('Temperature', t.dht_ok ? `${t.temperature_c} °C` : 'sensor not available', !t.dht_ok);
    row('Humidity', t.dht_ok ? `${t.humidity_pct}%` : 'sensor not available', !t.dht_ok);
    row('Wi-Fi', t.wifi_rssi ? `${t.wifi_rssi} dBm` : 'not connected', !t.wifi_rssi);
    row('Internet', { wifi: 'over Wi-Fi', mobile: 'over mobile data', none: 'none' }[t.internet] ?? 'not reported', t.internet === 'none');
    // only a plain address becomes a link
    if (/^(\d{1,3}\.){3}\d{1,3}$/.test(t.wifi_ip ?? '')) {
      const page = el('a', { href: `http://${t.wifi_ip}/`, target: '_blank', rel: 'noopener noreferrer', textContent: t.wifi_ip });
      rows.push(el('div', {}, el('dt', { textContent: 'Station web page' }), el('dd', {}, page)));
    }
    row('Clock', t.clock === 'ntp' ? 'from the internet' : t.clock === 'rtc' ? 'from the backup clock' : t.clock, t.clock === 'none');
    row('Backup clock', t.rtc_ok ? 'working' : 'none, or not keeping time', !t.rtc_ok);
    row('Calibration', `profile ${t.profile}`);
    // only builds with Bluetooth report it
    if (t.bluetooth) row('Bluetooth setup', t.bluetooth);
    row('Emergency SMS', t.sms_ready ? 'on' : t.internet === 'wifi' ? 'not active on Wi-Fi' : 'off');
    row('Running for', uptime(t.uptime_s ?? 0));
    row('Last update check', t.update ?? '');
  }
  $('readings').replaceChildren(...rows);
  loadHistory(s);
}

// fetched when another station is picked, then as its readings arrive
async function loadHistory(s) {
  const other = historyFor !== s.id;
  if (!other && s.telemetryAt === historySeen) return;
  if (other) history24.show([], Date.now()); // never another station's graph
  historyFor = s.id;
  historySeen = s.telemetryAt;
  try {
    const response = await fetch(`/api/stations/${s.id}/history`);
    if (!response.ok) throw new Error();
    const { samples, now } = await response.json();
    if (historyFor === s.id) history24.show(samples, now);
  } catch {
    historyFor = null; // try again at the next update
  }
}

function render() {
  renderList();
  renderStation();
  const online = !!current()?.online && link.connected;
  for (const button of document.querySelectorAll('[data-needs-online]')) button.disabled = !online;
}

function select(id) {
  if (id === selected) return;
  selected = id;
  for (const key of Object.keys(loaded)) delete loaded[key];
  $('settings').replaceChildren();
  $('calibration').hidden = true;
  $('log').replaceChildren();
  render();
  const s = current();
  if (s?.online && !s.telemetry) send('status').catch(() => {});
  openTab(tab);
}

function openTab(name) {
  tab = name;
  for (const button of document.querySelectorAll('[role="tab"]')) {
    button.setAttribute('aria-selected', String(button.dataset.tab === name));
    $(`tab-${button.dataset.tab}`).hidden = button.dataset.tab !== name;
  }
  if (name === 'calibration') renderProfiles();
  if (!current()?.online || loaded[name] === selected) return;
  if (name === 'settings') loadSettings();
  if (name === 'calibration') loadProfile(profile);
  if (name === 'log') loadLog();
}

/* ---------- settings ---------- */

const GROUPS = [
  ['Screen and H2 player', /^(name|h2_)/],
  ['Wi-Fi and station access', /^(wifi_|ap_|web_|ota_|ble_)/],
  ['Mobile data and SMS', /^(use_sim|prefer_wifi|apn|sim_pin|sms_pass)/],
  ['Server', /^(mqtt_|topic)/],
  ['Light and brightness', /^(lux_|smooth_|fade_|fb_)/],
  ['Behaviour', /./],
];

function field(f) {
  const id = `f-${f.key}`;
  if (f.type === 'flag') {
    const box = el('input', { type: 'checkbox', id, checked: f.value, disabled: !!f.read_only });
    Object.assign(box.dataset, { key: f.key, type: f.type, original: String(f.value) });
    return el('div', { className: 'field' }, el('label', { className: 'check' }, box, f.label));
  }
  const input = el('input', {
    id, disabled: !!f.read_only, autocomplete: f.type === 'secret' ? 'new-password' : 'off',
    type: f.type === 'secret' ? 'password' : f.type === 'number' ? 'number' : 'text',
    value: f.type === 'secret' ? '' : f.value,
  });
  if (f.type === 'number') Object.assign(input, { min: f.min, max: f.max, step: 1, required: true });
  else Object.assign(input, { maxLength: f.max || 200, placeholder: f.type === 'secret' ? (f.set ? 'set, leave empty to keep' : 'not set') : '' });
  Object.assign(input.dataset, { key: f.key, type: f.type, original: input.value });
  const box = el('div', { className: 'field' }, el('label', { htmlFor: id, textContent: f.label }), input);
  if (f.read_only) box.append(el('small', { textContent: "Can only be changed on the station's own web page." }));
  if (f.type === 'secret' && f.set && !['web_pass', 'ap_pass'].includes(f.key)) {
    const remove = el('input', { type: 'checkbox' });
    remove.dataset.remove = f.key;
    box.append(el('label', { className: 'check' }, remove, 'Remove it'));
  }
  return box;
}

async function loadSettings() {
  const id = selected;
  $('settings').replaceChildren(el('p', { textContent: 'Reading settings from the station…' }));
  try {
    const data = await send('cfg_get', {}, id);
    if (id !== selected) return;
    loaded.settings = id;
    const left = [...data.fields];
    const groups = GROUPS.map(([title, pattern]) => {
      const mine = left.filter((f) => pattern.test(f.key));
      for (const f of mine) left.splice(left.indexOf(f), 1);
      // a Wi-Fi only station has no SIM settings
      return mine.length ? el('fieldset', {}, el('legend', { textContent: title }), ...mine.map(field)) : '';
    });
    const warnings = [];
    if (data.factory_passwords) warnings.push(el('p', { className: 'notice bad', textContent: 'This station still uses a factory password. Change the hotspot and web page passwords.' }));
    const save = el('button', { type: 'submit', className: 'primary', textContent: 'Save changes' });
    save.setAttribute('data-needs-online', '');
    $('settings').replaceChildren(...warnings, ...groups, el('div', { className: 'buttons savebar' }, save));
  } catch (error) {
    if (id !== selected) return;
    $('settings').replaceChildren(el('p', { className: 'notice bad', textContent: error.message }));
  }
}

function changes() {
  const values = {};
  for (const input of $('settings').querySelectorAll('input[data-key]')) {
    const { key, type, original } = input.dataset;
    if (input.disabled) continue;
    if (type === 'flag') {
      if (String(input.checked) !== original) values[key] = input.checked;
    } else if (input.value !== original) {
      values[key] = type === 'number' ? Number(input.value) : input.value;
    }
  }
  for (const box of $('settings').querySelectorAll('input[data-remove]:checked')) values[box.dataset.remove] = '';
  return values;
}

$('settings').addEventListener('input', (event) => {
  const input = event.target;
  if (!input.dataset.key) return;
  const changed = input.type === 'checkbox' ? String(input.checked) !== input.dataset.original : input.value !== input.dataset.original;
  (input.type === 'checkbox' ? input.parentElement : input).classList.toggle('changed', changed);
});

$('settings').addEventListener('submit', (event) => {
  event.preventDefault();
  const values = changes();
  const keys = Object.keys(values);
  if (!keys.length) return toast('Nothing has been changed.');
  let question = `Change ${keys.join(', ')}? The station will restart.`;
  if (keys.some((k) => k === 'topic')) question += '\n\nThis app only sees stations whose topic prefix matches its own setting.';
  if (!confirm(question)) return;
  act(event.submitter, async () => {
    await send('cfg_set', { values });
    delete loaded.settings;
    $('settings').replaceChildren(el('p', { textContent: 'Saved. The station is restarting; reload the settings once it is back online.' }));
  }, 'Settings sent');
});

/* ---------- calibration ---------- */

function renderProfiles() {
  const active = current()?.telemetry?.profile;
  $('profiles').replaceChildren(...[1, 2, 3].map((n) => {
    const button = el('button', { type: 'button', textContent: n === active ? `Profile ${n}, in use` : `Profile ${n}`, onclick: () => loadProfile(n) });
    button.setAttribute('aria-pressed', String(n === profile));
    return button;
  }));
}

function addRow(to = '', percent = '') {
  const tr = el('tr', {},
    el('td', { className: 'from' }),
    el('td', {}, el('input', { type: 'number', className: 'to', min: 0, step: 'any', required: true, value: to, oninput: chain })),
    el('td', {}, el('input', { type: 'number', className: 'percent', min: 0, max: 100, step: 1, required: true, value: percent })),
    el('td', {}, el('button', { type: 'button', textContent: 'Remove', onclick: () => { tr.remove(); chain(); } })));
  $('rows').append(tr);
  chain();
}

// each range starts where the one above ends
function chain() {
  let from = 0;
  for (const tr of $('rows').children) {
    tr.querySelector('.from').textContent = from;
    from = tr.querySelector('.to').value || '';
  }
}

async function loadProfile(number) {
  const id = selected;
  profile = number;
  renderProfiles();
  $('calibration').hidden = true;
  try {
    const data = await send('cal_get', { profile: number }, id);
    if (id !== selected || number !== profile) return;
    loaded.calibration = id;
    $('rows').replaceChildren();
    for (const [, to, percent] of data.rows) addRow(to, percent);
    $('hysteresis').value = data.hysteresis_pct;
    $('debounce').value = data.debounce_s;
    $('calibration').hidden = false;
  } catch (error) {
    toast(error.message, true);
  }
}

$('add-row').onclick = () => {
  if ($('rows').children.length >= 16) return toast('16 ranges at most.', true);
  const last = Number($('rows').lastElementChild?.querySelector('.to').value || 0);
  addRow(last ? last * 2 : 100, 100);
};

$('calibration').addEventListener('submit', (event) => {
  event.preventDefault();
  let from = 0;
  const rows = [...$('rows').children].map((tr) => {
    const row = [from, Number(tr.querySelector('.to').value), Number(tr.querySelector('.percent').value)];
    from = row[1];
    return row;
  });
  if (!rows.length || rows.some(([a, b]) => b <= a)) return toast('Each range must end above where it starts.', true);
  act(event.submitter, () => send('cal_set', {
    profile, rows, hysteresis_pct: Number($('hysteresis').value), debounce_s: Number($('debounce').value),
  }), `Profile ${profile} saved`);
});

$('activate').onclick = (event) => act(event.target, async () => {
  await send('cal_activate', { profile });
  await send('status');
}, `Profile ${profile} is now in use`);

/* ---------- log ---------- */

async function loadLog() {
  const id = selected;
  $('log').replaceChildren(el('li', { textContent: 'Reading the log…' }));
  try {
    const data = await send('log_get', {}, id);
    if (id !== selected) return;
    loaded.log = id;
    $('log').replaceChildren(...data.lines.map((line) => el('li', { textContent: line })));
  } catch (error) {
    if (id === selected) $('log').replaceChildren(el('li', { textContent: error.message }));
  }
}

/* ---------- controls ---------- */

$('slider').oninput = () => ($('chosen').textContent = `${$('slider').value}%`);
$('manual').onsubmit = (event) => {
  event.preventDefault();
  const value = Number($('slider').value);
  act(event.submitter, async () => {
    await send('brightness', { value });
    await send('status');
  }, `Brightness set to ${value}%`);
};
$('auto').onclick = (event) => act(event.target, async () => {
  await send('auto');
  await send('status');
}, 'Back to automatic');
$('refresh').onclick = (event) => act(event.target, () => send('status'), 'Asked for new readings');
$('update').onclick = (event) => act(event.target, () => send('update'), 'Checking for an update');
$('reboot').onclick = (event) => {
  if (confirm(`Restart ${current().name || current().id}? It is offline for about a minute.`)) {
    act(event.target, () => send('reboot'), 'Restarting');
  }
};
$('load-settings').onclick = loadSettings;
$('load-log').onclick = loadLog;
for (const button of document.querySelectorAll('[role="tab"]')) button.onclick = () => openTab(button.dataset.tab);

/* ---------- live updates ---------- */

function showLink(next) {
  link = next;
  $('link').textContent = next.connected ? `Connected to the broker, watching "${next.prefix}"` : `No broker connection: ${next.problem}`;
  $('link').className = next.connected ? '' : 'bad';
}

function take(station) {
  stations.set(station.id, station);
  if (!selected) select(station.id);
}

const events = new EventSource('/api/events');
events.addEventListener('snapshot', (event) => {
  const data = JSON.parse(event.data);
  showLink(data.link);
  data.stations.forEach(take);
  render();
});
events.addEventListener('link', (event) => {
  showLink(JSON.parse(event.data));
  render();
});
events.addEventListener('station', (event) => {
  const station = JSON.parse(event.data);
  const was = stations.get(station.id)?.online;
  take(station);
  render();
  if (station.id === selected) {
    if (tab === 'calibration') renderProfiles();
    if (station.online && !was) openTab(tab);
  }
});
events.onerror = () => showLink({ connected: false, problem: 'the web app server is not reachable' });
