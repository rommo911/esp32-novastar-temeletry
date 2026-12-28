import { existsSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { Hub } from './lib/hub.js';
import { createApp } from './lib/http.js';
import { History } from './lib/history.js';

const envFile = fileURLToPath(new URL('.env', import.meta.url));
if (existsSync(envFile)) process.loadEnvFile(envFile);

const { MQTT_URL, MQTT_USER, MQTT_PASS, TOPIC_PREFIX = 'stations', APP_USER = 'admin', APP_PASS, PORT = '8080' } = process.env;
if (!MQTT_URL) {
  console.error('MQTT_URL is not set. Copy .env.example to .env and fill it in.');
  process.exit(1);
}
const host = APP_PASS ? process.env.HOST ?? '0.0.0.0' : '127.0.0.1';
const hub = new Hub({ url: MQTT_URL, username: MQTT_USER, password: MQTT_PASS, prefix: TOPIC_PREFIX });
let lastProblem = '';
hub.on('link', ({ connected, problem }) => {
  const now = connected ? 'connected to the broker' : `broker: ${problem}`;
  if (now !== lastProblem) console.log((lastProblem = now));
});
const history = new History(process.env.DATA_DIR || fileURLToPath(new URL('data', import.meta.url)));
createApp({ hub, user: APP_USER, password: APP_PASS, history }).listen(Number(PORT), host, () => {
  console.log(`station manager on http://${host === '0.0.0.0' ? 'localhost' : host}:${PORT}`);
  if (!APP_PASS) console.log('APP_PASS is not set: reachable from this computer only.');
});
