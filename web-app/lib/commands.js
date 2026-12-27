// What the browser may ask a station to do. Only known fields are passed on;
// the station validates values again.
import { Refused } from './hub.js';

const bad = (message) => new Refused(message, 400);
const profile = (value) => {
  if (![1, 2, 3].includes(value)) throw bad('Profile must be 1, 2 or 3.');
  return value;
};

export function command(body) {
  switch (body?.cmd) {
    case 'status':
    case 'auto':
    case 'reboot':
    case 'update':
    case 'cfg_get':
    case 'log_get':
      return { cmd: body.cmd };
    case 'brightness':
      if (!Number.isInteger(body.value) || body.value < 0 || body.value > 100) throw bad('Brightness is 0 to 100.');
      return { cmd: 'brightness', value: body.value };
    case 'cfg_set': {
      const values = body.values;
      if (!values || typeof values !== 'object' || Array.isArray(values) || Object.keys(values).length === 0) {
        throw bad('Nothing to change.');
      }
      if (!Object.values(values).every((v) => ['string', 'boolean'].includes(typeof v) || Number.isInteger(v))) {
        throw bad('Settings are text, whole numbers or on/off.');
      }
      return { cmd: 'cfg_set', values };
    }
    case 'cal_get':
    case 'cal_activate':
      return { cmd: body.cmd, profile: profile(body.profile) };
    case 'cal_set': {
      const rows = body.rows;
      const fine = Array.isArray(rows) && rows.length >= 1 && rows.length <= 16 &&
        rows.every((r) => Array.isArray(r) && r.length === 3 && r.every(Number.isFinite));
      if (!fine) throw bad('1 to 16 rows of from, to and brightness.');
      return { cmd: 'cal_set', profile: profile(body.profile), rows, hysteresis_pct: body.hysteresis_pct, debounce_s: body.debounce_s };
    }
    default:
      throw bad('Unknown command.');
  }
}
