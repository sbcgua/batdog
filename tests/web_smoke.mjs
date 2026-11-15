// Optional Windows browser verification: Node 24+ and installed Microsoft Edge.
// Uses only built-in modules, a loopback fixture server, and a disposable profile.
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import http from 'node:http';
import {spawn} from 'node:child_process';
import {fileURLToPath} from 'node:url';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const output = path.join(root, 'build', 'web-tests');
fs.mkdirSync(output, {recursive: true});
const profile = fs.mkdtempSync(path.join(output, 'edge-'));
const edge = process.env.BATDOG_EDGE_PATH || 'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe';
const delay = ms => new Promise(resolve => setTimeout(resolve, ms));
let fixture, sequence = 1;
const requests = [], browserErrors = [];

function battery(index) {
  const address = `02:00:00:00:00:${(index + 1).toString(16).padStart(2, '0')}`;
  const current = index === 0 ? 1.5 : index === 1 ? -2.4 : 0;
  return {id: address.replaceAll(':', '').toLowerCase() + '-0', address, address_type: 0,
    name: index === 0 ? '<img src=x onerror="globalThis.pwned=1">' : `Battery ${index + 1}`,
    advertised_name: `Fixture ${index + 1}`, app_suffix: index === 0 ? 'ABC' : '',
    has_sample: index !== 3, pending: false, stale: index >= 3, age_ms: index === 3 ? null : index === 4 ? 120000 : 2000,
    last_error: index === 4 ? 'response_timeout_or_disconnect' : '',
    soc_pct: index === 3 ? null : 80 - index, voltage_v: index === 3 ? null : 13.1,
    current_a: index === 3 ? null : current,
    activity: index === 3 ? 'Unknown' : current > 0 ? 'Charging' : current < 0 ? 'Discharging' : 'Idle'};
}

function setFleet(count) {
  fixture = {firmware: 'fixture', available: true, error: '', ble_busy: false, ble_faulted: false,
    capacity: 10, freshness_ms: 30000, uptime_ms: 100000, batteries: Array.from({length: count}, (_, i) => battery(i)),
    operations: [], scan_pending: false, scan_generation: 0, discovered: []};
}

function job(kind, name = '') {
  const id = sequence++;
  fixture.operations.push({id, kind, name, state: 'done', attempts: 1, duration_ms: 1500, error: '', retry_error: ''});
  return id;
}

setFleet(0);
const csp = "default-src 'self'; script-src 'self'; style-src 'self'; connect-src 'self'; object-src 'none'; base-uri 'none'; frame-ancestors 'none'";
const server = http.createServer(async (req, res) => {
  const url = new URL(req.url, 'http://127.0.0.1');
  const send = (value, status = 200) => {
    res.writeHead(status, {'Content-Type': 'application/json', 'Cache-Control': 'no-store'});
    res.end(JSON.stringify(value));
  };
  if (req.method === 'GET' && url.pathname === '/api/state') return send(fixture);
  if (req.method === 'GET' && url.pathname.startsWith('/api/batteries/')) {
    const entry = fixture.batteries.find(item => item.id === url.pathname.split('/').at(-1));
    return entry ? send({...entry, cells_v: [3.275, 3.275, 3.275, 3.275], temperature_slots_raw_c: [20, 21, 0, 0, 0],
      remaining_ah: 80, reported_capacity_ah: 100, cycles: 42, soh_raw: 101, protection_raw: '0x0000000000000000', balancing_raw: 0, heater_raw: 0}) : send({error: 'not_found'}, 404);
  }
  if (req.method === 'POST') {
    if (req.headers['x-batdog-request'] !== '1') return send({error: 'missing_header'}, 403);
    let raw = ''; for await (const part of req) raw += part;
    const body = JSON.parse(raw || '{}'); requests.push({path: url.pathname, body});
    if (url.pathname === '/api/refresh') return send({operations: [job('refresh')]});
    if (url.pathname === '/api/scan') {
      fixture.scan_generation = job('scan'); fixture.discovered = [{address: '02:00:00:00:01:01', address_type: 0, name: 'New fixture', rssi: -65, connectable: true, registered: false}];
      return send({operation: fixture.scan_generation});
    }
    if (url.pathname === '/api/register') {
      assert.equal(body.scan_generation, fixture.scan_generation);
      const added = {...battery(20), ...body, id: body.address.replaceAll(':', '').toLowerCase() + '-0', has_sample: true, stale: false, last_error: ''};
      fixture.batteries.push(added); fixture.discovered[0].registered = true;
      return send({operation: job('register', added.name)});
    }
    const [, , , id, operation] = url.pathname.split('/');
    const entry = fixture.batteries.find(item => item.id === id);
    if (!entry) return send({error: 'not_found'}, 404);
    if (operation === 'rename') Object.assign(entry, {name: body.name, app_suffix: body.app_suffix});
    else if (operation === 'remove') fixture.batteries = fixture.batteries.filter(item => item.id !== id);
    else if (operation === 'refresh') return send({operation: job('refresh', entry.name)});
    else return send({error: 'not_found'}, 404);
    return send({saved: true});
  }
  const assets = {'/': ['index.html', 'text/html'], '/app.js': ['app.js', 'text/javascript'], '/style.css': ['style.css', 'text/css']};
  const asset = assets[url.pathname];
  if (!asset) {res.writeHead(404); res.end(); return;}
  res.writeHead(200, {'Content-Type': asset[1] + '; charset=utf-8', 'Content-Security-Policy': csp, 'Cache-Control': 'no-store'});
  res.end(fs.readFileSync(path.join(root, 'main', 'web', asset[0])));
});

await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
const base = `http://127.0.0.1:${server.address().port}`;
let browser, socket;

try {
  const browserLog = fs.openSync(path.join(profile, 'browser.log'), 'w');
  browser = spawn(edge, ['--headless=new', '--disable-gpu', '--in-process-gpu', '--no-first-run', '--disable-background-networking',
    '--disable-component-update', '--disable-extensions', '--disable-sync', '--remote-debugging-port=0',
    '--user-data-dir=' + profile, 'about:blank'], {windowsHide: true, stdio: ['ignore', browserLog, browserLog]});
  fs.closeSync(browserLog);
  let launchError;
  browser.on('error', error => {launchError = error;});

  const activePort = path.join(profile, 'DevToolsActivePort');
  for (let i = 0; i < 150 && !fs.existsSync(activePort); i++) {if (launchError) throw launchError; await delay(100);}
  assert(fs.existsSync(activePort), 'Edge did not open its disposable debugging endpoint');
  const port = fs.readFileSync(activePort, 'utf8').split('\n')[0];
  const tabs = await (await fetch(`http://127.0.0.1:${port}/json/list`)).json();
  socket = new WebSocket(tabs.find(tab => tab.type === 'page').webSocketDebuggerUrl);
  await new Promise((resolve, reject) => {socket.addEventListener('open', resolve, {once: true}); socket.addEventListener('error', reject, {once: true});});
  const pending = new Map(); let nextId = 1;

  socket.addEventListener('message', event => {
    const value = JSON.parse(event.data);
    if (value.method === 'Runtime.exceptionThrown') browserErrors.push(value.params.exceptionDetails.exception?.description || value.params.exceptionDetails.text);
    if (!value.id) return;
    const request = pending.get(value.id); if (!request) return;
    pending.delete(value.id); clearTimeout(request.timer);
    value.error ? request.reject(new Error(value.error.message)) : request.resolve(value.result);
  });

  function cdp(method, params = {}) {
    return new Promise((resolve, reject) => {
      const id = nextId++;
      const timer = setTimeout(() => {pending.delete(id); reject(new Error('CDP timeout: ' + method));}, 15000);
      pending.set(id, {resolve, reject, timer}); socket.send(JSON.stringify({id, method, params}));
    });
  }

  async function evaluate(expression) {
    const result = await cdp('Runtime.evaluate', {expression, returnByValue: true, awaitPromise: true});
    if (result.exceptionDetails) throw new Error(result.exceptionDetails.text);
    return result.result.value;
  }

  async function waitFor(expression) {
    for (let i = 0; i < 60; i++) {if (await evaluate(expression)) return; await delay(150);}
    throw new Error('Browser condition timed out: ' + expression);
  }

  async function reload(count) {
    // A second navigation can have the same card count as the old document.
    // Wait for the new document rather than accepting its predecessor's DOM.
    await evaluate('globalThis.__batdog_previous_document = true');
    await cdp('Page.navigate', {url: base});
    await waitFor(`!globalThis.__batdog_previous_document && document.readyState === 'complete' && document.querySelectorAll('#batteries .card').length === ${count} && document.getElementById('connection')?.textContent === 'Connected to monitor'`);
  }

  console.log(JSON.stringify(await cdp('Browser.getVersion')));
  await cdp('Page.enable'); await cdp('Runtime.enable');
  await cdp('Emulation.setDeviceMetricsOverride', {width: 1280, height: 900, deviceScaleFactor: 1, mobile: false});
  await reload(0);
  assert(await evaluate("document.getElementById('batteries').textContent.includes('No batteries saved')"));

  setFleet(5); await reload(5);
  assert.equal(await evaluate("document.querySelectorAll('#batteries img').length"), 0, 'Remote names must be text, never HTML');
  assert.equal(await evaluate('globalThis.pwned || 0'), 0);
  const text = await evaluate("document.getElementById('batteries').textContent");
  for (const label of ['Charging', 'Discharging', 'Idle', 'Unknown', 'Read failed', 'last observed']) assert(text.includes(label), label);
  for (let i = 0; i < 30 && !requests.some(request => request.path === '/api/refresh' && request.body.only_stale === true); i++) await delay(100);
  assert(requests.some(request => request.path === '/api/refresh' && request.body.only_stale === true));

  await evaluate("document.querySelector('#batteries .name').click()");
  await waitFor("document.getElementById('attributes').textContent.includes('Cell voltages')");
  assert(await evaluate("document.getElementById('attributes').textContent.includes('Health (raw)')"));

  await evaluate("document.getElementById('detail-close').click(); document.querySelector('#batteries .actions button:nth-child(2)').click(); document.getElementById('name').value='Renamed fixture'; document.getElementById('suffix').value='XYZ'; document.getElementById('edit-form').requestSubmit()");
  await waitFor("document.querySelector('#batteries .name').textContent === 'Renamed fixture'");
  await evaluate("document.getElementById('discover').click()");
  await waitFor("document.querySelector('#candidates button')?.disabled === false");
  await evaluate("document.querySelector('#candidates button').click(); document.getElementById('name').value='Added fixture'; document.getElementById('edit-form').requestSubmit()");
  await waitFor("document.querySelectorAll('#batteries .card').length === 6");
  await evaluate("globalThis.confirm=()=>true; document.querySelector('#batteries .actions button:nth-child(3)').click()");
  await waitFor("document.querySelectorAll('#batteries .card').length === 5");

  setFleet(10); await reload(10);
  const desktop = await cdp('Page.captureScreenshot', {format: 'png'});
  fs.writeFileSync(path.join(output, 'desktop-10.png'), Buffer.from(desktop.data, 'base64'));
  await cdp('Emulation.setDeviceMetricsOverride', {width: 390, height: 844, deviceScaleFactor: 1, mobile: true});
  await reload(10);
  assert(await evaluate('document.documentElement.scrollWidth <= innerWidth'), 'No mobile horizontal overflow');

  const mobile = await cdp('Page.captureScreenshot', {format: 'png'});
  fs.writeFileSync(path.join(output, 'mobile-10.png'), Buffer.from(mobile.data, 'base64'));
  assert.equal(browserErrors.length, 0, 'No browser runtime exceptions');
  const result = {passed: true, browser: 'Microsoft Edge headless', fixture_fleets: [0, 5, 10],
    checks: ['cached/unknown/stale/error/activity display', 'untrusted names escaped', 'detail', 'scan/add', 'rename', 'remove', 'freshness request', 'mobile overflow'],
    requests: requests.map(request => request.path), screenshots: ['desktop-10.png', 'mobile-10.png']};
  fs.writeFileSync(path.join(output, 'result.json'), JSON.stringify(result, null, 2) + '\n');
  console.log(JSON.stringify(result, null, 2));
  await cdp('Browser.close').catch(() => {});
} finally {
  socket?.close(); browser?.kill(); server.closeAllConnections(); server.close();
}
