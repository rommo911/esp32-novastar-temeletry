// The app with a local broker and a simulated station, no hardware needed:
//   node test/demo.js   then open http://127.0.0.1:8791
import { spawn } from 'node:child_process';
import { setTimeout as sleep } from 'node:timers/promises';
import { Hub } from '../lib/hub.js';
import { createApp } from '../lib/http.js';
import { fakeStation } from './fake-station.js';

const url = 'mqtt://127.0.0.1:18899';
const broker = spawn(process.env.MOSQUITTO ?? 'mosquitto', ['-p', '18899'], { stdio: 'ignore' });
process.on('exit', () => broker.kill());
for (const signal of ['SIGINT', 'SIGTERM']) process.on(signal, () => process.exit());
await sleep(500);
const hub = new Hub({ url, prefix: 'demo' });
await fakeStation({ url, prefix: 'demo' }).ready;
const port = Number(process.env.DEMO_PORT ?? 8791);
createApp({ hub }).listen(port, '127.0.0.1', () => console.log(`demo on http://127.0.0.1:${port}`));
