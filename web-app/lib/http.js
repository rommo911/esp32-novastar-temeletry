// The browser side: login, the API, live updates and the static page.
import { createServer } from 'node:http';
import { readFile } from 'node:fs/promises';
import { createHash, timingSafeEqual } from 'node:crypto';
import { command } from './commands.js';
import { History } from './history.js';
import { ID, Refused } from './hub.js';

const FILES = {
  '/': ['index.html', 'text/html'],
  '/app.js': ['app.js', 'text/javascript'],
  '/chart.js': ['chart.js', 'text/javascript'],
  '/style.css': ['style.css', 'text/css'],
};
const MAX_BODY = 16 * 1024;

const digest = (text) => createHash('sha256').update(text).digest();

export function createApp({ hub, user, password, history = new History() }) {
  const expected = password ? digest(`Basic ${Buffer.from(`${user}:${password}`).toString('base64')}`) : null;
  const listeners = new Set();
  const broadcast = (event, data) => {
    for (const res of listeners) res.write(`event: ${event}\ndata: ${JSON.stringify(data)}\n\n`);
  };
  hub.on('station', (station) => broadcast('station', station));
  hub.on('telemetry', (id, data) => history.add(id, data));
  hub.on('link', (link) => broadcast('link', link));

  const send = (res, status, data) => {
    res.writeHead(status, { 'Content-Type': 'application/json', 'Cache-Control': 'no-store' });
    res.end(JSON.stringify(data));
  };

  async function readJson(req) {
    let size = 0;
    const chunks = [];
    for await (const chunk of req) {
      size += chunk.length;
      if (size > MAX_BODY) throw new Refused('Request too large.', 413);
      chunks.push(chunk);
    }
    try {
      return JSON.parse(Buffer.concat(chunks).toString());
    } catch {
      throw new Refused('Not valid JSON.', 400);
    }
  }

  async function handle(req, res) {
    res.setHeader('Content-Security-Policy', "default-src 'self'; frame-ancestors 'none'; form-action 'none'");
    res.setHeader('X-Content-Type-Options', 'nosniff');
    res.setHeader('Referrer-Policy', 'no-referrer');
    if (expected && !timingSafeEqual(digest(req.headers.authorization ?? ''), expected)) {
      res.writeHead(401, { 'WWW-Authenticate': 'Basic realm="Station manager", charset="UTF-8"' });
      return res.end('Login required');
    }
    const path = req.url.split('?')[0];

    if (req.method === 'GET' && FILES[path]) {
      const [name, type] = FILES[path];
      const content = await readFile(new URL(`../public/${name}`, import.meta.url));
      res.writeHead(200, { 'Content-Type': `${type}; charset=utf-8`, 'Cache-Control': 'no-cache' });
      return res.end(content);
    }
    if (req.method === 'GET' && path === '/api/events') {
      res.writeHead(200, { 'Content-Type': 'text/event-stream', 'Cache-Control': 'no-store' });
      res.write(`event: snapshot\ndata: ${JSON.stringify({ link: hub.link(), stations: hub.list() })}\n\n`);
      listeners.add(res);
      req.on('close', () => listeners.delete(res));
      return;
    }
    const past = /^\/api\/stations\/([^/]+)\/history$/.exec(path);
    if (req.method === 'GET' && past && ID.test(past[1])) {
      return send(res, 200, { now: Date.now(), samples: history.get(past[1]) });
    }
    const match = /^\/api\/stations\/([^/]+)\/command$/.exec(path);
    if (req.method === 'POST' && match && ID.test(match[1])) {
      // another website must not be able to use the browser's saved login
      const origin = req.headers.origin;
      const sameSite = !origin || (URL.canParse(origin) && new URL(origin).host === req.headers.host);
      if (!sameSite || !req.headers['content-type']?.startsWith('application/json')) {
        throw new Refused('Request refused.', 403);
      }
      return send(res, 200, await hub.request(match[1], command(await readJson(req))));
    }
    send(res, 404, { error: 'Not found.' });
  }

  const server = createServer((req, res) => {
    handle(req, res).catch((error) => {
      if (!(error instanceof Refused)) console.error(error);
      if (res.headersSent) return res.end();
      send(res, error instanceof Refused ? error.status : 500, {
        error: error instanceof Refused ? error.message : 'Something went wrong in the server.',
      });
    });
  });
  const heartbeat = setInterval(() => listeners.forEach((res) => res.write(': \n\n')), 25000);
  heartbeat.unref();
  server.on('close', () => clearInterval(heartbeat));
  return server;
}
