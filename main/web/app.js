'use strict';
const $ = (id) => document.getElementById(id);
const node = (tag, text, className) => {
  const element = document.createElement(tag);
  if (text !== undefined) element.textContent = text;
  if (className) element.className = className;
  return element;
};
function friendly(text) {
  if (text === 'ble_busy') return 'Bluetooth is busy. Try again after the current check or scan.';
  if (text === 'restart_pending') return 'An update or restart is already in progress.';
  if (text === 'boot_unconfirmed') return 'The device is still starting up. Try again shortly.';
  if (text === 'disconnect_cleanup_failed_reboot_required')
    return 'Bluetooth disconnect could not be confirmed';
  if (text === 'error ble_cleanup_fault_reboot_required') return 'Bluetooth cleanup still pending';
  return String(text || '').replaceAll('_', ' ');
}
let state = null,
  loadedAt = 0,
  firstLoad = true,
  loadSequence = 0;
let editorContext = null,
  detailId = null,
  lastOperations = [],
  pendingAcknowledgement = '';
let intervalDirty = false,
  savingInterval = false;
let restarting = false,
  reconnectAfter = 0;
let detailLoadSequence = 0;
let detailReading = null,
  detailLoadedAt = 0,
  detailError = '';
const detailMutations = new Set();
async function api(path, body) {
  const controller = new AbortController();
  const timer = setTimeout(() => controller.abort(), 6000);
  try {
    const response = await fetch(path, {
      method: body === undefined ? 'GET' : 'POST',
      cache: 'no-store',
      signal: controller.signal,
      headers: body === undefined ? {} : { 'Content-Type': 'application/json', 'X-Batdog-Request': '1' },
      body: body === undefined ? undefined : JSON.stringify(body),
    });
    const result = await response.json();
    if (!response.ok) throw new Error(friendly(result.error || `HTTP ${response.status}`));
    return result;
  } finally {
    clearTimeout(timer);
  }
}
function setStatus(id, text) {
  const element = $(id);
  if (element.textContent !== text) element.textContent = text;
}
function button(text, action, focus = '') {
  const result = node('button', text);
  result.type = 'button';
  result.addEventListener('click', action);
  if (focus) result.dataset.focus = focus;
  return result;
}
function age(ms) {
  const seconds = Math.floor(ms / 1000);
  if (seconds < 60) return `${seconds}s ago`;
  if (seconds < 3600) return `${Math.floor(seconds / 60)}m ago`;
  if (seconds >= 86400) return `${Math.floor(seconds / 86400)}d ${Math.floor((seconds % 86400) / 3600)}h ago`;
  return `${Math.floor(seconds / 3600)}h ago`;
}
function nextCheck(battery, elapsed) {
  if (battery.pending) return 'Checking…';
  if (!state.monitoring?.enabled) return 'Automatic checks off';
  if (battery.next_check_in_ms == null) return 'Next check pending';
  const ms = battery.next_check_in_ms - elapsed;
  return ms <= 0
    ? 'Check due'
    : 'Next in ' + (ms < 60000 ? Math.ceil(ms / 1000) + 's' : Math.ceil(ms / 60000) + 'm');
}
// Each endpoint reports ages relative to its own snapshot. Pending work leaves
// the previous completed check visible until a terminal result arrives.
function readingView(battery, receivedAt, unavailable = false) {
  const elapsed = performance.now() - receivedAt;
  const ageMs = battery.has_sample ? battery.age_ms + elapsed : null;
  const failed = battery.last_check_result === 'error' || !!battery.last_error;
  const live =
    !unavailable &&
    !document.body.classList.contains('offline') &&
    !failed &&
    !battery.stale &&
    ageMs !== null &&
    ageMs <= (state.stale_after_ms ?? 60000);
  const stats = battery.analytics ?? battery;
  const target = ['full', 'empty'].includes(stats.estimate_target) ? stats.estimate_target : '';
  const hours = stats.estimate_hours;
  return {
    live,
    ageMs,
    elapsed,
    failed,
    error: failed ? friendly(battery.last_error || 'unknown_error') : '',
    pending: battery.pending,
    next: nextCheck(battery, elapsed),
    target,
    estimate: live && target && Number.isFinite(hours) && hours >= 0 ? hours.toFixed(1) + ' h' : '',
  };
}
function stamp(view, label) {
  return view.ageMs === null ? 'Not read yet' : label + ' ' + age(view.ageMs);
}
function updateCard(card, battery, view) {
  card.classList.toggle('stale', !view.live);
  card.querySelector('.badge').textContent =
    battery.activity + (!view.live && battery.has_sample ? ' · last observed' : '');
  card.querySelector('.age').textContent = stamp(view, 'Read') + ' · ' + view.next;
  const estimate = card.querySelector('.card-estimate');
  if (estimate) estimate.textContent = view.estimate ? ' · ' + view.estimate + ' to ' + view.target : '';
}
function renderMonitoring() {
  if (!state) return;
  const minutes = state.monitoring?.interval_minutes ?? 0;
  const summary = minutes ? `· Every ${minutes} min` : '· Automatic checks Off';
  setStatus(
    'monitoring-summary',
    state.monitoring?.interval_error ? summary + ' · Saved interval unreadable. Save to repair.' : summary
  );
  if (!intervalDirty) $('interval').value = String(minutes);
  const unavailable = document.body.classList.contains('offline') || savingInterval || restarting;
  $('restart').disabled = unavailable;
  $('interval').disabled = unavailable || !state.available;
  $('save-interval').disabled =
    $('interval').disabled || (!intervalDirty && !state.monitoring?.interval_error);
}
let diagnosticsSequence = 0;
async function loadDiagnostics() {
  const sequence = ++diagnosticsSequence;
  const values = $('diagnostics-values');
  values.replaceChildren();
  if (!$('diagnostics').open) return;
  $('update-diagnostics').disabled = true;
  setStatus('diagnostics-status', 'Reading device…');
  try {
    const d = await api('/api/diagnostics');
    if (sequence !== diagnosticsSequence) return;
    const add = (label, value) => values.append(node('dt', label), node('dd', value));
    const seconds = Math.floor(d.uptime_ms / 1000);
    const bytes = (n) => n.toLocaleString() + ' B';
    let ble = d.ble_busy ? 'Busy' : 'Ready';
    if (!d.ble_synced) ble = 'Not synchronized';
    if (d.ble_faulted) ble = 'Cleanup pending';
    add('Firmware', d.firmware);
    add(
      'Uptime',
      `${Math.floor(seconds / 86400)}d ${Math.floor(seconds / 3600) % 24}h ${Math.floor(seconds / 60) % 60}m ${seconds % 60}s`
    );
    add('Reset reason', friendly(d.reset_cause));
    add('Free heap', bytes(d.heap_free));
    add('Minimum since boot', bytes(d.heap_min));
    add('Largest free block', bytes(d.largest_free_block));
    add('Bluetooth', ble);
    add('Last cleanup fault', friendly(d.ble_cleanup_error) || 'None');
    add('Failed state builds', d.state_failures);
    setStatus('diagnostics-status', 'Snapshot · ' + new Date().toLocaleString());
  } catch (_) {
    if (sequence === diagnosticsSequence)
      setStatus('diagnostics-status', 'Could not read diagnostics. Try again.');
  } finally {
    if (sequence === diagnosticsSequence) $('update-diagnostics').disabled = false;
  }
}
$('diagnostics').addEventListener('toggle', loadDiagnostics);
$('update-diagnostics').addEventListener('click', loadDiagnostics);
$('monitoring').addEventListener('toggle', () => {
  if (!$('monitoring').open) $('diagnostics').open = false;
});
function detailBattery() {
  return state?.batteries.find((battery) => battery.id === detailId);
}
function renderDetailActions() {
  const battery = detailBattery();
  const unavailable =
    !battery ||
    battery.pending ||
    (detailReading?.pending && !detailError && detailLoadedAt >= loadedAt) ||
    detailMutations.has(detailId) ||
    document.body.classList.contains('offline');
  $('detail-refresh').disabled = unavailable || !state?.available;
  $('detail-rename').disabled = $('detail-refresh').disabled;
  $('detail-remove').disabled = unavailable;
}
function setConnection(online, text) {
  document.body.classList.toggle('offline', !online);
  if (!online) updateReadings();
  $('monitor-status').classList.toggle('online', online);
  if ($('connection').textContent !== text) {
    $('connection').textContent = text;
    const trigger = $('monitor-status').querySelector('summary');
    trigger.setAttribute(
      'aria-label',
      online ? 'Monitor connection status: online' : 'Monitor connection status: offline'
    );
    trigger.title = text;
  }
}
function render() {
  if (!state) return;
  const focused = document.activeElement?.dataset.focus;
  $('batteries').replaceChildren();
  if (!state.batteries.length)
    $('batteries').append(node('p', 'No batteries saved yet. Choose Add battery to find one.', 'muted'));
  for (const battery of state.batteries) {
    const card = node('article', undefined, 'card battery-card');
    const view = readingView(battery, loadedAt);
    const title = button(battery.name, () => showDetail(battery.id), `detail-${battery.id}`);
    title.className = 'name';
    title.setAttribute('aria-haspopup', 'dialog');
    if (battery.app_suffix) title.append(node('span', ` (${battery.app_suffix})`, 'suffix'));
    const soc = node('div', battery.has_sample ? String(battery.soc_pct) : '—', 'soc');
    if (battery.has_sample) soc.append(node('span', '%'));
    const readout = node('div', undefined, 'readout');
    const badge = node('span', undefined, 'badge');
    if (battery.activity === 'Charging') badge.classList.add('charging');
    if (battery.activity === 'Discharging') badge.classList.add('discharging');
    readout.append(badge);
    if (battery.has_sample) {
      const stats = node('span', undefined, 'stats');
      const estimate = node('span', undefined, 'card-estimate');
      stats.append(node('span', `${battery.current_a.toFixed(3)} A`, 'current'), estimate);
      readout.append(stats);
    }
    card.append(title, soc, readout, node('div', undefined, 'age'));
    updateCard(card, battery, view);
    if (view.failed) {
      const retained = battery.has_sample ? '. Showing the last good reading.' : '.';
      card.append(node('p', 'Read failed: ' + view.error + retained, 'battery-note error'));
    }
    if (battery.capacity_error)
      card.append(node('p', 'Saved capacity unavailable. Set it again over USB.', 'battery-note error'));
    $('batteries').append(card);
  }
  renderDetailActions();
  renderMonitoring();
  $('refresh').disabled = !state.available || !state.batteries.length;
  $('discover').disabled = !state.available || state.batteries.length >= state.capacity;
  $('scan').disabled = state.scan_pending;
  const active = state.operations.filter((job) => job.state === 'queued' || job.state === 'running');
  renderScanStatus(active);
  $('candidates').replaceChildren();
  for (const device of state.discovered) {
    const card = node('article', undefined, 'card candidate');
    card.append(node('h3', device.name || 'Unnamed battery'));
    card.append(node('p', `${device.address} · ${device.rssi} dBm`, 'muted'));
    const add = button(device.registered ? 'Already saved' : 'Add', () => edit(null, device));
    add.disabled =
      device.registered ||
      !device.connectable ||
      state.scan_pending ||
      state.batteries.length >= state.capacity;
    card.append(add);
    $('candidates').append(card);
  }
  const jobs = [...state.operations].sort((a, b) => b.id - a.id);
  $('jobs').replaceChildren();
  for (const job of jobs.slice(0, 10)) {
    const label =
      `${job.name || (job.kind === 'scan' ? 'Battery scan' : 'Battery')} · ${job.kind} · ${job.state}` +
      (job.error ? `: ${friendly(job.error)}` : '') +
      (job.attempts > 1 ? ` (${job.attempts} attempts)` : '');
    $('jobs').append(node('li', label, job.error ? 'error' : ''));
  }
  setStatus('activity-status', active.length ? `${active.length} pending` : '');
  if (state.error) setStatus('message', friendly(state.error));
  else if (state.ble_faulted)
    setStatus(
      'message',
      'Bluetooth cleanup is pending. Try Refresh all. If this persists, restart the ESP32.'
    );
  else {
    const failures = jobs.filter((job) => lastOperations.includes(job.id) && job.state === 'error');
    setStatus(
      'message',
      failures.map((job) => `${job.name || 'Operation'}: ${friendly(job.error)}`).join('; ')
    );
    if (failures.length) $('activity').open = true;
  }
  $('version').textContent =
    `Batdog ${state.firmware} · ${state.batteries.length}/${state.capacity} batteries saved`;
  if (focused) document.querySelector(`[data-focus="${focused}"]`)?.focus({ preventScroll: true });
}
function renderScanStatus(active) {
  const count = state.discovered.length;
  if (state.scan_pending) setStatus('scan-status', 'Scan queued or in progress…');
  else if (active.some((job) => job.kind === 'register'))
    setStatus('scan-status', 'Checking battery before saving…');
  else if (state.scan_generation)
    setStatus('scan-status', `${count} nearby ${count === 1 ? 'battery' : 'batteries'} found.`);
  else setStatus('scan-status', 'Start a scan to find nearby batteries.');
}
async function load(acknowledgement = '') {
  // A later poll may supersede the reload. Keep the acknowledgement until state catches up.
  if (acknowledgement) pendingAcknowledgement = acknowledgement;
  const sequence = ++loadSequence;
  const checkingRestart = reconnectAfter && performance.now() >= reconnectAfter;
  // A poll and a reload after a command can overlap. Only the latest request
  // can change the snapshot or its connection status.
  let result;
  try {
    result = await api('/api/state');
  } catch (_) {
    if (sequence !== loadSequence) return;
    setConnection(false, 'Monitor unreachable. Showing the last loaded readings; they may be out of date.');
    if (pendingAcknowledgement)
      setStatus('message', pendingAcknowledgement + ' Could not reload the dashboard.');
    renderDetailActions();
    renderMonitoring();
    return;
  }
  if (sequence !== loadSequence) return;
  pendingAcknowledgement = '';
  if (result.uptime_ms < state?.uptime_ms) $('diagnostics').open = false;
  state = result;
  loadedAt = performance.now();
  if (checkingRestart) {
    restarting = false;
    reconnectAfter = 0;
    lastOperations = [];
    setStatus('restart-message', 'Monitor online.');
  }
  setConnection(true, 'Connected to monitor');
  render();
  if (firstLoad) {
    firstLoad = false;
    // Scheduled mode owns freshness. Off retains the original one-time page
    // freshness request; ordinary state polling never starts battery reads.
    if (!state.monitoring?.enabled && state.available && state.batteries.length) {
      try {
        const refreshed = await api('/api/refresh', { only_stale: true });
        if (sequence === loadSequence) lastOperations = refreshed.operations || [];
      } catch (error) {
        if (sequence === loadSequence) setStatus('message', error.message || 'Could not request a refresh.');
      }
    }
  }
  if (sequence === loadSequence && detailId && $('detail').open) {
    if (detailBattery()) await loadDetail(detailId);
    else {
      detailError = 'Battery is no longer saved.';
      updateDetail();
    }
  }
}
async function poll() {
  try {
    await load();
  } finally {
    const busy = state?.operations.some((job) => job.state === 'queued' || job.state === 'running');
    setTimeout(poll, busy ? 1000 : 5000);
  }
}
// Acknowledgement belongs to the POST. Callers can update the UI before reloading state.
async function submit(path, body, onError = (text) => setStatus('message', text)) {
  try {
    const result = await api(path, body);
    if (path !== '/api/settings')
      lastOperations = result.operations || (result.operation ? [result.operation] : []);
    return true;
  } catch (error) {
    onError(error.message || 'Request failed. Try again.');
    return false;
  }
}
function edit(battery, device) {
  editorContext = battery ? { battery } : { device, scan_generation: state.scan_generation };
  $('edit-title').textContent = battery ? 'Rename battery' : 'Add battery';
  $('edit-identity').textContent = battery?.address || device.address;
  $('name').value = battery?.name || device.name || 'Battery';
  $('suffix').value = battery?.app_suffix || '';
  $('edit-error').textContent = '';
  $('editor').showModal();
  $('name').focus();
}
$('edit-form').addEventListener('submit', async (event) => {
  event.preventDefault();
  const name = $('name').value.trim(),
    suffix = $('suffix').value.trim();
  if (!name || new TextEncoder().encode(name).length > 48 || new TextEncoder().encode(suffix).length > 16) {
    $('edit-error').textContent = 'Use a name up to 48 UTF-8 bytes and a suffix up to 16 bytes.';
    return;
  }
  const context = editorContext;
  const body = { name, app_suffix: suffix };
  const path = context.battery ? `/api/batteries/${context.battery.id}/rename` : '/api/register';
  if (context.device)
    Object.assign(body, {
      address: context.device.address,
      address_type: context.device.address_type,
      scan_generation: context.scan_generation,
    });
  $('edit-save').disabled = true;
  try {
    if (!(await submit(path, body, (text) => setStatus('edit-error', text)))) return;
    $('editor').close();
    await load(context.device ? 'Registration accepted.' : 'Battery saved.');
  } finally {
    $('edit-save').disabled = false;
  }
});
async function showDetail(id) {
  detailId = id;
  detailReading = null;
  detailError = '';
  $('analytics-values').replaceChildren();
  $('estimate-note').textContent = '';
  $('chart-note').textContent = 'Loading history…';
  $('detail-title').textContent = detailBattery()?.name || 'Battery details';
  $('attributes').replaceChildren();
  $('detail-status').textContent = 'Loading…';
  $('detail-error').textContent = '';
  renderDetailActions();
  $('detail').showModal();
  drawChart();
  $('detail').scrollTop = 0;
  await loadDetail(id);
}
async function loadDetail(id) {
  const sequence = ++detailLoadSequence;
  let battery;
  try {
    battery = await api(`/api/batteries/${id}`);
  } catch (_) {
    if (sequence === detailLoadSequence && detailId === id && $('detail').open && detailBattery()) {
      detailError = 'Could not load details.';
      updateDetail();
      renderDetailActions();
    }
    return;
  }
  if (sequence !== detailLoadSequence || detailId !== id || !$('detail').open || !detailBattery()) return;
  $('detail-title').textContent = battery.name;
  detailReading = battery;
  detailLoadedAt = performance.now();
  detailError = '';
  const view = readingView(battery, detailLoadedAt);
  renderAnalytics(battery, view);
  const labels = [
    ['address', 'Bluetooth address'],
    ['address_type', 'Address type'],
    ['advertised_name', 'Advertised name'],
    ['app_suffix', 'App serial suffix'],
    ['activity', 'Activity'],
    ['soc_pct', 'State of charge', '%'],
    ['voltage_v', 'Pack voltage', 'V'],
    ['current_a', 'Signed current', 'A'],
    ['cells_v', 'Cell voltages', 'V'],
    ['temperature_slots_raw_c', 'Temperature slots (raw)', '°C'],
    ['remaining_ah', 'Remaining capacity (provisional)', 'Ah'],
    ['reported_capacity_ah', 'Reported capacity (provisional)', 'Ah'],
    ['cycles', 'Cycles'],
    ['soh_raw', 'Health (raw)'],
    ['protection_raw', 'Protection flags (raw)'],
    ['balancing_raw', 'Balancing (raw)'],
    ['heater_raw', 'Heater (raw)'],
  ];
  $('attributes').replaceChildren();
  for (const [key, label, unit] of labels) {
    const value = battery[key];
    const formatted =
      value === undefined || value === null
        ? 'Unknown'
        : Array.isArray(value)
          ? value.join(', ')
          : String(value || (value === 0 ? 0 : '—'));
    const term = node('dt', label);
    const output = node('dd', formatted + (unit && value !== undefined && value !== null ? ' ' + unit : ''));
    if (key === 'current_a') output.className = 'detail-current';
    $('attributes').append(term, output);
  }
  updateDetail(view);
  renderDetailActions();
}
function updateDetail(view) {
  if (!$('detail').open) return;
  if (detailError) setStatus('detail-status', detailError);
  const battery = detailReading;
  if (!battery) return;
  view ??= readingView(battery, detailLoadedAt, !!detailError);
  if (!detailError) {
    const last =
      battery.last_attempt_age_ms == null
        ? 'Not checked yet'
        : 'Last check ' +
          age(battery.last_attempt_age_ms + view.elapsed) +
          (view.failed ? ' · Failed' : ' · OK');
    setStatus(
      'detail-status',
      [
        document.body.classList.contains('offline') && pendingAcknowledgement,
        stamp(view, 'Last good reading'),
        last,
        view.next,
        view.failed ? 'Last read failed: ' + view.error : '',
        view.pending ? 'Refresh queued or in progress…' : '',
      ]
        .filter(Boolean)
        .join(' · ')
    );
  }
  const current = $('attributes').querySelector('.detail-current');
  const power = $('analytics-values').querySelector('.detail-power');
  const watts = powerWatts(battery);
  current.classList.toggle('charging', view.live && battery.activity === 'Charging');
  current.classList.toggle('discharging', view.live && battery.activity === 'Discharging');
  power.classList.toggle('charging', view.live && watts > 0);
  power.classList.toggle('discharging', view.live && watts < 0);
  if (battery.analytics) setStatus('detail-estimate', view.estimate || '—');
}
function powerWatts(battery) {
  return battery.has_sample && Number.isFinite(battery.voltage_v) && Number.isFinite(battery.current_a)
    ? Math.round(battery.voltage_v * battery.current_a * 10) / 10
    : null;
}
function renderAnalytics(battery, view) {
  const restoreHelpFocus = document.activeElement?.id === 'discharge-session-info';
  const stats = battery.analytics;
  $('analytics-values').replaceChildren();
  const add = (label, value, id) => {
    const term = node('dt', label);
    const output = node('dd', value);
    if (id) output.id = id;
    $('analytics-values').append(term, output);
    return term;
  };
  const power = powerWatts(battery);
  const term = node('dt', 'Power');
  term.title = 'Pack voltage × signed current. Positive = charging; negative = discharging.';
  const output = node('dd', 'Unknown', 'detail-power');
  if (Number.isFinite(power)) {
    output.textContent = `${power > 0 ? '+' : ''}${power.toFixed(1)} W`;
  }
  $('analytics-values').append(term, output);
  if (!stats) {
    $('chart-note').textContent = 'History unavailable.';
    $('estimate-note').textContent = '';
    drawChart();
    return;
  }
  const minimum = stats.minimum_soc_pct;
  const when = stats.minimum_unix_ms
    ? new Date(stats.minimum_unix_ms).toLocaleString()
    : age(stats.minimum_age_ms || 0);
  add('Lowest SOC since restart', minimum === null ? '—' : `${minimum}% · ${when}`);
  const sessionTerm = add(
    '',
    !stats.discharge_session
      ? '—'
      : `${stats.discharge_hours.toFixed(1)} h${stats.discharge_paused ? ' · paused' : ''}${stats.discharge_interrupted ? ' · gap excluded' : ''}`
  );
  const sessionLabel = node('span', 'Discharge session', 'session-label');
  const help = node('button', '?', 'help-trigger');
  help.id = 'discharge-session-info';
  help.type = 'button';
  help.setAttribute('aria-label', 'About discharge session');
  help.setAttribute('aria-describedby', 'discharge-session-help');
  help.addEventListener('click', () => help.focus({ preventScroll: true }));
  const explanation = node(
    'span',
    'Elapsed time since the first observed discharge, including idle time. Charging resets it. Prolonged gaps in readings are excluded.',
    'help-text'
  );
  explanation.id = 'discharge-session-help';
  explanation.setAttribute('role', 'tooltip');
  sessionLabel.append(help, explanation);
  sessionTerm.append(sessionLabel);
  add('Time to ' + (view.target || 'full / empty'), view.estimate || '—', 'detail-estimate');
  $('estimate-note').textContent =
    stats.nominal_capacity_ah === null
      ? 'Set the nominal capacity again over USB to restore time to full.'
      : `At the recent rate · ${stats.estimate_observations}/3 current readings · nominal capacity ${stats.nominal_capacity_ah} Ah. Capacity/current remain provisional; charging may slow near full.`;
  if (restoreHelpFocus) help.focus({ preventScroll: true });
  drawChart();
}
function drawChart() {
  const canvas = $('soc-chart'),
    width = canvas.clientWidth;
  if (!width) return;
  const height = 170,
    ratio = window.devicePixelRatio || 1;
  canvas.width = Math.round(width * ratio);
  canvas.height = Math.round(height * ratio);
  const ctx = canvas.getContext('2d');
  ctx.scale(ratio, ratio);
  const colors = getComputedStyle(document.documentElement),
    ink = colors.getPropertyValue('--muted').trim();
  const left = 36,
    right = width - 8,
    top = 10,
    bottom = height - 26;
  ctx.font = '11px system-ui';
  ctx.lineWidth = 1;
  for (const soc of [0, 50, 100]) {
    const y = bottom - (soc / 100) * (bottom - top);
    ctx.strokeStyle = colors.getPropertyValue('--line').trim();
    ctx.beginPath();
    ctx.moveTo(left, y);
    ctx.lineTo(right, y);
    ctx.stroke();
    ctx.fillStyle = ink;
    ctx.textAlign = 'right';
    ctx.fillText(soc + '%', left - 5, y + 4);
  }
  ctx.textAlign = 'left';
  ctx.fillText('24h ago', left, height - 6);
  ctx.textAlign = 'center';
  ctx.fillText('12h ago', (left + right) / 2, height - 6);
  ctx.textAlign = 'right';
  ctx.fillText('Now', right, height - 6);
  const history = detailReading?.analytics?.history;
  if (!history || !/^[0-9a-f]{288}$/i.test(history.soc_hex)) {
    canvas.setAttribute('aria-label', 'SOC history; no readings yet');
    return;
  }
  let previous = null,
    count = 0;
  ctx.strokeStyle = colors.getPropertyValue('--accent').trim();
  ctx.fillStyle = ctx.strokeStyle;
  ctx.lineWidth = 2;
  for (let i = 0; i < 144; i++) {
    const soc = parseInt(history.soc_hex.slice(i * 2, i * 2 + 2), 16);
    if (soc > 100) {
      previous = null;
      continue;
    }
    const ageMs = (143 - i) * history.slot_ms + history.end_age_ms;
    const x = right - (ageMs / 86400000) * (right - left),
      y = bottom - (soc / 100) * (bottom - top);
    if (previous) {
      ctx.beginPath();
      ctx.moveTo(...previous);
      ctx.lineTo(x, y);
      ctx.stroke();
    }
    ctx.beginPath();
    ctx.arc(x, y, 2, 0, Math.PI * 2);
    ctx.fill();
    previous = [x, y];
    count++;
  }
  const description = `${count} ten-minute slots with readings. Gaps indicate no recorded sample. History resets when the monitor restarts.`;
  $('chart-note').textContent = description;
  canvas.setAttribute('aria-label', `SOC over the last 24 hours. ${description}`);
}
new ResizeObserver(() => {
  if ($('detail').open) drawChart();
}).observe($('soc-chart'));
window.matchMedia('(prefers-color-scheme: dark)').addEventListener('change', drawChart);
async function mutateDetail(operation) {
  const id = detailId;
  if (!id || detailMutations.has(id)) return;
  detailMutations.add(id);
  $('detail-error').textContent = '';
  renderDetailActions();
  try {
    const accepted = await submit(`/api/batteries/${id}/${operation}`, {}, (text) => {
      if (detailId === id && $('detail').open) $('detail-error').textContent = text;
      else setStatus('message', text);
    });
    if (!accepted) return;
    await load(operation === 'remove' ? 'Battery removed.' : 'Refresh accepted.');
    if (operation === 'remove' && detailId === id) $('detail').close();
  } finally {
    detailMutations.delete(id);
    renderDetailActions();
  }
}
async function scan() {
  setStatus('scan-status', 'Starting scan…');
  if (!(await submit('/api/scan', {}, (text) => setStatus('scan-status', `Could not start scan. ${text}`))))
    return;
  setStatus('scan-status', 'Scan accepted. Waiting for results…');
  await load();
}
for (let minutes = 0; minutes <= 60; minutes++) {
  const option = node('option', minutes ? `Every ${minutes} ${minutes === 1 ? 'minute' : 'minutes'}` : 'Off');
  option.value = String(minutes);
  $('interval').append(option);
}
$('interval').addEventListener('change', () => {
  intervalDirty = true;
  setStatus('monitoring-message', '');
  renderMonitoring();
});
$('monitoring-form').addEventListener('submit', async (event) => {
  event.preventDefault();
  if (savingInterval || (!intervalDirty && !state?.monitoring?.interval_error)) return;
  const interval = Number($('interval').value);
  savingInterval = true;
  renderMonitoring();
  try {
    const saved = await submit('/api/settings', { interval_minutes: interval }, (text) =>
      setStatus('monitoring-message', text)
    );
    if (!saved) return;
    intervalDirty = false;
    state.monitoring = { enabled: interval > 0, interval_minutes: interval };
    setStatus(
      'monitoring-message',
      interval ? `Saved: checks every ${interval} min.` : 'Saved: automatic checks off.'
    );
    await load();
  } finally {
    savingInterval = false;
    renderMonitoring();
  }
});
$('restart').addEventListener('click', async () => {
  if (
    restarting ||
    !confirm('Restart the monitor? This clears readings and history. Saved batteries and settings are kept.')
  )
    return;
  restarting = true;
  renderMonitoring();
  setStatus('restart-message', 'Requesting restart…');
  try {
    await api('/api/restart', { confirm: true });
    $('diagnostics').open = false;
    // Allow the delayed reboot to begin before trusting another state poll.
    reconnectAfter = performance.now() + 2000;
    setStatus('restart-message', 'Restart accepted. Waiting for the monitor…');
  } catch (error) {
    restarting = false;
    setStatus('restart-message', error.message || 'Could not confirm restart.');
    renderMonitoring();
  }
});
$('refresh').addEventListener('click', async () => {
  if (!(await submit('/api/refresh', {}))) return;
  await load('Refresh accepted.');
});
$('discover').addEventListener('click', () => {
  $('discovery').hidden = false;
  $('discover').setAttribute('aria-expanded', 'true');
  scan();
  $('discovery').scrollIntoView({ behavior: 'smooth', block: 'nearest' });
});
$('scan').addEventListener('click', scan);
$('hide-discovery').addEventListener('click', () => {
  $('discovery').hidden = true;
  $('discover').setAttribute('aria-expanded', 'false');
  $('discover').focus();
});
$('edit-cancel').addEventListener('click', () => $('editor').close());
$('detail-refresh').addEventListener('click', () => mutateDetail('refresh'));
$('detail-rename').addEventListener('click', () => {
  const battery = detailBattery();
  if (battery) edit(battery);
});
$('detail-remove').addEventListener('click', () => {
  const battery = detailBattery();
  if (battery && confirm(`Remove ${battery.name} from this monitor?`)) mutateDetail('remove');
});
$('detail-close').addEventListener('click', () => $('detail').close());
$('detail').addEventListener('close', () => {
  if ($('detail').open) return;
  const card = document.querySelector(`[data-focus="detail-${detailId}"]`);
  detailId = null;
  (card || $('batteries').querySelector('.name') || $('discover')).focus({ preventScroll: true });
});
function updateReadings() {
  if (!state) return;
  const cards = $('batteries').children;
  state.batteries.forEach((battery, i) => updateCard(cards[i], battery, readingView(battery, loadedAt)));
  updateDetail();
}
setInterval(updateReadings, 1000);
poll();
