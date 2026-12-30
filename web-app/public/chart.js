// The last 24 hours: one small chart per measure, sharing the time axis and cursor.
const DAY = 24 * 60 * 60 * 1000;
const HEIGHT = 120;
const LEFT = 52, RIGHT = 12, TOP = 8, BOTTOM = 20;

// column: position in a history row. Light spans dark to full sun, so its scale is logarithmic.
const MEASURES = [
  { column: 2, title: 'Screen brightness', unit: '%', range: () => [0, 100], ticks: () => [0, 50, 100] },
  { column: 1, title: 'Light', unit: ' lux', log: true, none: 'light sensor' },
  { column: 3, title: 'Temperature', unit: ' °C', none: 'temperature sensor' },
  { column: 4, title: 'Humidity', unit: '%', range: () => [0, 100], ticks: () => [0, 50, 100], none: 'humidity sensor' },
];

const svg = (tag, attributes = {}, text) => {
  const node = document.createElementNS('http://www.w3.org/2000/svg', tag);
  for (const [name, value] of Object.entries(attributes)) node.setAttribute(name, value);
  if (text !== undefined) node.textContent = text;
  return node;
};

const html = (tag, props = {}, ...children) => {
  const node = document.createElement(tag);
  Object.assign(node, props);
  node.append(...children);
  return node;
};

const clock = (at) => new Date(at).toLocaleTimeString([], { hour: '2-digit', minute: '2-digit' });
const compact = (value) => (value >= 1000 ? `${value / 1000}k` : String(value));

function scale(measure, values) {
  if (measure.log) {
    const top = Math.max(3, Math.ceil(Math.log10(Math.max(...values, 1))));
    const ticks = [0, ...Array.from({ length: top }, (_, i) => 10 ** (i + 1))];
    return { position: (v) => Math.log10(1 + v) / Math.log10(1 + 10 ** top), ticks: top > 3 ? ticks.filter((_, i) => i % 2 === 0) : ticks };
  }
  let [low, high] = measure.range?.() ?? [Math.floor((Math.min(...values) - 1) / 5) * 5, Math.ceil((Math.max(...values) + 1) / 5) * 5];
  return { position: (v) => (v - low) / (high - low), ticks: measure.ticks?.() ?? [low, (low + high) / 2, high] };
}

export function historyView(root) {
  let rows = [], end = Date.now(), cursor = null, width = 0, charts = [];
  const caption = html('p', { className: 'hint' });
  const plots = html('div', { className: 'charts' });
  const table = html('tbody');
  const headings = ['Time', ...MEASURES.map((m) => m.title + (m.unit.trim() ? ` (${m.unit.trim()})` : ''))];
  const details = html('details', {},
    html('summary', { textContent: 'Show as a table' }),
    html('div', { className: 'scroll' }, html('table', {}, html('thead', {}, html('tr', {}, ...headings.map((h) => html('th', { textContent: h })))), table)));
  root.replaceChildren(html('h3', { textContent: 'Last 24 hours' }), caption, plots, details);

  // where a line may join two readings: a longer silence is left as a gap
  function longestStep() {
    const steps = rows.slice(1).map((row, i) => row[0] - rows[i][0]).sort((a, b) => a - b);
    // stations report at least hourly
    return Math.max(70 * 60 * 1000, 3 * (steps[Math.floor(steps.length / 2)] ?? 0));
  }

  const x = (at) => LEFT + ((at - (end - DAY)) / DAY) * (width - LEFT - RIGHT);

  function draw() {
    width = plots.clientWidth;
    if (!width) return; // the tab is hidden; drawn when it shows
    const gap = longestStep();
    charts = MEASURES.map((measure) => {
      const value = html('strong');
      const head = html('figcaption', {}, html('span', { textContent: measure.title + (measure.log ? ', logarithmic scale' : '') }), value);
      const figure = html('figure', {}, head);
      const present = rows.filter((row) => row[measure.column] !== null);
      if (!present.length) {
        figure.append(html('p', { className: 'hint', textContent: measure.none ? `No ${measure.none} readings in the last 24 hours.` : 'No readings in the last 24 hours.' }));
        return { measure, value, figure };
      }
      const { position, ticks } = scale(measure, present.map((row) => row[measure.column]));
      const y = (v) => TOP + (1 - position(v)) * (HEIGHT - TOP - BOTTOM);
      const plot = svg('svg', { width, height: HEIGHT, role: 'img', 'aria-label': `${measure.title} over the last 24 hours`, tabindex: 0 });
      for (const tick of ticks) {
        plot.append(svg('line', { class: 'grid', x1: LEFT, x2: width - RIGHT, y1: y(tick), y2: y(tick) }),
          svg('text', { x: LEFT - 6, y: y(tick) + 4, 'text-anchor': 'end' }, compact(tick)));
      }
      const hour = new Date(end - DAY);
      hour.setMinutes(0, 0, 0);
      const every = width < 500 ? 6 : 3;
      for (let at = hour.getTime() + 3600000; at <= end; at += 3600000) {
        if (new Date(at).getHours() % every || x(at) > width - 32 || x(at) < LEFT + 14) continue;
        plot.append(svg('text', { x: x(at), y: HEIGHT - 4, 'text-anchor': 'middle' }, clock(at)));
      }
      let path = '', previous = null;
      const lone = []; // a reading with no neighbour would be an invisible line
      rows.forEach((row, i) => {
        const v = row[measure.column];
        if (v === null) return (previous = null);
        const joined = previous !== null && row[0] - previous <= gap;
        const next = rows[i + 1];
        path += `${joined ? 'L' : 'M'}${x(row[0]).toFixed(1)} ${y(v).toFixed(1)}`;
        if (!joined && !(next && next[measure.column] !== null && next[0] - row[0] <= gap)) lone.push(svg('circle', { class: 'marker', cx: x(row[0]), cy: y(v), r: 4 }));
        previous = row[0];
      });
      plot.append(svg('path', { class: 'series', d: path }), ...lone);
      const line = svg('line', { class: 'cursor', y1: TOP, y2: HEIGHT - BOTTOM });
      const dot = svg('circle', { class: 'marker', r: 4 });
      plot.append(line, dot);
      plot.addEventListener('pointermove', (event) => point(end - DAY + ((event.offsetX - LEFT) / (width - LEFT - RIGHT)) * DAY));
      plot.addEventListener('pointerleave', () => point(null));
      plot.addEventListener('blur', () => point(null));
      plot.addEventListener('keydown', (event) => {
        const step = { ArrowLeft: -1, ArrowRight: 1 }[event.key];
        if (!step) return;
        event.preventDefault();
        const at = cursor === null ? rows.length - 1 : rows.indexOf(cursor) + step;
        point(rows[Math.min(Math.max(at, 0), rows.length - 1)][0]);
      });
      figure.append(plot);
      return { measure, value, figure, line, dot, y };
    });
    const focused = charts.findIndex((c) => c.figure.contains(document.activeElement));
    plots.replaceChildren(...charts.map((c) => c.figure));
    if (focused >= 0) charts[focused].figure.querySelector('svg')?.focus();
    showCursor();
  }

  // the reading nearest to a time, or null to show the latest again
  function point(at) {
    cursor = at === null || !rows.length ? null : rows.reduce((best, row) => (Math.abs(row[0] - at) < Math.abs(best[0] - at) ? row : best));
    showCursor();
  }

  function showCursor() {
    caption.textContent = !rows.length ? 'Nothing recorded yet. Readings are kept from the moment this app sees the station.'
      : cursor ? `At ${clock(cursor[0])}` : `Latest reading ${clock(rows.at(-1)[0])}. Point at a chart to read an earlier one.`;
    for (const { measure, value, line, dot, y } of charts) {
      const row = cursor ?? rows.at(-1);
      const v = row?.[measure.column];
      value.textContent = v === null || v === undefined ? '–' : `${v}${measure.unit}`;
      if (!line) continue;
      line.style.display = cursor ? '' : 'none';
      dot.style.display = cursor && v !== null ? '' : 'none';
      if (!cursor) continue;
      for (const name of ['x1', 'x2']) line.setAttribute(name, x(cursor[0]));
      if (v !== null) {
        dot.setAttribute('cx', x(cursor[0]));
        dot.setAttribute('cy', y(v));
      }
    }
  }

  function fillTable() {
    if (!details.open) return table.replaceChildren();
    table.replaceChildren(...rows.toReversed().map((row) =>
      html('tr', {}, html('td', { textContent: clock(row[0]) }), ...MEASURES.map((m) => html('td', { textContent: row[m.column] ?? '–' })))));
  }

  details.addEventListener('toggle', fillTable);
  new ResizeObserver(() => plots.clientWidth !== width && draw()).observe(plots);

  return {
    show(samples, now) {
      rows = samples;
      end = now;
      cursor = cursor && (rows.find((row) => row[0] === cursor[0]) ?? null);
      draw();
      showCursor();
      fillTable();
    },
  };
}
