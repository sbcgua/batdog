'use strict';
const $ = id => document.getElementById(id);
const node = (tag, text, className) => {
  const element = document.createElement(tag);
  if (text !== undefined) element.textContent = text;
  if (className) element.className = className;
  return element;
};
const friendly = text => String(text || '').replaceAll('_', ' ');
let state = null, loadedAt = 0, firstLoad = true, loadSequence = 0, appliedSequence = 0;
let editorContext = null, detailId = null, lastOperations = [];
async function api(path, body) {
  const controller = new AbortController();
  const timer = setTimeout(() => controller.abort(), 6000);
  try {
    const response = await fetch(path, {
      method: body === undefined ? 'GET' : 'POST', cache: 'no-store', signal: controller.signal,
      headers: body === undefined ? {} : {'Content-Type': 'application/json', 'X-Batdog-Request': '1'},
      body: body === undefined ? undefined : JSON.stringify(body)
    });
    const result = await response.json();
    if (!response.ok) throw new Error(friendly(result.error || `HTTP ${response.status}`));
    return result;
  } finally { clearTimeout(timer); }
}
function message(text, error = false) {
  $('message').textContent = text;
  $('message').classList.toggle('error', error);
}
function button(text, action, quiet = false, focus = '') {
  const result = node('button', text, quiet ? 'quiet' : '');
  result.type = 'button'; result.addEventListener('click', action);
  if (focus) result.dataset.focus = focus;
  return result;
}
function age(ms) {
  const seconds = Math.floor(ms / 1000);
  if (seconds < 60) return `${seconds}s ago`;
  if (seconds < 3600) return `${Math.floor(seconds / 60)}m ago`;
  return `${Math.floor(seconds / 3600)}h ago`;
}
function stamp(battery) {
  if (!battery.has_sample) return 'Not read yet';
  return `Last good reading ${age(battery.age_ms + performance.now() - loadedAt)}`;
}
function render() {
  if (!state) return;
  const focused = document.activeElement?.dataset.focus;
  $('batteries').replaceChildren();
  if (!state.batteries.length) $('batteries').append(node('p', 'No batteries saved yet. Choose Add battery to find one.', 'muted'));
  for (const battery of state.batteries) {
    const card = node('article', undefined, 'card');
    const stale = battery.stale || battery.has_sample && battery.age_ms > 60000;
    card.classList.toggle('stale', stale);
    const title = button(battery.name, () => showDetail(battery.id), false, `detail-${battery.id}`);
    title.className = 'name'; card.append(title);
    if (battery.app_suffix) card.append(node('p', `App serial ends ${battery.app_suffix}`, 'muted'));
    card.append(node('div', battery.has_sample ? `${battery.soc_pct}%` : '—', 'soc'));
    card.append(node('span', battery.activity + (stale && battery.has_sample ? ' · last observed' : ''), 'badge'));
    if (battery.has_sample) card.append(node('p', `${battery.voltage_v.toFixed(3)} V · ${battery.current_a.toFixed(3)} A`));
    const timestamp = node('p', stamp(battery), 'muted'); timestamp.dataset.age = battery.id;
    card.append(timestamp);
    if (battery.last_error) card.append(node('p', `Read failed: ${friendly(battery.last_error)}. ${battery.has_sample ? 'Showing the last good reading.' : ''}`, 'error'));
    if (battery.pending) card.append(node('p', 'Refresh queued or in progress…', 'muted'));
    const actions = node('div', undefined, 'actions');
    const refresh = button('Refresh', () => mutate(`/api/batteries/${battery.id}/refresh`, {}), false, `refresh-${battery.id}`);
    refresh.disabled = battery.pending || !state.available;
    const rename = button('Rename', () => edit(battery), true, `rename-${battery.id}`);
    const remove = button('Remove', () => {
      if (confirm(`Remove ${battery.name} from this monitor?`)) mutate(`/api/batteries/${battery.id}/remove`, {});
    }, true, `remove-${battery.id}`);
    remove.disabled = battery.pending; remove.classList.add('danger');
    rename.disabled = remove.disabled || !state.available;
    actions.append(refresh, rename, remove); card.append(actions); $('batteries').append(card);
  }
  $('refresh').disabled = !state.available || !state.batteries.length;
  $('discover').disabled = !state.available || state.batteries.length >= state.capacity;
  $('scan').disabled = state.scan_pending;
  $('scan-status').textContent = state.scan_pending ? 'Scanning or waiting for the current battery read…' :
    state.scan_generation ? `${state.discovered.length} likely battery devices found. Select one to verify and add.` : 'Start a scan to find nearby batteries.';
  $('candidates').replaceChildren();
  for (const device of state.discovered) {
    const card = node('article', undefined, 'card');
    card.append(node('h3', device.name || 'Unnamed battery'));
    card.append(node('p', `${device.address} · ${device.rssi} dBm`, 'muted'));
    const add = button(device.registered ? 'Already saved' : 'Add', () => edit(null, device));
    add.disabled = device.registered || !device.connectable || state.scan_pending || state.batteries.length >= state.capacity;
    card.append(add); $('candidates').append(card);
  }
  const jobs = [...state.operations].sort((a, b) => b.id - a.id);
  $('jobs').replaceChildren();
  for (const job of jobs.slice(0, 10)) {
    const label = `${job.name || (job.kind === 'scan' ? 'Battery scan' : 'Battery')} · ${job.kind} · ${job.state}` +
      (job.error ? `: ${friendly(job.error)}` : '') + (job.attempts > 1 ? ` (${job.attempts} attempts)` : '');
    $('jobs').append(node('li', label, job.error ? 'error' : ''));
  }
  const active = jobs.filter(job => job.state === 'queued' || job.state === 'running');
  if (state.error) message(friendly(state.error), true);
  else if (state.ble_faulted) message('Bluetooth cleanup failed. Restart the ESP32 to recover.', true);
  else if (active.length) message(`${active.length} operation${active.length === 1 ? '' : 's'} queued or in progress. Readings update as each completes.`);
  else {
    const failures = jobs.filter(job => lastOperations.includes(job.id) && job.state === 'error');
    if (failures.length) { message(failures.map(job => `${job.name || 'Operation'}: ${friendly(job.error)}`).join('; '), true); $('activity').open = true; }
    else message('');
  }
  $('version').textContent = `Batdog ${state.firmware} · ${state.batteries.length}/${state.capacity} batteries saved`;
  if (focused) document.querySelector(`[data-focus="${focused}"]`)?.focus({preventScroll: true});
}
async function load() {
  const sequence = ++loadSequence;
  const result = await api('/api/state');
  if (sequence < appliedSequence) return;
  appliedSequence = sequence; state = result; loadedAt = performance.now();
  document.body.classList.remove('offline');
  $('connection').textContent = 'Connected to monitor';
  render();
  if (firstLoad) {
    firstLoad = false;
    if (state.available && state.batteries.length) {
      const refreshed = await api('/api/refresh', {only_stale: true});
      lastOperations = refreshed.operations || [];
    }
  }
  if (detailId && $('detail').open) await loadDetail(detailId);
}
async function poll() {
  try { await load(); }
  catch (_) { document.body.classList.add('offline'); $('connection').textContent = 'Monitor unreachable. Showing the last loaded readings; they may be out of date.'; }
  const busy = state?.operations.some(job => job.state === 'queued' || job.state === 'running');
  setTimeout(poll, busy ? 1000 : 5000);
}
async function mutate(path, body) {
  try {
    const result = await api(path, body);
    lastOperations = result.operations || (result.operation ? [result.operation] : []);
    await load();
    return true;
  } catch (error) { message(error.message || 'Request failed. Try again.', true); return false; }
}
function edit(battery, device) {
  editorContext = battery ? {battery} : {device, scan_generation: state.scan_generation};
  $('edit-title').textContent = battery ? 'Rename battery' : 'Add battery';
  $('edit-identity').textContent = battery?.address || device.address;
  $('name').value = battery?.name || device.name || 'Battery';
  $('suffix').value = battery?.app_suffix || '';
  $('edit-error').textContent = '';
  $('editor').showModal(); $('name').focus();
}
$('edit-form').addEventListener('submit', async event => {
  event.preventDefault();
  const name = $('name').value.trim(), suffix = $('suffix').value.trim();
  if (!name || new TextEncoder().encode(name).length > 48 || new TextEncoder().encode(suffix).length > 16) {
    $('edit-error').textContent = 'Use a name up to 48 UTF-8 bytes and a suffix up to 16 bytes.'; return;
  }
  const context = editorContext;
  const body = {name, app_suffix: suffix};
  const path = context.battery ? `/api/batteries/${context.battery.id}/rename` : '/api/register';
  if (context.device) Object.assign(body, {address: context.device.address, address_type: context.device.address_type, scan_generation: context.scan_generation});
  $('edit-save').disabled = true;
  try {
    const result = await api(path, body);
    lastOperations = result.operation ? [result.operation] : [];
    $('editor').close(); await load();
  } catch (error) { $('edit-error').textContent = error.message || 'Could not save battery.'; }
  finally { $('edit-save').disabled = false; }
});
async function showDetail(id) {
  detailId = id; $('detail-title').textContent = 'Battery details'; $('attributes').replaceChildren();
  $('detail-status').textContent = 'Loading…'; $('detail').showModal();
  try { await loadDetail(id); } catch (_) { $('detail-status').textContent = 'Could not load details.'; }
}
async function loadDetail(id) {
  const battery = await api(`/api/batteries/${id}`);
  if (detailId !== id || !$('detail').open) return;
  $('detail-title').textContent = battery.name;
  $('detail-status').textContent = `${stamp(battery)}${battery.last_error ? ' · last read failed: ' + friendly(battery.last_error) : ''}`;
  const labels = [
    ['address', 'Bluetooth address'], ['address_type', 'Address type'], ['advertised_name', 'Advertised name'], ['app_suffix', 'App serial suffix'],
    ['activity', 'Activity'], ['soc_pct', 'State of charge', '%'], ['voltage_v', 'Pack voltage', 'V'], ['current_a', 'Signed current', 'A'],
    ['cells_v', 'Cell voltages', 'V'], ['temperature_slots_raw_c', 'Temperature slots (raw)', '°C'],
    ['remaining_ah', 'Remaining capacity (provisional)', 'Ah'], ['reported_capacity_ah', 'Reported capacity (provisional)', 'Ah'],
    ['cycles', 'Cycles'], ['soh_raw', 'Health (raw)'], ['protection_raw', 'Protection flags (raw)'], ['balancing_raw', 'Balancing (raw)'], ['heater_raw', 'Heater (raw)']
  ];
  $('attributes').replaceChildren();
  for (const [key, label, unit] of labels) {
    const value = battery[key];
    const formatted = value === undefined || value === null ? 'Unknown' : Array.isArray(value) ? value.join(', ') : String(value || (value === 0 ? 0 : '—'));
    $('attributes').append(node('dt', label), node('dd', formatted + (unit && value !== undefined && value !== null ? ' ' + unit : '')));
  }
}
$('refresh').addEventListener('click', () => mutate('/api/refresh', {}));
$('discover').addEventListener('click', () => { $('discovery').hidden = false; mutate('/api/scan', {}); $('discovery').scrollIntoView({behavior: 'smooth'}); });
$('scan').addEventListener('click', () => mutate('/api/scan', {}));
$('hide-discovery').addEventListener('click', () => { $('discovery').hidden = true; });
$('edit-cancel').addEventListener('click', () => $('editor').close());
$('detail-close').addEventListener('click', () => $('detail').close());
$('detail').addEventListener('close', () => { detailId = null; });
setInterval(() => {
  if (!state) return;
  for (const battery of state.batteries) {
    const element = document.querySelector(`[data-age="${battery.id}"]`);
    if (element) element.textContent = stamp(battery);
  }
}, 1000);
poll();
