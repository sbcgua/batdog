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
  loadSequence = 0,
  appliedSequence = 0;
let editorContext = null,
  detailId = null,
  lastOperations = [];
let intervalDirty = false,
  savingInterval = false;
let restarting = false,
  reconnectAfter = 0;
let detailLoadSequence = 0;
let detailReading = null;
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
function stamp(battery, label = 'Last good reading') {
  if (!battery.has_sample) return 'Not read yet';
  return `${label} ${age(battery.age_ms + performance.now() - loadedAt)}`;
}
function nextCheck(battery) {
  if (battery.pending) return 'Checking…';
  if (!state?.monitoring?.enabled) return 'Automatic checks off';
  if (battery.next_check_in_ms === null || battery.next_check_in_ms === undefined)
    return 'Next check pending';
  const ms = Math.max(0, battery.next_check_in_ms - (performance.now() - loadedAt));
  return ms <= 0
    ? 'Check due'
    : `Next in ${ms < 60000 ? Math.ceil(ms / 1000) + 's' : Math.ceil(ms / 60000) + 'm'}`;
}
function lastCheck(battery) {
  if (battery.last_attempt_age_ms === null || battery.last_attempt_age_ms === undefined)
    return 'Not checked yet';
  return `Last check ${age(battery.last_attempt_age_ms + performance.now() - loadedAt)} · ${battery.last_check_result === 'error' ? 'Failed' : 'OK'}`;
}
function readingStale(battery) {
  return (
    battery.stale ||
    (battery.has_sample && battery.age_ms + performance.now() - loadedAt > (state.stale_after_ms ?? 60000))
  );
}
function cardEstimate(battery) {
  if (
    !battery.has_sample ||
    readingStale(battery) ||
    document.body.classList.contains('offline') ||
    !Number.isFinite(battery.estimate_hours) ||
    battery.estimate_hours < 0
  )
    return '';
  const target =
    battery.estimate_target === 'full' ? 'full' : battery.estimate_target === 'empty' ? 'empty' : '';
  return target ? ` · ${battery.estimate_hours.toFixed(1)} h to ${target}` : '';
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
function detailBattery() {
  return state?.batteries.find((battery) => battery.id === detailId);
}
function renderDetailActions() {
  const battery = detailBattery();
  const unavailable =
    !battery ||
    battery.pending ||
    detailMutations.has(detailId) ||
    document.body.classList.contains('offline');
  $('detail-refresh').disabled = unavailable || !state?.available;
  $('detail-rename').disabled = $('detail-refresh').disabled;
  $('detail-remove').disabled = unavailable;
}
function setConnection(online, text) {
  document.body.classList.toggle('offline', !online);
  if (!online && detailReading) renderAnalytics(detailReading, true);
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
    const stale = readingStale(battery);
    card.classList.toggle('stale', stale);
    const title = button(battery.name, () => showDetail(battery.id), `detail-${battery.id}`);
    title.className = 'name';
    title.setAttribute('aria-haspopup', 'dialog');
    if (battery.app_suffix) title.append(node('span', ` (${battery.app_suffix})`, 'suffix'));
    const soc = node('div', battery.has_sample ? String(battery.soc_pct) : '—', 'soc');
    if (battery.has_sample) soc.append(node('span', '%'));
    const readout = node('div', undefined, 'readout');
    const badge = node(
      'span',
      battery.activity + (stale && battery.has_sample ? ' · last observed' : ''),
      'badge'
    );
    if (battery.activity === 'Charging') badge.classList.add('charging');
    if (battery.activity === 'Discharging') badge.classList.add('discharging');
    readout.append(badge);
    if (battery.has_sample) {
      const stats = node('span', undefined, 'stats');
      const estimate = node('span', cardEstimate(battery), 'card-estimate');
      estimate.dataset.estimate = battery.id;
      stats.append(node('span', `${battery.current_a.toFixed(3)} A`, 'current'), estimate);
      readout.append(stats);
    }
    const timestamp = node('div', undefined, 'age');
    const readingAge = node('span', stamp(battery, 'Read'));
    readingAge.dataset.age = battery.id;
    timestamp.append(readingAge);
    const next = node('span', ' · ' + nextCheck(battery));
    next.dataset.next = battery.id;
    timestamp.append(next);
    card.append(title, soc, readout, timestamp);
    if (battery.last_error) {
      const retained = battery.has_sample ? '. Showing the last good reading.' : '.';
      card.append(node('p', `Read failed: ${friendly(battery.last_error)}${retained}`, 'battery-note error'));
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
async function load() {
  const sequence = ++loadSequence;
  const checkingRestart = reconnectAfter && performance.now() >= reconnectAfter;
  const result = await api('/api/state');
  if (sequence < appliedSequence) return;
  appliedSequence = sequence;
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
      const refreshed = await api('/api/refresh', { only_stale: true });
      lastOperations = refreshed.operations || [];
    }
  }
  if (detailId && $('detail').open) {
    if (detailBattery()) await loadDetail(detailId);
    else $('detail-status').textContent = 'Battery is no longer saved.';
  }
}
async function poll() {
  try {
    await load();
  } catch (_) {
    setConnection(false, 'Monitor unreachable. Showing the last loaded readings; they may be out of date.');
    renderDetailActions();
    renderMonitoring();
  }
  const busy = state?.operations.some((job) => job.state === 'queued' || job.state === 'running');
  setTimeout(poll, busy ? 1000 : 5000);
}
async function mutate(path, body, onError = (text) => setStatus('message', text)) {
  try {
    const result = await api(path, body);
    lastOperations = result.operations || (result.operation ? [result.operation] : []);
    await load();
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
    const result = await api(path, body);
    lastOperations = result.operation ? [result.operation] : [];
    $('editor').close();
    await load();
  } catch (error) {
    $('edit-error').textContent = error.message || 'Could not save battery.';
  } finally {
    $('edit-save').disabled = false;
  }
});
async function showDetail(id) {
  detailId = id;
  detailReading = null;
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
      $('detail-status').textContent = 'Could not load details.';
      if (detailReading) renderAnalytics(detailReading, true);
    }
    return;
  }
  if (sequence !== detailLoadSequence || detailId !== id || !$('detail').open || !detailBattery()) return;
  $('detail-title').textContent = battery.name;
  detailReading = battery;
  renderAnalytics(battery);
  const readStatus = battery.last_error ? 'Last read failed: ' + friendly(battery.last_error) : '';
  const progress = battery.pending ? 'Refresh queued or in progress…' : '';
  $('detail-status').textContent = [
    stamp(battery),
    lastCheck(battery),
    nextCheck(battery),
    readStatus,
    progress,
  ]
    .filter(Boolean)
    .join(' · ');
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
    if (key === 'current_a') {
      output.className = 'detail-current';
      if (
        battery.has_sample &&
        !battery.stale &&
        Number.isFinite(value) &&
        ['Charging', 'Discharging'].includes(battery.activity)
      )
        output.classList.add(battery.activity.toLowerCase());
    }
    $('attributes').append(term, output);
  }
}
function renderAnalytics(battery, hideEstimate = false) {
  const restoreHelpFocus = document.activeElement?.id === 'discharge-session-info';
  const stats = battery.analytics;
  $('analytics-values').replaceChildren();
  const add = (label, value) => {
    const term = node('dt', label);
    $('analytics-values').append(term, node('dd', value));
    return term;
  };
  const power =
    battery.has_sample && Number.isFinite(battery.voltage_v) && Number.isFinite(battery.current_a)
      ? Math.round(battery.voltage_v * battery.current_a * 10) / 10
      : null;
  const term = node('dt', 'Power');
  term.title = 'Pack voltage × signed current. Positive = charging; negative = discharging.';
  const output = node('dd', 'Unknown', 'detail-power');
  if (Number.isFinite(power)) {
    output.textContent = `${power > 0 ? '+' : ''}${power.toFixed(1)} W`;
    if (!battery.stale && power !== 0) output.classList.add(power > 0 ? 'charging' : 'discharging');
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
  const target =
    stats.estimate_target === 'full'
      ? 'Time to full'
      : stats.estimate_target === 'empty'
        ? 'Time to empty'
        : 'Time to full / empty';
  add(target, hideEstimate || stats.estimate_hours === null ? '—' : `${stats.estimate_hours.toFixed(1)} h`);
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
    const success = await mutate(`/api/batteries/${id}/${operation}`, {}, (text) => {
      if (detailId === id && $('detail').open) $('detail-error').textContent = text;
      else setStatus('message', text);
    });
    if (success && operation === 'remove' && detailId === id) $('detail').close();
  } finally {
    detailMutations.delete(id);
    renderDetailActions();
  }
}
function scan() {
  setStatus('scan-status', 'Starting scan…');
  mutate('/api/scan', {}, (text) => setStatus('scan-status', `Could not start scan. ${text}`));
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
    await api('/api/settings', { interval_minutes: interval });
    intervalDirty = false;
    setStatus(
      'monitoring-message',
      interval ? `Saved: checks every ${interval} min.` : 'Saved: automatic checks off.'
    );
    await load();
  } catch (error) {
    setStatus('monitoring-message', error.message || 'Could not save interval.');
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
    // Allow the delayed reboot to begin before trusting another state poll.
    reconnectAfter = performance.now() + 2000;
    setStatus('restart-message', 'Restart accepted. Waiting for the monitor…');
  } catch (error) {
    restarting = false;
    setStatus('restart-message', error.message || 'Could not confirm restart.');
    renderMonitoring();
  }
});
$('refresh').addEventListener('click', () => mutate('/api/refresh', {}));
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
setInterval(() => {
  if (!state) return;
  for (const battery of state.batteries) {
    const element = document.querySelector(`[data-age="${battery.id}"]`);
    if (element) element.textContent = stamp(battery, 'Read');
    const next = document.querySelector(`[data-next="${battery.id}"]`);
    if (next) next.textContent = ' · ' + nextCheck(battery);
    const estimate = document.querySelector(`[data-estimate="${battery.id}"]`);
    if (estimate) estimate.textContent = cardEstimate(battery);
  }
}, 1000);
poll();
