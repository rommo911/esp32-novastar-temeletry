// The MQTT side: tracks stations and sends them commands, one at a time each.
import { randomBytes } from 'node:crypto';
import { EventEmitter } from 'node:events';
import mqtt from 'mqtt';

export const ID = /^[0-9a-f]{12}$/;
const MAX_COMMAND = 2999; // bytes the station accepts
const REPLY_LEAF = { cfg_get: 'config', cal_get: 'calibration', log_get: 'log' };
const NO_REPLY = new Set(['status']); // answered by telemetry, which carries no request id
const LEAVES = ['status', 'telemetry', 'response', 'config', 'calibration', 'log'];

// The prefix may be a pattern: "+" is one topic level, a final "#" is any depth.
function prefixMatcher(pattern) {
  const want = pattern.split('/');
  const deep = want.at(-1) === '#';
  if (deep) want.pop();
  if (want.includes('#')) throw new Error('TOPIC_PREFIX: "#" can only be the last level');
  return (levels) => (deep ? levels.length >= Math.max(want.length, 1) : levels.length === want.length) &&
    want.every((level, i) => level === '+' || level === levels[i]);
}

export class Refused extends Error {
  constructor(message, status = 409) {
    super(message);
    this.status = status;
  }
}

export class Hub extends EventEmitter {
  constructor({ url, username, password, prefix, timeoutMs = 25000 }) {
    super();
    this.prefix = prefix;
    this.matches = prefixMatcher(prefix);
    this.timeoutMs = timeoutMs;
    this.stations = new Map();
    this.pending = new Map(); // req -> {id, leaf, resolve, reject}
    this.queues = new Map();  // id -> promise of the last request
    this.connected = false;
    this.problem = 'connecting';
    this.client = mqtt.connect(url, {
      username: username || undefined,
      password: password || undefined,
      clientId: `station-manager-${Math.random().toString(16).slice(2, 10)}`,
      reconnectPeriod: 5000,
      reconnectOnConnackError: true,
    });
    this.client.on('connect', () => this.#subscribe());
    this.client.on('close', () => this.#setLink(false, this.problem || 'broker connection lost'));
    this.client.on('error', (error) => this.#setLink(false, error.message));
    this.client.on('message', (topic, payload, packet) => this.#message(topic, payload, packet));
  }

  #subscribe() {
    // "#" must end a filter, so an any-depth pattern takes everything below it
    const topics = this.prefix.split('/').at(-1) === '#' ? [this.prefix] : LEAVES.map((leaf) => `${this.prefix}/+/${leaf}`);
    this.client.subscribe(topics, { qos: 1 }, (error, granted) => {
      const refused = error || granted.some((g) => g.qos > 2);
      this.#setLink(!refused, refused ? 'the broker refused the station topics; check the prefix and permissions' : '');
    });
  }

  #setLink(connected, problem) {
    this.connected = connected;
    this.problem = problem;
    this.emit('link', this.link());
  }

  link() {
    return { connected: this.connected, problem: this.problem, prefix: this.prefix };
  }

  list() {
    return [...this.stations.values()].sort((a, b) => a.id.localeCompare(b.id));
  }

  #station(id) {
    if (!this.stations.has(id)) this.stations.set(id, { id, online: false, telemetry: null, telemetryAt: null });
    return this.stations.get(id);
  }

  #message(topic, payload, packet) {
    const levels = topic.split('/');
    const leaf = levels.pop();
    const id = levels.pop();
    if (!LEAVES.includes(leaf) || !ID.test(id) || !this.matches(levels)) return;
    const prefix = levels.join('/');
    let data;
    try {
      data = JSON.parse(payload.toString());
    } catch {
      return;
    }
    if (!data || typeof data !== 'object') return;
    // another prefix may claim an ID only with an "online" status, and only while the station is not online
    const known = this.stations.get(id);
    if (known && known.prefix !== prefix && !(leaf === 'status' && !known.online && data.online === true)) return;
    if (leaf === 'status') {
      const station = this.#station(id);
      station.prefix = prefix;
      const came = data.online === true && !station.online;
      Object.assign(station, { online: data.online === true, name: String(data.name ?? ''), board: data.board, version: data.version });
      this.emit('station', station);
      // telemetry is only periodic: ask, so the page is not empty
      if (came) setTimeout(() => this.#publish(id, { cmd: 'status' }), 1500).unref();
    } else if (leaf === 'telemetry') {
      if (packet.retain) return;
      const station = this.#station(id);
      Object.assign(station, { prefix, telemetry: data, telemetryAt: Date.now() });
      this.emit('telemetry', id, data);
      this.emit('station', station);
    } else if (!packet.retain) {
      const waiting = this.pending.get(data.req);
      // a refusal arrives on "response" even for commands that answer elsewhere
      if (waiting && waiting.id === id && waiting.prefix === prefix && (leaf === waiting.leaf || leaf === 'response')) waiting.resolve({ leaf, data });
    }
  }

  #publish(id, message) {
    if (this.connected) this.client.publish(`${this.stations.get(id).prefix}/${id}/cmd`, JSON.stringify(message), { qos: 1, retain: false });
  }

  // Sends one command and returns the station's reply.
  request(id, message) {
    const previous = this.queues.get(id) ?? Promise.resolve();
    const next = previous.catch(() => {}).then(() => this.#send(id, message));
    this.queues.set(id, next);
    return next;
  }

  async #send(id, message) {
    if (!this.connected) throw new Refused('Not connected to the broker.', 503);
    const station = this.stations.get(id);
    if (!station) throw new Refused('Unknown station.', 404);
    if (!station.online) throw new Refused('The station is offline.');
    if (NO_REPLY.has(message.cmd)) {
      this.#publish(id, message);
      return { sent: true };
    }
    const req = `w${randomBytes(9).toString('base64url')}`;
    const body = { ...message, req };
    if (Buffer.byteLength(JSON.stringify(body)) > MAX_COMMAND) throw new Refused('That is too much to send at once.', 400);
    let timer;
    const reply = new Promise((resolve, reject) => {
      this.pending.set(req, { id, prefix: station.prefix, leaf: REPLY_LEAF[message.cmd] ?? 'response', resolve });
      timer = setTimeout(() => reject(new Refused('The station did not answer. Check the log before trying again.', 504)), this.timeoutMs);
    });
    try {
      this.#publish(id, body);
      const { leaf, data } = await reply;
      if (leaf === 'response' && data.ok !== true) {
        throw new Refused(data.field ? `${data.field}: ${data.error}` : data.error ?? 'refused');
      }
      return data;
    } finally {
      clearTimeout(timer);
      this.pending.delete(req);
    }
  }

  close() {
    return this.client.endAsync(true);
  }
}
