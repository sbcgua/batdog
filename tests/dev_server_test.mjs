// Dependency-free executable server/contract checks. Does not access the ESP32.
import assert from 'node:assert/strict';
import { readFile, mkdir, writeFile } from 'node:fs/promises';
import { spawn, spawnSync } from 'node:child_process';
import { once } from 'node:events';
import { fileURLToPath } from 'node:url';
import { createDeviceServer } from '../tools/dev_server.mjs';
import { representativeBatteries } from './api_fixtures.mjs';

const script = fileURLToPath(new URL('../tools/dev_server.mjs', import.meta.url));
const checks = [],
  delay = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
const output = new URL('../build/dev-server/', import.meta.url);
await mkdir(output, { recursive: true });
const started = new Date().toISOString();
let server, child, base;
async function start(options = {}) {
  server = createDeviceServer({ scanDelayMs: 100, readDelayMs: 150, ...options });
  server.listen(0, '127.0.0.1');
  await once(server, 'listening');
  base = `http://127.0.0.1:${server.address().port}`;
}
async function close() {
  if (server) {
    const done = once(server, 'close');
    server.close();
    server.closeAllConnections();
    await done;
    server = null;
  }
}
async function request(url, body, status = 200, extra = {}) {
  const response = await fetch(
    base + url,
    body === undefined
      ? extra
      : {
          method: 'POST',
          headers: { 'Content-Type': 'application/json', 'X-Batdog-Request': '1' },
          body: JSON.stringify(body),
          ...extra,
        }
  );
  const value = await response.json();
  assert.equal(response.status, status, JSON.stringify(value));
  return value;
}
const state = () => request('/api/state');
async function complete(id) {
  for (let count = 0; count < 150; count++) {
    const value = await state(),
      job = value.operations.find((job) => job.id === id);
    assert(job, `missing operation ${id}`);
    if (job.state === 'done' || job.state === 'error') return { value, job };
    await delay(10);
  }
  throw new Error('Operation did not finish');
}
const registration = (device, generation) => ({
  address: device.address,
  address_type: device.address_type,
  scan_generation: generation,
  name: device.name,
  app_suffix: 'DEMO',
});
try {
  await start();
  assert.equal((await state()).batteries.length, 0);
  assert.equal((await state()).scan_generation, 0);
  const diagnostics = await request('/api/diagnostics');
  assert.equal(diagnostics.firmware, 'dev-simulator');
  assert.equal(diagnostics.reset_cause, 'simulated');
  assert.equal(diagnostics.ble_synced, true);
  assert.equal(diagnostics.ble_faulted, false);
  assert.equal(diagnostics.state_failures, 0);
  assert(diagnostics.heap_min > 0 && diagnostics.heap_min <= diagnostics.heap_free);
  assert(diagnostics.largest_free_block > 0 && diagnostics.largest_free_block <= diagnostics.heap_free);
  assert.equal((await state()).operations.length, 0);
  await request('/api/diagnostics', {}, 404);
  await request('/api/diagnostics/', undefined, 404);
  for (const [url, file] of [
    ['/', 'index.html'],
    ['/app.js', 'app.js'],
    ['/style.css', 'style.css'],
  ]) {
    const response = await fetch(base + url);
    assert.equal(response.status, 200);
    assert.equal(response.headers.get('cache-control'), 'no-store');
    assert(response.headers.get('content-security-policy').includes("script-src 'self'"));
    assert.equal(
      await response.text(),
      await readFile(new URL('../main/web/' + file, import.meta.url), 'utf8')
    );
  }
  const icon = await fetch(base + '/favicon.ico');
  assert.equal(icon.status, 200);
  assert.equal(icon.headers.get('content-type'), 'image/vnd.microsoft.icon');
  assert.deepEqual(
    Buffer.from(await icon.arrayBuffer()),
    await readFile(new URL('../main/web/favicon.ico', import.meta.url))
  );
  await request('/README.md', undefined, 404);
  await request('/%2e%2e/README.md', undefined, 404);
  checks.push('empty startup, exact production assets, no-store/CSP and asset allowlist');
  const scan = await request('/api/scan', {}, 202);
  assert.deepEqual(await request('/api/scan', {}, 202), scan);
  assert.equal((await state()).scan_pending, true);
  const scanned = await complete(scan.operation);
  assert.equal(scanned.job.attempts, 1);
  assert.equal(scanned.value.discovered.length, 4);
  const generation = scanned.value.scan_generation;
  await request('/api/register', registration(scanned.value.discovered[0], generation + 1), 409);
  const ids = [];
  for (const device of scanned.value.discovered) {
    const added = await request('/api/register', registration(device, generation), 202);
    ids.push(added.operation);
    assert.deepEqual(await request('/api/register', registration(device, generation), 202), added);
  }
  const duringRegistration = await state();
  for (const entry of duringRegistration.batteries) {
    assert(
      duringRegistration.operations.some(
        (job) => job.kind === 'register' && job.name === entry.name && job.state === 'done'
      ),
      'registration visible only after successful read'
    );
  }
  assert(duringRegistration.operations.filter((job) => job.state === 'running').length <= 1);
  let value = (await complete(ids.at(-1))).value;
  assert.deepEqual(
    value.batteries.map(({ name, soc_pct, current_a, activity }) => ({
      name,
      soc_pct,
      current_a,
      activity,
    })),
    representativeBatteries,
    'shared browser examples match the simulator API'
  );
  assert.deepEqual(
    value.batteries.map((b) => [b.soc_pct, b.activity]),
    [
      [100, 'Idle'],
      [50, 'Idle'],
      [80, 'Discharging'],
      [30, 'Charging'],
    ]
  );
  assert(value.operations.every((job) => job.state === 'done'));
  assert(value.batteries.every((b) => b.has_sample && !b.pending && b.age_ms !== null && !b.stale));
  assert.equal((await state()).batteries.length, 4, 'subsequent clients share process state');
  checks.push(
    'scan/register dedup, generation validation, asynchronous serialized jobs and four requested samples'
  );
  const id = value.batteries[0].id,
    details = await request('/api/batteries/' + id);
  assert.equal(details.cells_v.length, 4);
  assert.equal(details.temperature_slots_raw_c.length, 5);
  assert.equal(details.remaining_ah, 100);
  assert.equal(details.analytics.minimum_soc_pct, 100);
  assert.equal(details.analytics.history.soc_hex.length, 288);
  const loadStats = (await request('/api/batteries/' + value.batteries[2].id)).analytics;
  const chargeStats = (await request('/api/batteries/' + value.batteries[3].id)).analytics;
  assert.equal(loadStats.discharge_session, true);
  assert.equal(loadStats.estimate_hours, 20);
  assert.equal(chargeStats.estimate_target, 'full');
  assert.equal(chargeStats.estimate_hours, 14);
  assert.equal(chargeStats.estimate_observations, 1);
  assert.equal(value.batteries[2].estimate_target, 'empty');
  assert.equal(value.batteries[2].estimate_hours, loadStats.estimate_hours);
  assert.equal(value.batteries[3].estimate_target, 'full');
  assert.equal(value.batteries[3].estimate_hours, chargeStats.estimate_hours);
  assert(!Object.hasOwn(value.batteries[2], 'analytics'), 'history is detail-only');
  assert.deepEqual(await request('/api/refresh', { only_stale: true }, 202), { operations: [] });
  const refresh = await request('/api/refresh', {}, 202);
  assert.equal(refresh.operations.length, 4);
  assert.deepEqual(await request('/api/refresh', {}, 202), refresh);
  assert.equal((await state()).operations.filter((job) => job.state === 'running').length, 1);
  assert.equal((await request('/api/restart', { confirm: true }, 409)).error, 'ble_busy');
  await request(`/api/batteries/${id}/remove`, {}, 409);
  await complete(refresh.operations.at(-1));
  await request(`/api/batteries/${id}/rename`, { name: 'Renamed', app_suffix: '123' }, 202);
  assert.equal((await request('/api/batteries/' + id)).name, 'Renamed');
  await request(`/api/batteries/${id}/rename`, { name: 'Not saved', app_suffix: '\n' }, 400);
  assert.equal((await request('/api/batteries/' + id)).name, 'Renamed', 'invalid rename must be atomic');
  const newer = await request('/api/scan', {}, 202);
  value = (await complete(newer.operation)).value;
  assert(value.discovered.every((device) => device.registered));
  await request(`/api/batteries/${id}/remove`, {}, 202);
  await request('/api/batteries/' + id, undefined, 404);
  const readd = await request('/api/register', registration(value.discovered[0], value.scan_generation), 202);
  await complete(readd.operation);
  checks.push('details, freshness, refresh dedup, busy removal, atomic rename, scan flags and remove/re-add');
  const malformed = [
    [{ headers: { 'Content-Type': 'application/json' } }, '{}', 403, 'same_origin_request_required'],
    [{ headers: { 'X-Batdog-Request': '1', 'Content-Type': 'text/plain' } }, '{}', 415, 'json_required'],
    [{}, 'x'.repeat(513), 413, 'body_too_large'],
    [{}, '{', 400, 'invalid_json'],
    [{}, '[]', 400, 'invalid_json'],
    [{}, '{"name":"\\u0000"}', 400, 'invalid_json_string'],
  ];
  for (const [extra, body, status, error] of malformed) {
    const response = await fetch(base + '/api/scan', {
      method: 'POST',
      headers: { 'X-Batdog-Request': '1', 'Content-Type': 'application/json' },
      body,
      ...extra,
    });
    assert.equal(response.status, status);
    assert.equal((await response.json()).error, error);
  }
  await request('/api/register', { address: 'bad', address_type: 0, scan_generation: 1, name: 'bad' }, 400);
  await request('/api/no-such-action', {}, 404);
  await state();
  for (let i = 0; i < 27; i++) await complete((await request('/api/scan', {}, 202)).operation);
  assert.equal((await state()).operations.length, 24);
  checks.push(
    'bounded operation history and HTTP errors including 513-byte rejection; server stays responsive'
  );
  const occupied = spawnSync(process.execPath, [script, '--port', String(server.address().port)], {
    encoding: 'utf8',
    windowsHide: true,
    timeout: 5000,
  });
  assert.equal(occupied.status, 1);
  assert.match(occupied.stderr, /already in use/);
  await close();
  let clockMs = 0;
  await start({ clock: () => clockMs, readDelayMs: 250, failRefresh: true });
  assert.equal((await state()).monitoring.interval_minutes, 5);
  value = (await complete((await request('/api/scan', {}, 202)).operation)).value;
  for (const device of value.discovered) {
    await complete(
      (await request('/api/register', registration(device, value.scan_generation), 202)).operation
    );
  }
  value = await state();
  assert(value.batteries.every((b) => b.next_check_in_ms === 300000 && b.last_check_result === 'ok'));
  for (const interval of [-1, 61, 1.5, '5', null])
    await request('/api/settings', { interval_minutes: interval }, 400);
  assert.equal((await state()).monitoring.interval_minutes, 5, 'invalid settings are atomic');
  await request('/api/settings', { interval_minutes: 1 }, 202);
  clockMs = 59000;
  await delay(150);
  assert(!(await state()).operations.some((job) => job.scheduled));
  clockMs = 60000;
  await delay(120);
  value = await state();
  const scheduled = value.operations.filter((job) => job.scheduled);
  assert.equal(scheduled.length, 4);
  const shared = await request(`/api/batteries/${value.batteries[3].id}/refresh`, {}, 202);
  assert.equal(shared.operation, scheduled[3].id);
  await request('/api/settings', { interval_minutes: 0 }, 202);
  value = await state();
  assert.equal(value.operations.filter((job) => job.state === 'cancelled').length, 2);
  await complete(shared.operation);
  assert((await state()).batteries.every((b) => b.next_check_in_ms === null));
  const countBeforeOff = (await state()).operations.length;
  clockMs = 660000;
  await delay(150);
  assert.equal((await state()).operations.length, countBeforeOff);
  await request('/api/settings', { interval_minutes: 1 }, 202);
  await delay(1300); // The server schedules and finishes reads without state polling or an open page.
  value = await state();
  assert.equal(value.operations.length, countBeforeOff + 4, 'one due read per battery, no catch-up burst');
  const failure = value.batteries.find((b) => b.name === 'Demo Load');
  assert.equal(failure.last_check_result, 'error');
  assert(failure.has_sample && failure.soc_pct === 80 && failure.stale && failure.last_error);
  assert(value.batteries.filter((b) => b.last_check_result === 'ok').length === 3);
  assert.deepEqual(await request('/api/refresh', { only_stale: true }, 202), { operations: [] });
  checks.push(
    'periodic scheduling without page polling, interval/Off validation, shared manual reads, cancelled queued work, no catch-up, failed-read retention'
  );
  for (const body of [
    {},
    { confirm: false },
    { confirm: 1 },
    { confirm: 'true' },
    { confirm: true, extra: 1 },
  ]) {
    assert.equal((await request('/api/restart', body, 400)).error, 'invalid_confirmation');
  }
  await request('/api/restart', { confirm: true }, 403, { headers: { 'Content-Type': 'application/json' } });
  assert(
    (await state()).batteries.every((b) => b.has_sample),
    'Rejected restart leaves history intact'
  );
  assert.deepEqual(await request('/api/restart', { confirm: true }, 202), { rebooting: true });
  const rebooted = await state();
  assert.equal(rebooted.uptime_ms, 0);
  assert.deepEqual(rebooted.monitoring, value.monitoring);
  assert.equal(rebooted.scan_generation, 0);
  assert.deepEqual(rebooted.discovered, []);
  assert.deepEqual(rebooted.operations, []);
  const identities = (fleet) => fleet.batteries.map((b) => [b.id, b.name, b.app_suffix]);
  assert.deepEqual(identities(rebooted), identities(value));
  assert(
    rebooted.batteries.every(
      (b) =>
        !b.has_sample &&
        b.last_check_result === 'never' &&
        !b.last_error &&
        b.soc_pct === null &&
        b.age_ms === null &&
        b.last_attempt_age_ms === null &&
        b.next_check_in_ms === 5000
    )
  );
  const emptyPack = await request('/api/batteries/' + failure.id);
  assert.equal(emptyPack.analytics.minimum_soc_pct, null);
  assert.equal(emptyPack.analytics.history.soc_hex, 'ff'.repeat(144));
  assert(!Object.hasOwn(emptyPack, 'cells_v'));
  clockMs += 5000;
  await delay(150);
  const resumedJobs = (await state()).operations;
  assert.equal(resumedJobs.length, 4);
  const resumedFleet = (await complete(resumedJobs.at(-1).id)).value;
  assert.equal(resumedFleet.batteries.filter((b) => b.has_sample).length, 3);
  assert.equal(resumedFleet.batteries.find((b) => b.id === failure.id).last_check_result, 'error');
  checks.push(
    'confirmed restart clears readings and history, preserves saved settings and batteries, and resumes scheduling'
  );
  await close();
  clockMs = 0;
  await start({ clock: () => clockMs, failRefresh: true });
  await request('/api/settings', { interval_minutes: 0 }, 202);
  value = (await complete((await request('/api/scan', {}, 202)).operation)).value;
  const load = value.discovered.find((device) => device.name === 'Demo Load');
  await complete((await request('/api/register', registration(load, value.scan_generation), 202)).operation);
  const packPath = '/api/batteries/' + (await state()).batteries[0].id;
  const initial = await request(packPath);
  // Advance the simulated clock past chart expiry without issuing catch-up reads.
  for (const [index, minute] of [1, 2, 3, 72 * 60].entries()) {
    clockMs = minute * 60000;
    const failed = await complete((await request(packPath + '/refresh', {}, 202)).operation);
    assert.equal(failed.job.state, 'error');
    assert.equal(failed.job.error, 'response_timeout_or_disconnect');
    const detail = await request(packPath);
    for (const reading of [failed.value.batteries[0], detail]) {
      assert(reading.has_sample && reading.stale && !reading.pending);
      assert.equal(reading.last_check_result, 'error');
      assert.equal(reading.last_error, failed.job.error);
      assert.equal(reading.last_attempt_age_ms, 0);
      assert.equal(reading.age_ms, clockMs);
      for (const key of ['soc_pct', 'voltage_v', 'current_a']) assert.equal(reading[key], initial[key]);
    }
    assert.equal(failed.value.batteries[0].estimate_hours, null);
    assert.deepEqual(detail.cells_v, initial.cells_v);
    assert.equal(detail.analytics.estimate_hours, null);
    assert.equal(detail.analytics.missed_checks, Math.min(index + 1, 3));
    assert.equal(detail.analytics.discharge_paused, index + 1 >= 3);
    assert.equal(
      detail.analytics.history.soc_hex,
      minute < 10 ? initial.analytics.history.soc_hex : 'ff'.repeat(144)
    );
  }
  checks.push(
    'repeated failures retain last good state and details through simulated chart expiry, pause discharge and hide estimates'
  );
  await close();
  clockMs = 0;
  let telemetry = { current_a: -10, remaining_ah: 60, soc_pct: 60 };
  await start({ clock: () => clockMs, readSample: (sample) => ({ ...sample, ...telemetry }) });
  value = (await complete((await request('/api/scan', {}, 202)).operation)).value;
  await request('/api/settings', { interval_minutes: 0 }, 202);
  await complete(
    (await request('/api/register', registration(value.discovered[2], value.scan_generation), 202)).operation
  );
  const analyticsId = (await state()).batteries[0].id;
  const analyticsDetail = async () => (await request('/api/batteries/' + analyticsId)).analytics;
  const sampleAt = async (ms, current) => {
    clockMs = ms;
    telemetry = { ...telemetry, current_a: current };
    await complete((await request(`/api/batteries/${analyticsId}/refresh`, {}, 202)).operation);
    return analyticsDetail();
  };
  assert.equal((await analyticsDetail()).estimate_hours, 6);
  assert.equal((await sampleAt(60000, -20)).estimate_hours, 4);
  assert.equal((await sampleAt(120000, -30)).estimate_hours, 3);
  const idle = await sampleAt(180000, 0);
  assert.equal(idle.estimate_hours, null);
  assert.equal(idle.discharge_hours, 0.05);
  const resumed = await sampleAt(240000, -10);
  assert.equal(resumed.estimate_observations, 1);
  assert.equal(resumed.estimate_hours, 6);
  assert.equal(resumed.discharge_hours, 240000 / 3600000);
  const charging = await sampleAt(300000, 5);
  assert.equal(charging.estimate_target, 'full');
  assert.equal(charging.estimate_hours, 8);
  assert.equal(charging.discharge_session, false);
  clockMs = 30 * 3600000;
  const expired = await analyticsDetail();
  assert.equal(expired.estimate_hours, null);
  assert.equal(expired.minimum_soc_pct, 60);
  assert.equal(expired.history.soc_hex, 'ff'.repeat(144));
  checks.push(
    'analytics API: immediate estimates, three-read smoothing, idle-included duration, direction reset, stale/history expiry and lifetime minimum'
  );
  await request('/api/restart', { confirm: true }, 202);
  assert.equal((await state()).batteries[0].next_check_in_ms, null);
  const afterOffRestart = await request('/api/refresh', { only_stale: true }, 202);
  assert.equal(afterOffRestart.operations.length, 1);
  assert((await complete(afterOffRestart.operations[0])).value.batteries[0].has_sample);
  const port = server.address().port;
  await close();
  const startChild = async () => {
    child = spawn(process.execPath, [script, '--port', String(port)], {
      cwd: fileURLToPath(new URL('../build/', import.meta.url)),
      windowsHide: true,
      stdio: ['ignore', 'pipe', 'pipe'],
    });
    let log = '';
    child.stdout.on('data', (part) => {
      log += part;
    });
    child.stderr.on('data', (part) => {
      log += part;
    });
    for (let i = 0; i < 100; i++) {
      if (log.includes('Batdog simulated device:')) return;
      if (child.exitCode !== null) break;
      await delay(20);
    }
    throw new Error('CLI did not start: ' + log);
  };
  const stopChild = async () => {
    const exited = once(child, 'exit');
    child.kill('SIGTERM');
    await exited;
    child = null;
  };
  await startChild();
  base = `http://127.0.0.1:${port}`;
  value = (await complete((await request('/api/scan', {}, 202)).operation)).value;
  await complete(
    (await request('/api/register', registration(value.discovered[0], value.scan_generation), 202)).operation
  );
  assert.equal((await state()).batteries.length, 1);
  await stopChild();
  await startChild();
  value = await state();
  assert.equal(value.batteries.length, 0);
  assert.equal(value.operations.length, 0);
  assert.equal(value.discovered.length, 0);
  assert.equal(value.scan_generation, 0);
  await stopChild();
  for (const args of [['--port', 'bad'], ['--port', '0'], ['--host'], ['--unknown']])
    assert.equal(spawnSync(process.execPath, [script, ...args], { windowsHide: true }).status, 1);
  assert.equal(spawnSync(process.execPath, [script, '--help'], { windowsHide: true }).status, 0);
  checks.push(
    'CLI cwd independence, occupied/invalid port/options, help, process shutdown/restart resets all state'
  );
  const result = { passed: true, started, finished: new Date().toISOString(), node: process.version, checks };
  await writeFile(new URL('result.json', output), JSON.stringify(result, null, 2) + '\n');
  console.log(JSON.stringify(result, null, 2));
} catch (error) {
  await writeFile(
    new URL('result.json', output),
    JSON.stringify(
      { passed: false, started, finished: new Date().toISOString(), checks, error: error.stack },
      null,
      2
    ) + '\n'
  );
  throw error;
} finally {
  if (child) child.kill('SIGTERM');
  await close();
}
