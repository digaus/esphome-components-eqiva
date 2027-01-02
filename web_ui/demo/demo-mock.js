/* Simulated ESPHome web_server (version 3) for the web UI demo (web_ui/demo/index.html) and the dev tools.
   Loaded as a classic script before eqiva-ui.js, it replaces window.EventSource, window.fetch and
   window.XMLHttpRequest for every URL: the UI gets the SSE stream ("ping", "state" with the entity names of
   table N in eqiva-ui.js, "log"), its POST commands and the firmware upload are answered here. Never part of
   the firmware (no js_include references it) and it never calls the network: the original fetch /
   EventSource / XMLHttpRequest are not kept, unknown requests are answered locally (404 / onerror).
   Query parameters of the page:
     set=<sets joined by +>  entity sets; absent: finger+fw+homekit+demo, empty (set=): none
       finger    fingerprint_grow device (fingerprint.yaml): 3 fingers, 2 of them named, and the access entries
                 of eqiva_access (example_web_ui.yaml pairs them): finger:1 Permanent, finger:2 Timed,
                 finger:3 Blocked (fingers only: the web UI edits no other keys; the mock accepts any key)
       fw        ota platforms web_server (upload, ping "ota": true) and http_request ("Firmware URL")
       homekit   component homekit_lock: QR code for Apple Home (mode "hkpaired": already added) and its options
       matter    Matter: QR code, open for pairing, and its options
       demo      title "Front Door", no "Write timeout" warning in the log stream (it would show a toast)
       live      like demo, title "Demo" (the public live demo)
       noshelly  YAML without the shelly_dw component
       nomac     shelly_dw configured, no sensor MAC set
       minimal   a plain lock YAML: no administration, door sensor, night lock or log
     mode=<test mode>         one of
       noread      "Read User Program" is never answered
       slowsave    "Save User Program" is never answered (no read-back)
       nolog       "Read Log" / "Show Log" publish no pages
       skippage    the first log output loses page 0 (like web_server coalescing)
       relockfail  the lock ignores auto-relock mode/program, mount options, rename and user rights (no read-back)
       dropfirst   the first select set and the first "Show Log" press get no HTTP response ("Load failed")
       unpaired    no user key / id: the UI opens its setup wizard; "Pair" completes within ~3 s
       pairnoscan  like unpaired, but the lock is never found
       fpmatch     an unnamed finger (ID 5) is recognised 3 s after connecting
       fpdenied    finger 3 (Blocked) is recognised 3 s after connecting and refused by its access entry
       fpfail      enrolling a finger fails after the last scan
       fwbusy      the firmware upload is refused as busy
       fwnolog     the update from "Firmware URL" writes no log lines
       hkpaired    (set homekit) the lock is already in Apple Home
     stream=<seconds>         the stream drops after this time (tests reconnects); default 0 = never
     shot=<name>              screenshot step of web_ui/dev/shots.js (not read here)
   window.__mockPosts lists "<METHOD> <url>" of every command (POST) the page sent. */
(() => {
'use strict';

/* ---------- Configuration from the page URL ---------- */
const query = new URLSearchParams(location.search);
// "+" in a query decodes to a space: accept "+", space and "," as separators.
const words = (v) => (v || '').split(/[+ ,]/).filter(Boolean);
const SET_NAMES = ['noshelly', 'nomac', 'minimal', 'finger', 'fw', 'homekit', 'matter', 'demo', 'live'];
const MODE_NAMES = ['noread', 'slowsave', 'nolog', 'skippage', 'relockfail', 'dropfirst', 'unpaired', 'pairnoscan',
  'fpmatch', 'fpdenied', 'fpfail', 'fwbusy', 'fwnolog', 'hkpaired'];
const SETS = new Set(query.has('set') ? words(query.get('set')).filter((s) => {
  if (SET_NAMES.includes(s)) return true;
  console.warn(`demo-mock: unknown set "${s}" ignored`);
  return false;
}) : ['finger', 'fw', 'homekit', 'demo']);
if (SETS.has('live')) SETS.add('demo');
let MODE = query.get('mode') || '';
if (MODE && !MODE_NAMES.includes(MODE)) { console.warn(`demo-mock: unknown mode "${MODE}" ignored`); MODE = ''; }
const STREAM_SECONDS = Math.max(0, parseInt(query.get('stream'), 10) || 0);

/* ---------- Device state ---------- */
const UPTIME = 3 * 86400 + 4 * 3600;
let BOOT = Date.now() - UPTIME * 1000;   // a restart (firmware update) sets it to the end of the down time
const up = () => Math.max(0, Math.floor((Date.now() - BOOT) / 1000));

// [id, value, state]; state null: the listing sends the value as state (like ESPHome for text entities).
let STATES = [
  ['text_sensor/Lock State', 'LOCKED', 'LOCKED'],
  ['text_sensor/Low Battery', 'false', 'false'],
  ['text_sensor/Lock BLE State', 'ESTABLISHED', 'ESTABLISHED'],
  ['text_sensor/Current User ID', '3', '3'],
  ['text_sensor/ESP Rights', 'ADMIN', 'ADMIN'],
  ['text_sensor/Users', '0:Alex iPhone(A), 1:Robin(P), 2:Cleaning(T), 3:ESP Door(A), 6:Guest Card(B)', null],
  ['text_sensor/Auto-Relock Program', '22:00-06:00', null],
  ['sensor/Lock Status Uptime', UPTIME - 140, 'x s'],
  ['sensor/Uptime Sensor', UPTIME, 'x s'],
  ['binary_sensor/Status', false, 'OFF'],
  ['sensor/Shelly Battery', 96, '96 %'],
  ['binary_sensor/Night Lock Active', false, 'OFF'],
  ['switch/Night Lock', true, 'ON'],
  ['time/Night Lock From', '22:00:00', '22:00:00'],
  ['time/Night Lock Until', '06:00:00', '06:00:00'],
  ['select/Auto-Relock Mode', 'Program', 'Program'],
  ['time/Auto-Relock From', '22:00:00', '22:00:00'],
  ['time/Auto-Relock Until', '06:00:00', '06:00:00'],
  ['text/Mac Address', '00:1A:22:12:34:56', null],
  ['number/User ID', '3', '3'],   // ESPHome sends number values as text
  ['text/User Key', '0123456789abcdef0123456789abcdef', null],
  ['text/Pairing Card Key', '', null],
  ['select/Close Direction', 'Left', 'Left'],
  ['select/Key Position', 'Vertical', 'Vertical'],
  ['select/Turns', '2', '2'],
  ['text_sensor/Mount Options', 'LEFT,VERTICAL,2', null],
  ['text_sensor/User Program', '2: Tu,Fr 0800-1200', null],
  ['text/User Program Text', '', null],
  ['text_sensor/Lock Log', '1:2401010800AL;end', null],   // listing repeats only the last page
  ['text_sensor/Last Log Entry', '2026-12-12 18:30 ESP Door: unlock', null],
  ['text/Shelly MAC', '3C:2E:F5:12:34:56', null],
  ['number/Night Lock Delay', '30', '30'],
  ['switch/Log Auto Read', false, 'OFF'],
  // administration inputs and buttons: ESPHome lists them too (buttons without a state)
  ['number/Admin User Slot', '0', '0'],
  ['text/New User Name', '', null],
  ['select/New User Rights', 'Permanent', 'Permanent'],
  ['switch/Confirm Remove User', false, 'OFF'],
].concat(['Request Status', 'Connect', 'Disconnect', 'Pair', 'Save', 'Refresh Users', 'Rename User', 'Set User Rights',
  'Remove User', 'Refresh Auto-Relock Program', 'Save Auto-Relock Program', 'Read User Program', 'Save User Program',
  'Read Log', 'Show Log', 'Reset Lock Connection'].map((b) => ['button/' + b, null, null]));

// Lock log, newest first: user/key/button/auto sources, refused (!), failed (x), one without date.
// Timestamps relative to the page load, "yyMMddHHmm" in local time.
const pad = (n) => String(n).padStart(2, '0');
const stamp = (days, hours, minutes) => {
  const d = new Date();
  d.setDate(d.getDate() - days); d.setHours(d.getHours() - hours); d.setMinutes(d.getMinutes() - minutes);
  return pad(d.getFullYear() % 100) + pad(d.getMonth() + 1) + pad(d.getDate()) + pad(d.getHours()) + pad(d.getMinutes());
};
const LOG_ENTRIES = [
  stamp(0, 0, 5) + '3U', stamp(0, 0, 50) + 'KL',
  stamp(0, 3, 0) + '0O', stamp(1, 1, 0) + 'AL',
  stamp(1, 2, 0) + '2U!', stamp(2, 0, 0) + 'BL',
  stamp(3, 0, 0) + '6Ux', stamp(5, 0, 0) + '0L',
  stamp(9, 0, 0) + '3U', '----------KL', stamp(40, 0, 0) + 'AL',
  stamp(60, 0, 0) + '1U', stamp(400, 0, 0) + '0L',
];
const LOG_PAGES = ['0:' + LOG_ENTRIES.slice(0, 10).join(','), '1:' + LOG_ENTRIES.slice(10).join(',') + ';end'];

if (MODE === 'unpaired' || MODE === 'pairnoscan') {   // no user key / id yet: the UI opens its setup wizard
  STATES = STATES.map(([i, v, st]) => [i,
    i === 'text/User Key' ? '' : i === 'number/User ID' ? 'nan' : v,
    i === 'text/User Key' ? '' : i === 'number/User ID' ? 'NA' : st]);
}
if (SETS.has('noshelly')) {   // YAML without the shelly_dw component
  STATES = STATES.filter(([i]) => !['text/Shelly MAC', 'binary_sensor/Status', 'sensor/Shelly Battery'].includes(i));
}
if (SETS.has('nomac')) {   // shelly_dw configured, no sensor MAC set
  STATES = STATES.map(([i, v, st]) => [i, i === 'text/Shelly MAC' ? '' : v, st]);
}
if (SETS.has('minimal')) {   // a plain lock YAML: no administration, door sensor, night lock or log
  const KEEP = ['text_sensor/Lock State', 'text_sensor/Low Battery', 'text_sensor/Lock BLE State', 'sensor/Uptime Sensor',
    'text/Mac Address', 'number/User ID', 'text/User Key', 'text/Pairing Card Key', 'button/Pair',
    'button/Connect', 'button/Disconnect', 'button/Request Status', 'sensor/Lock Status Uptime'];
  STATES = STATES.filter(([i]) => KEEP.includes(i));
}
// Access entries (eqiva_access) in slot order: [key, rights letter, program as the component formats it].
// A removed entry frees its slot, a new key takes the first free one (max_entries: 20 like the example YAML).
const ACCESS_SLOTS = 20;
const ACCESS = [['finger:1', 'P', 'none'], ['finger:2', 'T', 'Mo-Fr 0700-1800'], ['finger:3', 'B', 'none']];
const accessList = () => ACCESS.filter(Boolean).map(([k, l]) => `${k}=${l}`).join(';');
if (SETS.has('finger')) {   // fingerprint_grow device (fingerprint.yaml): 3 fingers, 2 of them named
  STATES = STATES.concat([
    ['text_sensor/Finger Event', 'ready', 'ready'], ['text/Finger Names', '1:Alex;2:Kim', null],
    ['sensor/Fingerprint Count', 3, '3'], ['sensor/Fingerprint Capacity', 200, '200'],
    ['sensor/Fingerprint Security Level', 3, '3'], ['sensor/Fingerprint Last Finger ID', 2, '2'],
    ['sensor/Fingerprint Last Confidence', 140, '140'], ['number/Finger ID', '0', '0'], ['number/Num Scans', '3', '3'],
    ['select/State', 'ALWAYS_OFF', 'ALWAYS_OFF'], ['select/Color', 'BLUE', 'BLUE'],
    // eqiva_access: "Access Program" holds the last read entry, "Access Event" the last decision
    ['text_sensor/Access Entries', accessList(), null], ['text_sensor/Access Program', 'finger:2=T: Mo-Fr 0700-1800', null],
    ['text_sensor/Access Event', 'allowed:finger:1', null], ['text/Access Key', '', null],
    ['select/Access Rights', 'Permanent', 'Permanent'], ['text/Access Program Text', '', null],
  ], ['Enroll', 'Cancel enroll', 'Remove finger', 'Remove all', 'Set Color', 'Save Access', 'Remove Access',
    'Read Access'].map((b) => ['button/' + b, null, null]));
}
if (SETS.has('fw')) {   // ota platforms web_server (upload) and http_request ("Firmware URL" + "Firmware Update")
  STATES = STATES.concat([['text/Firmware URL', '', null], ['button/Firmware Update', null, null]]);
}
let hkKept = '';   // "HomeKit Setup" from before HomeKit was switched off
const options = (app) => [[`switch/${app} Door Sensor`, true, 'ON'], [`switch/${app} Pull Latch`, false, 'OFF'],
  [`switch/${app} Doorbell`, true, 'ON']];
if (SETS.has('homekit')) {   // component homekit_lock: not in Apple Home yet; mode "hkpaired": already added
  STATES = STATES.concat([['text_sensor/HomeKit Setup', MODE === 'hkpaired' ? 'PAIRED' : 'X-HM://0062ZWRSYDEMO', null],
    ['switch/HomeKit', true, 'ON'], ['button/Restart HomeKit', null, null], ['button/Reset HomeKit', null, null]], options('HomeKit'));
}
if (SETS.has('matter')) {   // test codes of the Matter SDK
  STATES = STATES.concat([['text_sensor/Matter Setup', 'MT:Y.K9042C00KA0648G00', null], ['text_sensor/Matter Pairing Code', '3497-011-2332', null],
    ['binary_sensor/Matter Commissioning Window', true, 'ON'],
    ['button/Open Matter Commissioning', null, null], ['button/Matter Factory Reset', null, null]], options('Matter'),
    [['switch/Matter Battery Percent', false, 'OFF']]);
}

// What the device "has now": the listing at every connect sends these, like the real device (a reconnect
// must not undo the clicks of the demo). Every publish updates it.
const split = (id) => { const i = id.indexOf('/'); return { domain: id.slice(0, i), name: id.slice(i + 1) }; };
const current = new Map(STATES.map(([id, value, state]) =>
  [id, Object.assign(split(id), { value, state: state !== null ? state : value })]));

const MOCK = {
  gen: 0, down_until: 0, busy_until: 0, slot: 0, text: '', programs: { 2: 'Tu,Fr 0800-1200' },
  dropped: new Set(), skipped: false, selects: {}, relock: {}, name: '', card: '', fwurl: '',
  fp_id: 0, fp_scans: 3, fp_gen: 0, fp_count: 3,
  users: new Map([[0, ['Alex iPhone', 'A']], [1, ['Robin', 'P']], [2, ['Cleaning', 'T']], [3, ['ESP Door', 'A']], [6, ['Guest Card', 'B']]]),
};

/* ---------- Event stream ---------- */
const sources = new Set();   // open streams

// state: like ESPHome, numbers and texts send the value as state.
function publish(id, value, state) {
  const s = state === undefined ? value : state;
  const cur = current.get(id);
  if (cur) Object.assign(cur, { value, state: s });
  else current.set(id, Object.assign(split(id), { value, state: s }));
  // like ESPHome: no buffering for a client that is not connected (the next listing carries the value)
  for (const src of sources) src._queue.push({ id, value, state: s });
}
function log(line) {
  for (const src of sources) src._queue.push({ __log: line });
}

/** The device restarts: open streams close, /events is refused while it boots, the uptime starts at 0. */
function restart(down = 3) {
  MOCK.gen += 1;
  MOCK.busy_until = 0;
  MOCK.down_until = Date.now() + down * 1000;
  BOOT = Date.now() + down * 1000;
  for (const src of sources) src._queue = [];
}

class FakeEventSource extends EventTarget {
  constructor(url) {
    super();
    this.url = String(new URL(String(url), location.href));
    this.withCredentials = false;
    this.readyState = FakeEventSource.CONNECTING;
    this.onopen = null; this.onerror = null; this.onmessage = null;
    this._queue = []; this._gen = MOCK.gen; this._born = Date.now(); this._tick = 0; this._timers = new Set();
    this._later(0, () => this._connect());
  }
  _later(ms, fn) {
    const t = setTimeout(() => { this._timers.delete(t); fn(); }, ms);
    this._timers.add(t);
  }
  _emit(type, data) {
    const ev = data === undefined ? new Event(type) : new MessageEvent(type, { data });
    this.dispatchEvent(ev);
    const h = this['on' + type];
    if (typeof h === 'function') h.call(this, ev);
  }
  // The connection drops: the UI closes this source in onerror and reconnects by itself.
  _drop() {
    this._stop();
    this.readyState = FakeEventSource.CLOSED;
    this._emit('error');
  }
  _stop() {
    for (const t of this._timers) clearTimeout(t);
    this._timers.clear();
    clearInterval(this._interval);
    sources.delete(this);
  }
  close() {
    this._stop();
    this.readyState = FakeEventSource.CLOSED;
  }
  _connect() {
    if (this.readyState === FakeEventSource.CLOSED) return;
    if (Date.now() < MOCK.down_until) { this._drop(); return; }   // restarting: no answer at all
    this.readyState = FakeEventSource.OPEN;
    sources.add(this);
    this._emit('open');
    if (this.readyState !== FakeEventSource.OPEN) return;   // closed by an open listener
    const title =SETS.has('live') ? 'Demo' : SETS.has('demo') ? 'Front Door'
      : SETS.has('finger') ? 'esphome-eqiva-fingerprint' : 'esphome-eqiva-lock';
    this._emit('ping', JSON.stringify({ title, comment: '', ota: SETS.has('fw'), log: true, lang: 'en', uptime: up() }));
    // like ESPHome's listing at connect (DETAIL_ALL): carries domain and name
    for (const [id, e] of current) {
      if (this.readyState !== FakeEventSource.OPEN) return;
      this._emit('state', JSON.stringify({ id, domain: e.domain, name: e.name, value: e.value, state: e.state }));
    }
    if (this.readyState !== FakeEventSource.OPEN) return;
    if (!SETS.has('demo')) {   // demo (screenshots): no warning, it would show a toast
      this._emit('log', '\x1b[0;33m[W][eqiva_key_ble:975]: Write timeout, continuing with the next fragment\x1b[0m');
      if (this.readyState !== FakeEventSource.OPEN) return;   // closed by a log listener: no timers
    }
    if (MODE === 'fpmatch') {   // an unnamed finger (ID 5) is recognised 3 s after connecting
      setTimeout(() => {
        publish('sensor/Fingerprint Last Finger ID', 5);
        publish('sensor/Fingerprint Last Confidence', 120);
        publish('text_sensor/Finger Event', 'matched:5:120');
      }, 3000);
      setTimeout(() => publish('text_sensor/Finger Event', 'ready'), 4000);
    }
    if (MODE === 'fpdenied') {   // like the YAML: the condition decides, the LED blinks 1.5 s, then "denied:<id>"
      setTimeout(() => {
        publish('sensor/Fingerprint Last Finger ID', 3);
        publish('sensor/Fingerprint Last Confidence', 150);
        publish('text_sensor/Access Event', 'denied:finger:3:blocked');
      }, 3000);
      setTimeout(() => publish('text_sensor/Finger Event', 'denied:3'), 4500);
      setTimeout(() => publish('text_sensor/Finger Event', 'ready'), 5500);
    }
    this._interval = setInterval(() => this._beat(), 250);
  }
  _beat() {
    if (MOCK.gen !== this._gen) { this._drop(); return; }   // restarted: the connection drops
    if (STREAM_SECONDS > 0 && Date.now() - this._born >= STREAM_SECONDS * 1000) { this._drop(); return; }
    const pending = this._queue; this._queue = [];
    for (const d of pending) {   // state changes / log lines caused by POSTs
      if (this.readyState !== FakeEventSource.OPEN) return;
      if ('__log' in d) this._emit('log', d.__log);
      else this._emit('state', JSON.stringify(d));
    }
    if (this.readyState !== FakeEventSource.OPEN) return;
    // No keep-alive ping per tick: ESPHome pings every 10 s only (web_server.cpp set_interval(10000)), and every
    // ping re-renders the page - four times a second, a click lost its button between press and release.
    this._tick += 1;
    // like ESPHome: uptime every 10 s, not while the loop is blocked
    if (this._tick % 40 === 0 && Date.now() >= MOCK.busy_until) this._emit('ping', JSON.stringify({ uptime: up() }));
  }
}
FakeEventSource.CONNECTING = 0; FakeEventSource.OPEN = 1; FakeEventSource.CLOSED = 2;

/* ---------- Commands (POST /<domain>/<name>/<action>) ---------- */
const posts = [];
window.__mockPosts = posts;

const toInt = (v) => { const n = Math.trunc(parseFloat(v)); return Number.isFinite(n) ? n : 0; };
const after = (s, fn) => setTimeout(fn, s * 1000);

function publishUsers() {
  const text = [...MOCK.users.keys()].sort((a, b) => a - b)
    .map((k) => { const [n, r] = MOCK.users.get(k); return `${k}:${n}(${r})`; }).join(', ');
  publish('text_sensor/Users', text);
}

/* ---------- Access entries (components/eqiva_access, set "finger") ---------- */
const DAY_CODES = ['Mo', 'Tu', 'We', 'Th', 'Fr', 'Sa', 'Su'];
// "HHMM" or "HH:MM", 5-minute steps, up to 24:00 -> minutes, else NaN (eq3admin parseClock).
function accClock(raw) {
  const m = /^(\d\d):?(\d\d)$/.exec(raw.trim());
  const t = m ? +m[1] * 60 + +m[2] : NaN;
  return m && +m[2] <= 59 && +m[2] % 5 === 0 && t <= 1440 ? t : NaN;
}
// eq3admin::parseUserProgram: week (7 lists of [from, until]) or null when the component refuses the text.
function accParse(text) {
  const all = String(text).trim(); const week = DAY_CODES.map(() => []); const seen = new Set();
  if (!all) return null;
  if (all.toLowerCase() === 'none') return week;
  for (const raw of all.split(';')) {
    const g = raw.trim(); const i = g.search(/\d/);
    if (i <= 0) return null;
    const sel = new Set();   // per group, like the component's bool set: a day named twice here is fine
    for (const item of g.slice(0, i).split(',')) {
      const dash = item.indexOf('-'); const day = (x) => DAY_CODES.findIndex((c) => c.toLowerCase() === x.trim().toLowerCase());
      const a = day(dash < 0 ? item : item.slice(0, dash)); const b = dash < 0 ? a : day(item.slice(dash + 1));
      if (a < 0 || b < 0 || b < a) return null;
      for (let d = a; d <= b; d++) sel.add(d);
    }
    const periods = [];
    for (const p of g.slice(i).split(',')) {
      const dash = p.indexOf('-'); const f = accClock(p.slice(0, dash)); const u = accClock(p.slice(dash + 1));
      if (dash < 0 || !(f < u) || periods.length === 3 || (periods.length && f <= periods[periods.length - 1][1])) return null;
      periods.push([f, u]);
    }
    for (const d of sel) { if (seen.has(d)) return null; seen.add(d); week[d] = periods; }
  }
  return week;
}
// eq3admin::formatUserProgram: days with the same periods grouped, "Mo-Fr" for runs of 3 or more.
function accFormat(week) {
  const per = (ps) => ps.map((x) => x.map((m) => pad(Math.floor(m / 60)) + pad(m % 60)).join('-')).join(',');
  const done = new Set(); const out = [];
  week.forEach((ps, d) => {
    if (done.has(d) || !ps.length) return;
    const sel = []; for (let e = d; e < 7; e++) if (!done.has(e) && per(week[e]) === per(ps)) { sel.push(e); done.add(e); }
    const days = [];
    for (let i = 0; i < sel.length;) {
      let j = i; while (j + 1 < sel.length && sel[j + 1] === sel[j] + 1) j++;
      if (j - i >= 2) days.push(`${DAY_CODES[sel[i]]}-${DAY_CODES[sel[j]]}`);
      else for (let k = i; k <= j; k++) days.push(DAY_CODES[sel[k]]);
      i = j + 1;
    }
    out.push(`${days.join(',')} ${per(ps)}`);
  });
  return out.length ? out.join('; ') : 'none';
}
const ACC_KEY_RE = /^[A-Za-z0-9_.:@-]{1,31}$/;
const accSlot = (key) => ACCESS.findIndex((e) => e && e[0] === key);
const accValue = (id) => { const e = current.get(id); return e && e.value !== null ? String(e.value) : ''; };
const accRequest = (key) => {   // "Read Access" and every successful save: <key>=<P|T|B|U>: <program>
  const e = ACCESS[accSlot(key)];
  publish('text_sensor/Access Program', `${key}=${e ? `${e[1]}: ${e[2]}` : 'U: none'}`);
};
// "Save Access": refused saves publish "error:<key>" (eqiva_access sanitizeKey: the key's UTF-8 bytes cut to 31,
// every byte that is not a key character as "?", so "ä" becomes "??").
const accSanitize = (key) => [...new TextEncoder().encode(key)].slice(0, 31)
  .map((b) => /[A-Za-z0-9_.:@-]/.test(String.fromCharCode(b)) ? String.fromCharCode(b) : '?').join('');
function accSet(key, rights, program) {
  const error = () => publish('text_sensor/Access Event', 'error:' + accSanitize(key));
  const letter = { permanent: 'P', timed: 'T', blocked: 'B' }[rights.toLowerCase()];
  const week = letter === 'T' ? accParse(program) : [];
  if (!ACC_KEY_RE.test(key) || !letter || !week) { error(); return; }
  let slot = accSlot(key);
  if (slot < 0) for (let i = 0; i < ACCESS_SLOTS && slot < 0; i++) if (!ACCESS[i]) slot = i;
  if (slot < 0) { error(); return; }   // full
  ACCESS[slot] = [key, letter, letter === 'T' ? accFormat(week) : 'none'];
  publish('text_sensor/Access Entries', accessList());
  accRequest(key);
}
// eqiva_access.remove / remove_prefix: publish the list only when something was removed (like the component).
function accRemove(match) {
  let n = 0;
  ACCESS.forEach((e, i) => { if (e && match(e[0])) { ACCESS[i] = null; n++; } });
  if (n && SETS.has('finger')) publish('text_sensor/Access Entries', accessList());
}

// Lock commands (not in the Python mock): the lock turns, then reports the target; "open" springs back.
// A new command cancels the steps of the previous one.
let lockTimers = [];
function lockCommand(action) {
  const target = { lock: 'LOCKED', unlock: 'UNLOCKED', open: 'OPENED' }[action];
  if (!target) return;
  lockTimers.forEach(clearTimeout);
  const settle = (state) => { publish('text_sensor/Lock State', state); publish('sensor/Lock Status Uptime', up()); };
  lockTimers = [after(0.3, () => publish('text_sensor/Lock State', 'MOVING')), after(2.5, () => settle(target))];
  if (action === 'open') lockTimers.push(after(5.5, () => settle('UNLOCKED')));   // the latch springs back
}

// Runs the device side of one POST (port of do_POST of the former Python mock).
// Returns 'drop' when the request gets no HTTP response at all.
function handlePost(path, params) {
  const value = params.get('value') || '';
  const [, domain, name, action] = path.split('/');
  // dropfirst: the first select set and the first "Show Log" press get no HTTP response at all
  // (browser: "Load failed") - the UI repeats only the set.
  const kind = domain === 'select' ? 'set' : path === '/button/Show Log/press' ? 'press' : null;
  if (MODE === 'dropfirst' && kind && !MOCK.dropped.has(kind)) {
    MOCK.dropped.add(kind);
    return 'drop';
  }
  if (domain === 'lock') {
    lockCommand(action);
  } else if (path === '/button/Read Log/press' || path === '/button/Show Log/press') {
    let pages = LOG_PAGES.slice();
    if (MODE === 'skippage' && !MOCK.skipped) {
      MOCK.skipped = true;
      pages = pages.slice(1);   // like web_server coalescing: page 0 never arrives
    }
    if (MODE !== 'nolog') pages.forEach((t) => publish('text_sensor/Lock Log', t));
  } else if (domain === 'select') {
    const option = params.get('option') || '';
    MOCK.selects[name] = option;
    // Auto-Relock Mode: like the select lambda after the status read (mode "relockfail": lock ignores it)
    if (!(name === 'Auto-Relock Mode' && MODE === 'relockfail')) publish('select/' + name, option);
  } else if (path.startsWith('/time/Auto-Relock ')) {
    MOCK.relock[name.split(' ')[1]] = value.slice(0, 5);
  } else if (path === '/button/Save Auto-Relock Program/press' && MODE !== 'relockfail') {
    const f = MOCK.relock.From || '22:00'; const u = MOCK.relock.Until || '06:00';
    publish('text_sensor/Auto-Relock Program', f === u ? 'always' : f + '-' + (u === '00:00' ? '24:00' : u));
  } else if (path === '/button/Save/press' && MODE !== 'relockfail') {   // Montage: read back from the lock
    const sel = MOCK.selects;
    publish('text_sensor/Mount Options', `${(sel['Close Direction'] || 'Left').toUpperCase()},`
      + `${(sel['Key Position'] || 'Vertical').toUpperCase()},${sel.Turns || '2'}`);
  } else if (path === '/text/Pairing Card Key/set') {
    MOCK.card = value;
  } else if (path === '/button/Pair/press' && (MODE === 'unpaired' || MODE === 'pairnoscan')) {
    const card = MOCK.card;
    const mac = card.length >= 13 ? [0, 2, 4, 6, 8, 10].map((i) => card.slice(1 + i, 3 + i).toUpperCase()).join(':') : '';
    log('[I][eqiva_key_ble:434]: Pairing with lock ' + mac);
    publish('text_sensor/Lock BLE State', 'IDLE');
    if (MODE === 'unpaired') {   // found, connected, confirmed (on_pair_success) within ~3 s
      after(0.8, () => log(`[I][eqiva_ble:017]: Found Eqiva device (MAC: ${mac}) (UUID): 0x1A00  (Name): KEY-BLE`));
      after(1.0, () => publish('text_sensor/Lock BLE State', 'CONNECTING'));
      after(1.6, () => publish('text_sensor/Lock BLE State', 'ESTABLISHED'));
      after(3.0, () => {
        publish('text/User Key', 'a1b2c3d4e5f60718293a4b5c6d7e8f90');
        publish('number/User ID', '4');
        if (mac) publish('text/Mac Address', mac);
      });
    }
  } else if (path === '/text/Firmware URL/set') {
    MOCK.fwurl = value;
  } else if (path === '/button/Firmware Update/press') {   // ota.http_request.flash: blocks the loop
    const url = MOCK.fwurl;
    const L = MODE === 'fwnolog' ? () => {} : log;
    MOCK.busy_until = Date.now() + 99000;
    const free = () => { MOCK.busy_until = 0; };
    let steps;
    if (!url) {
      steps = [[0.1, () => L('\x1b[0;33m[W][main:290]: Firmware Update: enter the Firmware URL first (without .bin)\x1b[0m')], [0.2, free]];
    } else if (url.includes('fail')) {
      steps = [[0.3, () => L(`\x1b[0;32m[I][http_request.ota:274]: Connecting to: ${url}.md5\x1b[0m`)],
        [1.0, () => L(`\x1b[1;31m[E][http_request.idf:367]: HTTP Request failed; URL: ${url}.md5; Code: 404\x1b[0m`)],
        [1.05, () => L('\x1b[1;31m[E][http_request.ota:277]: Failed to connect to MD5 URL\x1b[0m')], [1.1, free]];
    } else {
      steps = [[0.3, () => L(`\x1b[0;32m[I][http_request.ota:104]: Connecting to: ${url}.bin\x1b[0m`)]];
      [12.5, 37.5, 62.5, 87.5, 100.0].forEach((p, i) =>
        steps.push([0.4 + 0.7 * i, () => L(`\x1b[0;36m[D][http_request.ota:181]: Progress: ${p.toFixed(1)}%\x1b[0m`)]));
      steps.push([4.0, () => L('\x1b[0;32m[I][http_request.ota:216]: Update complete\x1b[0m')], [4.1, () => restart()]);
    }
    steps.forEach(([delay, fn]) => after(delay, fn));
  } else if (path === '/button/Reset HomeKit/press' || path === '/button/Restart HomeKit/press') {
    // a new setup code (demo: only the last digits change); a restart keeps the pairing
    if (path.includes('Reset') || current.get('text_sensor/HomeKit Setup').value !== 'PAIRED') {
      publish('text_sensor/HomeKit Setup', `X-HM://0062P${Math.random().toString(36).slice(2, 6).toUpperCase().padEnd(4, '0')}DEMO`);
    }
  } else if (path === '/button/Open Matter Commissioning/press') {
    publish('binary_sensor/Matter Commissioning Window', true, 'ON');
  } else if (path === '/button/Matter Factory Reset/press') {
    after(0.3, () => restart());
  } else if (path === '/button/Reset Lock Connection/press') {
    ['text/Mac Address', 'text/User Key', 'text/Pairing Card Key'].forEach((ent) => publish(ent, ''));
    publish('text_sensor/Lock BLE State', 'IDLE');
  } else if (path === '/number/Finger ID/set') {
    MOCK.fp_id = toInt(value);
  } else if (path === '/number/Num Scans/set') {
    MOCK.fp_scans = toInt(value);
  } else if (path === '/button/Enroll/press') {   // like the YAML + fingerprint_grow: one scan every 1.2 s
    const fid = MOCK.fp_id; const n = MOCK.fp_scans;
    const gen = MOCK.fp_gen = MOCK.fp_gen + 1;
    const ev = (t) => { if (MOCK.fp_gen === gen) publish('text_sensor/Finger Event', t); };
    ev(`enroll_started:${fid}:${n}`);
    for (let k = 0; k < n; k++) after(1.2 * (k + 1), () => ev(`enroll_scan:${fid}:${k + 1}`));
    if (MODE === 'fpfail') {
      after(1.2 * n + 0.5, () => ev(`enroll_failed:${fid}`));
    } else {
      after(1.2 * n + 0.5, () => {
        if (MOCK.fp_gen !== gen) return;
        accRemove((k) => k === `finger:${fid}`);   // on_enrollment_done: a new finger never inherits old rights
        MOCK.fp_count += 1;
        publish('sensor/Fingerprint Count', MOCK.fp_count);
        publish('text_sensor/Finger Event', `enrolled:${fid}`);
      });
    }
  } else if (path === '/button/Cancel enroll/press') {
    MOCK.fp_gen += 1;
    publish('text_sensor/Finger Event', 'enroll_cancelled');
  } else if (path === '/button/Remove finger/press') {
    MOCK.fp_count = Math.max(0, MOCK.fp_count - 1);
    publish('sensor/Fingerprint Count', MOCK.fp_count);
    accRemove((k) => k === `finger:${MOCK.fp_id}`);
    publish('text_sensor/Finger Event', `deleted:${MOCK.fp_id}`);
  } else if (path === '/button/Remove all/press') {
    MOCK.fp_count = 0;
    publish('sensor/Fingerprint Count', 0);
    accRemove((k) => k.startsWith('finger:'));
    publish('text_sensor/Finger Event', 'deleted_all');
  } else if (path === '/button/Save Access/press') {   // the YAML's lambdas read the three template entities
    accSet(accValue('text/Access Key'), accValue('select/Access Rights'), accValue('text/Access Program Text'));
  } else if (path === '/button/Remove Access/press') {
    accRemove((k) => k === accValue('text/Access Key'));   // a key without entry: nothing is published
  } else if (path === '/button/Read Access/press') {
    accRequest(accValue('text/Access Key'));
  } else if (path === '/text/New User Name/set') {
    MOCK.name = value;
  } else if (path === '/button/Rename User/press' && MODE !== 'relockfail') {
    MOCK.users.set(MOCK.slot, [MOCK.name, (MOCK.users.get(MOCK.slot) || ['', 'P'])[1]]);
    publishUsers();
  } else if (path === '/button/Set User Rights/press' && MODE !== 'relockfail') {
    const letter = { Admin: 'A', Permanent: 'P', Timed: 'T', Blocked: 'B' }[MOCK.selects['New User Rights'] || 'Permanent'] || 'P';
    MOCK.users.set(MOCK.slot, [(MOCK.users.get(MOCK.slot) || ['', 'P'])[0], letter]);
    publishUsers();
  }
  // Like the component: a read publishes "<slot>: <program>", a save publishes the read-back.
  if (path === '/number/Admin User Slot/set') {
    MOCK.slot = toInt(value);
  } else if (path === '/text/User Program Text/set') {
    MOCK.text = value;
  } else if (path === '/button/Read User Program/press' || path === '/button/Save User Program/press') {
    const isSave = path === '/button/Save User Program/press';
    if (isSave) MOCK.programs[MOCK.slot] = MOCK.text;
    if ((MODE === 'noread' && !isSave) || (MODE === 'slowsave' && isSave)) return undefined;   // test mode: not answered
    publish('text_sensor/User Program', `${MOCK.slot}: ${MOCK.programs[MOCK.slot] !== undefined ? MOCK.programs[MOCK.slot] : 'none'}`);
  }
  // Optimistic template entities (example_web_ui.yaml: every text, number, time and switch) echo the new
  // value like the real device. Selects follow their own rule above (Auto-Relock Mode is not optimistic).
  if (['text', 'number', 'time'].includes(domain) && action === 'set') {
    publish(domain + '/' + name, value);
  } else if (domain === 'switch' && (action === 'turn_on' || action === 'turn_off')) {
    const on = action === 'turn_on';
    if (name === 'HomeKit') {   // no code while it is off; the pairing stays
      const setup = current.get('text_sensor/HomeKit Setup').value;
      if (!on && setup) hkKept = setup;
      publish('text_sensor/HomeKit Setup', on ? hkKept : '');
    }
    publish('switch/' + name, on, on ? 'ON' : 'OFF');
  }
  return undefined;
}

function fakeFetch(input, init) {
  const url = typeof input === 'string' ? input : input instanceof URL ? input.href : String(input && input.url);
  const method = String((init && init.method) || (input && typeof input === 'object' && input.method) || 'GET').toUpperCase();
  if (method !== 'POST') return Promise.resolve(new Response('', { status: 404 }));   // also the page's questions for single states
  posts.push(method + ' ' + url);
  // Every POST is answered 200, with or without a handler (like the web server for an existing entity).
  const u = new URL(url, location.href);
  let result;
  try {
    result = handlePost(decodeURIComponent(u.pathname), u.searchParams);
  } catch (e) {
    console.error('demo-mock:', e);
    result = 'drop';
  }
  return new Promise((resolve, reject) => setTimeout(() => {
    if (result === 'drop') reject(new TypeError('Load failed'));
    else resolve(new Response('', { status: 200 }));
  }, 30));
}
fakeFetch.__demoMock = true;

/* ---------- Firmware upload (XMLHttpRequest POST /update) ---------- */
class FakeXMLHttpRequest extends EventTarget {
  constructor() {
    super();
    this.readyState = 0; this.status = 0; this.statusText = ''; this.responseText = ''; this.response = '';
    this.upload = new EventTarget();
    this.upload.onprogress = null;
    this.onload = null; this.onerror = null; this.onabort = null; this.onloadend = null; this.onreadystatechange = null;
    this._timers = new Set(); this._done = false;
  }
  open(method, url) {
    this._method = String(method).toUpperCase(); this._url = String(url);
    this.readyState = 1;
  }
  setRequestHeader() { /* not needed */ }
  _later(ms, fn) {
    const t = setTimeout(() => { this._timers.delete(t); fn(); }, ms);
    this._timers.add(t);
  }
  _fire(target, type, ev) {
    target.dispatchEvent(ev);
    const h = target['on' + type];
    if (typeof h === 'function') h.call(target, ev);
  }
  _finish(type, status, text) {
    if (this._done) return;
    this._done = true;
    for (const t of this._timers) clearTimeout(t);
    this._timers.clear();
    this.status = status; this.responseText = text; this.response = text;
    this.readyState = 4;
    this._fire(this, 'readystatechange', new Event('readystatechange'));
    this._fire(this, type, new ProgressEvent(type));
    this._fire(this, 'loadend', new ProgressEvent('loadend'));
  }
  send(body) {
    posts.push(this._method + ' ' + this._url);
    const path = decodeURIComponent(new URL(this._url, location.href).pathname);
    if (this._method === 'POST' && path === '/update') this._update(body);
    else this._later(0, () => this._finish('error', 0, ''));   // nothing else is answered
  }
  // ota platform web_server: the upload (progress in 4 steps over ~0.8 s), the answer, a restart 100 ms later.
  _update(body) {
    const file = body && typeof body.get === 'function' ? body.get('update') : null;
    const blob = file instanceof Blob ? file : new Blob([]);
    const total = blob.size;
    const firstByte = blob.slice(0, 1).arrayBuffer().then((b) => new Uint8Array(b)[0]);
    [1, 2, 3, 4].forEach((k) => this._later(200 * k, () => {
      const ev = new ProgressEvent('progress', { lengthComputable: true, loaded: Math.round((total * k) / 4), total });
      this._fire(this.upload, 'progress', ev);
    }));
    this._later(850, () => firstByte.then((b) => {
      if (this._done) return;   // aborted meanwhile
      const ok = MODE !== 'fwbusy' && b === 0xE9;
      const msg = MODE === 'fwbusy' ? 'Update Failed! Another update is in progress, retry later.'
        : ok ? 'Update Successful!' : 'Update Failed!';
      this._finish('load', 200, msg);
      if (ok) setTimeout(() => restart(), 100);
    }));
  }
  abort() {
    this._finish('abort', 0, '');
  }
}
FakeXMLHttpRequest.UNSENT = 0; FakeXMLHttpRequest.OPENED = 1; FakeXMLHttpRequest.HEADERS_RECEIVED = 2;
FakeXMLHttpRequest.LOADING = 3; FakeXMLHttpRequest.DONE = 4;

window.EventSource = FakeEventSource;
window.fetch = fakeFetch;
window.XMLHttpRequest = FakeXMLHttpRequest;
})();
