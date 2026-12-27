// The whole app against a local broker and a simulated station. Needs mosquitto.
import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { once } from 'node:events';
import { createServer } from 'node:net';
import { after, before, test } from 'node:test';
import { setTimeout as sleep } from 'node:timers/promises';
import { Hub } from '../lib/hub.js';
import { createApp } from '../lib/http.js';
import { fakeStation } from './fake-station.js';

let broker, hub, station, server, base;
const login = `Basic ${Buffer.from('admin:secret').toString('base64')}`;

async function freePort() {
  const probe = createServer().listen(0, '127.0.0.1');
  await once(probe, 'listening');
  const { port } = probe.address();
  probe.close();
  return port;
}

const post = (body, headers = {}, id = station.id) => fetch(`${base}/api/stations/${id}/command`, {
  method: 'POST',
  headers: { Authorization: login, 'Content-Type': 'application/json', ...headers },
  body: JSON.stringify(body),
});

before(async () => {
  const port = await freePort();
  broker = spawn(process.env.MOSQUITTO ?? 'mosquitto', ['-p', String(port)], { stdio: 'ignore' });
  await sleep(500);
  const url = `mqtt://127.0.0.1:${port}`;
  hub = new Hub({ url, prefix: 'test/web', timeoutMs: 800 });
  await once(hub, 'link');
  station = fakeStation({ url, prefix: 'test/web' });
  await station.ready;
  server = createApp({ hub, user: 'admin', password: 'secret' }).listen(0, '127.0.0.1');
  await once(server, 'listening');
  base = `http://127.0.0.1:${server.address().port}`;
  await sleep(300);
});

after(async () => {
  server.closeAllConnections();
  server.close();
  await station.close();
  await hub.close();
  broker.kill();
});

test('nothing is served without the login', async () => {
  for (const path of ['/', '/app.js', '/api/events']) assert.equal((await fetch(base + path)).status, 401);
});

test('the station is listed as online', () => {
  assert.equal(hub.list().length, 1);
  assert.equal(hub.list()[0].online, true);
});

test('a command reaches the station and its answer comes back', async () => {
  const response = await post({ cmd: 'brightness', value: 33 });
  assert.equal(response.status, 200);
  assert.equal(station.state.brightness, 33);
});

test('settings are read, and a refusal names the field', async () => {
  const config = await (await post({ cmd: 'cfg_get' })).json();
  assert.ok(config.fields.some((f) => f.key === 'h2_host'));
  const refused = await post({ cmd: 'cfg_set', values: { h2_host: 'bad host' } });
  assert.equal(refused.status, 409);
  assert.match((await refused.json()).error, /h2_host/);
});

test('calibration and log have their own reply topics', async () => {
  assert.equal((await (await post({ cmd: 'cal_get', profile: 2 })).json()).profile, 2);
  assert.ok((await (await post({ cmd: 'log_get' })).json()).lines.length > 0);
});

test('requests to one station go one at a time', async () => {
  const replies = await Promise.all([1, 2, 3].map((n) => post({ cmd: 'cal_get', profile: n }).then((r) => r.json())));
  assert.deepEqual(replies.map((r) => r.profile), [1, 2, 3]);
});

test('bad requests never reach the station', async () => {
  const count = station.state.commands.length;
  for (const body of [{ cmd: 'brightness', value: 101 }, { cmd: 'format' }, { cmd: 'cfg_set', values: {} }, { cmd: 'cal_get', profile: 4 }, {}]) {
    assert.equal((await post(body)).status, 400, JSON.stringify(body));
  }
  assert.equal((await post({ cmd: 'auto' }, { Origin: 'http://evil.example' })).status, 403);
  assert.equal((await post({ cmd: 'auto' }, { 'Content-Type': 'text/plain' })).status, 403);
  assert.equal((await post({ cmd: 'auto' }, {}, '000000000000')).status, 404);
  assert.equal(station.state.commands.length, count);
});

test('a silent station gives a clear failure', async () => {
  station.state.silent = true;
  const response = await post({ cmd: 'auto' });
  assert.equal(response.status, 504);
  station.state.silent = false;
});
