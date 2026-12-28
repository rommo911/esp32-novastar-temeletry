// The last 24 hours of readings: one per station per minute, kept in a file so a
// restart does not lose them.
import { appendFileSync, mkdirSync, readFileSync, renameSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { ID } from './hub.js';

export const DAY = 24 * 60 * 60 * 1000;
const MINUTE = 60 * 1000;
const MAX_STATIONS = 200; // anyone who can publish can invent station IDs

const within = (value, min, max) => (typeof value === 'number' && value >= min && value <= max ? value : null);

export class History {
  // rows are [time, lux, brightness, temperature, humidity]; dir: null keeps them in memory only
  constructor(dir = null, now = Date.now) {
    this.now = now;
    this.stations = new Map();
    this.file = null;
    if (!dir) return;
    this.file = join(dir, 'history.jsonl');
    this.#disk(() => {
      mkdirSync(dir, { recursive: true });
      this.#load();
      this.compact();
    });
    // the file only grows between these
    this.timer = setInterval(() => this.compact(), 60 * MINUTE);
    this.timer.unref();
  }

  add(id, t) {
    const row = [
      this.now(),
      t.sensor_ok ? within(t.lux, 0, 1e7) : null,
      within(t.brightness, 0, 100),
      t.dht_ok ? within(t.temperature_c, -60, 100) : null,
      t.dht_ok ? within(t.humidity_pct, 0, 100) : null,
    ];
    if (this.#put(id, row) && this.file) this.#disk(() => appendFileSync(this.file, `${JSON.stringify([id, ...row])}\n`));
  }

  get(id) {
    const from = this.now() - DAY;
    return (this.stations.get(id) ?? []).filter((row) => row[0] >= from);
  }

  // drops what is older than a day, also from the file
  compact() {
    let text = '';
    for (const id of this.stations.keys()) {
      const rows = this.get(id);
      if (!rows.length) this.stations.delete(id);
      else {
        this.stations.set(id, rows);
        for (const row of rows) text += `${JSON.stringify([id, ...row])}\n`;
      }
    }
    if (!this.file) return;
    this.#disk(() => {
      writeFileSync(`${this.file}.tmp`, text);
      renameSync(`${this.file}.tmp`, this.file);
    });
  }

  #put(id, row) {
    let rows = this.stations.get(id);
    if (!rows) {
      if (this.stations.size >= MAX_STATIONS) return false;
      this.stations.set(id, (rows = []));
    }
    const last = rows.at(-1);
    if (last && Math.floor(last[0] / MINUTE) === Math.floor(row[0] / MINUTE)) rows[rows.length - 1] = row;
    else rows.push(row);
    while (rows[0][0] < row[0] - DAY) rows.shift();
    return true;
  }

  #load() {
    let text;
    try {
      text = readFileSync(this.file, 'utf8');
    } catch (error) {
      if (error.code === 'ENOENT') return;
      throw error;
    }
    for (const line of text.split('\n')) {
      let entry;
      try {
        entry = JSON.parse(line);
      } catch {
        continue; // a line cut short by a power cut
      }
      if (!Array.isArray(entry)) continue;
      const [id, ...row] = entry;
      if (ID.test(id) && row.length === 5 && row[0] >= this.now() - DAY) this.#put(id, row);
    }
  }

  // a full or read-only disk must not stop the app: readings then stay in memory
  #disk(action) {
    try {
      action();
    } catch (error) {
      if (!this.failed) console.error(`history is not being saved: ${error.message}`);
      this.failed = true;
    }
  }
}
