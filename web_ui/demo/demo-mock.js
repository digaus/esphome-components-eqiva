/* Simulated ESPHome web_server (version 3) for the web UI demo (web_ui/demo/index.html) and the dev tools.
   Loaded as a classic script before eqiva-ui.js, it replaces window.EventSource, window.fetch and
   window.XMLHttpRequest for every URL: the UI gets the SSE stream ("ping", "state" with the entity names of
   table N in eqiva-ui.js, "log"), its POST commands and the firmware upload are answered here. Never part of
   the firmware (no js_include references it) and it never calls the network: the original fetch /
   EventSource / XMLHttpRequest are not kept, unknown requests are answered locally (404 / onerror).
   Query parameters of the page:
     set=<sets joined by +>  entity sets; absent: finger+fw+demo, empty (set=): none
       finger    fingerprint_grow device (fingerprint.yaml): 3 fingers, 2 of them named
       fw        ota platforms web_server (upload, ping "ota": true) and http_request ("Firmware URL")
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
       fpfail      enrolling a finger fails after the last scan
       fwbusy      the firmware upload is refused as busy
       fwnolog     the update from "Firmware URL" writes no log lines
     stream=<seconds>         the stream drops after this time (tests reconnects); default 0 = never
     shot=<name>              screenshot step of web_ui/dev/shots.js (not read here)
   window.__mockPosts lists "<METHOD> <url>" of every request the page made. */
(() => {
'use strict';

/* ---------- Configuration from the page URL ---------- */
const query = new URLSearchParams(location.search);
// "+" in a query decodes to a space: accept "+", space and "," as separators.
const words = (v) => (v || '').split(/[+ ,]/).filter(Boolean);
const SET_NAMES = ['noshelly', 'nomac', 'minimal', 'finger', 'fw', 'demo', 'live'];
const MODE_NAMES = ['noread', 'slowsave', 'nolog', 'skippage', 'relockfail', 'dropfirst', 'unpaired', 'pairnoscan',
  'fpmatch', 'fpfail', 'fwbusy', 'fwnolog'];
const SETS = new Set(query.has('set') ? words(query.get('set')).filter((s) => {
  if (SET_NAMES.includes(s)) return true;
  console.warn(`demo-mock: unknown set "${s}" ignored`);
  return false;
}) : ['finger', 'fw', 'demo']);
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
if (SETS.has('finger')) {   // fingerprint_grow device (fingerprint.yaml): 3 fingers, 2 of them named
  STATES = STATES.concat([
    ['text_sensor/Finger Event', 'ready', 'ready'], ['text/Finger Names', '1:Alex;2:Kim', null],
    ['sensor/Fingerprint Count', 3, '3'], ['sensor/Fingerprint Capacity', 200, '200'],
    ['sensor/Fingerprint Security Level', 3, '3'], ['sensor/Fingerprint Last Finger ID', 2, '2'],
    ['sensor/Fingerprint Last Confidence', 140, '140'], ['number/Finger ID', '0', '0'], ['number/Num Scans', '3', '3'],
    ['select/State', 'ALWAYS_OFF', 'ALWAYS_OFF'], ['select/Color', 'BLUE', 'BLUE'],
  ], ['Enroll', 'Cancel enroll', 'Remove finger', 'Remove all', 'Set Color'].map((b) => ['button/' + b, null, null]));
}
if (SETS.has('fw')) {   // ota platforms web_server (upload) and http_request ("Firmware URL" + "Firmware Update")
  STATES = STATES.concat([['text/Firmware URL', '', null], ['button/Firmware Update', null, null]]);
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
    const title = SETS.has('live') ? 'Demo' : SETS.has('demo') ? 'Front Door'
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
    }
    if (MODE === 'fpmatch') {   // an unnamed finger (ID 5) is recognised 3 s after connecting
      setTimeout(() => {
        publish('sensor/Fingerprint Last Finger ID', 5);
        publish('sensor/Fingerprint Last Confidence', 120);
        publish('text_sensor/Finger Event', 'matched:5:120');
      }, 3000);
      setTimeout(() => publish('text_sensor/Finger Event', 'ready'), 4000);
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
    this._emit('ping', '');
    this._tick += 1;
    // like ESPHome: uptime every 10 s, not while the loop is blocked
    if (this._tick % 40 === 0 && Date.now() >= MOCK.busy_until) this._emit('ping', JSON.stringify({ uptime: up() }));
  }
}
FakeEventSource.CONNECTING = 0; FakeEventSource.OPEN = 1; FakeEventSource.CLOSED = 2;

/* ---------- Commands (POST /<domain>/<name>/<action>) ---------- */
const posts = [];
window.__mockPosts = posts;

// Runs the device side of one POST. Returns 'drop' when the request gets no HTTP response at all.
function handlePost(path, params) {   // eslint-disable-line no-unused-vars
  return undefined;
}

function fakeFetch(input, init) {
  const url = typeof input === 'string' ? input : input instanceof URL ? input.href : String(input && input.url);
  const method = String((init && init.method) || (input && typeof input === 'object' && input.method) || 'GET').toUpperCase();
  posts.push(method + ' ' + url);
  if (method !== 'POST') return Promise.resolve(new Response('', { status: 404 }));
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
  _update(body) {   // eslint-disable-line no-unused-vars
    this._later(0, () => this._finish('error', 0, ''));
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
