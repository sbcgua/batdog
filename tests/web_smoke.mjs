// Optional Windows browser verification: Node 24+ and installed Microsoft Edge.
// Uses only built-in modules, a loopback fixture server, and a disposable profile.
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import http from 'node:http';
import { spawn } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { representativeBatteries } from './api_fixtures.mjs';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const output = path.join(root, 'build', 'web-tests');
fs.mkdirSync(output, { recursive: true });
const profile = fs.mkdtempSync(path.join(output, 'edge-'));
const edge = process.env.BATDOG_EDGE_PATH || 'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe';
const delay = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
let nativeReading,
  fixture,
  diagnosticsRequests = 0,
  sequence = 1;
const requests = [],
  browserErrors = [],
  detailRequests = [];

function battery(index) {
  const address = `02:00:00:00:00:${(index + 1).toString(16).padStart(2, '0')}`;
  const current = index === 0 ? 1.5 : index === 1 ? -2.4 : 0;
  return {
    id: address.replaceAll(':', '').toLowerCase() + '-0',
    address,
    address_type: 0,
    name: index === 0 ? '<img src=x onerror="globalThis.pwned=1">' : `Battery ${index + 1}`,
    advertised_name: `Fixture ${index + 1}`,
    app_suffix: index === 0 ? 'ABC' : '',
    has_sample: index !== 3,
    pending: false,
    stale: index >= 3,
    age_ms: index === 3 ? null : index === 4 ? 120000 : 2000,
    last_error: index === 4 ? 'response_timeout_or_disconnect' : '',
    last_attempt_age_ms: index === 3 ? null : 2000,
    last_check_result: index === 3 ? 'never' : index === 4 ? 'error' : 'ok',
    next_check_in_ms: 300000,
    soc_pct: index === 3 ? null : 80 - index,
    voltage_v: index === 3 ? null : 13.1,
    current_a: index === 3 ? null : current,
    activity: index === 3 ? 'Unknown' : current > 0 ? 'Charging' : current < 0 ? 'Discharging' : 'Idle',
  };
}

function setFleet(count) {
  fixture = {
    firmware: 'fixture',
    available: true,
    error: '',
    ble_busy: false,
    ble_faulted: false,
    capacity: 10,
    freshness_ms: 300000,
    stale_after_ms: 360000,
    monitoring: { enabled: true, interval_minutes: 5 },
    uptime_ms: 100000,
    batteries: Array.from({ length: count }, (_, i) => battery(i)),
    operations: [],
    scan_pending: false,
    scan_generation: 0,
    discovered: [],
  };
}
function analyticsFor(entry) {
  if (entry.analytics) return entry.analytics;
  return {
    minimum_soc_pct: entry.has_sample ? 23 : null,
    minimum_age_ms: 187200000,
    minimum_unix_ms: null,
    discharge_session: entry.current_a < 0,
    discharge_hours: 6,
    discharge_paused: false,
    discharge_interrupted: false,
    nominal_capacity_ah: 100,
    estimate_observations: entry.current_a ? 3 : 0,
    estimate_target: entry.current_a > 0 ? 'full' : entry.current_a < 0 ? 'empty' : 'none',
    estimate_hours: !entry.has_sample || entry.stale || !entry.current_a ? null : 12.345,
    history: {
      slot_ms: 600000,
      end_age_ms: 2000,
      soc_hex: Array.from({ length: 144 }, (_, i) =>
        !entry.has_sample || i < 100 || i === 120 ? 'ff' : (90 - Math.floor((i - 100) / 4)).toString(16)
      ).join(''),
    },
  };
}

function job(kind, name = '') {
  const id = sequence++;
  fixture.operations.push({
    id,
    kind,
    name,
    state: 'done',
    attempts: 1,
    duration_ms: 1500,
    error: '',
    retry_error: '',
  });
  return id;
}

function completeScan(error = '') {
  const operation = fixture.operations.find((item) => item.kind === 'scan' && item.state === 'running');
  assert(operation, 'A scan must be running before it completes');
  Object.assign(operation, { state: error ? 'error' : 'done', error });
  fixture.scan_pending = false;
  if (error) return;
  fixture.scan_generation = operation.id;
  fixture.discovered = [
    {
      address: '02:00:00:00:01:01',
      address_type: 0,
      name: 'New fixture',
      rssi: -65,
      connectable: true,
      registered: false,
    },
  ];
}

setFleet(0);
const csp =
  "default-src 'self'; script-src 'self'; style-src 'self'; connect-src 'self'; object-src 'none'; base-uri 'none'; frame-ancestors 'none'";
const server = http.createServer(async (req, res) => {
  const url = new URL(req.url, 'http://127.0.0.1');
  const send = (value, status = 200) => {
    res.writeHead(status, { 'Content-Type': 'application/json', 'Cache-Control': 'no-store' });
    res.end(JSON.stringify(value));
  };
  if (nativeReading && req.method === 'GET') {
    if (url.pathname === '/api/state') return send(nativeReading.state);
    if (url.pathname === '/api/batteries/' + nativeReading.detail.id) return send(nativeReading.detail);
  }
  if (req.method === 'GET' && url.pathname === '/api/diagnostics') {
    diagnosticsRequests++;
    return send({
      firmware: fixture.firmware,
      uptime_ms: fixture.uptime_ms,
      reset_cause: 'power_on',
      heap_free: 60000,
      heap_min: 2004,
      largest_free_block: 32768,
      state_failures: 0,
      ble_synced: true,
      ble_busy: fixture.ble_busy,
      ble_faulted: fixture.ble_faulted,
      ble_cleanup_error: 'disconnect_timeout',
    });
  }
  if (req.method === 'GET' && url.pathname === '/api/state')
    return send({
      ...fixture,
      batteries: fixture.batteries.map((entry) => {
        const { analytics, ...summary } = entry;
        const stats = analyticsFor(entry);
        return { ...summary, estimate_target: stats.estimate_target, estimate_hours: stats.estimate_hours };
      }),
    });
  if (req.method === 'GET' && url.pathname.startsWith('/api/batteries/')) {
    detailRequests.push(url.pathname);
    const entry = fixture.batteries.find((item) => item.id === url.pathname.split('/').at(-1));
    return entry
      ? send({
          ...entry,
          analytics: analyticsFor(entry),
          cells_v: [3.275, 3.275, 3.275, 3.275],
          temperature_slots_raw_c: [20, 21, 0, 0, 0],
          remaining_ah: 80,
          reported_capacity_ah: 100,
          cycles: 42,
          soh_raw: 101,
          protection_raw: '0x0000000000000000',
          balancing_raw: 0,
          heater_raw: 0,
        })
      : send({ error: 'not_found' }, 404);
  }
  if (req.method === 'POST') {
    if (req.headers['x-batdog-request'] !== '1') return send({ error: 'missing_header' }, 403);
    let raw = '';
    for await (const part of req) raw += part;
    const body = JSON.parse(raw || '{}');
    requests.push({ path: url.pathname, body });
    if (url.pathname === '/api/restart') {
      assert.deepEqual(body, { confirm: true });
      if (fixture.ble_busy) return send({ error: 'ble_busy' }, 409);
      fixture.ble_faulted = false;
      fixture.uptime_ms = 0;
      return send({ rebooting: true }, 202);
    }
    if (url.pathname === '/api/settings') {
      assert(
        Number.isInteger(body.interval_minutes) && body.interval_minutes >= 0 && body.interval_minutes <= 60
      );
      fixture.monitoring = { enabled: body.interval_minutes > 0, interval_minutes: body.interval_minutes };
      fixture.freshness_ms = body.interval_minutes ? body.interval_minutes * 60000 : 30000;
      fixture.stale_after_ms = body.interval_minutes ? fixture.freshness_ms + 60000 : 60000;
      return send({ saved: true }, 202);
    }
    if (url.pathname === '/api/refresh') return send({ operations: [job('refresh')] }, 202);
    if (url.pathname === '/api/scan') {
      const operation = job('scan');
      fixture.scan_pending = true;
      fixture.operations.at(-1).state = 'running';
      return send({ operation }, 202);
    }
    if (url.pathname === '/api/register') {
      assert.equal(fixture.scan_pending, false);
      assert.equal(body.scan_generation, fixture.scan_generation);
      const added = {
        ...battery(20),
        ...body,
        id: body.address.replaceAll(':', '').toLowerCase() + '-0',
        has_sample: true,
        stale: false,
        last_error: '',
      };
      fixture.batteries.push(added);
      fixture.discovered[0].registered = true;
      return send({ operation: job('register', added.name) }, 202);
    }
    const [, , , id, operation] = url.pathname.split('/');
    const entry = fixture.batteries.find((item) => item.id === id);
    if (!entry) return send({ error: 'not_found' }, 404);
    if (operation === 'rename') Object.assign(entry, { name: body.name, app_suffix: body.app_suffix });
    else if (operation === 'remove') fixture.batteries = fixture.batteries.filter((item) => item.id !== id);
    else if (operation === 'refresh') return send({ operation: job('refresh', entry.name) }, 202);
    else return send({ error: 'not_found' }, 404);
    return send({ saved: true }, 202);
  }
  const assets = {
    '/': ['index.html', 'text/html'],
    '/app.js': ['app.js', 'text/javascript'],
    '/style.css': ['style.css', 'text/css'],
    '/favicon.ico': ['favicon.ico', 'image/vnd.microsoft.icon'],
  };
  const asset = assets[url.pathname];
  if (!asset) {
    res.writeHead(404);
    res.end();
    return;
  }
  res.writeHead(200, {
    'Content-Type': asset[1].startsWith('text/') ? asset[1] + '; charset=utf-8' : asset[1],
    'Content-Security-Policy': csp,
    'Cache-Control': 'no-store',
  });
  res.end(fs.readFileSync(path.join(root, 'main', 'web', asset[0])));
});

await new Promise((resolve) => server.listen(0, '127.0.0.1', resolve));
const base = `http://127.0.0.1:${server.address().port}`;
let browser, socket;

try {
  const browserLog = fs.openSync(path.join(profile, 'browser.log'), 'w');
  browser = spawn(
    edge,
    [
      '--headless=new',
      '--disable-gpu',
      '--in-process-gpu',
      '--no-first-run',
      '--disable-background-networking',
      '--disable-component-update',
      '--disable-extensions',
      '--disable-sync',
      '--remote-debugging-port=0',
      '--user-data-dir=' + profile,
      'about:blank',
    ],
    { windowsHide: true, stdio: ['ignore', browserLog, browserLog] }
  );
  fs.closeSync(browserLog);
  let launchError;
  browser.on('error', (error) => {
    launchError = error;
  });

  const activePort = path.join(profile, 'DevToolsActivePort');
  for (let i = 0; i < 150 && !fs.existsSync(activePort); i++) {
    if (launchError) throw launchError;
    await delay(100);
  }
  assert(fs.existsSync(activePort), 'Edge did not open its disposable debugging endpoint');
  const port = fs.readFileSync(activePort, 'utf8').split('\n')[0];
  const tabs = await (await fetch(`http://127.0.0.1:${port}/json/list`)).json();
  socket = new WebSocket(tabs.find((tab) => tab.type === 'page').webSocketDebuggerUrl);
  await new Promise((resolve, reject) => {
    socket.addEventListener('open', resolve, { once: true });
    socket.addEventListener('error', reject, { once: true });
  });
  const pending = new Map();
  let nextId = 1;

  socket.addEventListener('message', (event) => {
    const value = JSON.parse(event.data);
    if (value.method === 'Runtime.exceptionThrown')
      browserErrors.push(
        value.params.exceptionDetails.exception?.description || value.params.exceptionDetails.text
      );
    if (!value.id) return;
    const request = pending.get(value.id);
    if (!request) return;
    pending.delete(value.id);
    clearTimeout(request.timer);
    value.error ? request.reject(new Error(value.error.message)) : request.resolve(value.result);
  });

  function cdp(method, params = {}) {
    return new Promise((resolve, reject) => {
      const id = nextId++;
      const timer = setTimeout(() => {
        pending.delete(id);
        reject(new Error('CDP timeout: ' + method));
      }, 15000);
      pending.set(id, { resolve, reject, timer });
      socket.send(JSON.stringify({ id, method, params }));
    });
  }

  async function evaluate(expression) {
    const result = await cdp('Runtime.evaluate', { expression, returnByValue: true, awaitPromise: true });
    if (result.exceptionDetails) throw new Error(result.exceptionDetails.text);
    return result.result.value;
  }

  async function waitFor(expression) {
    for (let i = 0; i < 60; i++) {
      if (await evaluate(expression)) return;
      await delay(150);
    }
    throw new Error('Browser condition timed out: ' + expression);
  }

  async function reload(count) {
    // A second navigation can have the same card count as the old document.
    // Wait for the new document rather than accepting its predecessor's DOM.
    await evaluate('globalThis.__batdog_previous_document = true');
    await cdp('Page.navigate', { url: base });
    await waitFor(
      `!globalThis.__batdog_previous_document && document.readyState === 'complete' && document.querySelectorAll('#batteries .card').length === ${count} && document.getElementById('connection')?.textContent === 'Connected to monitor'`
    );
  }

  async function checkRequestOrdering() {
    // Drive poll() explicitly on this page. Leave request timeouts and other timers alone.
    const script = await cdp('Page.addScriptToEvaluateOnNewDocument', {
      source: `const schedule = window.setTimeout;
        window.setTimeout = (fn, ...args) => fn === window.poll ? 0 : schedule(fn, ...args);`,
    });
    setFleet(1);
    await reload(1);
    await cdp('Page.removeScriptToEvaluateOnNewDocument', { identifier: script.identifier });
    const online = "document.getElementById('monitor-status').classList.contains('online')";
    const soc = "document.querySelector('#batteries .soc').textContent";
    const scanStatus = "document.getElementById('scan-status').textContent";
    await evaluate(`
      const realFetch = window.fetch;
      function interceptOnce(path, reply) {
        window.fetch = (url, options) => {
          if (url !== path) return realFetch(url, options);
          window.fetch = realFetch;
          return reply();
        };
      }
      function failState() {
        interceptOnce('/api/state', () => Promise.reject(new TypeError('fixture network failure')));
      }
      function holdPoll() {
        const gate = Promise.withResolvers();
        interceptOnce('/api/state', () => gate.promise);
        return { ...gate, done: poll() };
      }
    `);
    // A slow success must never overwrite a more recent reading.
    assert.equal(await evaluate(soc), '80%');
    await evaluate("fetch('/api/state').then(response => { globalThis.previous = response; })");
    await evaluate('globalThis.older = holdPoll(); void 0');
    fixture.batteries[0].soc_pct = 72;
    await evaluate('load()');
    assert.equal(await evaluate(soc), '72%');
    await evaluate('older.resolve(previous); older.done');
    assert.equal(await evaluate(soc), '72%');
    assert(await evaluate(online));

    // A current failure still marks the cached reading offline until a successful poll.
    await evaluate('failState(); poll()');
    assert.equal(await evaluate(online), false);
    assert.equal(await evaluate(soc), '72%');
    await evaluate('poll()');
    assert(await evaluate(online));

    await evaluate('globalThis.older = holdPoll(); void 0');
    fixture.batteries[0].soc_pct = 65;
    await evaluate('load()');
    assert(await evaluate(online));
    await evaluate("older.reject(new TypeError('late failure')); older.done");
    assert.equal(await evaluate(soc), '65%');
    assert(await evaluate(online), 'An obsolete failure cannot mark a newer snapshot offline');

    await evaluate("fetch('/api/state').then(response => { globalThis.previous = response; })");
    await evaluate('globalThis.older = holdPoll(); failState(); poll()');
    await evaluate('older.resolve(previous); older.done');
    assert.equal(await evaluate(online), false, 'An obsolete success cannot clear a newer failure');
    await evaluate('poll()');
    assert(await evaluate(online));

    // A newer failed poll can supersede the refresh reload. The POST is still accepted.
    await evaluate(`
      globalThis.reloadGate = Promise.withResolvers();
      interceptOnce('/api/state', () => reloadGate.promise);
      document.getElementById('refresh').click();
    `);
    await waitFor('window.fetch === realFetch');
    await evaluate('failState(); poll()');
    assert.match(await evaluate("document.getElementById('message').textContent"), /Refresh accepted/);
    await evaluate("reloadGate.reject(new TypeError('late reload failure'))");
    await evaluate('poll()');
    assert.equal(await evaluate("document.getElementById('message').textContent"), '');

    // Compare an actual POST rejection with a 202 followed by a failed GET.
    await evaluate(`
      interceptOnce('/api/scan', () => Promise.resolve(Response.json({error: 'ble_busy'}, {status: 409})));
      document.getElementById('discover').click();
    `);
    await waitFor(`${scanStatus}.includes('Could not start scan. Bluetooth is busy')`);
    const before = requests.length;
    await evaluate("failState(); document.getElementById('scan').click()");
    await waitFor(`!${online}`);
    assert.deepEqual(requests.slice(before), [{ path: '/api/scan', body: {} }]);
    assert(fixture.scan_pending);
    assert.match(await evaluate(scanStatus), /^Scan accepted/);
    await evaluate('poll()');
    assert.match(await evaluate(scanStatus), /Scan queued/);
    assert.equal(requests.length, before + 1, 'Recovery never repeats the scan POST');

    completeScan();
    await evaluate('poll()');
    await evaluate(`
      document.getElementById('monitoring').open = true;
      document.getElementById('interval').value = '12';
      document.getElementById('interval').dispatchEvent(new Event('change'));
      failState();
      document.getElementById('monitoring-form').requestSubmit();
    `);
    await waitFor(`!${online}`);
    assert.match(await evaluate("document.getElementById('monitoring-message').textContent"), /Saved.*12/);
    assert.equal(await evaluate("document.getElementById('interval').value"), '12');
    await evaluate('poll()');
    assert.equal(fixture.monitoring.interval_minutes, 12);

    await evaluate("document.querySelector('#batteries .name').click()");
    await waitFor("!!document.querySelector('.detail-current')");
    await evaluate(`
      document.getElementById('detail-rename').click();
      document.getElementById('name').value = 'Confirmed name';
      failState();
      document.getElementById('edit-form').requestSubmit();
    `);
    await waitFor(`!${online}`);
    assert(
      await evaluate(
        "!document.getElementById('editor').open && !document.getElementById('edit-error').textContent"
      )
    );
    assert.match(await evaluate("document.getElementById('detail-status').textContent"), /Battery saved/);
    await evaluate('poll()');
    assert.equal(await evaluate("document.getElementById('detail-title').textContent"), 'Confirmed name');
    await evaluate("failState(); document.getElementById('detail-refresh').click()");
    await waitFor(`!${online}`);
    assert.match(await evaluate("document.getElementById('detail-status').textContent"), /Refresh accepted/);
    await evaluate('poll()');
    await evaluate(
      "failState(); globalThis.confirm = () => true; document.getElementById('detail-remove').click()"
    );
    await waitFor(`!${online} && !document.getElementById('detail').open`);
    await evaluate('poll()');
    assert.equal(await evaluate("document.querySelectorAll('#batteries .card').length"), 0);
    assert.deepEqual(
      requests.slice(before).map((item) => item.path),
      [
        '/api/scan',
        '/api/settings',
        '/api/batteries/020000000001-0/rename',
        '/api/batteries/020000000001-0/refresh',
        '/api/batteries/020000000001-0/remove',
      ]
    );
  }
  // Use the manually polled page from checkRequestOrdering. Advance only the dashboard clock.
  async function checkReadingPresentation() {
    setFleet(1);
    const pack = fixture.batteries[0];
    Object.assign(pack, { age_ms: 358000, last_attempt_age_ms: 2000, next_check_in_ms: 30000 });
    const badge = "document.querySelector('#batteries .badge').textContent";
    const status = "document.getElementById('detail-status').textContent";
    const estimate = "document.getElementById('analytics-values').lastElementChild.textContent";
    const neutral =
      "['.detail-current', '.detail-power'].every(selector => !document.querySelector(selector).matches('.charging,.discharging'))";
    await evaluate('globalThis.clock = 1000; performance.now = () => clock; poll()');
    await evaluate("clock = 2500; document.querySelector('#batteries .name').click()");
    await waitFor("!!document.querySelector('.detail-current')");
    assert.match(await evaluate(status), /Last check 2s ago.*Next in 30s/);
    await evaluate("document.getElementById('discharge-session-info').focus(); clock = 3000");
    await waitFor("document.querySelector('#batteries .age').textContent.includes('Next in 28s')");
    assert.equal(await evaluate(badge), 'Charging', 'The exact stale limit is still fresh');
    await evaluate('clock = 3001');
    await waitFor(`${badge}.includes('last observed')`);
    assert(await evaluate("document.querySelector('#batteries .card').classList.contains('stale')"));
    assert.equal(await evaluate("document.querySelector('.card-estimate').textContent"), '');
    assert.equal(await evaluate(estimate), '12.3 h', 'The later detail has its own receipt time');
    assert(await evaluate("document.querySelector('.detail-current').classList.contains('charging')"));
    await evaluate('clock = 4501');
    await waitFor(`${estimate} === '—'`);
    assert(await evaluate(neutral));
    assert.match(await evaluate(status), /Last check 4s ago.*Next in 28s/);
    assert.equal(await evaluate('document.activeElement.id'), 'discharge-session-info');

    pack.age_ms = 2000;
    await evaluate('poll()');
    assert.equal(await evaluate(badge), 'Charging');
    assert.equal(await evaluate(estimate), '12.3 h');
    assert.equal(await evaluate('document.activeElement.id'), 'discharge-session-info');
    // An older detail may complete after a newer state failure. Never restore an offline ETA.
    await evaluate(`
      globalThis.detailGate = Promise.withResolvers();
      interceptOnce('/api/batteries/' + detailId, () => detailGate.promise);
      globalThis.delayedDetail = loadDetail(detailId);
      failState(); poll();
    `);
    await evaluate("detailGate.resolve(fetch('/api/batteries/' + detailId)); delayedDetail");
    assert.equal(await evaluate(estimate), '—');
    assert(await evaluate(neutral));
    await evaluate('poll()');
    assert.equal(await evaluate(estimate), '12.3 h');
    await evaluate(`
      interceptOnce('/api/batteries/' + detailId, () => Promise.reject(new TypeError('detail failed')));
      poll();
    `);
    assert.match(await evaluate(status), /Could not load details/);
    assert.equal(await evaluate(estimate), '—');
    assert(await evaluate(neutral));
    assert.match(await evaluate("document.querySelector('.card-estimate').textContent"), /12.3 h/);
    await evaluate('poll()');
    assert.equal(await evaluate(estimate), '12.3 h');
    assert.equal(await evaluate(neutral), false);

    // The detail endpoint can already see a new check while the card still has the previous state.
    pack.pending = true;
    await evaluate('loadDetail(detailId)');
    assert.match(await evaluate(status), /Refresh queued/);
    assert(await evaluate("document.getElementById('detail-remove').disabled"));
    assert.equal(await evaluate(estimate), '12.3 h');

    // Simulate another client restarting the monitor while this tab has details open.
    fixture.uptime_ms = 1000;
    Object.assign(pack, {
      has_sample: false,
      pending: false,
      stale: true,
      activity: 'Unknown',
      soc_pct: null,
      voltage_v: null,
      current_a: null,
      last_check_result: 'never',
      last_attempt_age_ms: null,
      age_ms: null,
      next_check_in_ms: 4000,
    });
    await evaluate('poll()');
    assert.match(await evaluate(status), /Not read yet.*Not checked yet/);
    assert.equal(await evaluate(estimate), '—');
    assert(await evaluate(neutral));
    assert.equal(await evaluate("document.querySelector('.detail-power').textContent"), 'Unknown');
    assert.equal(await evaluate("document.querySelector('#batteries .soc').textContent"), '—');
    assert(
      await evaluate(
        "document.getElementById('soc-chart').getAttribute('aria-label').includes('0 ten-minute slots')"
      )
    );
    assert.equal(await evaluate('document.activeElement.id'), 'discharge-session-info');
    assert(await evaluate("!document.getElementById('detail-refresh').disabled"));
  }
  // Replay the native HTTP handlers' responses on the manually polled page with details open.
  async function checkNativeReadings(file) {
    const readings = fs.readFileSync(file, 'utf8').trim().split('\n').map(JSON.parse);
    assert.equal(readings.length, 4);
    const status = "document.getElementById('detail-status').textContent";
    const soc = "document.querySelector('#batteries .soc').textContent";
    const stale = "document.querySelector('#batteries .card').classList.contains('stale')";
    nativeReading = readings[0];
    await evaluate('poll()');
    assert.equal(await evaluate("document.getElementById('detail-title').textContent"), 'Workshop');
    assert.equal(await evaluate("document.querySelector('.detail-power').textContent"), '-60.5 W');
    assert.equal(await evaluate(soc), '73%');
    nativeReading = readings[1];
    await evaluate('poll()');
    assert.match(await evaluate(status), /OK.*Checking.*Refresh queued/);
    assert.equal(await evaluate(stale), false);
    nativeReading = readings[2];
    await evaluate('poll()');
    assert.match(await evaluate(status), /Last read failed: connect failed/);
    assert.equal(await evaluate(stale), true);
    assert.equal(await evaluate(soc), '73%');
    assert.equal(await evaluate("document.querySelector('.detail-power').className"), 'detail-power');
    nativeReading = readings[3];
    await evaluate('poll()');
    assert.match(await evaluate(status), /OK.*Next in/);
    assert.equal(await evaluate(stale), false);
    assert.equal(await evaluate(soc), '72%');
    assert(await evaluate("document.querySelector('.detail-power').classList.contains('discharging')"));
  }
  async function checkCurrentColor(direction) {
    for (const scheme of ['light', 'dark']) {
      await cdp('Emulation.setEmulatedMedia', {
        features: [{ name: 'prefers-color-scheme', value: scheme }],
      });
      const rgb = await evaluate(
        "getComputedStyle(document.querySelector('.detail-current')).color.match(/\\d+/g).map(Number)"
      );
      assert(
        await evaluate(
          "getComputedStyle(document.querySelector('#analytics-values .detail-power')).color === getComputedStyle(document.querySelector('.detail-current')).color"
        ),
        `${direction} power color in ${scheme} mode`
      );
      assert(
        direction === 'charging' ? rgb[1] > rgb[0] && rgb[1] > rgb[2] : rgb[0] > rgb[1] && rgb[0] > rgb[2],
        `${direction} current color in ${scheme} mode`
      );
    }
    await cdp('Emulation.setEmulatedMedia', { features: [] });
  }

  console.log(JSON.stringify(await cdp('Browser.getVersion')));
  await cdp('Page.enable');
  await cdp('Runtime.enable');
  await cdp('Emulation.setDeviceMetricsOverride', {
    width: 320,
    height: 760,
    deviceScaleFactor: 1,
    mobile: true,
  });
  fixture.uptime_ms = 267420000;
  await reload(0);
  await evaluate("document.getElementById('monitoring').open = true; load()");
  assert.equal(diagnosticsRequests, 0);
  await evaluate("document.querySelector('#diagnostics summary').click()");
  const diagnosticText = "document.getElementById('diagnostics-values').textContent";
  await waitFor(`${diagnosticText}.includes('Ready')`);
  assert.deepEqual(
    await evaluate(
      "Array.from(document.querySelectorAll('#diagnostics-values dd'), el => el.textContent.replace(/[^a-zA-Z0-9 ]/g, ''))"
    ),
    [
      'fixture',
      '3d 2h 17m 0s',
      'power on',
      '60000 B',
      '2004 B',
      '32768 B',
      'Ready',
      'disconnect timeout',
      '0',
    ]
  );
  assert(await evaluate('document.documentElement.scrollWidth <= innerWidth'));
  await evaluate("document.getElementById('diagnostics').scrollIntoView()");
  const diagnosticsImage = await cdp('Page.captureScreenshot', { format: 'png' });
  fs.writeFileSync(path.join(output, 'diagnostics-320.png'), Buffer.from(diagnosticsImage.data, 'base64'));
  await evaluate('load()');
  assert.equal(diagnosticsRequests, 1, 'Normal polls never request another snapshot');
  fixture.ble_faulted = true;
  await evaluate("document.getElementById('update-diagnostics').click()");
  await waitFor(`${diagnosticText}.includes('Cleanup pending')`);
  assert.equal(diagnosticsRequests, 2);
  await evaluate(`const realFetch = window.fetch;
    window.fetch = (url, options) => url === '/api/diagnostics' ? Promise.reject(new Error()) : realFetch(url, options);
    document.getElementById('update-diagnostics').click()`);
  await waitFor("document.getElementById('diagnostics-status').textContent.includes('Try again')");
  assert.equal(await evaluate(diagnosticText), '');
  assert(await evaluate("document.getElementById('monitor-status').classList.contains('online')"));
  await evaluate('window.fetch = realFetch');
  setFleet(0);
  await evaluate('load()');
  assert(await evaluate("!document.getElementById('diagnostics').open"), 'Restart drops the snapshot');
  await cdp('Emulation.setDeviceMetricsOverride', {
    width: 1280,
    height: 900,
    deviceScaleFactor: 1,
    mobile: false,
  });
  await reload(0);
  assert(await evaluate("document.querySelector('link[rel=icon]').getAttribute('href') === '/favicon.ico'"));
  assert(
    await evaluate(
      "(async () => { const icon = new Image(); icon.src = '/favicon.ico'; await icon.decode(); return [16, 32, 48].includes(icon.naturalWidth) && icon.naturalWidth === icon.naturalHeight; })()"
    ),
    'Browser decodes the packaged B1 favicon'
  );
  assert(await evaluate("document.getElementById('batteries').textContent.includes('No batteries saved')"));
  assert(await evaluate("document.querySelector('#monitoring summary').textContent.startsWith('Settings')"));
  await evaluate(
    "document.getElementById('monitoring').open = true; globalThis.confirm = text => { globalThis.promptText = text; return false; }; document.getElementById('restart').click()"
  );
  assert.match(
    await evaluate('globalThis.promptText'),
    /clears readings and history.*Saved batteries and settings are kept/
  );
  assert.equal(requests.length, 0, 'Cancelling a restart has no side effects');
  fixture.ble_busy = true;
  await evaluate("globalThis.confirm = () => true; document.getElementById('restart').click()");
  await waitFor(
    "document.getElementById('restart-message').textContent.includes('Bluetooth is busy') && !document.getElementById('restart').disabled"
  );
  fixture.ble_busy = false;
  fixture.ble_faulted = true;
  await evaluate('load()');
  assert(
    await evaluate(
      "!document.getElementById('restart').disabled && document.getElementById('message').textContent.includes('cleanup')"
    )
  );
  await evaluate("document.getElementById('restart').click(); document.getElementById('restart').click()");
  await waitFor(
    "document.getElementById('restart-message').textContent.includes('Restart accepted') && document.getElementById('restart').disabled"
  );
  await waitFor(
    "document.getElementById('restart-message').textContent.includes('Monitor online') && !document.getElementById('restart').disabled"
  );
  assert.equal(
    requests.filter((request) => request.path === '/api/restart').length,
    2,
    'Only the busy attempt and confirmed restart sent requests'
  );

  setFleet(5);
  await reload(5);
  assert.equal(
    await evaluate("document.querySelectorAll('#batteries img').length"),
    0,
    'Remote names must be text, never HTML'
  );
  assert.equal(await evaluate('globalThis.pwned || 0'), 0);
  const text = await evaluate("document.getElementById('batteries').textContent");
  for (const label of ['Charging', 'Discharging', 'Idle', 'Unknown', 'Read failed', 'last observed'])
    assert(text.includes(label), label);
  assert.equal(
    await evaluate(
      "new Set([...document.querySelectorAll('#batteries .badge')].slice(0, 3).map(badge => getComputedStyle(badge).backgroundColor)).size"
    ),
    3,
    'Charging, Discharging, and Idle have distinct badge colors'
  );
  assert(
    !requests.some((request) => request.path === '/api/refresh'),
    'Opening a page does not trigger BLE reads'
  );
  assert.equal(detailRequests.length, 0, 'Card estimates do not fetch battery details/history');
  assert.equal(
    await evaluate("document.querySelectorAll('#batteries .stats')[0].textContent"),
    '1.500 A · 12.3 h to full'
  );
  assert.equal(
    await evaluate("document.querySelectorAll('#batteries .stats')[1].textContent"),
    '-2.400 A · 12.3 h to empty'
  );
  assert(
    await evaluate(
      "[...document.querySelectorAll('#batteries .stats')].every(s => !s.textContent.includes(' V'))"
    ),
    'Voltage is absent from cards'
  );
  fixture.monitoring.interval_error = 'invalid_saved_monitor_settings_not_erased';
  fixture.batteries[0].capacity_error = 'invalid_saved_capacity_not_erased';
  fixture.batteries[0].analytics = {
    ...analyticsFor(fixture.batteries[0]),
    nominal_capacity_ah: null,
    capacity_source: 'unavailable',
    estimate_hours: null,
  };
  await evaluate('load()');
  assert(
    await evaluate("document.getElementById('monitoring-summary').textContent.includes('Save to repair')")
  );
  assert(
    await evaluate("!document.getElementById('save-interval').disabled"),
    'Can save the fallback interval unchanged'
  );
  await evaluate(
    "document.getElementById('monitoring').open=true; document.getElementById('monitoring-form').requestSubmit()"
  );
  await waitFor(
    "!document.getElementById('monitoring-summary').textContent.includes('Save to repair') && document.getElementById('save-interval').disabled"
  );
  assert.equal(requests.at(-1).body.interval_minutes, 5);
  assert(
    await evaluate(
      "document.querySelector('#batteries .card').textContent.includes('Saved capacity unavailable')"
    )
  );
  assert.equal(await evaluate("document.querySelector('#batteries .stats').textContent"), '1.500 A');
  await evaluate("document.querySelector('#batteries .name').click()");
  await waitFor("document.getElementById('estimate-note').textContent.includes('over USB')");
  delete fixture.batteries[0].capacity_error;
  delete fixture.batteries[0].analytics;
  await evaluate('load()');
  assert(await evaluate("document.getElementById('estimate-note').textContent.includes('100 Ah')"));
  await evaluate("document.getElementById('detail-close').click()");
  await evaluate(
    "document.getElementById('monitoring').open=true; document.getElementById('interval').value='1'; document.getElementById('interval').dispatchEvent(new Event('change')); document.getElementById('monitoring-form').requestSubmit()"
  );
  await waitFor(
    "document.getElementById('monitoring-summary').textContent.includes('Every 1 min') && document.getElementById('save-interval').disabled"
  );
  await evaluate(
    "document.getElementById('interval').value='0'; document.getElementById('interval').dispatchEvent(new Event('change')); document.getElementById('monitoring-form').requestSubmit()"
  );
  await waitFor(
    "document.getElementById('monitoring-summary').textContent.includes('Off') && document.getElementById('save-interval').disabled"
  );
  const freshnessBefore = requests.filter(
    (request) => request.path === '/api/refresh' && request.body.only_stale
  ).length;
  await reload(5);
  for (
    let i = 0;
    i < 30 &&
    requests.filter((request) => request.path === '/api/refresh' && request.body.only_stale).length ===
      freshnessBefore;
    ++i
  )
    await delay(100);
  assert.equal(
    requests.filter((request) => request.path === '/api/refresh' && request.body.only_stale).length,
    freshnessBefore + 1,
    'Off preserves the one-time page-load freshness request'
  );
  await evaluate(
    "document.getElementById('interval').value='5'; document.getElementById('interval').dispatchEvent(new Event('change')); document.getElementById('monitoring-form').requestSubmit()"
  );
  await waitFor(
    "document.getElementById('monitoring-summary').textContent.includes('Every 5 min') && document.getElementById('save-interval').disabled"
  );
  await evaluate("document.getElementById('monitoring').open=false");

  const hitCard = await evaluate(`(() => {
    const soc = document.querySelector('#batteries .soc').getBoundingClientRect();
    const hit = document.elementFromPoint(soc.x + soc.width / 2, soc.y + soc.height / 2);
    hit.click();
    return hit.matches('#batteries button.name');
  })()`);
  assert(hitCard, 'Tapping the SOC opens details through the card button');
  await waitFor("document.getElementById('attributes').textContent.includes('Cell voltages')");
  assert(await evaluate("document.getElementById('attributes').textContent.includes('Health (raw)')"));
  assert.equal(
    await evaluate("document.querySelector('#analytics-values .detail-power').textContent"),
    '+19.7 W'
  );
  assert(await evaluate("!document.getElementById('attributes').textContent.includes('Power')"));
  assert(await evaluate("document.querySelector('.detail-current').classList.contains('charging')"));
  await checkCurrentColor('charging');
  await evaluate("document.getElementById('discharge-session-info').focus()");
  assert(
    await evaluate("getComputedStyle(document.getElementById('discharge-session-help')).display === 'block'")
  );
  assert(
    await evaluate(
      "document.getElementById('discharge-session-help').textContent.includes('including idle time')"
    )
  );
  await evaluate('loadDetail(detailId)');
  assert(
    await evaluate("document.activeElement.id === 'discharge-session-info'"),
    'Help remains focused through detail polling'
  );
  await evaluate("document.getElementById('detail-close').focus()");
  assert(
    await evaluate("document.getElementById('analytics-values').textContent.includes('23% · 2d 4h ago')")
  );
  assert(
    await evaluate("document.getElementById('analytics-values').textContent.includes('Time to full12.3 h')")
  );
  assert(
    await evaluate(
      "document.getElementById('soc-chart').getAttribute('aria-label').includes('43 ten-minute slots')"
    )
  );
  assert(await evaluate("document.querySelector('#batteries canvas') === null"), 'Chart stays out of cards');
  fixture.batteries[0].analytics = { ...analyticsFor(fixture.batteries[0]), minimum_unix_ms: 1700000000000 };
  await evaluate('loadDetail(detailId)');
  assert(
    await evaluate("!document.getElementById('analytics-values').textContent.includes('2d 4h ago')"),
    'Synchronized minimum uses calendar time'
  );

  await evaluate("document.getElementById('detail-refresh').click()");
  await waitFor("!document.getElementById('detail-refresh').disabled");
  assert(requests.some((request) => request.path === `/api/batteries/${battery(0).id}/refresh`));
  await evaluate(
    "document.getElementById('detail-rename').click(); document.getElementById('name').value='Renamed fixture'; document.getElementById('suffix').value='XYZ'; document.getElementById('edit-form').requestSubmit()"
  );
  await waitFor(
    "document.querySelector('#batteries .name').textContent === 'Renamed fixture (XYZ)' && document.getElementById('detail-title').textContent === 'Renamed fixture'"
  );
  await evaluate("document.getElementById('detail-close').click()");
  await waitFor(
    "!document.getElementById('detail').open && document.activeElement === document.querySelector('#batteries .name')"
  );
  await cdp('Emulation.setDeviceMetricsOverride', {
    width: 390,
    height: 650,
    deviceScaleFactor: 1,
    mobile: true,
  });
  const batteryPosition =
    "Math.round(document.getElementById('batteries').getBoundingClientRect().top + scrollY)";
  const beforeScan = await evaluate(batteryPosition);
  await evaluate("document.getElementById('discover').click()");
  await waitFor(
    "document.getElementById('scan-status').textContent.includes('Scan queued') && document.getElementById('activity-status').textContent === '1 pending'"
  );
  assert.equal(await evaluate(batteryPosition), beforeScan, 'Scan progress keeps the cards in place');
  assert.equal(fixture.scan_generation, 0, 'A pending first scan has no successful generation');
  assert.deepEqual(fixture.discovered, []);
  assert.equal(await evaluate("document.querySelectorAll('#candidates button').length"), 0);
  completeScan();
  await waitFor("document.querySelector('#candidates button')?.disabled === false");
  assert.equal(await evaluate(batteryPosition), beforeScan, 'Scan completion keeps the cards in place');
  const successfulGeneration = fixture.scan_generation;
  const successfulCandidates = structuredClone(fixture.discovered);
  await evaluate("document.getElementById('scan').click()");
  await waitFor(
    "document.getElementById('scan-status').textContent.includes('Scan queued') && document.querySelector('#candidates button')?.disabled === true"
  );
  const failedGeneration = fixture.operations.at(-1).id;
  assert.notEqual(failedGeneration, successfulGeneration);
  assert.equal(fixture.scan_generation, successfulGeneration);
  assert.deepEqual(fixture.discovered, successfulCandidates);
  assert.equal(await evaluate("document.querySelector('#candidates h3').textContent"), 'New fixture');
  const beforeDisabledAdd = requests.length;
  await evaluate("document.querySelector('#candidates button').click()");
  assert.equal(await evaluate("document.getElementById('editor').open"), false);
  assert.equal(requests.length, beforeDisabledAdd, 'Disabled Add cannot submit a registration');
  completeScan('scan_timeout_or_reset');
  await evaluate('load()');
  await waitFor("document.querySelector('#candidates button')?.disabled === false");
  assert.equal(
    fixture.scan_generation,
    successfulGeneration,
    'A failed rescan retains the successful generation'
  );
  assert.deepEqual(
    fixture.discovered,
    successfulCandidates,
    'A failed rescan retains the successful candidates'
  );
  assert(await evaluate("document.getElementById('jobs').textContent.includes('scan timeout or reset')"));
  assert.equal(await evaluate(batteryPosition), beforeScan, 'A failed rescan keeps the cards in place');
  await evaluate(
    "document.querySelector('#candidates button').click(); document.getElementById('name').value='Added fixture'; document.getElementById('edit-form').requestSubmit()"
  );
  await waitFor("document.querySelectorAll('#batteries .card').length === 6");
  assert.equal(
    requests.findLast((request) => request.path === '/api/register').body.scan_generation,
    successfulGeneration
  );
  await evaluate(
    "globalThis.confirm=()=>true; document.querySelector('#batteries .name').click(); document.getElementById('detail-remove').click()"
  );
  await waitFor(
    "document.querySelectorAll('#batteries .card').length === 5 && !document.getElementById('detail').open"
  );

  setFleet(4);
  fixture.batteries.forEach((entry, index) =>
    Object.assign(
      entry,
      {
        has_sample: true,
        stale: false,
        age_ms: 2000,
        voltage_v: 13.1,
        app_suffix: String(index + 1).padStart(4, '0'),
      },
      representativeBatteries[index]
    )
  );
  for (const [width, height, mobile] of [
    [1280, 720, false],
    [390, 650, true],
    [320, 568, true],
  ]) {
    await cdp('Emulation.setDeviceMetricsOverride', { width, height, deviceScaleFactor: 1, mobile });
    await reload(4);
    const image = await cdp('Page.captureScreenshot', { format: 'png' });
    fs.writeFileSync(path.join(output, `compact-4-${width}.png`), Buffer.from(image.data, 'base64'));
    const footerBottom = await evaluate("document.getElementById('version').getBoundingClientRect().bottom");
    assert(
      footerBottom <= height,
      `Four batteries and footer fit within ${width} × ${height} (footer at ${footerBottom})`
    );
    assert(
      await evaluate("document.querySelector('header').getBoundingClientRect().height < 70"),
      `Header fits on one line at ${width} px`
    );
    assert(
      await evaluate('document.documentElement.scrollWidth <= innerWidth'),
      `No overflow at ${width} px`
    );
    await evaluate("document.querySelectorAll('#batteries .name')[2].click()");
    await waitFor("document.getElementById('analytics-values').textContent.includes('Discharge session')");
    assert(await evaluate("document.getElementById('analytics-values').textContent.includes('6.0 h')"));
    assert(
      await evaluate("document.querySelector('.session-label').getBoundingClientRect().height <= 24"),
      `Discharge label stays on one line at ${width}px`
    );
    assert(
      await evaluate(
        "document.getElementById('detail').scrollWidth <= document.getElementById('detail').clientWidth"
      ),
      `Detail/chart fits at ${width}px`
    );
    const detailImage = await cdp('Page.captureScreenshot', { format: 'png' });
    fs.writeFileSync(
      path.join(output, `analytics-detail-${width}.png`),
      Buffer.from(detailImage.data, 'base64')
    );
    await evaluate("document.getElementById('detail-close').click()");
  }

  setFleet(10);
  await reload(10);
  await cdp('Emulation.setDeviceMetricsOverride', {
    width: 1280,
    height: 900,
    deviceScaleFactor: 1,
    mobile: false,
  });
  const desktop = await cdp('Page.captureScreenshot', { format: 'png' });
  fs.writeFileSync(path.join(output, 'desktop-10.png'), Buffer.from(desktop.data, 'base64'));
  await cdp('Emulation.setDeviceMetricsOverride', {
    width: 390,
    height: 844,
    deviceScaleFactor: 1,
    mobile: true,
  });
  await reload(10);
  assert(
    await evaluate('document.documentElement.scrollWidth <= innerWidth'),
    'No mobile horizontal overflow'
  );

  const mobile = await cdp('Page.captureScreenshot', { format: 'png' });
  fs.writeFileSync(path.join(output, 'mobile-10.png'), Buffer.from(mobile.data, 'base64'));

  // Keep details open across state polls. The same battery retries, fails and recovers.
  const loadPack = fixture.batteries[1],
    loadCard = "document.querySelectorAll('#batteries .card')[1]";
  await evaluate(`${loadCard}.querySelector('.name').click()`);
  await waitFor("document.querySelector('.detail-power')?.textContent === '-31.4 W'");
  job('refresh', loadPack.name);
  const retry = fixture.operations.at(-1);
  fixture.uptime_ms += 299000;
  Object.assign(retry, { state: 'queued', retry_error: 'connect_failed', scheduled: true });
  Object.assign(loadPack, {
    pending: true,
    next_check_in_ms: null,
    age_ms: 301000,
    last_attempt_age_ms: 301000,
  });
  await evaluate('load()');
  await waitFor("document.getElementById('detail-status').textContent.includes('Refresh queued')");
  assert(await evaluate("document.getElementById('detail-status').textContent.includes('· OK')"));
  assert(await evaluate("document.getElementById('detail-refresh').disabled"));
  assert.equal(
    await evaluate(`${loadCard}.querySelector('.stats').textContent`),
    '-2.400 A · 12.3 h to empty'
  );
  assert(await evaluate(`!${loadCard}.querySelector('.error')`));

  Object.assign(retry, { state: 'error', attempts: 2, error: 'connect_failed' });
  fixture.uptime_ms += 9000;
  Object.assign(loadPack, {
    pending: false,
    stale: true,
    last_error: retry.error,
    last_check_result: 'error',
    age_ms: 310000,
    last_attempt_age_ms: 2000,
    next_check_in_ms: 298000,
  });
  await evaluate('load()');
  await waitFor(
    "document.getElementById('detail-status').textContent.includes('Last read failed: connect failed')"
  );
  assert.match(
    await evaluate("document.getElementById('detail-status').textContent"),
    /Last good reading 5m ago · Last check \d+s ago · Failed/
  );
  assert.equal(await evaluate("document.querySelector('.detail-power').textContent"), '-31.4 W');
  assert.equal(
    await evaluate("document.getElementById('analytics-values').lastElementChild.textContent"),
    '—'
  );
  assert(await evaluate("!document.getElementById('detail-refresh').disabled"));
  assert.equal(await evaluate(`${loadCard}.querySelector('.soc').textContent`), '79%');
  assert.equal(await evaluate(`${loadCard}.querySelector('.stats').textContent`), '-2.400 A');
  assert.match(
    await evaluate(`${loadCard}.querySelector('.error').textContent`),
    /connect failed.*last good reading/
  );
  assert.equal(
    await evaluate("document.querySelector('#batteries .stats').textContent"),
    '1.500 A · 12.3 h to full'
  );

  fixture.ble_faulted = true;
  fixture.ble_cleanup_error = 'disconnect_timeout';
  loadPack.last_error = 'error ble_cleanup_fault_reboot_required';
  retry.error = 'disconnect_cleanup_failed_reboot_required';
  await evaluate('load()');
  assert(await evaluate("document.getElementById('message').textContent.includes('Try Refresh all')"));
  assert(await evaluate("!document.getElementById('refresh').disabled"));
  assert(
    await evaluate(
      "document.getElementById('detail-status').textContent.includes('Bluetooth cleanup still pending')"
    )
  );
  assert(
    await evaluate(
      "document.getElementById('jobs').textContent.includes('Bluetooth disconnect could not be confirmed')"
    )
  );
  fixture.ble_faulted = false; // The historical cleanup reason survives recovery.
  job('refresh', loadPack.name);
  fixture.uptime_ms += 300000;
  Object.assign(loadPack, battery(1), { current_a: -3, soc_pct: 78 });
  await evaluate('load()');
  assert.equal(await evaluate("document.getElementById('message').textContent"), '');
  await waitFor("document.querySelector('.detail-power')?.textContent === '-39.3 W'");
  assert(await evaluate("!document.getElementById('detail-status').textContent.includes('failed')"));
  assert(
    await evaluate("document.getElementById('analytics-values').textContent.includes('Time to empty12.3 h')")
  );
  assert(await evaluate(`!${loadCard}.matches('.stale') && !${loadCard}.querySelector('.error')`));
  assert.equal(await evaluate(`${loadCard}.querySelector('.soc').textContent`), '78%');
  assert.equal(
    await evaluate(`${loadCard}.querySelector('.stats').textContent`),
    '-3.000 A · 12.3 h to empty'
  );

  setFleet(5);
  await reload(5);
  await evaluate("document.querySelectorAll('#batteries .name')[2].click()");
  await waitFor("document.querySelector('.detail-power')?.textContent === '0.0 W'");
  assert(
    await evaluate("document.querySelector('.detail-current').className === 'detail-current'"),
    'Idle current is neutral'
  );
  fixture.batteries[2].current_a = -0.001;
  await evaluate('loadDetail(detailId)');
  assert.equal(
    await evaluate("document.querySelector('.detail-power').textContent"),
    '0.0 W',
    'Power does not display negative zero'
  );
  assert(
    await evaluate("document.querySelector('.detail-power').className === 'detail-power'"),
    'Rounded zero power is neutral'
  );
  await evaluate("document.getElementById('detail-close').click()");
  await evaluate("document.querySelectorAll('#batteries .name')[3].click()");
  await waitFor("document.getElementById('analytics-values').textContent.includes('Lowest SOC')");
  assert(
    await evaluate(
      "document.getElementById('analytics-values').textContent.includes('Lowest SOC since restart—')"
    )
  );
  assert(
    await evaluate(
      "document.getElementById('soc-chart').getAttribute('aria-label').includes('0 ten-minute slots')"
    )
  );
  assert.equal(await evaluate("document.querySelector('.detail-power').textContent"), 'Unknown');
  assert(
    await evaluate("document.querySelector('.detail-power').className === 'detail-power'"),
    'Unknown power is neutral'
  );
  fixture.batteries[4].current_a = 2;
  fixture.batteries[4].activity = 'Charging';
  await evaluate(
    "document.getElementById('detail-close').click(); document.querySelectorAll('#batteries .name')[4].click()"
  );
  await waitFor("document.getElementById('detail-status').textContent.includes('Last read failed')");
  assert(
    await evaluate("document.getElementById('analytics-values').lastElementChild.textContent === '—'"),
    'Failed sample has no ETA'
  );
  assert(
    await evaluate("document.querySelector('.detail-current').className === 'detail-current'"),
    'Stale current is neutral'
  );
  assert(
    await evaluate("document.querySelector('.detail-power').className === 'detail-power'"),
    'Stale power is neutral'
  );
  await evaluate(
    "document.getElementById('detail-close').click(); document.querySelectorAll('#batteries .name')[1].click()"
  );
  await waitFor("document.getElementById('analytics-values').textContent.includes('Time to empty12.3 h')");
  assert.equal(await evaluate("document.querySelector('.detail-power').textContent"), '-31.4 W');
  assert(await evaluate("document.querySelector('.detail-current').classList.contains('discharging')"));
  await checkCurrentColor('discharging');
  await evaluate("setConnection(false, 'Fixture offline'); renderMonitoring()");
  assert(await evaluate("document.getElementById('restart').disabled"), 'Restart disabled while offline');
  assert(
    await evaluate("document.getElementById('analytics-values').lastElementChild.textContent === '—'"),
    'Offline details hide old ETA'
  );
  assert(
    await evaluate("document.querySelector('#monitor-status summary').textContent.trim() === ''"),
    'Offline header has only the circle'
  );
  assert(
    await evaluate("document.querySelector('#monitor-status summary').title === 'Fixture offline'"),
    'Offline tooltip is preserved'
  );
  assert(
    await evaluate(
      "[...document.querySelectorAll('.card-estimate')].every(e => getComputedStyle(e).display === 'none')"
    ),
    'Offline cards hide cached ETAs'
  );
  assert(
    await evaluate(
      "getComputedStyle(document.querySelector('.detail-current')).color === getComputedStyle(document.getElementById('attributes')).color"
    ),
    'Offline current is neutral'
  );
  assert(
    await evaluate(
      "getComputedStyle(document.querySelector('.detail-power')).color === getComputedStyle(document.getElementById('attributes')).color"
    ),
    'Offline power is neutral'
  );
  await checkRequestOrdering();
  await checkReadingPresentation();
  if (process.argv[2]) await checkNativeReadings(process.argv[2]);
  assert.equal(browserErrors.length, 0, 'No browser runtime exceptions');
  const result = {
    passed: true,
    native_readings: Boolean(nativeReading),
    browser: 'Microsoft Edge headless',
    fixture_fleets: [0, 1, 4, 5, 10],
    checks: [
      'cached/unknown/stale/error/activity display',
      'independent card and detail clocks, stale boundary, delayed offline details and detail recovery',
      'obsolete successes and failures, current poll failure and recovery, genuine scan rejection',
      'scan, settings, rename and removal acknowledgements survive failed reloads without repeated POSTs',
      'retry, retained sample on failure and recovery across card and open details',
      'distinct activity colors',
      'untrusted names escaped',
      'card tap and detail close',
      'restart confirmation, cancellation, BLE busy, duplicate suppression and recovery',
      'scan/add without layout shift',
      'scan success publishes candidates, pending rescan disables Add, failed rescan retains registration generation',
      'per-battery refresh/rename/remove',
      'saved interval/Off controls, cached scheduled load and Off freshness request',
      'analytics chart/gaps, calendar/relative minima, session and charge/empty estimates',
      'current/ETA cards without detail requests or voltage, circle-only offline state, focusable session help',
      'signed power/zero/unknown and charging/discharging current colors in light/dark, neutral idle/stale/offline',
      'mobile overflow',
      'four batteries fit on phone and laptop',
    ],
    requests: requests.map((request) => request.path),
    screenshots: [
      'diagnostics-320.png',
      'compact-4-1280.png',
      'compact-4-390.png',
      'compact-4-320.png',
      'analytics-detail-1280.png',
      'analytics-detail-390.png',
      'analytics-detail-320.png',
      'desktop-10.png',
      'mobile-10.png',
    ],
  };
  fs.writeFileSync(path.join(output, 'result.json'), JSON.stringify(result, null, 2) + '\n');
  console.log(JSON.stringify(result, null, 2));
  await cdp('Browser.close').catch(() => {});
} finally {
  socket?.close();
  browser?.kill();
  server.closeAllConnections();
  server.close();
}
