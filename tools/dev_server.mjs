// A disposable device simulator: the production UI is read directly from main/web.
// Run with Node 24+: node tools/dev_server.mjs --help. No packages or device access.
import http from 'node:http';
import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { BatteryAnalytics } from './analytics.mjs';

const webRoot = fileURLToPath(new URL('../main/web/', import.meta.url));
const assets = {
  '/': ['index.html', 'text/html'],
  '/app.js': ['app.js', 'text/javascript'],
  '/style.css': ['style.css', 'text/css'],
  '/favicon.ico': ['favicon.ico', 'image/vnd.microsoft.icon'],
};
const csp =
  "default-src 'self'; script-src 'self'; style-src 'self'; connect-src 'self'; object-src 'none'; base-uri 'none'; frame-ancestors 'none'";
const fixtures = [
  ['Demo Full', 100, 0, 13.6],
  ['Demo Half', 50, 0, 13.2],
  ['Demo Load', 80, -4, 13.1],
  ['Demo Charge', 30, 5, 13.4],
].map(([name, soc_pct, current_a, voltage_v], index) => ({
  name,
  soc_pct,
  current_a,
  voltage_v,
  address: `02:00:00:00:00:0${index + 1}`,
  address_type: 0,
  id: `02000000000${index + 1}-0`,
  rssi: -45 - index * 5,
  cells_v: Array(4).fill(voltage_v / 4),
  temperature_slots_raw_c: [21 + index, 22 + index, 0, 0, 0],
  remaining_ah: soc_pct,
  reported_capacity_ah: 100,
  cycles: 20 + index,
  soh_raw: 100,
  protection_raw: '0x0000000000000000',
  balancing_raw: 0,
  heater_raw: 0,
}));
const active = (job) => job.state === 'queued' || job.state === 'running';
const fail = (error, status = 409) => {
  throw Object.assign(new Error(error), { status });
};
function label(value, limit, optional = false) {
  if (value === undefined && optional) return '';
  if (
    typeof value !== 'string' ||
    (!optional && !value) ||
    Buffer.byteLength(value) > limit ||
    /[\x00-\x1f\x7f\ud800-\udfff]/u.test(value)
  )
    fail('invalid_name', 400);
  return value;
}

export function createDeviceServer({
  scanDelayMs = 500,
  readDelayMs = 700,
  failRefresh = false,
  clock = () => performance.now(),
  readSample = (sample) => sample,
} = {}) {
  const registry = new Map(),
    jobs = [];
  let started = clock();
  let sequence = 0,
    scanGeneration = 0,
    discovered = false,
    workerTimer,
    closed = false;
  let intervalMinutes = 5,
    periodicJobs = [];
  const now = () => Math.floor(clock() - started);
  const freshness = () => (intervalMinutes ? intervalMinutes * 60000 : 30000);
  const nextCheck = (entry) => (entry.attempted === null ? 5000 : entry.attempted + freshness());
  const staleAfter = () => (intervalMinutes ? freshness() + 60000 : 60000);
  const analyticsGap = () => (intervalMinutes ? freshness() : 60000) * 3 + 60000;
  const pending = (id) => jobs.some((job) => active(job) && job.entry?.id === id);
  const scanPending = () => jobs.some((job) => active(job) && job.kind === 'scan');
  const snapshotBattery = (entry, details = false) => {
    const { sample, fixture } = entry;
    const age = sample ? now() - entry.sampled : null;
    const result = {
      id: entry.id,
      address: fixture.address,
      address_type: fixture.address_type,
      name: entry.name,
      advertised_name: fixture.name,
      app_suffix: entry.app_suffix,
      has_sample: Boolean(sample),
      pending: pending(entry.id),
      stale: !sample || Boolean(entry.last_error) || age > staleAfter(),
      last_error: entry.last_error,
      activity: !sample
        ? 'Unknown'
        : sample.current_a > 0.05
          ? 'Charging'
          : sample.current_a < -0.05
            ? 'Discharging'
            : 'Idle',
      last_attempt_age_ms: entry.attempted === null ? null : now() - entry.attempted,
      last_check_result: entry.attempted === null ? 'never' : entry.last_error ? 'error' : 'ok',
      age_ms: age,
      next_check_in_ms: intervalMinutes && !pending(entry.id) ? Math.max(0, nextCheck(entry) - now()) : null,
      soc_pct: sample?.soc_pct ?? null,
      voltage_v: sample?.voltage_v ?? null,
      current_a: sample?.current_a ?? null,
    };
    const analytics = entry.analytics.snapshot(sample, now(), result.stale, analyticsGap());
    if (details) {
      result.analytics = analytics;
      if (!sample) return result;
      for (const key of [
        'cells_v',
        'temperature_slots_raw_c',
        'remaining_ah',
        'reported_capacity_ah',
        'cycles',
        'soh_raw',
        'protection_raw',
        'balancing_raw',
        'heater_raw',
      ])
        result[key] = sample[key];
      result.current_sign_verification = 'negative_discharge_confirmed_positive_charge_pending';
      result.provisional_fields =
        'capacity, SOH, temperature-slot meaning, raw status flags; not calibrated measurements';
    } else {
      result.estimate_target = analytics.estimate_target;
      result.estimate_hours = analytics.estimate_hours;
    }
    return result;
  };
  const deviceStatus = () => ({
    firmware: 'dev-simulator',
    uptime_ms: now(),
    heap_free: 92620,
    ble_busy: jobs.some((job) => job.state === 'running'),
    ble_faulted: false,
  });
  const state = () => ({
    ...deviceStatus(),
    available: true,
    error: '',
    capacity: 10,
    freshness_ms: freshness(),
    stale_after_ms: staleAfter(),
    monitoring: { enabled: intervalMinutes > 0, interval_minutes: intervalMinutes },
    batteries: [...registry.values()].map((entry) => snapshotBattery(entry)),
    operations: jobs.map(
      ({ id, kind, state, name, error, retry_error, attempts, duration_ms, scheduled }) => ({
        id,
        kind,
        state,
        name,
        error,
        retry_error,
        attempts,
        duration_ms,
        scheduled,
      })
    ),
    scan_generation: scanGeneration,
    scan_pending: scanPending(),
    discovered: discovered
      ? fixtures.map((sample) => ({
          address: sample.address,
          address_type: sample.address_type,
          name: sample.name,
          rssi: sample.rssi,
          manufacturer_id: 0,
          connectable: true,
          registered: registry.has(sample.id),
        }))
      : [],
  });
  function runNext() {
    if (closed) return;
    if (jobs.some((job) => job.state === 'running')) return;
    const job = jobs.filter((job) => job.state === 'queued').sort((a, b) => a.id - b.id)[0];
    if (!job) return;
    job.state = 'running';
    job.attempts++;
    const began = now();
    workerTimer = setTimeout(
      () => {
        if (job.kind === 'scan') {
          discovered = true;
          scanGeneration = job.id;
        } else {
          const entry = job.kind === 'register' ? job.entry : registry.get(job.entry.id);
          entry.attempted = now();
          if (failRefresh && job.kind === 'refresh' && entry.fixture.current_a < 0) {
            entry.last_error = job.error = 'response_timeout_or_disconnect';
            entry.analytics.failed();
          } else {
            entry.sampled = entry.attempted;
            entry.last_error = '';
            entry.sample = { ...readSample(entry.fixture) };
            entry.analytics.record(entry.sample, now(), analyticsGap());
            if (job.kind === 'register') registry.set(entry.id, entry);
          }
        }
        job.duration_ms = now() - began;
        job.state = job.error ? 'error' : 'done';
        runNext();
      },
      job.kind === 'scan' ? scanDelayMs : readDelayMs
    );
  }
  function queue(kind, entry, scheduled = false) {
    const duplicate = jobs.find(
      (job) =>
        active(job) &&
        (kind === 'scan' ? job.kind === 'scan' : job.kind !== 'scan' && job.entry.id === entry.id)
    );
    if (duplicate) {
      if (!scheduled && kind === 'refresh') duplicate.scheduled = false;
      return duplicate.id;
    }
    if (jobs.length === 24) {
      const oldest = jobs.filter((job) => !active(job)).sort((a, b) => a.id - b.id)[0];
      if (!oldest) fail('queue_full');
      jobs.splice(jobs.indexOf(oldest), 1);
    }
    jobs.push({
      id: ++sequence,
      kind,
      entry,
      name: entry?.name || '',
      state: 'queued',
      attempts: 0,
      duration_ms: 0,
      error: '',
      retry_error: '',
      scheduled,
    });
    // Yield so responses expose queued/running transitions without blocking HTTP.
    setImmediate(runNext);
    return sequence;
  }
  function refresh(entry, onlyStale) {
    if (pending(entry.id)) {
      const job = jobs.find((job) => active(job) && job.entry?.id === entry.id);
      if (!onlyStale) job.scheduled = false;
      return job.id;
    }
    if (
      onlyStale &&
      entry.attempted !== null &&
      (intervalMinutes
        ? now() - entry.attempted < freshness()
        : !entry.last_error && now() - entry.sampled < 30000)
    )
      return 0;
    return queue('refresh', entry);
  }
  function schedule() {
    for (const entry of registry.values()) entry.analytics.expire(now(), analyticsGap());
    if (
      closed ||
      !intervalMinutes ||
      periodicJobs.some((id) => jobs.some((job) => job.id === id && active(job)))
    )
      return;
    periodicJobs = [];
    for (const entry of registry.values()) {
      if (pending(entry.id) || now() < nextCheck(entry)) continue;
      try {
        periodicJobs.push(queue('refresh', entry, true));
      } catch (error) {
        if (error.message === 'queue_full') break;
        throw error;
      }
    }
  }
  function action(url, body) {
    if (url === '/api/restart') {
      if (body.confirm !== true || Object.keys(body).length !== 1) fail('invalid_confirmation', 400);
      if (jobs.some((job) => job.state === 'running')) fail('ble_busy');
      started = clock();
      sequence = scanGeneration = 0;
      discovered = false;
      jobs.length = periodicJobs.length = 0;
      for (const entry of registry.values()) {
        Object.assign(entry, {
          attempted: null,
          sampled: null,
          sample: null,
          last_error: '',
          analytics: new BatteryAnalytics(),
        });
      }
      return { rebooting: true };
    }
    if (url === '/api/settings') {
      if (!Number.isInteger(body.interval_minutes) || body.interval_minutes < 0 || body.interval_minutes > 60)
        fail('invalid_interval', 400);
      intervalMinutes = body.interval_minutes;
      if (!intervalMinutes)
        for (const job of jobs) if (job.scheduled && job.state === 'queued') job.state = 'cancelled';
      return { saved: true };
    }
    if (url === '/api/scan') return { operation: queue('scan') };
    if (url === '/api/register') {
      let name, suffix;
      try {
        name = label(body.name, 48);
        suffix = label(body.app_suffix, 16, true);
      } catch {
        fail('invalid_registration', 400);
      }
      if (
        typeof body.address !== 'string' ||
        !/^(?:[0-9a-f]{2}:){5}[0-9a-f]{2}$/i.test(body.address) ||
        /^00:00:00:00:00:00$/i.test(body.address) ||
        ![0, 1].includes(body.address_type) ||
        !Number.isInteger(body.scan_generation) ||
        body.scan_generation < 1 ||
        body.scan_generation > 0xffffffff
      )
        fail('invalid_registration', 400);
      const id = body.address.replaceAll(':', '').toLowerCase() + '-' + body.address_type;
      if (registry.has(id)) fail('already_registered');
      const duplicate = jobs.find((job) => active(job) && job.kind === 'register' && job.entry.id === id);
      if (duplicate) return { operation: duplicate.id };
      if (body.scan_generation !== scanGeneration || scanPending()) fail('scan_expired_scan_again');
      const fixture = fixtures.find((sample) => sample.id === id);
      if (!discovered || !fixture) fail('not_a_discovered_battery');
      if (registry.size + jobs.filter((job) => active(job) && job.kind === 'register').length >= 10)
        fail('registry_full');
      return {
        operation: queue('register', {
          id,
          name,
          app_suffix: suffix,
          fixture,
          sampled: 0,
          attempted: 0,
          last_error: '',
          analytics: new BatteryAnalytics(),
        }),
      };
    }
    if (url === '/api/refresh')
      return {
        operations: [...registry.values()]
          .map((entry) => refresh(entry, body.only_stale === true))
          .filter(Boolean),
      };
    const match = /^\/api\/batteries\/([^/]+)\/(refresh|rename|remove)$/.exec(url);
    const entry = match && registry.get(match[1]);
    if (!entry) fail('not_found', 404);
    if (match[2] === 'refresh') return { operation: refresh(entry, false) };
    if (match[2] === 'remove') {
      if (pending(entry.id)) fail('battery_busy');
      registry.delete(entry.id);
    } else {
      const name = label(body.name, 48),
        suffix = label(body.app_suffix, 16, true);
      entry.name = name;
      entry.app_suffix = suffix;
    }
    return { saved: true };
  }
  const server = http.createServer(async (request, response) => {
    const send = (body, status = 200, type = 'application/json') => {
      response.writeHead(status, {
        'Content-Type': type,
        'Cache-Control': 'no-store',
        'X-Content-Type-Options': 'nosniff',
        'Content-Security-Policy': csp,
      });
      response.end(type === 'application/json' ? JSON.stringify(body) : body);
    };
    const url = request.url;
    try {
      if (request.method === 'GET') {
        if (Object.hasOwn(assets, url)) {
          const [file, type] = assets[url];
          return send(
            await readFile(path.join(webRoot, file)),
            200,
            type.startsWith('text/') ? type + '; charset=utf-8' : type
          );
        }
        if (url === '/api/state') return send(state());
        if (url === '/api/diagnostics')
          return send({
            ...deviceStatus(),
            reset_cause: 'simulated',
            heap_min: 32128,
            largest_free_block: 65536,
            state_failures: 0,
            ble_synced: true,
          });
        const entry = url.startsWith('/api/batteries/') && registry.get(url.slice(15));
        if (entry) return send(snapshotBattery(entry, true));
        fail('not_found', 404);
      }
      if (request.method !== 'POST' || !url.startsWith('/api/')) fail('not_found', 404);
      if (request.headers['x-batdog-request'] !== '1') fail('same_origin_request_required', 403);
      const type = request.headers['content-type'] || '';
      if (type !== 'application/json' && !type.startsWith('application/json;')) fail('json_required', 415);
      if (Number(request.headers['content-length']) > 512) fail('body_too_large', 413);
      const parts = [];
      let size = 0;
      const deadline = setTimeout(() => request.destroy(new Error('incomplete_body')), 2000);
      try {
        for await (const part of request) {
          size += part.length;
          if (size > 512) fail('body_too_large', 413);
          parts.push(part);
        }
      } finally {
        clearTimeout(deadline);
      }
      const raw = Buffer.concat(parts).toString('utf8');
      if (raw.includes('\0') || raw.includes('\\u0000')) fail('invalid_json_string', 400);
      let body;
      try {
        body = raw ? JSON.parse(raw) : {};
      } catch {
        fail('invalid_json', 400);
      }
      if (!body || typeof body !== 'object' || Array.isArray(body)) fail('invalid_json', 400);
      send(action(url, body), 202);
    } catch (error) {
      request.resume();
      if (!response.destroyed && !response.headersSent)
        send({ error: error.status ? error.message : 'simulator_error' }, error.status || 503);
      if (!error.status) console.error('Simulator request failed:', error.message);
    }
  });
  server.requestTimeout = 3000;
  server.headersTimeout = 3000;
  const periodicTimer = setInterval(schedule, 100);
  periodicTimer.unref();
  server.on('close', () => {
    closed = true;
    clearTimeout(workerTimer);
    clearInterval(periodicTimer);
  });
  return server;
}

function parseOptions(args) {
  const options = { host: '127.0.0.1', port: 8080, failRefresh: false };
  for (let i = 0; i < args.length; i++) {
    const arg = args[i];
    if (arg === '--help' || arg === '-h') return { help: true };
    if (arg === '--fail-refresh') {
      options.failRefresh = true;
      continue;
    }
    if (arg !== '--port' && arg !== '--host') throw new Error(`Unknown option: ${arg}`);
    const value = args[++i];
    if (!value || value.startsWith('--')) throw new Error(`Missing value for ${arg}`);
    if (arg === '--port') {
      if (!/^\d+$/.test(value) || Number(value) > 65535 || Number(value) < 1)
        throw new Error('Port must be an integer from 1 to 65535.');
      options.port = Number(value);
    } else options.host = value;
  }
  return options;
}
if (process.argv[1] && pathToFileURL(path.resolve(process.argv[1])).href === import.meta.url) {
  try {
    const options = parseOptions(process.argv.slice(2));
    if (options.help)
      console.log(
        'Usage: node tools/dev_server.mjs [--host 127.0.0.1] [--port 8080] [--fail-refresh]\nNo dependencies. Ctrl+C stops Node and clears all saved batteries.\n--fail-refresh: Demo Load refresh fails and retains any previous sample.'
      );
    else {
      const server = createDeviceServer(options);
      server.on('error', (error) => {
        console.error(
          error.code === 'EADDRINUSE'
            ? `Port ${options.port} is already in use. Choose --port <number>.`
            : `Cannot start simulator: ${error.message}`
        );
        process.exitCode = 1;
      });
      server.listen(options.port, options.host, () => {
        const address = server.address(),
          host = address.address.includes(':') ? `[${address.address}]` : address.address;
        console.log(
          `Batdog simulated device: http://${host}:${address.port}\nServing main/web directly. Empty registry; scan/add four demo batteries.\nCtrl+C stops Node and clears all simulator state.`
        );
        if (options.host === '0.0.0.0' || options.host === '::')
          console.log(`For iPhone preview, use this PC's LAN IP and port ${address.port}.`);
        if (options.failRefresh)
          console.log('Failure scenario enabled: Demo Load refresh retains its last sample with an error.');
      });
      const stop = () => {
        server.close();
        server.closeAllConnections();
      };
      process.once('SIGINT', stop);
      process.once('SIGTERM', stop);
    }
  } catch (error) {
    console.error(error.message);
    process.exitCode = 1;
  }
}
