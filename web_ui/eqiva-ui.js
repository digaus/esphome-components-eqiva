/* Eqiva lock web UI for ESPHome (components eqiva_key_ble / shelly_dw), see README "Web UI".
   ESPHome web_server version 3 with `js_url: ""` and `js_include: eqiva-ui.js` loads only this file
   (no ESPHome table). States come from /events (SSE event "state", id "<domain>/<entity name>"),
   commands go to POST /<domain>/<entity name>/<action>. The names in N must match the YAML.
   Cards, tiles, tabs and wizard steps of parts the YAML does not have stay hidden (F); the texts are in
   English (default) and German (TXT), chosen by the browser language or under Settings -> General.
   Settings -> Apple Home: QR code of the component homekit_lock.
   Settings -> Matter: QR code while the lock can be added, open the pairing again, factory reset.
   Settings -> Firmware: upload a .bin (ota platform web_server) and/or "Firmware URL" (http_request). */
(() => {
'use strict';

// Header name: the YAML's friendly_name (web_server sends it as the "title" of its ping; empty: the name).
const displayName = () => meta.title || '';

const N = {
  lockState: 'text_sensor/Lock State', lowBattery: 'text_sensor/Low Battery', bleState: 'text_sensor/Lock BLE State',
  ownId: 'text_sensor/Current User ID', ownRights: 'text_sensor/ESP Rights', users: 'text_sensor/Users',
  program: 'text_sensor/Auto-Relock Program', statusUptime: 'sensor/Lock Status Uptime', uptime: 'sensor/Uptime Sensor',
  door: 'binary_sensor/Status', doorBattery: 'sensor/Shelly Battery',
  nightActive: 'binary_sensor/Night Lock Active', nightOn: 'switch/Night Lock',
  nightFrom: 'time/Night Lock From', nightUntil: 'time/Night Lock Until',
  relockMode: 'select/Auto-Relock Mode', relockFrom: 'time/Auto-Relock From', relockUntil: 'time/Auto-Relock Until',
  mac: 'text/Mac Address', userId: 'number/User ID', userKey: 'text/User Key', card: 'text/Pairing Card Key',
  dir: 'select/Close Direction', pos: 'select/Key Position', turns: 'select/Turns', mountOptions: 'text_sensor/Mount Options',
  adminSlot: 'number/Admin User Slot', adminName: 'text/New User Name', adminRights: 'select/New User Rights',
  removeArmed: 'switch/Confirm Remove User', lock: 'lock/Lock',
  bStatus: 'button/Request Status', bConnect: 'button/Connect', bDisconnect: 'button/Disconnect', bPair: 'button/Pair',
  bMount: 'button/Save', bUsers: 'button/Refresh Users', bRename: 'button/Rename User', bRights: 'button/Set User Rights',
  bRemove: 'button/Remove User', bProgRefresh: 'button/Refresh Auto-Relock Program', bProgSave: 'button/Save Auto-Relock Program',
  // User access programs (Mo-Su). New names on purpose: N.program / N.bProgSave are the auto-relock window.
  userProgram: 'text_sensor/User Program', userProgText: 'text/User Program Text',
  bUserProgRead: 'button/Read User Program', bUserProgSave: 'button/Save User Program',
  // Lock log (Protokoll): pages of the last complete read, readable newest entry, fresh read / cached output.
  lockLog: 'text_sensor/Lock Log', lastLogEntry: 'text_sensor/Last Log Entry',
  bLogRead: 'button/Read Log', bLogShow: 'button/Show Log', logAuto: 'switch/Log Auto Read',
  // Door sensor (component shelly_dw) and the night-lock delay
  shellyMac: 'text/Shelly MAC', nightDelay: 'number/Night Lock Delay',
  bReset: 'button/Reset Lock Connection', powerMode: 'select/Power Mode',
  // Fingerprint sensor (fingerprint_grow, optional): see the fingerprint section
  fpEvent: 'text_sensor/Finger Event', fpNames: 'text/Finger Names', fpCount: 'sensor/Fingerprint Count',
  fpCapacity: 'sensor/Fingerprint Capacity', fpSecurity: 'sensor/Fingerprint Security Level',
  fpLastId: 'sensor/Fingerprint Last Finger ID', fpLastConf: 'sensor/Fingerprint Last Confidence',
  fpId: 'number/Finger ID', fpScans: 'number/Num Scans', bFpEnroll: 'button/Enroll', bFpCancel: 'button/Cancel enroll',
  bFpDelete: 'button/Remove finger', bFpDeleteAll: 'button/Remove all',
  fpLedState: 'select/State', fpLedColor: 'select/Color', bFpLed: 'button/Set Color',
  // Access entries (component eqiva_access, optional): rights of the openers the ESP checks itself (fingers,
  // Home Assistant users). Key, rights and program go into the three inputs, then a button acts on that key.
  accEntries: 'text_sensor/Access Entries', accProgram: 'text_sensor/Access Program', accEvent: 'text_sensor/Access Event',
  accKey: 'text/Access Key', accRights: 'select/Access Rights', accProgText: 'text/Access Program Text',
  bAccSave: 'button/Save Access', bAccRead: 'button/Read Access',
  // Apple Home (component homekit_lock, optional): content of the HomeKit QR code, "PAIRED" once paired
  hkSetup: 'text_sensor/HomeKit Setup', bHkRestart: 'button/Restart HomeKit', bHkReset: 'button/Reset HomeKit',
  hkOn: 'switch/HomeKit',   // OFF: no HomeKit at all, "HomeKit Setup" is empty then
  hkDoor: 'switch/HomeKit Door Sensor', hkLatch: 'switch/HomeKit Pull Latch', hkBell: 'switch/HomeKit Doorbell',
  // Matter (optional): content of the Matter QR code, the same as digits, ON while a controller can add the lock
  mtSetup: 'text_sensor/Matter Setup', mtCode: 'text_sensor/Matter Pairing Code', mtWindow: 'binary_sensor/Matter Commissioning Window',
  bMtOpen: 'button/Open Matter Commissioning', bMtReset: 'button/Matter Factory Reset',
  mtDoor: 'switch/Matter Door Sensor', mtLatch: 'switch/Matter Pull Latch', mtBell: 'switch/Matter Doorbell',
  mtBattery: 'switch/Matter Battery Percent',
  // Firmware (optional): download from "Firmware URL" (ota platform http_request). The upload (ota platform
  // web_server, POST /update) has no entity; the web server's first ping says "ota": true.
  fwUrl: 'text/Firmware URL', bFwUpdate: 'button/Firmware Update',
};

/* ---------- Styles ---------- */
const CSS = `
:root, .app[data-mode="light"] {
  --bg: #e6eaf1; --surface: #ffffff; --surface-2: #f1f4f9; --line: #d6dce6;
  --fg: #131925; --muted: #5a6476;
  --accent: #1f4fd1; --accent-soft: #e2e9ff; --on-accent: #ffffff;
  --ok: #13763a; --ok-soft: #daf2e2; --warn: #845400; --warn-soft: #fdf0cc; --danger: #b3261e; --danger-soft: #fce1df;
  --shadow: 0 1px 2px rgb(19 25 37 / .06), 0 6px 18px rgb(19 25 37 / .07);
  --scrim: rgb(10 14 22 / .45); --knob: #ffffff;
  --font: system-ui, -apple-system, "Segoe UI", Roboto, "Helvetica Neue", Arial, sans-serif;
  --mono: ui-monospace, "SF Mono", Menlo, Consolas, monospace;
  color-scheme: light;
}
@media (prefers-color-scheme: dark) {
  :root {
    --bg: #0d1117; --surface: #161b24; --surface-2: #1e2430; --line: #2a3140; --fg: #e7ebf2; --muted: #97a1b2;
    --accent: #86a6ff; --accent-soft: #1c2848; --on-accent: #0b1020;
    --ok: #55d38a; --ok-soft: #12301f; --warn: #f1c255; --warn-soft: #362a0e; --danger: #ff8a80; --danger-soft: #3a1714;
    --shadow: 0 1px 2px rgb(0 0 0 / .45); --scrim: rgb(0 0 0 / .6); --knob: #e7ebf2;
    color-scheme: dark;
  }
}
.app[data-mode="dark"] {
  --bg: #0d1117; --surface: #161b24; --surface-2: #1e2430; --line: #2a3140; --fg: #e7ebf2; --muted: #97a1b2;
  --accent: #86a6ff; --accent-soft: #1c2848; --on-accent: #0b1020;
  --ok: #55d38a; --ok-soft: #12301f; --warn: #f1c255; --warn-soft: #362a0e; --danger: #ff8a80; --danger-soft: #3a1714;
  --shadow: 0 1px 2px rgb(0 0 0 / .45); --scrim: rgb(0 0 0 / .6); --knob: #e7ebf2;
  color-scheme: dark;
}
* { box-sizing: border-box; }
html, body { height: 100%; margin: 0; touch-action: manipulation; }   /* no double-tap zoom */
body { background: var(--bg); color: var(--fg); font-family: var(--font); font-size: 15px; line-height: 1.45; -webkit-tap-highlight-color: transparent; padding-block: env(safe-area-inset-top, 0px) env(safe-area-inset-bottom, 0px); }
[hidden] { display: none !important; }
esp-app { display: none; }
.app { min-height: 100%; background: var(--bg); color: var(--fg); font-family: var(--font); }
.app[data-state="LOCKED"] { --st: var(--ok); --st-soft: var(--ok-soft); }
.app[data-state="UNLOCKED"] { --st: var(--danger); --st-soft: var(--danger-soft); }
.app[data-state="OPENED"] { --st: var(--accent); --st-soft: var(--accent-soft); }
.app[data-state="MOVING"], .app[data-state="UNKNOWN"] { --st: var(--muted); --st-soft: var(--surface-2); }
.app::before { content: ""; position: fixed; inset: 0 0 auto; height: env(safe-area-inset-top, 0px); z-index: 10; background: var(--surface); }
.wrap { max-width: 480px; margin: 0 auto; padding-left: max(16px, env(safe-area-inset-left, 0px)); padding-right: max(16px, env(safe-area-inset-right, 0px)); }
button { font: inherit; color: inherit; }
button:focus-visible, input:focus-visible { outline: 2px solid var(--accent); outline-offset: 2px; }
svg.i { flex: none; }
.top { position: sticky; top: env(safe-area-inset-top, 0px); z-index: 5; background: var(--surface); border-bottom: 1px solid var(--line); }
.top .wrap { display: flex; align-items: center; gap: 12px; padding-block: 12px; }
.badge-ico { width: 44px; height: 44px; border-radius: 50%; display: grid; place-items: center; background: var(--st-soft); color: var(--st); flex: none; transition: background .3s, color .3s; }
.title { flex: 1; min-width: 0; }
.title h1 { font-size: 18px; line-height: 1.2; margin: 0; font-weight: 750; letter-spacing: -.01em; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
.title .sub { display: flex; flex-wrap: wrap; gap: 4px 8px; align-items: center; font-size: 13.5px; color: var(--st); font-weight: 650; }
.top-right { display: flex; flex-direction: column; align-items: flex-end; gap: 6px; flex: none; }
.themes { display: flex; background: var(--surface-2); border-radius: 999px; padding: 3px; gap: 2px; }
.themes button { width: 30px; height: 26px; border-radius: 999px; border: 0; background: transparent; color: var(--muted); display: grid; place-items: center; cursor: pointer; }
.themes button[aria-pressed="true"] { background: var(--surface); color: var(--fg); box-shadow: var(--shadow); }
.clock { font-size: 12.5px; color: var(--muted); font-variant-numeric: tabular-nums; display: flex; gap: 4px; align-items: center; }
main.wrap { padding-block: 16px calc(92px + env(safe-area-inset-bottom, 0px)); display: flex; flex-direction: column; gap: 14px; }
.card { background: var(--surface); border-radius: 18px; box-shadow: var(--shadow); padding: 16px; display: flex; flex-direction: column; gap: 14px; min-width: 0; }
.card-head { display: flex; align-items: center; justify-content: space-between; gap: 10px; }
h2 { font-size: 12.5px; text-transform: uppercase; letter-spacing: .07em; color: var(--muted); margin: 0; font-weight: 750; }
.row { display: flex; align-items: center; gap: 10px; flex-wrap: wrap; }
.grow { flex: 1; }
.hint { margin: 0; font-size: 13.5px; color: var(--muted); }
.chip { display: inline-flex; align-items: center; gap: 6px; font-size: 13px; font-weight: 600; padding: 6px 11px; border-radius: 999px; background: var(--surface-2); color: var(--muted); }
.chip.ok { background: var(--ok-soft); color: var(--ok); }
.tag { font-size: 10.5px; font-weight: 800; letter-spacing: .07em; text-transform: uppercase; padding: 2px 7px; border-radius: 6px; background: var(--surface-2); color: var(--muted); white-space: nowrap; }
.tag.lockside { background: var(--accent-soft); color: var(--accent); }
.btn { appearance: none; border: 1px solid var(--line); background: var(--surface); color: var(--fg); border-radius: 12px; padding: 9px 14px; font-weight: 650; cursor: pointer; display: inline-flex; align-items: center; justify-content: center; gap: 8px; min-height: 44px; text-align: center; }
.btn:disabled { opacity: .45; cursor: not-allowed; }
.btn.primary { background: var(--accent); border-color: var(--accent); color: var(--on-accent); }
.btn.danger { background: var(--danger-soft); border-color: transparent; color: var(--danger); }
.btn.danger.solid { background: var(--danger); color: var(--on-accent); }
.btn.sm { min-height: 36px; padding: 6px 12px; font-size: 14px; border-radius: 10px; }
.switch { width: 52px; height: 32px; border-radius: 999px; border: 0; background: var(--line); position: relative; cursor: pointer; flex: none; transition: background .2s; }
.switch span { position: absolute; top: 3px; left: 3px; width: 26px; height: 26px; border-radius: 50%; background: var(--knob); box-shadow: var(--shadow); transition: transform .2s; }
.switch[aria-checked="true"] { background: var(--accent); }
.switch[aria-checked="true"] span { transform: translateX(20px); }
.icon-btn { width: 40px; height: 40px; border-radius: 12px; border: 1px solid var(--line); background: var(--surface); color: var(--muted); display: grid; place-items: center; cursor: pointer; flex: none; }
.note { display: flex; gap: 10px; align-items: flex-start; padding: 12px 14px; border-radius: 14px; font-size: 14px; line-height: 1.4; }
.note p { margin: 0; }
.note.warn { background: var(--warn-soft); color: var(--warn); }
.note.ok { background: var(--ok-soft); color: var(--ok); }
.note.info { background: var(--surface-2); color: var(--muted); }
.note.danger { background: var(--danger-soft); color: var(--danger); }
.seg { display: grid; grid-auto-flow: column; grid-auto-columns: 1fr; background: var(--surface-2); border-radius: 12px; padding: 4px; gap: 4px; }
.seg button { border: 0; background: transparent; border-radius: 9px; padding: 9px 6px; font-weight: 650; font-size: 14px; color: var(--muted); cursor: pointer; min-height: 40px; }
.seg button[aria-pressed="true"] { background: var(--surface); color: var(--fg); box-shadow: var(--shadow); }
.seg button:disabled { cursor: not-allowed; opacity: .5; }
.field { display: flex; flex-direction: column; gap: 6px; min-width: 0; }
.field > label, .label { font-size: 13px; font-weight: 650; color: var(--muted); }
.input { font: inherit; padding: 10px 12px; border-radius: 12px; border: 1px solid var(--line); background: var(--surface-2); color: var(--fg); min-height: 44px; width: 100%; min-width: 0; }
.mono { font-family: var(--mono); font-size: 14px; letter-spacing: .02em; }
.counter { font-size: 12.5px; color: var(--muted); font-variant-numeric: tabular-nums; }
.counter.bad { color: var(--danger); font-weight: 650; }
.counter.good { color: var(--ok); font-weight: 650; }
.scene { display: block; width: 100%; max-width: 330px; margin: 4px auto 0; height: auto; }
.scene .leaf, .scene .frame { fill: var(--surface-2); stroke: var(--line); stroke-width: 2; }
.scene .plate { fill: var(--line); }
.scene .slot { fill: var(--bg); }
.scene .ring { fill: var(--surface); stroke: var(--st); stroke-width: 6; transition: stroke .3s; }
.scene .grip { fill: var(--surface-2); stroke: var(--line); stroke-width: 2; }
.scene .knob { transform-box: fill-box; transform-origin: center; }   /* knob, bolt, latch: moved by script (moveTo) */
.scene .knob rect { fill: var(--st); transition: fill .3s; }
.scene .knob circle { fill: var(--surface); }
.scene .bolt, .scene .latch { fill: var(--muted); transition: fill .3s; }
.scene[data-bolt="out"] .bolt { fill: var(--st); }
.scene .dir { fill: none; stroke: var(--ok); stroke-width: 3; stroke-linecap: round; stroke-linejoin: round; opacity: .85; }
.scene .dir-label { fill: var(--muted); font: 650 11px var(--font); }
[data-card="mounting"] .scene { max-width: 250px; }   /* a preview: smaller than on the lock tab, its label readable */
[data-card="mounting"] .dir-label { font-size: 13px; }
.state-text { text-align: center; display: flex; flex-direction: column; gap: 2px; }
.state-text strong { font-size: 30px; line-height: 1.15; letter-spacing: -.02em; color: var(--st); font-weight: 800; transition: color .3s; }
.state-text span { font-size: 14px; color: var(--muted); }
.actions { display: grid; grid-template-columns: repeat(3, 1fr); gap: 10px; }
.act { flex-direction: column; gap: 4px; min-height: 78px; border-radius: 22px; border-width: 2px; font-size: 15.5px; font-weight: 750; border-color: var(--c); color: var(--c); background: var(--cs); padding: 8px 4px; }
.act.lock { --c: var(--ok); --cs: var(--ok-soft); }
.act.unlock { --c: var(--danger); --cs: var(--danger-soft); }
.act.open { --c: var(--accent); --cs: var(--accent-soft); }
.act[aria-current="true"], .act.confirm { background: var(--c); color: var(--on-accent); }
.act.confirm { font-size: 14px; }
.tiles { display: grid; grid-template-columns: 1fr 1fr; gap: 10px; }
.tile { background: var(--surface); border-radius: 16px; box-shadow: var(--shadow); padding: 12px 14px; display: flex; flex-direction: column; gap: 2px; min-width: 0; }
.tile .k { font-size: 12.5px; color: var(--muted); display: flex; gap: 6px; align-items: center; }
.tile .v { font-size: 17px; font-weight: 750; overflow-wrap: anywhere; }
.tile .s { font-size: 12.5px; color: var(--muted); }
.tile .v.ok { color: var(--ok); } .tile .v.warn { color: var(--warn); } .tile .v.danger { color: var(--danger); }
.list { display: flex; flex-direction: column; }
.list > * + * { border-top: 1px solid var(--line); }
.user { display: flex; align-items: center; gap: 12px; padding: 12px 2px; border: 0; background: transparent; width: 100%; text-align: left; cursor: pointer; min-width: 0; }
.avatar { width: 40px; height: 40px; border-radius: 50%; display: grid; place-items: center; font-weight: 750; font-size: 14px; background: var(--surface-2); color: var(--fg); flex: none; }
.avatar.own { background: var(--accent-soft); color: var(--accent); }
.user .who { flex: 1; min-width: 0; display: flex; flex-direction: column; }
.user .name { font-weight: 700; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
.user .meta { font-size: 12.5px; color: var(--muted); }
.pill { font-size: 12px; font-weight: 750; padding: 3px 9px; border-radius: 999px; white-space: nowrap; }
.pill.ADMIN { background: var(--accent-soft); color: var(--accent); }
.pill.PERMANENT { background: var(--ok-soft); color: var(--ok); }
.pill.TIMED { background: var(--warn-soft); color: var(--warn); }
.pill.BLOCKED { background: var(--danger-soft); color: var(--danger); }
.chev { color: var(--muted); }
.group { display: flex; flex-direction: column; gap: 8px; min-width: 0; }
.group h2 { padding: 4px 4px 0; font-size: 14px; text-transform: none; letter-spacing: 0; }
.group .card { padding-block: 4px; gap: 0; }
.set { display: flex; align-items: center; gap: 10px; width: 100%; min-height: 52px; padding: 0; border: 0; background: none; font-weight: 650; text-align: left; white-space: nowrap; cursor: pointer; }
.set + .set { border-top: 1px solid var(--line); }
.set .i { color: var(--muted); }
.set .i:last-child { margin: 0 -5px 0 -4px; }   /* the arrow fills half of its box: ends with the divider */
.set .v { flex: 1; min-width: 0; overflow: hidden; text-overflow: ellipsis; text-align: right; font-size: 13.5px; font-weight: 400; color: var(--muted); }
.set .v.warn { color: var(--warn); font-weight: 650; }
.set .v.bad { color: var(--danger); font-weight: 650; }
.back { align-self: flex-start; display: flex; align-items: center; gap: 4px; min-height: 44px; margin: -8px 0; padding: 0 8px 0 0; border: 0; background: none; color: var(--accent); font-weight: 650; cursor: pointer; }
.bar { position: relative; height: 30px; border-radius: 9px; background: var(--surface-2); overflow: hidden; }
.bar i { position: absolute; top: 0; bottom: 0; background: var(--ok); opacity: .85; }
.bar.off i { background: var(--muted); opacity: .45; }
.bar .now { position: absolute; top: -2px; bottom: -2px; width: 2px; background: var(--fg); }
.ticks { display: flex; justify-content: space-between; font-size: 11.5px; color: var(--muted); font-variant-numeric: tabular-nums; }
/* minmax(0, 1fr): columns may shrink below the content width (iOS gives time inputs a wide intrinsic size). */
.pair2 { display: grid; grid-template-columns: minmax(0, 1fr) minmax(0, 1fr); gap: 10px; }
input[type="time"].input { -webkit-appearance: none; appearance: none; display: block; min-width: 0; max-width: 100%; text-align: left; }
.stepper { background: var(--surface-2); border-radius: 14px; padding: 10px 6px; display: flex; flex-direction: column; align-items: center; gap: 4px; min-width: 0; }
.stepper .val { display: flex; align-items: center; gap: 4px; max-width: 100%; }
.stepper output { font-size: clamp(18px, 5.4vw, 26px); font-weight: 800; font-variant-numeric: tabular-nums; text-align: center; min-width: 0; }
.stepper button { width: 32px; height: 32px; border-radius: 10px; border: 1px solid var(--line); background: var(--surface); cursor: pointer; display: grid; place-items: center; flex: none; padding: 0; }
.dim { opacity: .55; }
.overlay { position: fixed; inset: 0; background: var(--scrim); z-index: 20; display: flex; align-items: flex-end; justify-content: center; }
.sheet { background: var(--surface); color: var(--fg); width: 100%; max-width: 480px; max-height: 92%; overflow: auto; border-radius: 22px 22px 0 0; padding-block: 18px calc(20px + env(safe-area-inset-bottom, 0px)); padding-left: max(16px, env(safe-area-inset-left, 0px)); padding-right: max(16px, env(safe-area-inset-right, 0px)); display: flex; flex-direction: column; gap: 16px; animation: up .22s ease-out; }
@keyframes up { from { transform: translateY(24px); opacity: .6; } }
.sheet-head { display: flex; align-items: flex-start; justify-content: space-between; gap: 12px; }
.sheet-head h3 { margin: 0; font-size: 20px; letter-spacing: -.01em; }
.nav { position: fixed; left: 0; right: 0; bottom: 0; background: var(--surface); border-top: 1px solid var(--line); padding-bottom: env(safe-area-inset-bottom, 0px); z-index: 6; }
.nav .wrap { display: grid; grid-auto-flow: column; grid-auto-columns: 1fr; }
.nav button { background: none; border: 0; color: var(--muted); font-size: 12px; font-weight: 650; display: flex; flex-direction: column; align-items: center; gap: 3px; padding: 10px 0 9px; cursor: pointer; }
.nav button[aria-current="page"] { color: var(--accent); }
.toast { position: fixed; left: 50%; transform: translateX(-50%); bottom: calc(84px + env(safe-area-inset-bottom, 0px)); z-index: 30; background: var(--fg); color: var(--bg); padding: 10px 16px; border-radius: 12px; font-size: 14px; font-weight: 600; width: max-content; max-width: min(440px, calc(100% - 32px)); box-shadow: var(--shadow); }
.hk { display: grid; gap: 12px; text-align: center; }
.hk .qr { width: 100%; border-radius: 14px; background: #fff; }
.hk .code { display: block; font-size: min(34px, 9.4vw); line-height: 1.2; font-weight: 700; letter-spacing: .04em; user-select: all; -webkit-user-select: all; }
dl.kv { display: grid; grid-template-columns: auto 1fr; gap: 8px 16px; margin: 0; font-size: 14px; }
dl.kv dt { color: var(--muted); }
dl.kv dd { margin: 0; text-align: right; font-variant-numeric: tabular-nums; }
ol.steps { margin: 0; padding-left: 20px; display: flex; flex-direction: column; gap: 4px; font-size: 14px; color: var(--muted); }
.log-list { list-style: none; margin: 0; padding: 0; }
.log-row { display: grid; grid-template-columns: auto minmax(0, 1fr) auto; gap: 10px; align-items: center; padding: 8px 0; border-top: 1px solid var(--line); }
.log-row:first-child { border-top: 0; }
.log-ico { width: 32px; height: 32px; border-radius: 10px; display: grid; place-items: center; background: var(--surface-2); color: var(--muted); }
.log-ico.L { background: var(--ok-soft); color: var(--ok); }
.log-ico.O { background: var(--warn-soft); color: var(--warn); }
.log-main { min-width: 0; display: flex; flex-direction: column; }
.log-main strong { font-size: 14.5px; }
.log-who { font-size: 13px; color: var(--muted); overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
.log-res { display: inline-block; margin-left: 6px; font-size: 11.5px; font-weight: 700; padding: 1px 7px; border-radius: 999px; background: var(--surface-2); color: var(--muted); vertical-align: 1px; }
.log-res.warn { background: var(--warn-soft); color: var(--warn); }
.log-res.bad { background: var(--danger-soft); color: var(--danger); }
.log-time { color: var(--muted); font-size: 13px; white-space: nowrap; font-variant-numeric: tabular-nums; }
.week { display: grid; grid-template-columns: 26px 1fr; gap: 6px 8px; align-items: center; font-size: 12.5px; font-weight: 650; color: var(--muted); }
.week .bar { height: 10px; border-radius: 5px; }
.week .bar i { background: var(--accent); opacity: 1; border-radius: 5px; }
.week-ticks { margin-left: 34px; }
.access { display: flex; flex-direction: column; gap: 10px; padding: 14px; border-radius: 16px; background: var(--surface-2); }
.access .week .bar { background: var(--surface); }
.days { display: grid; grid-template-columns: repeat(7, 1fr); gap: 6px; }
.days button { min-height: 40px; border-radius: 10px; border: 2px solid var(--line); background: var(--surface); font-weight: 700; cursor: pointer; padding: 0; }
.days button[aria-pressed="true"] { border-color: var(--accent); color: var(--accent); background: var(--accent-soft); }
.quick { display: flex; gap: 6px; flex-wrap: wrap; }
.quick button { border: 1px solid var(--line); background: var(--surface); border-radius: 999px; padding: 5px 12px; font-size: 13.5px; font-weight: 600; cursor: pointer; }
.period { display: grid; grid-template-columns: minmax(0, 1fr) auto minmax(0, 1fr) auto; gap: 8px; align-items: center; }
.period .input { background: var(--surface); }
.access-state { min-height: 1.45em; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
.access-edit, .sheet-form { border: 0; margin: 0; padding: 0; min-width: 0; display: flex; flex-direction: column; }
.access-edit { gap: 10px; }
.sheet-form { gap: 16px; }
.access-edit:disabled { opacity: .5; }
.btn.saving { position: relative; overflow: hidden; }
.btn.saving:disabled { opacity: 1; cursor: progress; }
/* iOS zooms into a focused field whose text is smaller than 16 px: keep fields at 16 px on touch screens. */
@media (pointer: coarse) { input, select, textarea, .input { font-size: 16px !important; } }
.pair-steps { list-style: none; margin: 0; padding: 0; display: flex; flex-direction: column; gap: 6px; }
.pair-steps li { display: flex; gap: 8px; align-items: baseline; font-size: 14px; color: var(--muted); }
.pair-steps li::before { content: '○'; width: 16px; flex: none; text-align: center; }
.pair-steps li.done { color: var(--ok); }
.pair-steps li.done::before { content: '✓'; }
.pair-steps li.active { color: var(--fg); font-weight: 650; }
.pair-steps li.active::before { content: '●'; color: var(--accent); }
.pair-bar { position: relative; height: 4px; border-radius: 2px; background: var(--surface-2); overflow: hidden; color: var(--accent); }
.save-bar { position: absolute; left: 0; right: 0; bottom: 0; height: 4px; background: currentColor; opacity: .6; transform-origin: left center; transform: scaleX(0); animation-name: savefill; animation-timing-function: cubic-bezier(.25, .8, .35, 1); animation-fill-mode: forwards; pointer-events: none; }
@keyframes savefill { to { transform: scaleX(.95); } }
.btn.ghost { border-style: dashed; color: var(--accent); background: transparent; }
.err { color: var(--danger); font-size: 13.5px; font-weight: 600; margin: 0; }
.chip.warn { background: var(--warn-soft); color: var(--warn); }
.chip.active { background: var(--accent-soft); color: var(--accent); }
.fp-progress { position: relative; height: 6px; border-radius: 3px; background: var(--surface-2); overflow: hidden; }
.fp-progress i { position: absolute; left: 0; top: 0; bottom: 0; background: var(--accent); transition: width .3s; }
.sheet strong.mono { overflow-wrap: anywhere; }
.swatches { display: flex; gap: 10px; flex-wrap: wrap; margin-bottom: 4px; }
.swatches button { width: 34px; height: 34px; border-radius: 50%; border: 2px solid var(--line); cursor: pointer; padding: 0; }
.swatches button[aria-pressed="true"] { outline: 3px solid var(--accent); outline-offset: 2px; }
@media (prefers-reduced-motion: reduce) { *, *::before, *::after { animation: none !important; transition: none !important; } }
`;

/* ---------- Icons ---------- */
const P = {
  lock: '<rect x="5" y="11" width="14" height="10" rx="2"/><path d="M8 11V7a4 4 0 0 1 8 0v4"/>',
  unlock: '<rect x="5" y="11" width="14" height="10" rx="2"/><path d="M8 11V7a4 4 0 0 1 7.6-1.8"/>',
  door: '<path d="M6 21V4a1 1 0 0 1 1-1h10a1 1 0 0 1 1 1v17"/><path d="M4 21h16"/><path d="M14.5 12h.01"/>',
  users: '<circle cx="9" cy="8" r="3.5"/><path d="M2.5 20c.8-3.6 3.4-5.5 6.5-5.5s5.7 1.9 6.5 5.5"/><path d="M16 4.6a3.5 3.5 0 0 1 0 6.8M18.5 14.8c1.6.8 2.6 2.5 3 5.2"/>',
  clock: '<circle cx="12" cy="12" r="9"/><path d="M12 7v5l3 2"/>',
  sliders: '<path d="M4 7h10M18 7h2M4 17h4M12 17h8"/><circle cx="16" cy="7" r="2"/><circle cx="10" cy="17" r="2"/>',
  refresh: '<path d="M20 12a8 8 0 1 1-2.3-5.7"/><path d="M20 4v5h-5"/>',
  sun: '<circle cx="12" cy="12" r="4"/><path d="M12 2v2M12 20v2M4.9 4.9l1.4 1.4M17.7 17.7l1.4 1.4M2 12h2M20 12h2M4.9 19.1l1.4-1.4M17.7 6.3l1.4-1.4"/>',
  moon: '<path d="M20 14.5A8 8 0 0 1 9.5 4a8 8 0 1 0 10.5 10.5z"/>',
  auto: '<circle cx="12" cy="12" r="9"/><path d="M12 3a9 9 0 0 1 0 18z" fill="currentColor"/>',
  warn: '<path d="M12 3.5 2.5 20h19L12 3.5z"/><path d="M12 10v4.5M12 17.5v.01"/>',
  shield: '<path d="M12 3l7 3v5c0 4.5-3 8.2-7 10-4-1.8-7-5.5-7-10V6l7-3z"/><path d="M9 12l2 2 4-4"/>',
  battery: '<rect x="2.5" y="7" width="16" height="10" rx="2"/><path d="M21.5 10.5v3M6 10.5v3M9.5 10.5v3"/>',
  ble: '<path d="M7 7l10 10-5 4V3l5 4L7 17"/>',
  night: '<path d="M20 14.5A8 8 0 0 1 9.5 4a8 8 0 1 0 10.5 10.5z"/><path d="M16 3v3M14.5 4.5h3"/>',
  trash: '<path d="M4 7h16M9 7V4h6v3M6.5 7l1 13h9l1-13"/>',
  x: '<path d="M6 6l12 12M18 6 6 18"/>',
  chev: '<path d="M9 6l6 6-6 6"/>',
  back: '<path d="M15 6l-6 6 6 6"/>',
  key: '<circle cx="8" cy="15" r="4.5"/><path d="M11.2 11.8 20 3M16 7l3 3"/>',
  list: '<path d="M9 6h11M9 12h11M9 18h11M4.5 6v.01M4.5 12v.01M4.5 18v.01"/>',
  home: '<path d="M3.5 11 12 4l8.5 7"/><path d="M6 9v11h12V9"/>',
  plus: '<path d="M12 5v14M5 12h14"/>',
  minus: '<path d="M5 12h14"/>',
  eye: '<path d="M2 12s3.6-7 10-7 10 7 10 7-3.6 7-10 7S2 12 2 12z"/><circle cx="12" cy="12" r="3"/>',
  upload: '<path d="M12 15V4M7 9l5-5 5 5"/><path d="M4 15v4a1 1 0 0 0 1 1h14a1 1 0 0 0 1-1v-4"/>',
};
const ico = (n, s = 20) => `<svg class="i" viewBox="0 0 24 24" width="${s}" height="${s}" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">${P[n]}</svg>`;
const esc = (s) => String(s).replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));

/* ---------- Helpers ---------- */
const pad = (n) => String(n).padStart(2, '0');
const fmt = (min) => (min === 1440 ? '24:00' : `${pad(Math.floor(min / 60) % 24)}:${pad(min % 60)}`);
const fmtEnd = (min) => fmt(min === 0 ? 1440 : min);   // end of a time window: 00:00 reads as 24:00
const parseHm = (v) => { const m = /^(\d{1,2}):(\d{2})/.exec(v || ''); return m ? +m[1] * 60 + +m[2] : null; };
const nowMin = () => { const d = new Date(); return d.getHours() * 60 + d.getMinutes(); };
const bytes = (s) => new TextEncoder().encode(s).length;
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const inWindow = (m, f, u) => (f === u ? true : f < u ? m >= f && m < u : m >= f || m < u);
const initials = (n) => n.trim().split(/\s+/).slice(0, 2).map((w) => w[0]).join('').toUpperCase() || '?';
const ago = (t) => tr.ago(Math.round((Date.now() - t) / 1000));
const duration = (sec) => { sec = Math.floor(sec); return tr.duration(Math.floor(sec / 86400), Math.floor((sec % 86400) / 3600), Math.floor((sec % 3600) / 60)); };

// Options of the YAML selects and state codes of the component (not translated; the texts are in TXT).
const RIGHTS = { ADMIN: { opt: 'Admin' }, PERMANENT: { opt: 'Permanent' }, TIMED: { opt: 'Timed' }, BLOCKED: { opt: 'Blocked' } };
const RIGHT_LETTER = { A: 'ADMIN', P: 'PERMANENT', T: 'TIMED', B: 'BLOCKED' };
const STATE_KEYS = ['LOCKED', 'UNLOCKED', 'OPENED', 'MOVING', 'UNKNOWN'];
const RELOCK = { NORMAL: { opt: 'Normal' }, ALWAYS: { opt: 'Always' }, PROGRAM: { opt: 'Program' } };
const BLE_CONNECTED = ['CONNECTED', 'ESTABLISHED'];
const BLE_LINKING = ['SEARCHING', 'DISCOVERED', 'READY_TO_CONNECT', 'CONNECTING', 'CONNECTED'];   // towards ESTABLISHED (CONNECTED: the lock's services are still being read)
const BLE_PASSING = ['INIT', 'DISCONNECTING', ...BLE_LINKING];   // on the way to another one (INIT stays while Bluetooth is off)
const bleText = (b) => tr.ble[b] || b || '–';

/* ---------- Texts: English (default) and German ----------
   The language follows the browser (the first of navigator.languages offered here, else English) unless
   one is chosen under Settings -> General (kept in localStorage). Both tables have the same keys. */
const WD_EN = ['Sun', 'Mon', 'Tue', 'Wed', 'Thu', 'Fri', 'Sat'];
const MON_EN = ['Jan', 'Feb', 'Mar', 'Apr', 'May', 'Jun', 'Jul', 'Aug', 'Sep', 'Oct', 'Nov', 'Dec'];
const WD_DE = ['So', 'Mo', 'Di', 'Mi', 'Do', 'Fr', 'Sa'];
const TXT = {
  en: {
    ago: (s) => (s < 60 ? 'just now' : s < 3600 ? `${Math.round(s / 60)} min ago` : s < 86400 ? `${Math.round(s / 3600)} h ago` : `${Math.round(s / 86400)} d ago`),
    duration: (d, h, m) => (d ? `${d} d ${h} h` : h ? `${h} h ${m} min` : `${m} min`),
    when: (o) => (o.days === 0 ? `Today ${o.hm}` : o.days === 1 ? `Yesterday ${o.hm}`
      : o.sameYear ? `${WD_EN[o.wd]} ${o.d} ${MON_EN[o.mo - 1]} ${o.hm}` : `${o.d} ${MON_EN[o.mo - 1]} ${o.y} ${o.hm}`),
    noTime: 'no time',
    error: (m) => `Error: ${m}`,
    noAnswerEsp: 'No answer from the ESP – the command may not have been carried out.',
    states: {
      LOCKED: { t: 'Locked', cap: 'Bolt extended' },
      UNLOCKED: { t: 'Unlocked', cap: 'Bolt retracted, the door opens with the handle' },
      OPENED: { t: 'Open', cap: 'Latch pulled, the door is free' },
      MOVING: { t: 'Moving …', cap: 'The motor is turning the cylinder' },
      UNKNOWN: { t: 'Unknown', cap: 'No clear answer from the lock' },
    },
    ble: { CONNECTED: 'Connected', ESTABLISHED: 'Connected', CONNECTING: 'Connecting …', DISCOVERED: 'Connecting …', IDLE: 'Disconnected', INIT: 'Starting …', DISCONNECTING: 'Disconnecting …', SEARCHING: 'Searching …', READY_TO_CONNECT: 'Connecting …' },
    rights: {
      ADMIN: { label: 'Admin', desc: 'May do everything, including managing users and schedules.' },
      PERMANENT: { label: 'Permanent', desc: 'May lock and unlock at any time.' },
      TIMED: { label: 'Timed', desc: 'May lock and unlock only during the access times below.' },
      BLOCKED: { label: 'Blocked', desc: 'May do nothing. The slot stays taken.' },
    },
    relock: {
      NORMAL: { label: 'Off', desc: 'The lock does not lock by itself.' },
      ALWAYS: { label: 'Always', desc: 'The lock locks again by itself shortly after every unlock.' },
      PROGRAM: { label: 'Schedule', desc: 'The lock locks by itself only within the time window below.' },
    },
    dir: { L: 'Left', R: 'Right' },
    pos: { V: 'Vertical', H: 'Horizontal' },
    posLower: { V: 'vertical', H: 'horizontal' },
    days: ['Mo', 'Tu', 'We', 'Th', 'Fr', 'Sa', 'Su'],
    connecting: 'Connecting …',
    noEsp: 'No connection to the ESP',
    appearance: 'Appearance',
    modes: { auto: 'System', light: 'Light', dark: 'Dark' },
    tabs: { schloss: 'Lock', benutzer: 'Users', zeitplan: 'Schedule', einstellungen: 'Settings' },
    navLabel: 'Sections',
    offlineLost: 'Connection to the ESP lost. The page reconnects by itself; the values may be outdated.',
    offlineConnecting: 'Connecting to the ESP …',
    now: 'Now',
    sceneLabel: (n, left) => `Lock: ${n}× to the ${left ? 'left' : 'right'}`,
    sceneAria: (state, pos, n, left) => `${state}. Key ${pos}, locks with ${n} ${n === 1 ? 'turn' : 'turns'} to the ${left ? 'left' : 'right'}.`,
    moving: (n, left) => `Turning ${n}× to the ${left ? 'left' : 'right'}`,
    movingLatch: (n, left) => `Turning ${n}× to the ${left ? 'left' : 'right'} and pulling the latch`,
    pullingLatch: 'Pulling the latch',
    daily: 'Daily',
    periodOrder: (a, b) => `Period ${a}–${b}: “until” must be after “from”.`,
    period5: 'Only 5-minute steps (e.g. 07:05, 07:10).',
    periodOverlap: 'Periods must not overlap or touch.',
    noLockAnswer: 'No answer from the lock.',
    logIncomplete: 'Log transfer incomplete.',
    confirmed: 'Confirmed by the lock.',
    saving: 'Saving …',
    lockCard: 'Lock',
    asOf: (x) => `Updated ${x}`,
    asOfUnknown: 'Not updated yet',
    refresh: 'Refresh',
    stateCap: (cap, pos) => `${cap} · key ${pos}`,
    actLock: 'Lock',
    actUnlock: 'Unlock',
    actOpen: 'Open',
    actOpenConfirm: 'Really open?',
    openHint: 'Tap again: “Open” pulls the latch and the door springs open.',
    battery: 'Battery',
    batteryLow: 'Low',
    ok: 'OK',
    lockWord: 'Lock',
    connection: 'Connection',
    bleToLock: 'Bluetooth to the lock',
    door: 'Door',
    doorOpen: 'Open',
    doorClosed: 'Closed',
    shellyBattery: (n) => `Shelly · battery ${n} %`,
    night: 'Night lock',
    off: 'Off',
    active: 'Active',
    ready: 'Ready',
    nightOffEsp: 'Switched off · ESP',
    autoLock: 'Auto lock',
    relockSchedule: (w) => `Schedule ${w}`,
    allDay: 'all day',
    relockTileSub: 'Setting in the lock, change it under Schedule',
    adminYes: (slot) => `<strong>This device is an admin</strong>${slot !== null ? ` (slot ${slot})` : ''} and may change users and schedules.`,
    adminNo: (r) => `<strong>This device is not an admin</strong> (rights: ${r}). Give it admin rights in the eqiva app, otherwise the lock refuses changes.`,
    usersHead: (n) => `Users · ${n} of 8 slots`,
    readListAgain: 'Read the list again',
    noName: '(no name)',
    slot: (n) => `Slot ${n}`,
    thisDevice: 'This device',
    noUsers: 'The lock reports no users.',
    noListYet: 'No list yet. Tap “Read the list again”.',
    free: (l) => `Free: slot ${l}. `,
    pairNewUsers: 'Pair new users in the eqiva app or with the key card.',
    notReadYet: 'not read yet',
    noWindow: 'no time window',
    allDayCap: 'All day',
    everyDay: (a, b, over) => `Every day from ${a} to ${b}${over ? ' (past midnight)' : ''}`,
    earlier: (l) => `${l} 15 minutes earlier`,
    later: (l) => `${l} 15 minutes later`,
    switchedOn: 'On',
    switchedOff: 'Off',
    nightNoAuto: 'The ESP does not lock by itself at night.',
    activeUntil: (x) => `Active until ${x}`,
    startsAt: (x) => `Starts at ${x}`,
    from: 'From',
    until: 'Until',
    nightDelay: 'Lock when the door has been closed this long (seconds)',
    nightHintDoor: (f, u, d) => `At ${f} the ESP locks if the door is closed. Until ${u} it also locks every time the door has been closed for ${d} s.`,
    nightHintNoDoor: (f) => `At ${f} the ESP locks. Without a door sensor it does not check whether the door is closed.`,
    tagLock: 'in the lock',
    mode: 'Mode',
    modeNotRead: 'Mode not read yet.',
    onlyWithSave: ' Takes effect only with “Save to lock”.',
    timeWindow: 'Time window',
    onlyInSchedule: ' (only in mode Schedule)',
    windowHint: (t) => `<strong style="color:var(--fg)">${t}.</strong> The same for every weekday: the lock stores no weekdays for auto lock. 15-minute steps.`,
    inLock: (m, w) => `In the lock: ${m}, time window ${w}`,
    readWindowAgain: 'Read the time window again',
    saveToLock: 'Save to lock',
    lockNoDoor: 'The lock does not know whether the door is closed. If it is open, the bolt extends anyway.',
    cardEmpty: 'Complete text from the QR code, starts with M.',
    cardBad: 'Unknown format: expected M, 12-character MAC, K, 32-character key.',
    cardOk: (mac, repl) => `Key card recognised · pairs with MAC ${mac}${repl ? ' – replaces the entered MAC' : ''}`,
    macEmpty: 'Empty = no door sensor – the night lock then goes by time only.',
    macOk: 'Format OK.',
    macBad: 'Not saved – format: AA:BB:CC:DD:EE:FF',
    fromLock: 'Values from the lock.',
    mountDiffers: (d, p, n) => `Not saved – in the lock: ${d}, ${p}, ${n} ${n === 1 ? 'turn' : 'turns'}.`,
    lockDoor: 'Lock and door',
    backSettings: 'Back to settings',
    unsaved: 'Not saved',
    connHead: 'Connection',
    mac: 'MAC address',
    userNo: 'User no.',
    userKey: 'User key',
    keyToggle: (shown) => (shown ? 'Hide key' : 'Show key'),
    connect: 'Connect',
    disconnect: 'Disconnect',
    resetConn: 'Reset connection',
    resetHint: 'Disconnects the lock and deletes the MAC address, user key and card key on this ESP. Then the setup starts for pairing again.',
    doorSensor: 'Door sensor',
    doorMac: 'MAC address (Shelly BLU Door/Window)',
    doorWait: 'The door state appears once the door has been opened or closed.',
    doorHint: 'Unencrypted BTHome (encryption off in the Shelly app). Leave empty if no door sensor is used.',
    mounting: 'Mounting',
    closingDir: 'Closing direction',
    keyPos: 'Key position',
    turnsToLock: 'Turns to lock',
    mountWarn: 'After saving, open the lock once (“Open” on the lock), otherwise it cannot lock.',
    mountHint: 'The selection changes the drawing right away; it goes to the lock only with “Save to lock”. The bar in the knob is the key, the green arrow the direction to lock.',
    general: 'General',
    name: 'Name',
    uptime: 'Uptime',
    page: 'Page',
    live: 'live',
    disconnected: 'disconnected',
    language: 'Language',
    langAuto: 'Browser',
    log: 'Log',
    logAdminOnly: 'Only an admin user can read the log.',
    loading: 'loading …',
    newEntries: ' · new entries',
    notLoaded: 'not loaded',
    autoCheck: 'Check automatically',
    autoOn: 'The ESP checks for new entries every 5 minutes and reports them to Home Assistant.',
    autoOff: 'Off: the ESP reads the log only when you ask for it.',
    autoAria: 'Check the log automatically',
    show: 'Show',
    logIdle: 'The list does not load by itself. “Show” shows what the ESP read last.',
    logEmpty: 'No entries in the lock.',
    less: 'Less',
    showAll: (n) => `Show all (${n})`,
    readFromLock: 'Read again from the lock',
    logAct: { L: 'Locked', U: 'Unlocked', O: 'Opened', '?': 'Unknown' },
    logSrc: { K: 'Key', B: 'Button on the lock', A: 'Automatic', '?': 'Unknown' },
    logRes: { '!': 'refused', x: 'failed', '?': 'unclear' },
    user: (n) => `User ${n}`,
    nameEmpty: 'The name must not be empty.',
    nameLong: 'Too long: at most 20 bytes, letters like ä or é count twice.',
    stNoAdmin: 'Not an admin – the access times cannot be read.',
    stReading: 'Reading from the lock …',
    stNotRead: 'Not read yet – read first, then edit.',
    stSent: 'Sent, waiting for the lock to confirm.',
    stRead: 'Read from the lock.',
    accessTimes: 'Access times',
    read: 'Read',
    tooManyBlocked: 'Too many periods to show – please check in the eqiva app. Saving is blocked.',
    fourPeriods: 'One day has 4 periods stored – please reduce them to 3, otherwise saving is not possible.',
    setDayAgain: (e) => `${e} – please set this day again.`,
    editDays: 'Edit days',
    periods: 'Periods (up to 3, 5-minute steps)',
    periodFrom: (k) => `Period ${k} from`,
    to: 'to',
    periodUntil: (k) => `Period ${k} until`,
    periodDelete: (k) => `Delete period ${k}`,
    period: 'Period',
    applyTo: (d) => `Apply to ${d}`,
    chooseDays: 'Choose days first',
    applyHint: 'Applying without a period means no access on these days. “Until 00:00” means until midnight. It goes to the lock only with “Save”.',
    close: 'Close',
    bytes: (b) => `${b} / 20 bytes`,
    rightsLabel: 'Rights',
    ownNote: 'Changing your own rights or removing yourself is not possible, as in the eqiva app.',
    noAccessConfirm: (n) => `Without periods ${n} has no access any more. Tap again to save.`,
    thisUser: 'this user',
    saveAnyway: 'Save anyway',
    save: 'Save',
    removeWarn: 'Permanent: the phone or card must be paired again afterwards.',
    cancel: 'Cancel',
    removeForever: 'Remove permanently',
    removeUser: 'Remove user',
    pairStartedToast: 'Pairing started. Keep the lock in pairing mode.',
    resetTitle: 'Reset the connection?',
    resetText: 'The ESP disconnects from the lock and forgets the MAC address, user key and card key. It must be paired again afterwards.',
    resetWarn: 'The previous user stays registered in the lock and takes a slot there – remove it in the eqiva app or under “Users” from another admin.',
    reset: 'Reset',
    pairOtherTitle: 'Pair a different lock?',
    pairOtherText: (a, b) => `The card belongs to the lock <strong class="mono">${a}</strong>, the entered one is <strong class="mono">${b}</strong>.`,
    pairOtherWarn: 'Pairing replaces the MAC address, user no. and user key – the previous lock is then no longer connected to this ESP.',
    pair: 'Pair',
    wizSteps: { pair: 'Pair', mount: 'Mounting', door: 'Door sensor' },
    paired: 'Paired. User no. and key are stored.',
    pStarted: (mac) => `Pairing started${mac ? ` · lock ${mac}` : ''}`,
    pFound: 'Lock found',
    pSearching: 'Searching for the lock …',
    pConnected: 'Connected – pairing request sent',
    pConnect: 'Connect',
    pConfirm: 'Confirmation from the lock (is it flashing?)',
    pElapsed: (s, max) => `${s} s – up to ${max} s`,
    pNotFound: 'The lock has not been found yet. Is it in range? “Try again” restarts the search.',
    pRefused: 'The lock refused the pairing. Is it flashing (hold the open button for 5 s)? Does the card belong to this lock? Then “Try again”.',
    notPaired: 'This ESP is not paired with a lock yet.',
    wiz1: 'Scan the QR code of the key card with the camera app and paste the text below – it also contains the lock’s MAC.',
    wiz2: 'Hold the open button on the lock for 5 s until it flashes.',
    wiz3: 'Tap “Pair”. MAC, user no. and key are taken over as soon as the lock confirms.',
    cardKey: 'Card key',
    pNoConfirm: 'No confirmation from the lock. Is it still flashing (pairing mode)? Then “Try again”.',
    pairing: 'Pairing …',
    tryAgain: 'Try again',
    mountIntro: 'How the lock sits on the door. The selection applies only after “Save to lock”.',
    skip: 'Skip',
    next: 'Next',
    doorIntro: 'Optional: the Shelly BLU Door/Window the night lock uses to check whether the door is closed.',
    doorMacWiz: 'MAC address of the door sensor',
    done: 'Done',
    setup: 'Setup',
    stepOf: (n, m, s) => `Step ${n} of ${m} · ${s}`,
    laterBtn: 'Later',
    reqStatus: 'Requesting the status …',
    sent: { lock: 'Lock sent.', unlock: 'Unlock sent.', open: 'Open sent.' },
    readingUsers: 'Reading the user list …',
    nothingChanged: 'Nothing changed.',
    partName: 'name',
    partRights: 'rights',
    partAccess: 'access times',
    notConfirmed: (l) => `Not confirmed: ${l} – please check and save again.`,
    clearing: (n) => `Clearing slot ${n} …`,
    nightSwitched: (on) => `Night lock switched ${on ? 'on' : 'off'}.`,
    logAutoSwitched: (on) => `Automatic log check switched ${on ? 'on' : 'off'}.`,
    readingWindow: 'Reading the time window …',
    relockFail: (parts) => `Not applied: the lock reports ${parts.join(' and ')}. Please try again.`,
    failMode: (m) => `mode “${m}”`,
    failWindow: (w) => `time window “${w}”`,
    mountFail: (lm) => `Mounting not confirmed${lm ? ` – in the lock: ${lm}` : ''}. Please try again.`,
    mountOk: 'Mounting saved. Now open the lock once (“Open” on the lock), otherwise it does not lock.',
    disconnecting: 'Disconnecting.',
    pasteCard: 'Please paste the card key first.',
    cardUnknown: 'The card key has an unknown format.',
    resetDone: 'Connection reset. Now pair again.',
    savedTime: (from, x) => `Saved: ${from ? 'from' : 'until'} ${x}.`,
    doorMacSaved: (v) => `Door sensor MAC saved: ${v}.`,
    doorOff: 'Door sensor switched off.',
    delay: (x) => `Delay: ${x} s.`,
    transport: 'Bluetooth to the lock disturbed – a command may have been lost.',
    tNotAdmin: 'Refused: the ESP is not an admin on the lock.',
    tRefused: 'The lock refused the last command.',
    tDropped: (open) => `Lock not reachable – “${open ? 'Open' : 'Unlock'}” dropped.`,
    tNotSent: 'Access times not sent completely – please read again.',
    espReports: (t) => `ESP reports: ${t}`,
    fpTitle: 'Fingerprints',
    fpTag: 'Sensor',
    fpReady: 'Ready – place a finger',
    fpScanning: 'Reading the finger …',
    fpMatched: (n) => `Recognised: ${n}`,
    fpUnmatched: 'Finger not recognised',
    fpMisplaced: 'Finger misplaced – place it flat again',
    fpPlaceFinger: 'Enrolling: place the finger on the sensor',
    fpScanOf: (k, n) => (n ? `Scan ${k} of ${n} done – lift the finger and place it again` : `Scan ${k} done – lift the finger and place it again`),
    fpNoAnswer: 'No answer from the sensor for 60 s – cancel and try again.',
    fpFingers: 'Fingers',
    fpUsed: (c, cap) => `${c} of ${cap} slots used`,
    fpSecurity: 'Security level',
    fpLast: 'Last recognised',
    fpLastShort: 'last recognised',
    fpQuality: (q) => `quality ${q}`,
    fpId: (id) => `ID ${id}`,
    fpIdName: (id) => `Finger ${id}`,
    fpNameIt: (id) => `Name finger ${id}`,
    fpNoneNamed: 'No named fingers yet.',
    fpUnknown: (n) => `${n} ${n === 1 ? 'finger' : 'fingers'} without a name (enrolled before the list or elsewhere): place it on the sensor, then tap “Name finger”.`,
    fpNew: 'Enroll a new finger',
    fpIdLabel: 'ID on the sensor',
    fpScans: 'Scans',
    fpEnroll: 'Enroll',
    fpOverwrite: (id, n) => `ID ${id} belongs to ${n} – enrolling replaces that finger.`,
    fpUnknownIds: 'Fingers without a name may use any ID: if this ID is taken, enrolling replaces that finger.',
    fpIdRange: (max) => `The ID must be between 0 and ${max}.`,
    fpEnrollStarted: 'Enrolling: place the finger on the sensor.',
    fpEnrolled: (n) => `Finger enrolled: ${n}.`,
    fpEnrolledNoName: (id) => `Finger ${id} enrolled.`,
    fpEnrollFailed: 'Enrolling failed – please try again.',
    fpCancelled: 'Enrolling cancelled.',
    fpNamesFull: 'Too many names (the list holds 255 characters).',
    fpNameSaved: 'Name saved.',
    fpDeleteFinger: 'Delete finger',
    fpDeleteWarn: 'The sensor forgets this finger; it no longer opens the door.',
    fpDeleteForever: 'Delete',
    fpDeleted: (n) => `${n} deleted.`,
    fpDeleteAll: 'Delete all fingers',
    fpDeleteAllWarn: 'All fingers are deleted from the sensor – no finger opens the door any more.',
    fpAllDeleted: 'All fingers deleted.',
    fpLed: 'LED when idle',
    fpLedMode: 'LED mode',
    fpLedColors: { RED: 'Red', BLUE: 'Blue', PURPLE: 'Purple', GREEN: 'Green', YELLOW: 'Yellow', CYAN: 'Cyan', WHITE: 'White' },
    fpLedModes: { BREATHING: 'Breathing', FLASHING: 'Flashing', ALWAYS_ON: 'On', ALWAYS_OFF: 'Off', GRADUAL_ON: 'Fade in', GRADUAL_OFF: 'Fade out' },
    fpOpensDoor: 'Every enrolled finger opens the door.',
    fpOpensDoorAcc: 'Every enrolled finger opens the door unless its access says otherwise.',
    fpDenied: (n, why) => `${n} recognised, but no access${why ? ` (${why})` : ''}`,
    accError: (who) => `Not saved: ${who} – invalid entry or the list is full.`,
    accReasons: { blocked: 'blocked', time: 'outside its times', notime: 'the ESP’s clock is not set yet', unknown: 'no entry' },
    accRightsDesc: { PERMANENT: 'Opens at any time.', TIMED: 'Opens only during the access times below (the ESP’s local time).', BLOCKED: 'Never opens. The entry stays.' },
    accStReading: 'Reading from the ESP …',
    accStRead: 'Read from the ESP.',
    accStBad: 'These times cannot be shown here – read again.',
    accApplyHint: 'Applying without a period means no access on these days. “Until 00:00” means until midnight. It is stored on the ESP only with “Save”.',
    accSaved: 'Access saved.',
    fpNameCount: (n) => `${n} / 24 characters`,
    fpSaved: 'Name and access saved.',
    pairOpen: 'Ready to pair',   // Apple Home and Matter
    hkPaired: 'Set up',
    hkCode: 'Setup code',
    hkHow: 'In the Home app: + → Add Accessory, then scan the QR code. If this page is open on the same iPhone: “More options”, choose the lock and enter the code.',
    hkOnce: 'The lock is not certified by Apple, so iOS asks for a confirmation.',
    hkPairedHint: 'The lock is in Apple Home. More people get access there by inviting them to the home.',
    hkNewCode: 'Generate a new code',
    hkNewCodeDone: 'HomeKit restarted with a new code.',
    hkRestart: 'Restart HomeKit',
    hkRestartDone: 'HomeKit restarted.',
    hkReset: 'Reset Apple Home',
    hkResetTitle: 'Reset Apple Home?',
    hkResetText: 'The ESP forgets all Apple devices. The lock can then be added again with a QR code.',
    hkResetWarn: 'Also remove the lock in the Home app, it stays there as “No Response”.',
    hkResetDone: 'Apple Home was reset.',
    mtClosed: 'Pairing closed',
    mtCode: 'Pairing code',
    mtHow: 'In Google Home, Alexa, Apple Home or Home Assistant: add a device → Matter, then scan the QR code or enter the pairing code.',
    mtClosedHint: 'To add the lock to another app, allow pairing again, or share it from an app that already has it.',
    mtAllow: 'Allow pairing',
    mtAllowDone: 'The lock can be added now.',
    mtReset: 'Reset Matter',
    mtResetTitle: 'Reset Matter?',
    mtResetText: 'The ESP forgets all Matter apps and hubs. The lock can then be added again with the QR code.',
    mtResetWarn: 'Also remove the lock in the apps that had it, it stays there as unreachable.',
    mtResetDone: 'Matter was reset, the ESP is restarting.',
    optDoor: 'Show door sensor (Shelly)',
    optDoorHint: 'Shows the door sensor as a contact sensor of its own, e.g. for locking after closing.',
    optLatch: 'Pull the latch when unlocking',
    optLatchHint: 'Unlocking then opens the door.',
    optBell: 'Doorbell',
    optOn: 'Apple Home',
    optOnHint: 'Off: Apple Home does not see the lock. A pairing is kept.',
    hkBellHint: 'Rings in Apple Home: notification on the devices, chime on HomePods.',
    mtBellHint: 'Appears as a button for automations, not as a doorbell. As far as known, Apple Home does not support Matter doorbells.',
    optBattery: 'Lock battery in %',
    optBatteryHint: 'Estimated, the lock only reports good (100 %) or low (10 %). Meant for Alexa, which shows 0 % without a percentage.',
    optSwitched: (name, on) => `${name}: ${on ? 'on' : 'off'}.`,
    firmware: 'Firmware',
    fwFile: 'Upload a file',
    fwChoose: 'Choose file',
    fwNoFile: 'no file chosen',
    fwFileHint: 'In ESPHome: Install → Manual download → “OTA format” (file …ota.bin).',
    fwEmpty: 'The file is empty.',
    fwFactory: 'This is the “Factory format” (for USB) – choose the “OTA format” (…ota.bin).',
    fwNotImage: 'Not an ESP32 firmware file.',
    fwInstall: 'Install',
    fwUrl: 'Firmware URL',
    fwUrlEmpty: 'Address without .bin – the device loads <url>.bin and checks it with <url>.md5.',
    fwUrlFiles: (bin, md5) => `Loads ${bin} and checks it with ${md5}.`,
    fwUrlBad: 'Must start with http:// or https://.',
    fwUrlLong: 'At most 255 characters.',
    fwUrlSaved: 'Firmware URL saved.',
    fwFromUrl: 'Load from URL and install',
    fwUploading: (p) => `Uploading … ${p} %`,
    fwDownloading: (p) => (p ? `The device loads the firmware … ${p} %` : 'The device loads the firmware …'),
    fwRebooting: 'Installed – the device restarts …',
    fwDone: 'Update done – the device runs the new firmware.',
    fwBusy: 'Another update is running – try again later.',
    fwRejected: 'The device refused the file and keeps its current firmware.',
    fwBroken: 'Upload interrupted – the device keeps its current firmware.',
    fwFailed: (t) => `Update failed: ${t}`,
    fwNoRestart: 'The device did not restart – the update failed (details in the ESPHome log).',
    fwNoAnswer: 'No answer from the device for 5 minutes – check it in ESPHome.',
    fwConfirmTitle: 'Install firmware?',
    fwConfirmFile: (n) => `The device installs <strong class="mono">${n}</strong> and restarts.`,
    fwConfirmUrl: (n) => `The device loads <strong class="mono">${n}</strong>, checks it against the .md5 file and restarts.`,
    fwConfirmWarn: 'During the update (about 1–2 minutes) the lock cannot be operated through this device. Do not switch it off.',
  },
  de: {
    ago: (s) => (s < 60 ? 'gerade eben' : s < 3600 ? `vor ${Math.round(s / 60)} min` : s < 86400 ? `vor ${Math.round(s / 3600)} h` : `vor ${Math.round(s / 86400)} T`),
    duration: (d, h, m) => (d ? `${d} T ${h} h` : h ? `${h} h ${m} min` : `${m} min`),
    when: (o) => {
      const dm = `${pad(o.d)}.${pad(o.mo)}.`;
      return o.days === 0 ? `Heute ${o.hm}` : o.days === 1 ? `Gestern ${o.hm}`
        : o.sameYear ? `${WD_DE[o.wd]} ${dm} ${o.hm}` : `${dm}${String(o.y).slice(2)} ${o.hm}`;
    },
    noTime: 'ohne Zeit',
    error: (m) => `Fehler: ${m}`,
    noAnswerEsp: 'Keine Antwort vom ESP – Befehl vielleicht nicht ausgeführt.',
    states: {
      LOCKED: { t: 'Verriegelt', cap: 'Riegel ausgefahren' },
      UNLOCKED: { t: 'Aufgeschlossen', cap: 'Riegel eingefahren, Tür öffnet mit der Klinke' },
      OPENED: { t: 'Geöffnet', cap: 'Falle gezogen, die Tür ist frei' },
      MOVING: { t: 'Bewegt sich …', cap: 'Der Antrieb dreht den Zylinder' },
      UNKNOWN: { t: 'Unbekannt', cap: 'Keine eindeutige Rückmeldung vom Schloss' },
    },
    ble: { CONNECTED: 'Verbunden', ESTABLISHED: 'Verbunden', CONNECTING: 'Verbinde …', DISCOVERED: 'Verbinde …', IDLE: 'Getrennt', INIT: 'Startet …', DISCONNECTING: 'Trennt …', SEARCHING: 'Sucht …', READY_TO_CONNECT: 'Verbinde …' },
    rights: {
      ADMIN: { label: 'Admin', desc: 'Darf alles, auch Benutzer und Zeitpläne verwalten.' },
      PERMANENT: { label: 'Dauerhaft', desc: 'Darf jederzeit auf- und zuschließen.' },
      TIMED: { label: 'Zeitgesteuert', desc: 'Darf nur zu den Zugangszeiten unten auf- und zuschließen.' },
      BLOCKED: { label: 'Gesperrt', desc: 'Darf nichts. Der Platz bleibt belegt.' },
    },
    relock: {
      NORMAL: { label: 'Aus', desc: 'Das Schloss verriegelt nicht von selbst.' },
      ALWAYS: { label: 'Immer', desc: 'Das Schloss verriegelt kurz nach jedem Aufschließen wieder von selbst.' },
      PROGRAM: { label: 'Zeitplan', desc: 'Das Schloss verriegelt nur im Zeitfenster unten von selbst.' },
    },
    dir: { L: 'Links', R: 'Rechts' },
    pos: { V: 'Senkrecht', H: 'Waagerecht' },
    posLower: { V: 'senkrecht', H: 'waagerecht' },
    days: ['Mo', 'Di', 'Mi', 'Do', 'Fr', 'Sa', 'So'],
    connecting: 'Verbinde …',
    noEsp: 'Keine Verbindung zum ESP',
    appearance: 'Darstellung',
    modes: { auto: 'Wie System', light: 'Hell', dark: 'Dunkel' },
    tabs: { schloss: 'Schloss', benutzer: 'Benutzer', zeitplan: 'Zeitplan', einstellungen: 'Einstellungen' },
    navLabel: 'Bereiche',
    offlineLost: 'Verbindung zum ESP unterbrochen. Die Seite verbindet sich von selbst neu, die Werte können veraltet sein.',
    offlineConnecting: 'Verbinde mit dem ESP …',
    now: 'Jetzt',
    sceneLabel: (n, left) => `Zu: ${n}× ${left ? 'links' : 'rechts'} herum`,
    sceneAria: (state, pos, n, left) => `${state}. Schlüssel ${pos}, verriegelt mit ${n} Umdrehungen ${left ? 'links' : 'rechts'} herum.`,
    moving: (n, left) => `Dreht ${n}× ${left ? 'links' : 'rechts'} herum`,
    movingLatch: (n, left) => `Dreht ${n}× ${left ? 'links' : 'rechts'} herum und zieht die Falle`,
    pullingLatch: 'Zieht die Falle',
    daily: 'Täglich',
    periodOrder: (a, b) => `Zeitraum ${a}–${b}: „bis“ muss nach „von“ liegen.`,
    period5: 'Nur 5-Minuten-Schritte (z. B. 07:05, 07:10).',
    periodOverlap: 'Zeiträume dürfen sich nicht überschneiden oder direkt aneinandergrenzen.',
    noLockAnswer: 'Keine Antwort vom Schloss.',
    logIncomplete: 'Protokoll unvollständig übertragen.',
    confirmed: 'Vom Schloss bestätigt.',
    saving: 'Wird gespeichert …',
    lockCard: 'Schloss',
    asOf: (x) => `Stand: ${x}`,
    asOfUnknown: 'Stand: unbekannt',
    refresh: 'Aktualisieren',
    stateCap: (cap, pos) => `${cap} · Schlüssel ${pos}`,
    actLock: 'Zu',
    actUnlock: 'Auf',
    actOpen: 'Öffnen',
    actOpenConfirm: 'Wirklich öffnen?',
    openHint: 'Noch einmal tippen: „Öffnen“ zieht die Falle, die Tür springt auf.',
    battery: 'Batterie',
    batteryLow: 'Schwach',
    ok: 'OK',
    lockWord: 'Schloss',
    connection: 'Verbindung',
    bleToLock: 'Bluetooth zum Schloss',
    door: 'Tür',
    doorOpen: 'Offen',
    doorClosed: 'Geschlossen',
    shellyBattery: (n) => `Shelly · Batterie ${n} %`,
    night: 'Nachtverriegelung',
    off: 'Aus',
    active: 'Aktiv',
    ready: 'Bereit',
    nightOffEsp: 'Ausgeschaltet · ESP',
    autoLock: 'Automatisch verriegeln',
    relockSchedule: (w) => `Zeitplan ${w}`,
    allDay: 'ganztägig',
    relockTileSub: 'Einstellung im Schloss, änderbar unter Zeitplan',
    adminYes: (slot) => `<strong>Dieses Gerät ist Admin</strong>${slot !== null ? ` (Platz ${slot})` : ''} und darf Benutzer und Zeitpläne ändern.`,
    adminNo: (r) => `<strong>Dieses Gerät ist kein Admin</strong> (Rechte: ${r}). Gib ihm in der eqiva-App Admin-Rechte, sonst lehnt das Schloss Änderungen ab.`,
    usersHead: (n) => `Benutzer · ${n} von 8 Plätzen`,
    readListAgain: 'Liste neu lesen',
    noName: '(ohne Namen)',
    slot: (n) => `Platz ${n}`,
    thisDevice: 'Dieses Gerät',
    noUsers: 'Das Schloss meldet keine Benutzer.',
    noListYet: 'Noch keine Liste. Tippe auf „Liste neu lesen“.',
    free: (l) => `Frei: Platz ${l}. `,
    pairNewUsers: 'Neue Benutzer koppelst du in der eqiva-App oder mit der Schlüsselkarte.',
    notReadYet: 'noch nicht gelesen',
    noWindow: 'kein Zeitfenster',
    allDayCap: 'Ganztägig',
    everyDay: (a, b, over) => `Jeden Tag von ${a} bis ${b}${over ? ' (über Mitternacht)' : ''}`,
    earlier: (l) => `${l} 15 Minuten früher`,
    later: (l) => `${l} 15 Minuten später`,
    switchedOn: 'Eingeschaltet',
    switchedOff: 'Ausgeschaltet',
    nightNoAuto: 'Der ESP verriegelt nachts nicht von selbst.',
    activeUntil: (x) => `Aktiv bis ${x}`,
    startsAt: (x) => `Startet um ${x}`,
    from: 'Von',
    until: 'Bis',
    nightDelay: 'Verriegeln, wenn die Tür so lange zu ist (Sekunden)',
    nightHintDoor: (f, u, d) => `Um ${f} verriegelt der ESP, wenn die Tür zu ist. Bis ${u} verriegelt er außerdem jedes Mal, sobald die Tür ${d} s geschlossen ist.`,
    nightHintNoDoor: (f) => `Um ${f} verriegelt der ESP. Ohne Türsensor prüft er nicht, ob die Tür zu ist.`,
    tagLock: 'im Schloss',
    mode: 'Modus',
    modeNotRead: 'Modus noch nicht gelesen.',
    onlyWithSave: ' Wird erst mit „Im Schloss speichern“ übernommen.',
    timeWindow: 'Zeitfenster',
    onlyInSchedule: ' (wirkt nur im Modus Zeitplan)',
    windowHint: (t) => `<strong style="color:var(--fg)">${t}.</strong> Gilt für alle Wochentage gleich: Für das automatische Verriegeln speichert das Schloss keine Wochentage. Raster 15 Minuten.`,
    inLock: (m, w) => `Im Schloss: ${m}, Zeitfenster ${w}`,
    readWindowAgain: 'Zeitfenster neu lesen',
    saveToLock: 'Im Schloss speichern',
    lockNoDoor: 'Das Schloss weiß nicht, ob die Tür zu ist. Steht sie offen, fährt der Riegel trotzdem aus.',
    cardEmpty: 'Kompletter Text aus dem QR-Code, beginnt mit M.',
    cardBad: 'Unbekanntes Format: erwartet M, 12 Zeichen MAC, K, 32 Zeichen Schlüssel.',
    cardOk: (mac, repl) => `Schlüsselkarte erkannt · koppelt mit MAC ${mac}${repl ? ' – ersetzt die eingetragene MAC' : ''}`,
    macEmpty: 'Leer = kein Türsensor – die Nachtverriegelung geht dann nur nach Uhrzeit.',
    macOk: 'Format in Ordnung.',
    macBad: 'Nicht gespeichert – Format: AA:BB:CC:DD:EE:FF',
    fromLock: 'Werte aus dem Schloss.',
    mountDiffers: (d, p, n) => `Nicht gespeichert – im Schloss: ${d}, ${p}, ${n} Umdrehung${n === 1 ? '' : 'en'}.`,
    lockDoor: 'Schloss und Tür',
    backSettings: 'Zurück zu den Einstellungen',
    unsaved: 'Nicht gespeichert',
    connHead: 'Verbindung',
    mac: 'MAC-Adresse',
    userNo: 'Benutzer-Nr.',
    userKey: 'Benutzer-Schlüssel',
    keyToggle: (shown) => `Schlüssel ${shown ? 'verbergen' : 'zeigen'}`,
    connect: 'Verbinden',
    disconnect: 'Trennen',
    resetConn: 'Verbindung zurücksetzen',
    resetHint: 'Trennt das Schloss und löscht MAC-Adresse, Benutzer-Schlüssel und Karten-Schlüssel auf diesem ESP. Danach startet die Einrichtung zum neuen Koppeln.',
    doorSensor: 'Türsensor',
    doorMac: 'MAC-Adresse (Shelly BLU Door/Window)',
    doorWait: 'Der Türzustand erscheint, sobald die Tür einmal geöffnet oder geschlossen wurde.',
    doorHint: 'Unverschlüsseltes BTHome (Verschlüsselung in der Shelly-App aus). Leer lassen, wenn kein Türsensor genutzt wird.',
    mounting: 'Montage',
    closingDir: 'Schließrichtung',
    keyPos: 'Schlüssel steckt',
    turnsToLock: 'Umdrehungen zum Verriegeln',
    mountWarn: 'Nach dem Speichern muss das Schloss einmal geöffnet werden („Öffnen“ am Schloss), sonst kann es nicht abschließen.',
    mountHint: 'Die Auswahl wirkt sofort auf die Grafik, ans Schloss geht sie erst mit „Im Schloss speichern“. Der Strich im Knauf ist der Schlüssel, der grüne Pfeil die Richtung zum Verriegeln.',
    general: 'Allgemein',
    name: 'Name',
    uptime: 'Laufzeit',
    page: 'Seite',
    live: 'live verbunden',
    disconnected: 'getrennt',
    language: 'Sprache',
    langAuto: 'Browser',
    log: 'Protokoll',
    logAdminOnly: 'Das Protokoll kann nur ein Admin-Benutzer lesen.',
    loading: 'wird geladen …',
    newEntries: ' · neue Einträge',
    notLoaded: 'nicht geladen',
    autoCheck: 'Automatisch prüfen',
    autoOn: 'Der ESP prüft alle 5 Minuten auf neue Einträge und meldet sie an Home Assistant.',
    autoOff: 'Aus: Der ESP liest das Protokoll nur, wenn du es anforderst.',
    autoAria: 'Protokoll automatisch prüfen',
    show: 'Anzeigen',
    logIdle: 'Die Liste lädt nicht von selbst. „Anzeigen“ zeigt den Stand, den der ESP zuletzt gelesen hat.',
    logEmpty: 'Keine Einträge im Schloss.',
    less: 'Weniger',
    showAll: (n) => `Alle anzeigen (${n})`,
    readFromLock: 'Neu aus dem Schloss lesen',
    logAct: { L: 'Abgeschlossen', U: 'Aufgeschlossen', O: 'Geöffnet', '?': 'Unbekannt' },
    logSrc: { K: 'Schlüssel', B: 'Taste am Schloss', A: 'Automatisch', '?': 'Unbekannt' },
    logRes: { '!': 'abgelehnt', x: 'fehlgeschlagen', '?': 'unklar' },
    user: (n) => `Benutzer ${n}`,
    nameEmpty: 'Der Name darf nicht leer sein.',
    nameLong: 'Zu lang: höchstens 20 Bytes, Umlaute zählen doppelt.',
    stNoAdmin: 'Kein Admin – die Zugangszeiten lassen sich nicht lesen.',
    stReading: 'Wird aus dem Schloss gelesen …',
    stNotRead: 'Noch nicht gelesen – erst lesen, dann bearbeiten.',
    stSent: 'Gesendet, Bestätigung vom Schloss steht aus.',
    stRead: 'Aus dem Schloss gelesen.',
    accessTimes: 'Zugangszeiten',
    read: 'Lesen',
    tooManyBlocked: 'Zu viele Zeiträume zum Anzeigen – bitte in der eqiva-App prüfen. Speichern ist gesperrt.',
    fourPeriods: 'An einem Tag sind 4 Zeiträume gespeichert – bitte auf 3 kürzen, sonst lässt sich nicht speichern.',
    setDayAgain: (e) => `${e} – bitte diesen Tag neu setzen.`,
    editDays: 'Tage bearbeiten',
    periods: 'Zeiträume (bis zu 3, Raster 5 min)',
    periodFrom: (k) => `Zeitraum ${k} von`,
    to: 'bis',
    periodUntil: (k) => `Zeitraum ${k} bis`,
    periodDelete: (k) => `Zeitraum ${k} löschen`,
    period: 'Zeitraum',
    applyTo: (d) => `Für ${d} übernehmen`,
    chooseDays: 'Erst Tage wählen',
    applyHint: 'Übernehmen ohne Zeitraum heißt: an diesen Tagen kein Zugang. „Bis 00:00“ bedeutet bis Mitternacht. Ans Schloss geht es erst mit „Speichern“.',
    close: 'Schließen',
    bytes: (b) => `${b} / 20 Bytes`,
    rightsLabel: 'Rechte',
    ownNote: 'Eigene Rechte ändern und sich selbst entfernen geht nicht, wie in der eqiva-App.',
    noAccessConfirm: (n) => `Ohne Zeiträume hat ${n} keinen Zugang mehr. Zum Speichern noch einmal tippen.`,
    thisUser: 'dieser Benutzer',
    saveAnyway: 'Trotzdem speichern',
    save: 'Speichern',
    removeWarn: 'Endgültig: Das Handy oder die Karte muss danach neu gekoppelt werden.',
    cancel: 'Abbrechen',
    removeForever: 'Endgültig entfernen',
    removeUser: 'Benutzer entfernen',
    pairStartedToast: 'Kopplung gestartet. Halte das Schloss im Koppelmodus.',
    resetTitle: 'Verbindung zurücksetzen?',
    resetText: 'Der ESP trennt sich vom Schloss und vergisst MAC-Adresse, Benutzer-Schlüssel und Karten-Schlüssel. Danach muss er neu gekoppelt werden.',
    resetWarn: 'Der bisherige Benutzer bleibt im Schloss angelegt und belegt dort einen Platz – entfernen in der eqiva-App oder unter „Benutzer“ von einem anderen Admin.',
    reset: 'Zurücksetzen',
    pairOtherTitle: 'Anderes Schloss koppeln?',
    pairOtherText: (a, b) => `Die Karte gehört zum Schloss <strong class="mono">${a}</strong>, eingetragen ist <strong class="mono">${b}</strong>.`,
    pairOtherWarn: 'Beim Koppeln werden MAC-Adresse, Benutzer-Nr. und Benutzer-Schlüssel ersetzt – das bisherige Schloss ist danach nicht mehr mit diesem ESP verbunden.',
    pair: 'Koppeln',
    wizSteps: { pair: 'Koppeln', mount: 'Montage', door: 'Türsensor' },
    paired: 'Gekoppelt. Benutzer-Nr. und Schlüssel sind gespeichert.',
    pStarted: (mac) => `Kopplung gestartet${mac ? ` · Schloss ${mac}` : ''}`,
    pFound: 'Schloss gefunden',
    pSearching: 'Suche das Schloss …',
    pConnected: 'Verbunden – Kopplungsanfrage gesendet',
    pConnect: 'Verbinden',
    pConfirm: 'Bestätigung vom Schloss (blinkt es?)',
    pElapsed: (s, max) => `${s} s – bis zu ${max} s`,
    pNotFound: 'Das Schloss wurde noch nicht gefunden. Ist es in Reichweite? „Erneut versuchen“ startet die Suche neu.',
    pRefused: 'Das Schloss hat die Kopplung abgelehnt. Blinkt es (Öffnen-Taste 5 s halten)? Gehört die Karte zu diesem Schloss? Dann „Erneut versuchen“.',
    notPaired: 'Dieser ESP ist noch mit keinem Schloss gekoppelt.',
    wiz1: 'Den QR-Code der Schlüsselkarte mit der Kamera-App lesen und den Text unten einfügen – er enthält auch die MAC des Schlosses.',
    wiz2: 'Am Schloss die Öffnen-Taste 5 s halten, bis es blinkt.',
    wiz3: '„Koppeln“ tippen. MAC, Benutzer-Nr. und Schlüssel werden übernommen, sobald das Schloss bestätigt.',
    cardKey: 'Karten-Schlüssel',
    pNoConfirm: 'Keine Bestätigung vom Schloss. Blinkt es noch (Koppelmodus)? Dann „Erneut versuchen“.',
    pairing: 'Koppelt …',
    tryAgain: 'Erneut versuchen',
    mountIntro: 'Wie das Schloss an der Tür sitzt. Die Auswahl gilt erst nach „Im Schloss speichern“.',
    skip: 'Überspringen',
    next: 'Weiter',
    doorIntro: 'Optional: der Shelly BLU Door/Window, mit dem die Nachtverriegelung prüft, ob die Tür zu ist.',
    doorMacWiz: 'MAC-Adresse des Türsensors',
    done: 'Fertig',
    setup: 'Einrichtung',
    stepOf: (n, m, s) => `Schritt ${n} von ${m} · ${s}`,
    laterBtn: 'Später',
    reqStatus: 'Status wird abgefragt …',
    sent: { lock: 'Zuschließen gesendet.', unlock: 'Aufschließen gesendet.', open: 'Öffnen gesendet.' },
    readingUsers: 'Benutzerliste wird gelesen …',
    nothingChanged: 'Nichts geändert.',
    partName: 'Name',
    partRights: 'Rechte',
    partAccess: 'Zugangszeiten',
    notConfirmed: (l) => `Nicht bestätigt: ${l} – bitte prüfen und erneut speichern.`,
    clearing: (n) => `Platz ${n} wird geleert …`,
    nightSwitched: (on) => `Nachtverriegelung ${on ? 'eingeschaltet' : 'ausgeschaltet'}.`,
    logAutoSwitched: (on) => `Automatische Protokollprüfung ${on ? 'eingeschaltet' : 'ausgeschaltet'}.`,
    readingWindow: 'Zeitfenster wird gelesen …',
    relockFail: (parts) => `Nicht übernommen: Das Schloss meldet ${parts.join(' und ')}. Bitte erneut versuchen.`,
    failMode: (m) => `Modus „${m}“`,
    failWindow: (w) => `Zeitfenster „${w}“`,
    mountFail: (lm) => `Montage nicht bestätigt${lm ? ` – im Schloss: ${lm}` : ''}. Bitte erneut versuchen.`,
    mountOk: 'Montage gespeichert. Jetzt das Schloss einmal öffnen („Öffnen“ am Schloss), sonst schließt es nicht ab.',
    disconnecting: 'Verbindung wird getrennt.',
    pasteCard: 'Bitte zuerst den Karten-Schlüssel einfügen.',
    cardUnknown: 'Der Karten-Schlüssel hat ein unbekanntes Format.',
    resetDone: 'Verbindung zurückgesetzt. Jetzt neu koppeln.',
    savedTime: (from, x) => `Gespeichert: ${from ? 'Von' : 'Bis'} ${x}.`,
    doorMacSaved: (v) => `Türsensor-MAC gespeichert: ${v}.`,
    doorOff: 'Türsensor ausgeschaltet.',
    delay: (x) => `Verzögerung: ${x} s.`,
    transport: 'Bluetooth zum Schloss gestört – ein Befehl kann verloren gegangen sein.',
    tNotAdmin: 'Abgelehnt: Der ESP ist am Schloss kein Admin.',
    tRefused: 'Das Schloss hat den letzten Befehl abgelehnt.',
    tDropped: (open) => `Schloss nicht erreichbar – „${open ? 'Öffnen' : 'Aufschließen'}“ verworfen.`,
    tNotSent: 'Zugangszeiten nicht vollständig gesendet – bitte neu lesen.',
    espReports: (t) => `ESP meldet: ${t}`,
    fpTitle: 'Fingerabdrücke',
    fpTag: 'Sensor',
    fpReady: 'Bereit – Finger auflegen',
    fpScanning: 'Finger wird gelesen …',
    fpMatched: (n) => `Erkannt: ${n}`,
    fpUnmatched: 'Finger nicht erkannt',
    fpMisplaced: 'Finger falsch aufgelegt – flach neu auflegen',
    fpPlaceFinger: 'Anlernen: Finger auf den Sensor legen',
    fpScanOf: (k, n) => (n ? `Scan ${k} von ${n} fertig – Finger anheben und erneut auflegen` : `Scan ${k} fertig – Finger anheben und erneut auflegen`),
    fpNoAnswer: 'Seit 60 s keine Rückmeldung vom Sensor – abbrechen und erneut versuchen.',
    fpFingers: 'Finger',
    fpUsed: (c, cap) => `${c} von ${cap} Plätzen belegt`,
    fpSecurity: 'Sicherheitsstufe',
    fpLast: 'Zuletzt erkannt',
    fpLastShort: 'zuletzt erkannt',
    fpQuality: (q) => `Qualität ${q}`,
    fpId: (id) => `ID ${id}`,
    fpIdName: (id) => `Finger ${id}`,
    fpNameIt: (id) => `Finger ${id} benennen`,
    fpNoneNamed: 'Noch keine benannten Finger.',
    fpUnknown: (n) => `${n} Finger ohne Namen (vor der Liste oder anderswo angelernt): Finger auflegen, dann „Finger benennen“ tippen.`,
    fpNew: 'Neuen Finger anlernen',
    fpIdLabel: 'ID im Sensor',
    fpScans: 'Scans',
    fpEnroll: 'Anlernen',
    fpOverwrite: (id, n) => `ID ${id} gehört ${n} – Anlernen ersetzt diesen Finger.`,
    fpUnknownIds: 'Finger ohne Namen können jede ID belegen: Ist diese ID schon vergeben, ersetzt das Anlernen den Finger.',
    fpIdRange: (max) => `Die ID muss zwischen 0 und ${max} liegen.`,
    fpEnrollStarted: 'Anlernen: Finger auf den Sensor legen.',
    fpEnrolled: (n) => `Finger angelernt: ${n}.`,
    fpEnrolledNoName: (id) => `Finger ${id} angelernt.`,
    fpEnrollFailed: 'Anlernen fehlgeschlagen – bitte erneut versuchen.',
    fpCancelled: 'Anlernen abgebrochen.',
    fpNamesFull: 'Zu viele Namen (die Liste fasst 255 Zeichen).',
    fpNameSaved: 'Name gespeichert.',
    fpDeleteFinger: 'Finger löschen',
    fpDeleteWarn: 'Der Sensor vergisst diesen Finger, er öffnet die Tür dann nicht mehr.',
    fpDeleteForever: 'Löschen',
    fpDeleted: (n) => `${n} gelöscht.`,
    fpDeleteAll: 'Alle Finger löschen',
    fpDeleteAllWarn: 'Alle Finger werden vom Sensor gelöscht – danach öffnet kein Finger mehr die Tür.',
    fpAllDeleted: 'Alle Finger gelöscht.',
    fpLed: 'LED im Ruhezustand',
    fpLedMode: 'LED-Modus',
    fpLedColors: { RED: 'Rot', BLUE: 'Blau', PURPLE: 'Lila', GREEN: 'Grün', YELLOW: 'Gelb', CYAN: 'Cyan', WHITE: 'Weiß' },
    fpLedModes: { BREATHING: 'Atmen', FLASHING: 'Blinken', ALWAYS_ON: 'An', ALWAYS_OFF: 'Aus', GRADUAL_ON: 'Einblenden', GRADUAL_OFF: 'Ausblenden' },
    fpOpensDoor: 'Jeder angelernte Finger öffnet die Tür.',
    fpOpensDoorAcc: 'Jeder angelernte Finger öffnet die Tür, außer sein Zugang sagt etwas anderes.',
    fpDenied: (n, why) => `${n} erkannt, aber kein Zugang${why ? ` (${why})` : ''}`,
    accError: (who) => `Nicht gespeichert: ${who} – ungültiger Eintrag oder die Liste ist voll.`,
    accReasons: { blocked: 'gesperrt', time: 'außerhalb seiner Zeiten', notime: 'die Uhr des ESP ist noch nicht gestellt', unknown: 'kein Eintrag' },
    accRightsDesc: { PERMANENT: 'Öffnet jederzeit.', TIMED: 'Öffnet nur zu den Zugangszeiten unten (Ortszeit des ESP).', BLOCKED: 'Öffnet nie. Der Eintrag bleibt.' },
    accStReading: 'Wird vom ESP gelesen …',
    accStRead: 'Vom ESP gelesen.',
    accStBad: 'Diese Zeiten lassen sich hier nicht anzeigen – erneut lesen.',
    accApplyHint: 'Übernehmen ohne Zeitraum heißt: an diesen Tagen kein Zugang. „Bis 00:00“ bedeutet bis Mitternacht. Im ESP gespeichert wird es erst mit „Speichern“.',
    accSaved: 'Zugang gespeichert.',
    fpNameCount: (n) => `${n} / 24 Zeichen`,
    fpSaved: 'Name und Zugang gespeichert.',
    pairOpen: 'Bereit zum Koppeln',   // Apple Home and Matter
    hkPaired: 'Eingerichtet',
    hkCode: 'Setup-Code',
    hkHow: 'In der Home-App: + → „Gerät hinzufügen“, dann den QR-Code scannen. Ist diese Seite auf demselben iPhone offen: „Weitere Optionen“, das Schloss wählen und den Code eingeben.',
    hkOnce: 'Das Schloss ist nicht von Apple zertifiziert, deshalb fragt iOS noch einmal nach.',
    hkPairedHint: 'Das Schloss ist in Apple Home. Weitere Personen bekommen dort Zugriff, indem du sie in das Zuhause einlädst.',
    hkNewCode: 'Neuen Code erzeugen',
    hkNewCodeDone: 'HomeKit neu gestartet, neuer Code erzeugt.',
    hkRestart: 'HomeKit neu starten',
    hkRestartDone: 'HomeKit neu gestartet.',
    hkReset: 'Apple Home zurücksetzen',
    hkResetTitle: 'Apple Home zurücksetzen?',
    hkResetText: 'Der ESP vergisst alle Apple-Geräte. Danach lässt sich das Schloss mit einem QR-Code neu hinzufügen.',
    hkResetWarn: 'Entferne das Schloss auch in der Home-App, dort bleibt es sonst mit „Keine Antwort“ stehen.',
    hkResetDone: 'Apple Home wurde zurückgesetzt.',
    mtClosed: 'Koppeln geschlossen',
    mtCode: 'Kopplungscode',
    mtHow: 'In Google Home, Alexa, Apple Home oder Home Assistant: Gerät hinzufügen → Matter, dann den QR-Code scannen oder den Kopplungscode eingeben.',
    mtClosedHint: 'Für eine weitere App: Koppeln erneut erlauben oder das Schloss aus einer App teilen, die es schon hat.',
    mtAllow: 'Koppeln erlauben',
    mtAllowDone: 'Das Schloss kann jetzt hinzugefügt werden.',
    mtReset: 'Matter zurücksetzen',
    mtResetTitle: 'Matter zurücksetzen?',
    mtResetText: 'Der ESP vergisst alle Matter-Apps und -Zentralen. Danach lässt sich das Schloss mit dem QR-Code neu hinzufügen.',
    mtResetWarn: 'Entferne das Schloss auch in den Apps, die es hatten, dort bleibt es sonst als „nicht erreichbar“ stehen.',
    mtResetDone: 'Matter wurde zurückgesetzt, der ESP startet neu.',
    optDoor: 'Türsensor (Shelly) anzeigen',
    optDoorHint: 'Zeigt den Türsensor als eigenen Kontaktsensor, z. B. zum Verriegeln nach dem Schließen.',
    optLatch: 'Beim Aufschließen Falle ziehen',
    optLatchHint: 'Aufschließen öffnet dann direkt die Tür.',
    optBell: 'Türklingel',
    optOn: 'Apple Home',
    optOnHint: 'Aus: Apple Home sieht das Schloss nicht. Eine Kopplung bleibt erhalten.',
    hkBellHint: 'Klingelt in Apple Home: Mitteilung auf den Geräten, Ton auf HomePods.',
    mtBellHint: 'Erscheint als Taste für Automationen, nicht als Türklingel. Apple Home unterstützt Matter-Türklingeln nach bisherigem Stand nicht.',
    optBattery: 'Batterie des Schlosses in %',
    optBatteryHint: 'Geschätzt, das Schloss meldet nur gut (100 %) oder schwach (10 %). Gedacht für Alexa, das ohne Prozentwert 0 % anzeigt.',
    optSwitched: (name, on) => `${name}: ${on ? 'ein' : 'aus'}.`,
    firmware: 'Firmware',
    fwFile: 'Datei hochladen',
    fwChoose: 'Datei wählen',
    fwNoFile: 'keine Datei gewählt',
    fwFileHint: 'In ESPHome: Install → Manual download → „OTA format“ (Datei …ota.bin).',
    fwEmpty: 'Die Datei ist leer.',
    fwFactory: 'Das ist das „Factory format“ (für USB) – bitte das „OTA format“ (…ota.bin) wählen.',
    fwNotImage: 'Keine ESP32-Firmware-Datei.',
    fwInstall: 'Installieren',
    fwUrl: 'Firmware-URL',
    fwUrlEmpty: 'Adresse ohne .bin – das Gerät lädt <url>.bin und prüft sie mit <url>.md5.',
    fwUrlFiles: (bin, md5) => `Lädt ${bin} und prüft sie mit ${md5}.`,
    fwUrlBad: 'Muss mit http:// oder https:// beginnen.',
    fwUrlLong: 'Höchstens 255 Zeichen.',
    fwUrlSaved: 'Firmware-URL gespeichert.',
    fwFromUrl: 'Von URL laden und installieren',
    fwUploading: (p) => `Wird hochgeladen … ${p} %`,
    fwDownloading: (p) => (p ? `Das Gerät lädt die Firmware … ${p} %` : 'Das Gerät lädt die Firmware …'),
    fwRebooting: 'Installiert – das Gerät startet neu …',
    fwDone: 'Update fertig – das Gerät läuft mit der neuen Firmware.',
    fwBusy: 'Es läuft schon ein Update – bitte später erneut versuchen.',
    fwRejected: 'Das Gerät hat die Datei abgelehnt und behält seine bisherige Firmware.',
    fwBroken: 'Hochladen abgebrochen – das Gerät behält seine bisherige Firmware.',
    fwFailed: (t) => `Update fehlgeschlagen: ${t}`,
    fwNoRestart: 'Das Gerät ist nicht neu gestartet – das Update ist fehlgeschlagen (Details im ESPHome-Log).',
    fwNoAnswer: 'Seit 5 Minuten keine Rückmeldung vom Gerät – bitte in ESPHome nachsehen.',
    fwConfirmTitle: 'Firmware installieren?',
    fwConfirmFile: (n) => `Das Gerät installiert <strong class="mono">${n}</strong> und startet neu.`,
    fwConfirmUrl: (n) => `Das Gerät lädt <strong class="mono">${n}</strong>, prüft sie mit der .md5-Datei und startet neu.`,
    fwConfirmWarn: 'Während des Updates (etwa 1–2 Minuten) lässt sich das Schloss über dieses Gerät nicht bedienen. Nicht vom Strom trennen.',
  },
};
const LANG_CODES = ['en', 'de'];
const LANG_NAMES = { en: 'English', de: 'Deutsch' };
let langPref = 'auto';   // 'auto' or one of LANG_CODES
try { const l = localStorage.getItem('eqiva-ui-lang'); if (l === 'auto' || LANG_CODES.includes(l)) langPref = l; } catch (e) { /* no storage */ }
function browserLang() {
  const list = navigator.languages && navigator.languages.length ? navigator.languages : [navigator.language || 'en'];
  for (const l of list) { const k = String(l).toLowerCase().split('-')[0]; if (LANG_CODES.includes(k)) return k; }
  return 'en';
}
let LANG = 'en'; let tr = TXT.en;
function applyLang() { LANG = langPref === 'auto' ? browserLang() : langPref; tr = TXT[LANG]; document.documentElement.lang = LANG; }
applyLang();

/* ---------- Entity store (filled by /events) ---------- */
const E = Object.create(null);
// uptimeRef: ESP uptime (s) seen at a local time; connectingSince: start of the current (re)connect, 0 = none;
// listing: the ESP is sending its state listing; listed: one was complete
const meta = { title: '', online: false, everOnline: false, uptimeRef: null, connectingSince: 0, listing: false, listed: false, ota: false };
const st = (id) => (E[id] && E[id].state != null ? String(E[id].state) : '');
const val = (id) => (E[id] ? E[id].value : undefined);
const known = (id) => id in E;
// number entities send their value as text ("3", "NaN"), sensors as a JSON number.
const num = (id) => { const x = val(id); const n = typeof x === 'number' ? x : parseFloat(x); return Number.isFinite(n) ? n : null; };
const isOn = (id) => val(id) === true || st(id) === 'ON';

/* ---------- Derived state ---------- */
const lockStatus = () => (STATE_KEYS.includes(st(N.lockState)) ? st(N.lockState) : 'UNKNOWN');
// Mounting as codes: dir L/R (closing direction), pos V/H (key position); the texts are in TXT.
function mount() {
  return {
    dir: st(N.dir) === 'Right' ? 'R' : 'L',
    pos: st(N.pos) === 'Horizontal' ? 'H' : 'V',
    turns: Math.min(4, Math.max(1, parseInt(st(N.turns), 10) || 1)),
    known: known(N.dir) && known(N.pos) && known(N.turns) && st(N.turns) !== '',
  };
}
// Mount options as stored in the lock ("LEFT,VERTICAL,2"), or null. The selects stay the source for
// drawing and saving; this is only compared with them.
function lockMount() {
  const m = /^(LEFT|RIGHT),(VERTICAL|HORIZONTAL),(\d)$/.exec(st(N.mountOptions));
  if (!m) return null;
  return { dir: m[1] === 'LEFT' ? 'L' : 'R', pos: m[2] === 'HORIZONTAL' ? 'H' : 'V', turns: +m[3] };
}
const sameMount = (m, lm) => m.known && lm.dir === m.dir && lm.pos === m.pos && lm.turns === m.turns;
// Optional parts of the YAML: a card, tile, tab or wizard step shows only when its entities exist (the
// state listing at every connect carries all entities, buttons included). doorSet: a door sensor is set.
const F = {
  door: () => known(N.door) || known(N.shellyMac),
  doorSet: () => known(N.door) && (!known(N.shellyMac) || st(N.shellyMac).trim() !== ''),
  night: () => known(N.nightOn),
  relock: () => known(N.relockMode),
  users: () => known(N.users),
  admin: () => known(N.adminSlot),
  access: () => known(N.userProgram) && known(N.bUserProgRead) && known(N.adminSlot),
  mount: () => known(N.dir) && known(N.bMount),
  log: () => known(N.lockLog) && known(N.bLogShow),
  pairing: () => known(N.card) && known(N.bPair),
  finger: () => known(N.fpEvent) && known(N.fpId) && known(N.bFpEnroll),
  accesses: () => known(N.accEntries) && known(N.accProgram) && known(N.accKey) && known(N.accRights)
    && known(N.accProgText) && known(N.bAccSave) && known(N.bAccRead),
  homekit: () => known(N.hkSetup),
  matter: () => known(N.mtSetup),
  fwUpload: () => meta.ota === true,
  fwUrl: () => known(N.fwUrl) && known(N.bFwUpdate),
};
/* web_server sends a door without a state as OFF. The Shelly reports only when the door moves, door and battery in
   one frame: OFF without a battery value = nothing received since the ESP started. A live battery report without a
   value comes when the sensor's MAC changes: the door state is gone too. Without a battery entity OFF counts. */
const doorKnown = () => known(N.door) && !S.doorUnknown;
function onDoorSensor(id, listed) {
  const battery = num(N.doorBattery) !== null;
  if (id === N.doorBattery ? battery : !listed || isOn(N.door)) S.doorUnknown = false;
  else if (known(N.doorBattery) && !battery && (!listed || !isOn(N.door))) S.doorUnknown = true;
}
function users() {
  const s = st(N.users);
  if (!s || s === 'none' || s === 'unknown') return [];
  const out = []; const re = /(\d):(.*?)\(([ABPT])\)(?:, |$)/g; let m;
  while ((m = re.exec(s))) out.push({ slot: +m[1], name: m[2], rights: RIGHT_LETTER[m[3]] });
  return out;
}
const ownSlot = () => { const n = parseInt(st(N.ownId), 10); return Number.isInteger(n) && n >= 0 && n <= 7 ? n : null; };
const relockMode = () => { const o = st(N.relockMode); return Object.keys(RELOCK).find((k) => RELOCK[k].opt === o) || null; };
function windowOf(text) { // "22:00-06:00" -> [1320, 360]
  const m = /^(\d{2}:\d{2})-(\d{2}:\d{2})$/.exec((text || '').trim());
  return m ? [parseHm(m[1]), parseHm(m[2])] : null;
}
const timeVal = (id, fallback) => { const m = parseHm(st(N[id] || id)); return m === null ? fallback : m; };
// "Lock Status Uptime" = ESP uptime at the last status answer; compared with the current uptime,
// so the age is right even for a status received before this page was opened.
function statusAt() {
  const s = num(N.statusUptime);
  if (s === null || !meta.uptimeRef) return null;
  const nowUp = meta.uptimeRef.up + (Date.now() - meta.uptimeRef.at) / 1000;
  return Date.now() - Math.max(0, nowUp - s) * 1000;
}

/* ---------- UI state ---------- */
const S = { tab: 'schloss', sub: '', mode: 'auto', confirmOpen: false, showKey: false, sheet: null, draft: null, pending: null, connDraft: {}, connBase: {}, connSent: { mac: [], userId: [], userKey: [] },
  pos: 'LOCKED', target: 'LOCKED', angle: 0, moveText: '', bolt: 'out', latch: 'out' };
try { const m = localStorage.getItem('eqiva-ui-mode'); if (m === 'light' || m === 'dark' || m === 'auto') S.mode = m; } catch (e) { /* no storage */ }
const T = {};

/* ---------- Commands ---------- */
function urlFor(id, action, params) {
  const i = id.indexOf('/');
  const q = params ? `?${Object.entries(params).map(([k, v]) => `${k}=${encodeURIComponent(v)}`).join('&')}` : '';
  return `/${id.slice(0, i)}/${encodeURIComponent(id.slice(i + 1))}${action ? `/${action}` : ''}${q}`;
}
// No HTTP response at all (WebKit: "Load failed"): idempotent actions are sent once more after 800 ms.
// A press is never repeated (open, save could run twice).
async function post(id, action, params) {
  const send = () => fetch(urlFor(id, action, params), { method: 'POST' });
  let r;
  try {
    r = await send();
  } catch (e) {
    if (!['set', 'turn_on', 'turn_off'].includes(action)) throw new Error(tr.noAnswerEsp);
    await sleep(800);
    try { r = await send(); } catch (e2) { throw new Error(tr.noAnswerEsp); }
  }
  if (!r.ok) throw new Error(`${id} ${action}: HTTP ${r.status}`);
}
async function run(label, fn) {
  try { await fn(); if (label) toast(label); } catch (e) { toast(tr.error(e.message)); }
}
const press = (id) => post(id, 'press');

/* ---------- Toast ---------- */
let toastEl;
function toast(msg) {
  toastEl.textContent = msg; toastEl.hidden = false;
  clearTimeout(T.toast); T.toast = setTimeout(() => { toastEl.hidden = true; }, 3800);
}

/* ---------- Lock drawing (persistent SVG; see angle model below) ----------
   Knob angle 0 = key vertical; positive = clockwise. Seen from the inside the key turns towards
   the frame to lock: "Links" = counter-clockwise with bolt and frame on the left. */
const SCENE = `<svg class="scene" viewBox="0 0 300 176" role="img">
  <g class="door">
    <rect class="frame" x="214" y="8" width="78" height="160" rx="8"/>
    <rect class="slot" x="214" y="56" width="30" height="22" rx="3"/>
    <rect class="slot" x="214" y="104" width="48" height="26" rx="3"/>
    <path class="latch" d="M200 58h24l10 9-10 9h-24z"/>
    <rect class="bolt" x="200" y="106" width="58" height="22" rx="3"/>
    <rect class="leaf" x="8" y="8" width="200" height="160" rx="10"/>
    <rect class="plate" x="196" y="20" width="12" height="136" rx="3"/>
  </g>
  <g class="knob-g">
    <g class="dir-g"><path class="dir" d="M33.65 52A72 72 0 0 1 158.35 52"/><path class="dir" d="M148.65 47.21L158.35 52L159.05 41.21"/></g>
    <circle class="ring" cx="96" cy="88" r="58"/>
    <circle class="grip" cx="96" cy="88" r="38"/>
    <g class="knob"><rect x="91" y="56" width="10" height="64" rx="5"/><circle cx="96" cy="63" r="2.4"/></g>
    <text class="dir-label" x="96" y="163" text-anchor="middle"></text>
  </g>
</svg>`;
function angleFor(pos, m = mount()) {
  const sign = m.dir === 'L' ? -1 : 1;
  const base = m.pos === 'H' ? 90 : 0;
  const unlocked = -sign * m.turns * 360;
  return base + (pos === 'LOCKED' ? 0 : pos === 'UNLOCKED' ? unlocked : unlocked - sign * 90);
}
/* Knob, bolt and latch move by script, not by CSS transitions: every re-render of the tab takes the drawing
   out of the page and puts it back, and that cancels a running transition (the movement jumped to its end).
   A movement is { from, to, t0, dur }; the current value follows from the time, so it survives re-renders. */
const TURN_MS = 2500;   // one full knob turn (the extra quarter turn for "open": 625 ms)
const BOLT_IN = -50; const LATCH_IN = -26;   // px the bolt / latch move into the door
const MOVE = { knob: null, bolt: null, latch: null };
const easeInOut = (p) => (p < 0.5 ? 4 * p * p * p : 1 - ((-2 * p + 2) ** 3) / 2);
const reducedMotion = () => !!(window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches);
function partNow(key, target) {   // current knob angle / bolt or latch offset; ends a finished movement
  const a = MOVE[key];
  if (!a) return target;
  const p = (performance.now() - a.t0) / a.dur;
  if (p >= 1) { MOVE[key] = null; return target; }
  return a.from + (a.to - a.from) * easeInOut(Math.max(0, p));
}
const knobNow = () => partNow('knob', S.angle);
const boltNow = () => partNow('bolt', S.bolt === 'in' ? BOLT_IN : 0);
const latchNow = () => partNow('latch', S.latch === 'in' ? LATCH_IN : 0);
const slide = (key, from, to, dur) => { MOVE[key] = from === to || !dur || reducedMotion() ? null : { from, to, t0: performance.now(), dur }; };
function moveTo(pos) {   // the knob turns from where it is now (also mid-movement) to pos
  const from = knobNow(); const to = angleFor(pos);
  const dur = Math.max(350, Math.round((Math.abs(to - from) / 360) * TURN_MS));
  slide('knob', from, to, dur);
  S.angle = to; S.pos = pos;
  return dur;
}
function placeAt(pos) {
  S.pos = pos; S.target = pos; S.angle = angleFor(pos);
  S.bolt = pos === 'LOCKED' ? 'out' : 'in'; S.latch = pos === 'OPENED' ? 'in' : 'out';
  MOVE.knob = MOVE.bolt = MOVE.latch = null;
}
function animateTo(target) {
  // S.target: where the running animation ends; S.pos can be its intermediate stop ("open" from locked
  // goes via UNLOCKED). The lock's final state arriving mid-animation must not re-plan it.
  if (target === S.target) return;
  S.target = target;
  clearTimeout(T.phase);
  const bolt0 = boltNow(); const latch0 = latchNow();
  S.bolt = target === 'LOCKED' ? 'out' : 'in';
  if (target === 'OPENED' && S.pos === 'LOCKED') {
    // The bolt retracts with the turns; the latch moves only once the bolt is fully in.
    const first = moveTo('UNLOCKED');
    S.latch = 'out';
    slide('bolt', bolt0, BOLT_IN, first); slide('latch', latch0, 0, first);
    T.phase = setTimeout(() => {
      const l0 = latchNow(); const d = moveTo('OPENED');
      S.latch = 'in'; slide('latch', l0, LATCH_IN, d);
      applyScene(); runScene();
    }, first);
  } else {
    const d = moveTo(target);
    S.latch = target === 'OPENED' ? 'in' : 'out';
    slide('bolt', bolt0, S.bolt === 'in' ? BOLT_IN : 0, d);
    slide('latch', latch0, S.latch === 'in' ? LATCH_IN : 0, d);
  }
  runScene();
}
let sceneEl = null;
function drawParts() {
  const k = knobNow(); const b = boltNow(); const l = latchNow();   // also ends finished movements
  if (!sceneEl || !sceneEl.isConnected) return;
  sceneEl.querySelector('.knob').style.transform = `rotate(${k}deg)`;
  sceneEl.querySelector('.bolt').style.transform = `translateX(${b}px)`;
  sceneEl.querySelector('.latch').style.transform = `translateX(${l}px)`;
}
let sceneFrame = 0;
function runScene() {   // one frame loop while something moves; a re-mounted drawing just continues
  if (sceneFrame) return;
  const step = () => {
    sceneFrame = 0;
    drawParts();
    if (MOVE.knob || MOVE.bolt || MOVE.latch) sceneFrame = requestAnimationFrame(step);
  };
  sceneFrame = requestAnimationFrame(step);
}
function applyScene() {
  if (!sceneEl || !sceneEl.isConnected) return;
  const m = mount();
  const left = m.dir === 'L';
  sceneEl.dataset.bolt = S.bolt; sceneEl.dataset.latch = S.latch;
  drawParts();
  const set = (sel, tf) => { const n = sceneEl.querySelector(sel); if (left) n.setAttribute('transform', tf); else n.removeAttribute('transform'); };
  set('.door', 'translate(300 0) scale(-1 1)');
  set('.knob-g', 'translate(108 0)');
  set('.dir-g', 'translate(192 0) scale(-1 1)');
  sceneEl.querySelector('.dir-label').textContent = tr.sceneLabel(m.turns, left);
  sceneEl.setAttribute('aria-label', tr.sceneAria(tr.states[lockStatus()].t, tr.posLower[m.pos], m.turns, left));
}
function mountScene() {
  const slot = document.getElementById('scene-slot');
  if (!slot) return;
  if (!sceneEl) { const t = document.createElement('template'); t.innerHTML = SCENE.trim(); sceneEl = t.content.firstElementChild; }
  slot.replaceWith(sceneEl);
  applyScene();   // a running movement continues from its current position (runScene)
}

/* Lock status changes drive the drawing. MOVING heads for the command sent from this page,
   otherwise for the opposite of the current position. */
let lastLock = null; let lastMount = '';
function onLockChange() {
  const s = lockStatus();
  const m = mount(); const sig = `${m.dir}|${m.pos}|${m.turns}`;
  if (sig !== lastMount) { lastMount = sig; placeAt(S.pos); }
  if (s === lastLock) return;
  const first = lastLock === null; lastLock = s;
  if (first) { placeAt(s === 'UNLOCKED' || s === 'OPENED' ? s : 'LOCKED'); return; }
  if (s === 'MOVING') {
    const target = S.pending && Date.now() - S.pending.at < 30000 ? S.pending.target : S.pos === 'LOCKED' ? 'UNLOCKED' : 'LOCKED';
    const left = m.dir === 'L';   // locking turns towards the closing direction, unlocking back
    S.moveText = target === 'LOCKED' ? tr.moving(m.turns, left) : target === 'UNLOCKED' ? tr.moving(m.turns, !left)
      : S.pos === 'LOCKED' ? tr.movingLatch(m.turns, !left) : tr.pullingLatch;
    animateTo(target);
  } else if (s !== 'UNKNOWN') {
    S.pending = null;
    animateTo(s);
  }
}

/* ---------- Bars ---------- */
const segs = (list) => list.map(([f, u]) => `<i style="left:${(f / 14.4).toFixed(3)}%;width:${((u - f) / 14.4).toFixed(3)}%"></i>`).join('');
const windowSegs = (f, u) => (f === u ? [[0, 1440]] : f < u ? [[f, u]] : [[f, 1440], [0, u]]);
const ticks = () => '<div class="ticks"><span>0</span><span>6</span><span>12</span><span>18</span><span>24</span></div>';
const nowMark = () => `<b class="now" style="left:${(nowMin() / 14.4).toFixed(3)}%" title="${tr.now}"></b>`;

/* ---------- User access programs (Mo-Su) ----------
   Text format of the component (eq3admin::formatUserProgram): "Mo-Fr 0645-0800,1300-1900; Sa,Su 0900-2100"
   or "none"; the sensor shows "<slot>: <program>" of the last read user, cut with "..." beyond 255 chars. */
const DAY_CODES = ['Mo', 'Tu', 'We', 'Th', 'Fr', 'Sa', 'Su'];  // program text
const emptyWeek = () => [[], [], [], [], [], [], []];
const copyWeek = (w) => w.map((ps) => ps.map((p) => p.slice()));
const PROGRAMS = {};   // slot -> { week, truncated }
function parseProgramText(text) {
  const week = emptyWeek();
  const t = (text || '').trim();
  if (t.toLowerCase() === 'none') return week;
  for (const raw of t.split(';')) {
    const g = raw.trim(); const i = g.search(/\d/);
    if (i <= 0) return null;
    const sel = [];
    for (const item of g.slice(0, i).split(',')) {
      const parts = item.split('-').map((x) => DAY_CODES.indexOf(x.trim()));
      const a = parts[0]; const b = parts.length > 1 ? parts[1] : a;
      if (a < 0 || b < 0 || b < a) return null;
      for (let d = a; d <= b; d++) sel.push(d);
    }
    const periods = [];
    for (const p of g.slice(i).split(',')) {
      const m = /^\s*(\d\d):?(\d\d)\s*-\s*(\d\d):?(\d\d)\s*$/.exec(p);
      if (!m) return null;
      periods.push([+m[1] * 60 + +m[2], +m[3] * 60 + +m[4]]);
    }
    for (const d of sel) week[d] = periods.map((x) => x.slice());
  }
  return week;
}
const clock4 = (m) => `${pad(Math.floor(m / 60))}${pad(m % 60)}`;   // 1440 -> "2400"
function daysText(sel) {   // runs >= 3 as "Mo-Fr", shorter runs as "Sa,Su" (same as the component)
  const out = [];
  for (let i = 0; i < sel.length;) {
    let j = i;
    while (j + 1 < sel.length && sel[j + 1] === sel[j] + 1) j++;
    if (j - i >= 2) out.push(`${DAY_CODES[sel[i]]}-${DAY_CODES[sel[j]]}`);
    else for (let k = i; k <= j; k++) out.push(DAY_CODES[sel[k]]);
    i = j + 1;
  }
  return out.join(',');
}
function programText(week) {   // canonical text, identical to eq3admin::formatUserProgram
  const key = (ps) => ps.map(([f, u]) => `${clock4(f)}-${clock4(u)}`).join(',');
  const done = [false, false, false, false, false, false, false]; const groups = [];
  for (let d = 0; d < 7; d++) {
    if (done[d] || !week[d].length) continue;
    const k = key(week[d]); const sel = [];
    for (let e = d; e < 7; e++) if (!done[e] && key(week[e]) === k) { sel.push(e); done[e] = true; }
    groups.push(`${daysText(sel)} ${k}`);
  }
  return groups.length ? groups.join('; ') : 'none';
}
function dayLabel(idx) {
  if (idx.length === 7) return tr.daily;
  const D = tr.days;
  const runs = []; let s = idx[0]; let p = idx[0];
  for (const i of idx.slice(1)) { if (i === p + 1) { p = i; continue; } runs.push([s, p]); s = p = i; }
  runs.push([s, p]);
  return runs.map(([a, b]) => (a === b ? D[a] : b === a + 1 ? `${D[a]}, ${D[b]}` : `${D[a]}–${D[b]}`)).join(', ');
}
const weekGrid = (days) => `<div class="week">${tr.days.map((d, i) => `<span>${d}</span><div class="bar">${segs(days[i])}</div>`).join('')}</div><div class="ticks week-ticks"><span>0</span><span>6</span><span>12</span><span>18</span><span>24</span></div>`;
function validPeriods(list) {   // same rules as the component: 5-minute steps, ascending, no overlap or touching
  const ps = list.map(([f, u]) => [f, u === 0 ? 1440 : u]).sort((a, b) => a[0] - b[0]);
  for (let i = 0; i < ps.length; i++) {
    if (ps[i][0] >= ps[i][1]) return { err: tr.periodOrder(fmt(ps[i][0]), fmt(ps[i][1])) };
    if (ps[i][0] % 5 || ps[i][1] % 5) return { err: tr.period5 };
    if (i && ps[i][0] <= ps[i - 1][1]) return { err: tr.periodOverlap };
  }
  return { ps };
}

/* All flows that use the shared "Admin User Slot" number (rename, rights, remove, program read/save)
   run one after another, so an automatic program read can never redirect a pending rename/remove. */
let slotLock = Promise.resolve();
function exclusive(fn) { const p = slotLock.then(fn, fn); slotLock = p.catch(() => {}); return p; }
const readQ = { list: [], current: null, timer: 0, retry: 0 };
let savePending = null;   // { slot, until }: reads wait while a program save runs (its read-back comes by itself)
const savingNow = () => !!(savePending && Date.now() < savePending.until);
// Program reads are admin actions: skip automatic reads when the ESP is known not to be admin.
const adminKnownNo = () => { const r = st(N.ownRights); return !!r && r !== 'ADMIN'; };
function pumpReads() {
  if (readQ.current !== null || !readQ.list.length || !meta.online || document.visibilityState === 'hidden') return;
  if (meta.listing) return;   // a read-back during the listing would be lost: listingDone() goes on
  // Checked here, after the listing (numbers are listed after the text sensors): no user programs in this YAML.
  if (!F.access()) { readQ.list = []; return; }
  if (savingNow()) {   // resume when the save is answered or its window ends
    clearTimeout(readQ.retry);
    readQ.retry = setTimeout(pumpReads, savePending.until - Date.now() + 100);
    return;
  }
  const slot = readQ.list.shift(); readQ.current = slot;
  clearTimeout(readQ.timer);
  exclusive(async () => {
    try { await post(N.adminSlot, 'set', { value: slot }); await sleep(300); await press(N.bUserProgRead); } catch (e) { /* next */ }
  }).then(() => {
    // the 4 s answer window starts once the read is really pressed (it may wait behind other admin flows)
    if (readQ.current !== slot) return;
    readQ.timer = setTimeout(() => {
      if (readQ.current !== slot) return;
      readQ.current = null;
      // No answer within 4 s. While the stream is down the answer is lost (ESPHome drops events
      // without a connected client): ask again after the next connect.
      if (!meta.online) readQ.list.unshift(slot);
      if (S.sheet && S.sheet.slot === slot) sheetChanged();   // re-enable "Lesen" in the sheet
      pumpReads(); schedule();
    }, 4000);
  });
  schedule();
}
function enqueueRead(slot) {
  if (adminKnownNo()) return;
  if (readQ.current === slot || readQ.list.includes(slot)) return;
  readQ.list.push(slot); pumpReads();
}
const reading = (slot) => readQ.current === slot || readQ.list.includes(slot);
function onUserProgram(listing) {
  const m = /^(\d+):\s*(.*)$/.exec(st(N.userProgram));
  if (!m) return;
  const slot = +m[1]; const body = m[2];
  if (listing) {
    // Replayed at every (re)connect: the last program this ESP read, possibly old. Only a first value
    // for the user sheet's grid; it never unlocks the editor, replaces a cache entry or answers a read.
    if (!PROGRAMS[slot] && !(savePending && savePending.slot === slot) && !body.endsWith('...')) {
      const w = parseProgramText(body);
      if (w) PROGRAMS[slot] = { week: w, truncated: false, stale: true };
    }
    return;
  }
  if (savePending && savePending.slot === slot && savePending.skip) {
    // Answer to a read that was pressed before the save: it shows the week before the save, so it
    // must not confirm the save or reach the editor. The save's own read-back follows.
    savePending.skip = false;
    if (readQ.current === slot) { readQ.current = null; clearTimeout(readQ.timer); setTimeout(pumpReads, 300); }
    return;
  }
  if (body.endsWith('...')) PROGRAMS[slot] = { week: PROGRAMS[slot] ? PROGRAMS[slot].week : null, truncated: true };
  else { const w = parseProgramText(body); if (w) PROGRAMS[slot] = { week: w, truncated: false }; }
  if (readQ.current === slot) { readQ.current = null; clearTimeout(readQ.timer); setTimeout(pumpReads, 300); }
  if (savePending && savePending.slot === slot) { savePending = null; setTimeout(pumpReads, 300); }
  const sh = S.sheet;
  if (sh && sh.slot === slot && PROGRAMS[slot]) {
    sh.known = true;   // the lock's week for this sheet has arrived: editing may start
    if (!sh.daysDirty && PROGRAMS[slot].week) {
      sh.days = copyWeek(PROGRAMS[slot].week);
      if (!sh.tmplTouched) sh.tmpl = defaultTmpl(sh.days);
    }
    sheetChanged();
  }
}
// Template periods of the editor: the first day with periods, else 08:00-17:00.
const defaultTmpl = (days) => { const f = days.find((ps) => ps.length); return f ? f.slice(0, 3).map((x) => x.slice(0, 2)) : [[8 * 60, 17 * 60]]; };
// Re-render the sheet, but not while one of its inputs is being edited (on blur instead).
function sheetChanged() {
  if (hold(sheetChanged)) return;   // not while a press is down (pointer gate)
  const a = document.activeElement;
  if (S.sheet && a && a.tagName === 'INPUT' && a.closest('#sheet')) { S.sheet.needsRender = true; return; }
  renderSheet();
}

/* ---------- Lock log (Protokoll) ----------
   Sensor "Lock Log": pages "<n>:<entry>,…" (";end" on the last) of the component's last complete read,
   one page per 500 ms. Entry: YYMMDDhhmm (or ----------) + source (0-7 user, K key, B button, A auto
   relock, ? unknown) + action (L lock, U unlock, O open, ?) + result ("" ok, ! refused, x failed, ?).
   "Show Log" outputs the cached read (no Bluetooth), "Read Log" reads the lock first. */
const LOG = { entries: null, newer: false, pages: [], awaitZero: false, reading: false, fresh: false, retried: false, timer: 0, wait: null, readAt: 0, error: '', expanded: false, debounce: 0 };
function parseLogPage(text) {
  const m = /^(\d+):(.*?)(;end)?$/.exec(String(text || ''));
  if (!m) return null;
  const list = [];
  for (const e of m[2] ? m[2].split(',') : []) {
    const x = /^(\d{10}|-{10})([0-7?KBA])([LUO?])([!x?]?)$/.exec(e);
    if (x) list.push({ stamp: x[1][0] === '-' ? null : x[1], src: x[2], act: x[3], res: x[4] });
  }
  return { page: +m[1], list, end: !!m[3] };
}
// Like the component: majority of adjacent dated pairs; tie/undecidable = newest first.
function logNewestFirst(list) {
  let desc = 0; let asc = 0; let prev = null;
  for (const e of list) {
    if (!e.stamp) continue;
    if (prev !== null) { if (prev > e.stamp) desc++; else if (prev < e.stamp) asc++; }
    prev = e.stamp;
  }
  return desc >= asc;
}
function logTimer() {
  clearTimeout(LOG.timer);
  LOG.timer = setTimeout(() => { LOG.reading = false; LOG.error = tr.noLockAnswer; schedule(); }, LOG.fresh ? 30000 : 10000);
}
function readLog(fresh) {
  if (!meta.online || LOG.reading || adminKnownNo()) return;
  LOG.wait = null;
  if (meta.listing) { LOG.wait = () => readLog(fresh); schedule(); return; }   // output during the listing would be lost: listingDone()
  Object.assign(LOG, { reading: true, fresh, pages: [], awaitZero: false, error: '', retried: false });
  logTimer();
  press(fresh ? N.bLogRead : N.bLogShow).catch((e) => { clearTimeout(LOG.timer); LOG.reading = false; LOG.error = tr.error(e.message); schedule(); });
  schedule();
}
function onLockLog(listing) {
  if (listing) return;   // the state listing at every (re)connect repeats only the last page
  const p = parseLogPage(st(N.lockLog));
  if (!p) return;
  if (p.page === 0) {   // a new output (also one asked for by HA or another page)
    LOG.pages = []; LOG.awaitZero = false;
    if (!LOG.reading) Object.assign(LOG, { reading: true, retried: false, error: '' });
  }
  if (!LOG.reading || LOG.awaitZero) return;   // after a retry: the rest of the broken output is ignored
  // Pages only in sequence: web_server keeps only the newest deferred state of an entity, so a page can
  // get lost, and two outputs (a restart) must not be mixed.
  if (p.page !== LOG.pages.length) {
    if (!LOG.retried) {
      Object.assign(LOG, { retried: true, fresh: false, pages: [], awaitZero: true });
      logTimer();
      press(N.bLogShow).catch(() => {});
    } else {
      clearTimeout(LOG.timer); LOG.reading = false; LOG.error = tr.logIncomplete;
    }
    schedule();
    return;
  }
  LOG.pages.push(p.list);
  logTimer();
  if (!p.end) return;
  const all = [].concat(...LOG.pages);
  clearTimeout(LOG.timer);
  Object.assign(LOG, { entries: logNewestFirst(all) ? all : all.reverse(), readAt: Date.now(), reading: false, error: '', newer: false });
  schedule();
}
// New entries in the lock since the list was loaded: only marked, loading stays a tap ("Anzeigen").
function onLastLogEntry(listing) {
  if (listing || LOG.entries === null) return;
  LOG.newer = true;
}

/* ---------- Saving to the lock: progress bar until the lock reports the new values ----------
   A write can get lost on the way to the lock (Bluetooth), so a save counts only when the lock's
   read-back shows it. The bar keeps its position across re-renders (negative animation-delay). */
const SAVES = {};   // key -> { since, ms, ok, fail, okText, done, timer }
function watchSave(key, o) {
  if (SAVES[key]) clearTimeout(SAVES[key].timer);
  SAVES[key] = Object.assign({ since: Date.now(), timer: setTimeout(() => finishSave(key, o.ok()), o.ms) }, o);
  schedule();
}
function finishSave(key, success, message) {
  const sv = SAVES[key];
  if (!sv) return;
  clearTimeout(sv.timer); delete SAVES[key];
  toast(message || (success ? sv.okText || tr.confirmed : sv.fail()));
  if (sv.done) sv.done(success);
  schedule();
}
const failSave = (key, e) => finishSave(key, false, tr.error(e.message));
function checkSaves() { for (const k of Object.keys(SAVES)) if (SAVES[k].ok()) finishSave(k, true); }
// Button that shows "Saving …" and the progress bar while its save runs.
function saveButton(key, cls, attrs, label) {
  const sv = SAVES[key];
  if (!sv) return `<button class="${cls}" ${attrs}>${label}</button>`;
  return `<button class="${cls} saving" ${attrs} disabled>${tr.saving}<span class="save-bar" style="animation-duration:${sv.ms}ms;animation-delay:-${Date.now() - sv.since}ms"></span></button>`;
}
const waitUntil = (cond, ms) => new Promise((resolve) => {
  const t0 = Date.now();
  const step = () => (cond() || Date.now() - t0 > ms ? resolve() : setTimeout(step, 250));
  step();
});

/* ---------- Header + nav ---------- */
const TABS = ['schloss', 'benutzer', 'zeitplan', 'einstellungen'];
const TAB_ICONS = { schloss: 'lock', benutzer: 'users', zeitplan: 'clock', einstellungen: 'sliders' };
// Tabs without content in this YAML are hidden once the first state listing is certainly complete.
const tabShown = (id) => !meta.listed || id === 'schloss' || id === 'einstellungen' ||
  (id === 'benutzer' ? F.users() || F.finger() : F.night() || F.relock());
const currentTab = () => (tabShown(S.tab) ? S.tab : 'schloss');
function renderTop() {
  const s = lockStatus();
  const icon = s === 'OPENED' ? 'door' : s === 'LOCKED' ? 'lock' : 'unlock';
  const t = new Date();
  return `<div class="wrap">
    <div class="badge-ico">${ico(icon, 24)}</div>
    <div class="title"><h1>${esc(displayName())}</h1><div class="sub"><span>${meta.online ? tr.states[s].t : meta.connectingSince ? tr.connecting : tr.noEsp}</span></div></div>
    <div class="top-right">
      <div class="themes" role="group" aria-label="${tr.appearance}">
        ${['auto', 'light', 'dark'].map((m) => `<button data-a="mode" data-v="${m}" aria-pressed="${S.mode === m}" aria-label="${tr.modes[m]}" title="${tr.modes[m]}">${ico(m === 'light' ? 'sun' : m === 'dark' ? 'moon' : 'auto', 16)}</button>`).join('')}
      </div>
      <div class="clock">${ico('clock', 14)}<span id="clock">${pad(t.getHours())}:${pad(t.getMinutes())}</span></div>
    </div>
  </div>`;
}
function renderNav() {
  const cur = currentTab();
  return `<div class="wrap">${TABS.filter(tabShown).map((id) => `<button data-a="tab" data-v="${id}" ${cur === id ? 'aria-current="page"' : ''}>${ico(TAB_ICONS[id], 24)}${tr.tabs[id]}</button>`).join('')}</div>`;
}
// A short reconnect (page shown again) shows no banner; only one that takes longer than 2.5 s.
const RECONNECT_QUIET_MS = 2500;
function offlineNote() {
  if (meta.online) return '';
  if (meta.connectingSince && Date.now() - meta.connectingSince < RECONNECT_QUIET_MS) return '';
  return `<div class="note warn">${ico('warn', 20)}<p>${meta.everOnline ? tr.offlineLost : tr.offlineConnecting}</p></div>`;
}

/* ---------- Tab: Schloss ---------- */
function renderSchloss() {
  const s = lockStatus(); const m = mount();
  const at = statusAt();
  const fresh = at !== null && Date.now() - at < 5 * 60e3;
  const night = isOn(N.nightOn);
  const nightActive = isOn(N.nightActive);
  const nf = timeVal('nightFrom', null); const nu = timeVal('nightUntil', null);
  const rm = relockMode();
  const prog = st(N.program);
  const relockText = rm === 'PROGRAM' ? tr.relockSchedule(prog === 'always' ? tr.allDay : prog && prog !== 'none' && prog !== 'unknown' ? prog.replace(/-/g, '–') : '') : rm ? tr.relock[rm].label : '–';
  const doorOpen = isOn(N.door);
  const battKnown = known(N.lowBattery) && !!st(N.lowBattery);
  const battLow = st(N.lowBattery) === 'true';
  const ble = st(N.bleState);
  const cur = (x) => (s === x ? 'true' : 'false');
  const dis = s === 'MOVING' || !meta.online ? 'disabled' : '';
  const tiles = [
    known(N.lowBattery) && `<div class="tile"><span class="k">${ico('battery', 16)} ${tr.battery}</span><span class="v ${!battKnown ? '' : battLow ? 'danger' : 'ok'}">${!battKnown ? '–' : battLow ? tr.batteryLow : tr.ok}</span><span class="s">${tr.lockWord}</span></div>`,
    known(N.bleState) && `<div class="tile"><span class="k">${ico('ble', 16)} ${tr.connection}</span><span class="v">${esc(bleText(ble))}</span><span class="s">${tr.bleToLock}</span></div>`,
    F.doorSet() && `<div class="tile"><span class="k">${ico('door', 16)} ${tr.door}</span><span class="v ${!doorKnown() ? '' : doorOpen ? 'warn' : 'ok'}">${doorText()}</span><span class="s">${num(N.doorBattery) !== null ? tr.shellyBattery(Math.round(num(N.doorBattery))) : 'Shelly'}</span></div>`,
    F.night() && `<div class="tile"><span class="k">${ico('night', 16)} ${tr.night}</span><span class="v">${!night ? tr.off : nightActive ? tr.active : tr.ready}</span><span class="s">${night && nf !== null && nu !== null ? `${fmt(nf)}–${fmtEnd(nu)} · ESP` : tr.nightOffEsp}</span></div>`,
  ].filter(Boolean).join('');
  return `${offlineNote()}
  <section class="card" aria-label="${tr.lockCard}">
    <div class="card-head">
      <span class="chip ${fresh ? 'ok' : ''}">${ico('clock', 16)} ${at === null ? tr.asOfUnknown : tr.asOf(`<span data-ago="${at}">${ago(at)}</span>`)}</span>
      ${known(N.bStatus) ? `<button class="btn sm" data-a="refresh">${ico('refresh', 18)} ${tr.refresh}</button>` : ''}
    </div>
    <div id="scene-slot"></div>
    <div class="state-text"><strong>${tr.states[s].t}</strong><span>${s === 'MOVING' && S.moveText ? S.moveText : tr.stateCap(tr.states[s].cap, tr.posLower[m.pos])}</span></div>
    <div class="actions">
      <button class="btn act lock" data-a="cmd" data-v="lock" aria-current="${cur('LOCKED')}" ${dis}>${ico('lock', 24)}${tr.actLock}</button>
      <button class="btn act unlock" data-a="cmd" data-v="unlock" aria-current="${cur('UNLOCKED')}" ${dis}>${ico('unlock', 24)}${tr.actUnlock}</button>
      <button class="btn act open ${S.confirmOpen ? 'confirm' : ''}" data-a="cmd" data-v="open" aria-current="${cur('OPENED')}" ${dis}>${ico('door', 24)}${S.confirmOpen ? tr.actOpenConfirm : tr.actOpen}</button>
    </div>
    ${S.confirmOpen ? `<p class="hint" style="text-align:center">${tr.openHint}</p>` : ''}
  </section>
  ${tiles ? `<div class="tiles">${tiles}</div>` : ''}
  ${F.relock() ? `<div class="tile"><span class="k">${ico('clock', 16)} ${tr.autoLock}</span><span class="v">${esc(relockText)}</span><span class="s">${tr.relockTileSub}</span></div>` : ''}`;
}

/* ---------- Tab: Benutzer ---------- */
function renderBenutzer() {
  return `${offlineNote()}${F.users() ? renderUsersCard() : ''}${F.finger() ? renderFingerCard() : ''}`;
}
function renderUsersCard() {
  const list = users(); const own = ownSlot(); const rights = st(N.ownRights);
  const used = list.map((u) => u.slot);
  const free = [0, 1, 2, 3, 4, 5, 6, 7].filter((x) => !used.includes(x));
  const admin = rights === 'ADMIN';
  const editable = F.admin();   // rename / rights / remove need the administration entities of the YAML
  const note = !rights ? '' : `<div class="note ${admin ? 'ok' : 'warn'}">${ico(admin ? 'shield' : 'warn', 20)}<p>${admin ? tr.adminYes(own) : tr.adminNo(esc(rights))}</p></div>`;
  const row = (u) => {
    const inner = `<span class="avatar ${u.slot === own ? 'own' : ''}">${esc(initials(u.name))}</span>
        <span class="who"><span class="name">${esc(u.name || tr.noName)}</span><span class="meta">${tr.slot(u.slot)}${u.slot === own ? ` · ${tr.thisDevice}` : ''}</span></span>
        <span class="pill ${u.rights}">${tr.rights[u.rights].label}</span>`;
    return editable ? `<button class="user" data-a="editUser" data-slot="${u.slot}">${inner}<span class="chev">${ico('chev', 18)}</span></button>`
      : `<div class="user">${inner}</div>`;
  };
  return `${note}
  <section class="card">
    <div class="card-head"><h2>${tr.usersHead(list.length)}</h2>${known(N.bUsers) ? `<button class="icon-btn" data-a="refreshUsers" aria-label="${tr.readListAgain}" title="${tr.readListAgain}">${ico('refresh', 18)}</button>` : ''}</div>
    ${list.length ? `<div class="list">${list.map(row).join('')}</div>`
      : `<p class="hint">${st(N.users) === 'none' ? tr.noUsers : tr.noListYet}</p>`}
    ${list.length ? `<p class="hint">${free.length ? tr.free(free.join(', ')) : ''}${tr.pairNewUsers}</p>` : ''}
  </section>`;
}

/* ---------- Fingerprint sensor (fingerprint_grow, optional) ----------
   "Finger Event" (template text sensor of the YAML): ready | scanning | matched:<id>:<confidence> | unmatched |
   misplaced | denied:<id> (recognised, but its access entry refuses it) | enroll_started:<id>:<scans> |
   enroll_scan:<id>:<n> | enrolled:<id> | enroll_failed:<id> | enroll_cancelled | deleted:<id> | deleted_all. "Finger Names": "id:name;id:name", kept by this page - the
   sensor itself can only count its fingers. Enrolling sets "Finger ID" and "Num Scans", then presses "Enroll". */
// gone / allGone: deleted in this session - the sensor's "Last Finger ID" may still name such a finger.
const FP = { enroll: null, pending: null, last: null, lastBad: null, confirmAll: false, sheet: null, form: null, gone: new Set(), allGone: false };
const FP_COLORS = { RED: '#e5484d', BLUE: '#3e63dd', PURPLE: '#8e4ec6', GREEN: '#30a46c', YELLOW: '#f5d90a', CYAN: '#05a2c2', WHITE: '#ffffff' };
const FP_MODES = ['BREATHING', 'FLASHING', 'ALWAYS_ON', 'ALWAYS_OFF', 'GRADUAL_ON', 'GRADUAL_OFF'];
const FP_QUIET_MS = 60000;   // enrolling without any sensor event this long: hint to cancel
function fingerNames() {
  const m = new Map();
  for (const part of st(N.fpNames).split(';')) {
    const x = /^\s*(\d+)\s*:(.*)$/.exec(part);
    if (x && x[2].trim()) m.set(+x[1], x[2].trim());
  }
  return m;
}
const namesText = (m) => [...m].sort((a, b) => a[0] - b[0]).map(([id, n]) => `${id}:${n}`).join(';');
const cleanFingerName = (s) => String(s || '').replace(/[;\r\n]/g, ' ').trim().slice(0, 24);
const fpNameOf = (id) => (id === null || id === undefined ? null : fingerNames().get(id) || null);
const fpMaxId = () => { const c = num(N.fpCapacity); return Math.min(150, c ? c - 1 : 150); };   // "Finger ID" allows 0-150
function fpSuggestId() {
  const names = fingerNames(); const count = num(N.fpCount) || 0; const max = fpMaxId();
  // All fingers named: the lowest free ID. Fingers without a name exist: above their count and above every
  // named ID (free for IDs that were enrolled one after another from 0 or from 1).
  let id = count > names.size ? Math.max(count + 1, ...[...names.keys()].map((k) => k + 1)) : 0;
  while (names.has(id) && id < max) id++;
  return Math.min(id, max);
}
async function saveFingerNames(m) {
  const text = namesText(m);
  if (bytes(text) > 255) throw new Error(tr.fpNamesFull);
  await post(N.fpNames, 'set', { value: text });
}
function onFingerEvent(listing) {
  if (listing) return;   // the listing at every connect repeats the last event
  const p = st(N.fpEvent).split(':'); const kind = p[0]; const id = p.length > 1 ? +p[1] : null;
  if (kind === 'enroll_started') FP.enroll = { id, scans: +p[2] || 0, scan: 0, at: Date.now() };
  else if (kind === 'enroll_scan') {
    if (!FP.enroll || FP.enroll.id !== id) FP.enroll = { id, scans: 0, scan: 0, at: Date.now() };
    Object.assign(FP.enroll, { scan: +p[2] || 0, at: Date.now() });
  } else if (kind === 'enrolled') {
    FP.enroll = null;
    const pend = FP.pending && FP.pending.id === id ? FP.pending : null; FP.pending = null;
    if (pend) {
      const m = fingerNames(); m.set(id, pend.name);
      saveFingerNames(m).then(() => toast(tr.fpEnrolled(pend.name))).catch((e) => toast(tr.error(e.message)));
    } else toast(tr.fpEnrolledNoName(id));
  } else if (kind === 'enroll_failed') { FP.enroll = null; FP.pending = null; toast(tr.fpEnrollFailed); }
  else if (kind === 'enroll_cancelled') { FP.enroll = null; FP.pending = null; }
  else if (kind === 'matched') { FP.last = { id, conf: +p[2] || 0, at: Date.now() }; FP.gone.delete(id); FP.allGone = false; setTimeout(schedule, 15100); }
  else if (kind === 'deleted') FP.gone.add(id);
  else if (kind === 'deleted_all') FP.allGone = true;
  else if (kind === 'unmatched' || kind === 'misplaced') { FP.lastBad = { kind, at: Date.now() }; setTimeout(schedule, 15100); }
  else if (kind === 'denied') { FP.lastBad = { kind, id, at: Date.now() }; FP.gone.delete(id); FP.allGone = false; setTimeout(schedule, 15100); }
}
function fpStatus() {
  const e = FP.enroll;
  if (e) return { cls: 'active', text: e.scan ? tr.fpScanOf(e.scan, e.scans) : tr.fpPlaceFinger };
  const recent = (x) => x && Date.now() - x.at < 15000;
  if (recent(FP.last) && !(recent(FP.lastBad) && FP.lastBad.at > FP.last.at)) return { cls: 'ok', text: tr.fpMatched(esc(fpNameOf(FP.last.id) || tr.fpIdName(FP.last.id))) };
  if (recent(FP.lastBad) && FP.lastBad.kind === 'denied') {   // the reason comes with the "Access Event" of the same scan
    const e = ACC.event; const id = FP.lastBad.id;
    const why = e && e.verdict === 'denied' && e.key === `finger:${id}` && recent(e) ? accReason(e.reason) : '';
    return { cls: 'warn', text: tr.fpDenied(esc(fpNameOf(id) || tr.fpIdName(id)), esc(why)) };
  }
  if (recent(FP.lastBad)) return { cls: 'warn', text: FP.lastBad.kind === 'misplaced' ? tr.fpMisplaced : tr.fpUnmatched };
  return { cls: '', text: st(N.fpEvent) === 'scanning' ? tr.fpScanning : tr.fpReady };
}
function fpIdHint(id, names) {
  if (!Number.isInteger(id)) return '';
  if (names.has(id)) return tr.fpOverwrite(id, esc(names.get(id)));
  return (num(N.fpCount) || 0) > names.size ? tr.fpUnknownIds : '';
}
function renderFingerCard() {
  const names = fingerNames(); const count = num(N.fpCount); const cap = num(N.fpCapacity); const sec = num(N.fpSecurity);
  const s = fpStatus(); const e = FP.enroll;
  const quiet = e && Date.now() - e.at > FP_QUIET_MS;
  let lastId = FP.last ? FP.last.id : num(N.fpLastId); const lastConf = FP.last ? FP.last.conf : num(N.fpLastConf);
  if (lastId !== null && (FP.allGone || FP.gone.has(lastId))) lastId = null;   // that finger was deleted
  const lastName = fpNameOf(lastId);
  const unknown = count !== null ? Math.max(0, count - names.size) : 0;
  const f = FP.form || { name: '', id: String(fpSuggestId()), scans: String(num(N.fpScans) !== null ? Math.round(num(N.fpScans)) : 3) };   // raw input text
  // Rights of each finger's access entry (no entry: the finger opens = Permanent), when the YAML has them.
  const acc = F.accesses() ? accessEntries() : null;
  const pill = (id) => { if (!acc) return ''; const r = acc.get(`finger:${id}`) || 'PERMANENT'; return `<span class="pill ${r}">${tr.rights[r].label}</span>`; };
  const rows = [...names].sort((a, b) => a[0] - b[0]).map(([id, n]) => `<button class="user" data-a="fpOpen" data-id="${id}">
      <span class="avatar">${esc(initials(n))}</span>
      <span class="who"><span class="name">${esc(n)}</span><span class="meta">${tr.fpId(id)}${lastId === id && FP.last ? ` · ${tr.fpLastShort}` : ''}</span></span>
      ${pill(id)}<span class="chev">${ico('chev', 18)}</span></button>`).join('');
  const color = st(N.fpLedColor); const mode = st(N.fpLedState);
  const off = !meta.online ? 'disabled' : '';
  return `<section class="card" data-card="finger" aria-label="${tr.fpTitle}">
    <div class="card-head"><h2>${tr.fpTitle}</h2><span class="tag">${tr.fpTag}</span></div>
    <span class="chip ${s.cls}" aria-live="polite">${ico('shield', 16)} ${s.text}</span>
    ${e ? `<div class="fp-progress"><i style="width:${e.scans ? Math.round((e.scan / e.scans) * 100) : 5}%"></i></div>` : ''}
    ${quiet ? `<div class="note warn">${ico('warn', 20)}<p>${tr.fpNoAnswer}</p></div>` : ''}
    <dl class="kv">
      <dt>${tr.fpFingers}</dt><dd>${count === null ? '–' : cap ? tr.fpUsed(Math.round(count), Math.round(cap)) : Math.round(count)}</dd>
      ${sec !== null ? `<dt>${tr.fpSecurity}</dt><dd>${Math.round(sec)}</dd>` : ''}
      <dt>${tr.fpLast}</dt><dd>${lastId === null ? '–' : `${esc(lastName || tr.fpIdName(lastId))}${lastConf ? ` · ${tr.fpQuality(Math.round(lastConf))}` : ''}${FP.last ? ` · <span data-ago="${FP.last.at}">${ago(FP.last.at)}</span>` : ''}`}</dd>
    </dl>
    ${lastId !== null && !lastName && known(N.fpNames) ? `<button class="btn sm" data-a="fpOpen" data-id="${lastId}">${tr.fpNameIt(lastId)}</button>` : ''}
    ${known(N.fpNames) ? (rows ? `<div class="list">${rows}</div>` : `<p class="hint">${tr.fpNoneNamed}</p>`) : ''}
    ${unknown && known(N.fpNames) ? `<p class="hint">${tr.fpUnknown(unknown)}</p>` : ''}
    <span class="label">${tr.fpNew}</span>
    <fieldset class="access-edit" ${e ? 'disabled' : ''}>
      ${known(N.fpNames) ? `<div class="field"><label for="fp-name">${tr.name}</label><input id="fp-name" class="input" value="${esc(f.name)}" maxlength="24" placeholder="${esc(tr.fpIdName(f.id))}" autocomplete="off"></div>` : ''}
      <div class="pair2">
        <div class="field"><label for="fp-id">${tr.fpIdLabel}</label><input id="fp-id" class="input mono" type="number" inputmode="numeric" min="0" max="${fpMaxId()}" value="${esc(f.id)}"></div>
        <div class="field"><label for="fp-scans">${tr.fpScans}</label><input id="fp-scans" class="input mono" type="number" inputmode="numeric" min="1" max="10" value="${esc(f.scans)}"></div>
      </div>
      <p class="hint" id="fp-id-hint">${fpIdHint(parseInt(f.id, 10), names)}</p>
    </fieldset>
    ${e ? `<button class="btn" data-a="fpCancel" ${off}>${tr.cancel}</button>`
      : `<button class="btn primary" data-a="fpEnroll" ${off}>${tr.fpEnroll}</button>`}
    ${known(N.fpLedColor) && known(N.bFpLed) ? `<div class="field"><span class="label">${tr.fpLed}</span>
      <div class="swatches" role="group" aria-label="${tr.fpLed}">${Object.keys(FP_COLORS).map((c) => `<button data-a="fpColor" data-v="${c}" style="background:${FP_COLORS[c]}" aria-pressed="${color === c}" aria-label="${tr.fpLedColors[c]}" title="${tr.fpLedColors[c]}" ${off}></button>`).join('')}</div>
      ${known(N.fpLedState) ? `<select id="fp-mode" class="input" aria-label="${tr.fpLedMode}" ${off}>${FP_MODES.map((m) => `<option value="${m}" ${mode === m ? 'selected' : ''}>${tr.fpLedModes[m]}</option>`).join('')}</select>` : ''}</div>` : ''}
    <div class="note info">${ico('shield', 20)}<p>${F.accesses() ? tr.fpOpensDoorAcc : tr.fpOpensDoor}</p></div>
    ${known(N.bFpDeleteAll) ? (FP.confirmAll
      ? `<div class="note danger">${ico('warn', 20)}<p>${tr.fpDeleteAllWarn}</p></div>
         <div class="row"><button class="btn grow" data-a="fpDeleteAllCancel">${tr.cancel}</button><button class="btn danger solid grow" data-a="fpDeleteAll" ${off}>${tr.fpDeleteAll}</button></div>`
      : `<button class="btn danger" data-a="fpDeleteAll" ${off}>${ico('trash', 18)} ${tr.fpDeleteAll}</button>`) : ''}
  </section>`;
}
/* Sheet of one finger (#fsheet), laid out like the lock-user sheet without the admin part: name (the "Finger Names"
   list), the rights of its access entry "finger:<id>" (when the YAML has eqiva_access; no entry = Permanent) with the
   access times for Timed, one "Save", delete finger at the bottom. Only one sheet is open at a time.
   FP.sheet = { id, confirmDelete, name, needsRender, acc } - name: the edited name (null: untouched, the field shows
   the current one); acc: the access state of its key (newAccState), null without the access entities. */
function openFinger(id) {
  if (S.sheet) { S.sheet = null; renderSheet(); }
  const acc = F.accesses() ? newAccState(`finger:${id}`) : null;
  FP.sheet = { id, confirmDelete: false, name: null, needsRender: false, acc };
  renderFingerSheet();
  if (acc && acc.rights === 'TIMED') readAccess();   // the week editor needs the stored week; for the rights the list is enough
}
function closeFinger() { FP.sheet = null; clearTimeout(T.accRead); renderFingerSheet(); }
const fpNameDraft = (f) => (f.name !== null ? f.name : fpNameOf(f.id) || '');
// The name field's counter: its characters, or that the list of all names would get too long.
function fpNameState(id, raw) {
  const n = cleanFingerName(raw); const m = fingerNames();
  if (n) m.set(id, n); else m.delete(id);
  return bytes(namesText(m)) > 255 ? { ok: false, text: tr.fpNamesFull } : { ok: true, text: tr.fpNameCount(n.length) };
}
// The access part of a finger's save: null while the entry stays as it is - untouched, or back to what is stored
// (a finger without an entry opens = Permanent, so Permanent creates none).
function fpAccChange(sh) {
  if (!sh || !(sh.rightsTouched || sh.ed.daysDirty)) return null;
  const timed = sh.rights === 'TIMED'; const text = timed ? programText(sh.ed.days) : 'none';
  if (sh.exists ? sh.rights === sh.orig && (!timed || text === sh.origText) : sh.rights === 'PERMANENT') return null;
  return { rights: sh.rights, timed, text };
}
// Each finger's save has its own key (like user<slot>); one runs at a time, as each writes the whole name list.
const fpSaveKey = (id) => `fp${id}`;
const fpSaveRunning = () => Object.keys(SAVES).some((k) => /^fp\d+$/.test(k));
// "Save" is blocked: a finger save runs, the name list would get too long, the entry is being read, or changed
// times the ESP would refuse.
function fpSaveBlocked(f) {
  const a = f.acc;
  if (fpSaveRunning()) return true;
  if (known(N.fpNames) && !fpNameState(f.id, fpNameDraft(f)).ok) return true;
  return !!a && (a.reading || (a.rights === 'TIMED' && (a.rightsTouched || a.ed.daysDirty) && programBlocked(a.ed)));
}
// Re-render the sheet (new name list, read answer, save result): not while one of its inputs is edited (on blur
// instead), not while a press is down.
function fingerSheetChanged() {
  if (hold(fingerSheetChanged)) return;
  const a = document.activeElement;
  if (FP.sheet && a && a.tagName === 'INPUT' && a.closest('#fsheet')) { FP.sheet.needsRender = true; return; }
  renderFingerSheet();
}
function fingerSheetHtml(f) {
  const name = fpNameOf(f.id); const a = f.acc; const names = known(N.fpNames);
  const saving = !!SAVES[fpSaveKey(f.id)]; const busy = !saving && fpSaveRunning();   // busy: another finger's save
  const ns = fpNameState(f.id, fpNameDraft(f));
  return `<div class="sheet-head"><div><h3 id="fs-t">${esc(name || tr.fpIdName(f.id))}</h3><span class="hint">${tr.fpId(f.id)}</span></div>
      <button class="icon-btn" data-a="fpClose" aria-label="${tr.close}">${ico('x', 18)}</button></div>
    <fieldset class="sheet-form" ${saving ? 'disabled' : ''}>
    ${names ? `<div class="field"><label for="fs-name">${tr.name}</label><input id="fs-name" class="input" value="${esc(fpNameDraft(f))}" maxlength="24" placeholder="${esc(tr.fpIdName(f.id))}" autocomplete="off">
      <span class="counter ${ns.ok ? '' : 'bad'}" id="fs-count">${esc(ns.text)}</span></div>` : ''}
    ${a ? accFields(a) : ''}
    ${a && a.ed.confirmEmpty ? `<div class="note danger">${ico('warn', 20)}<p>${tr.noAccessConfirm(esc(name || tr.fpIdName(f.id)))}</p></div>` : ''}
    </fieldset>
    ${names || a ? saveButton(fpSaveKey(f.id), 'btn primary', `data-a="fpSave" id="fs-save" ${fpSaveBlocked(f) ? 'disabled' : ''}`, a && a.ed.confirmEmpty ? tr.saveAnyway : tr.save) : ''}
    ${saving ? '' : f.confirmDelete ? `<div class="note danger">${ico('warn', 20)}<p>${tr.fpDeleteWarn}</p></div>
      <div class="row"><button class="btn grow" data-a="fpDeleteCancel">${tr.cancel}</button><button class="btn danger solid grow" data-a="fpDelete">${tr.fpDeleteForever}</button></div>`
      : `<button class="btn danger" data-a="fpDelete" ${busy ? 'disabled' : ''}>${ico('trash', 18)} ${tr.fpDeleteFinger}</button>`}`;
}
// Like renderSheet: an open sheet keeps its overlay and scroll position, only the content is replaced.
function renderFingerSheet() {
  const box = document.getElementById('fsheet'); const f = FP.sheet;
  if (!f) { box.innerHTML = ''; delete box.dataset.id; return; }
  const el = box.querySelector('.sheet');
  if (el && box.dataset.id === String(f.id)) {
    const top = el.scrollTop;
    el.innerHTML = fingerSheetHtml(f);
    el.scrollTop = top;
    return;
  }
  box.dataset.id = String(f.id);
  box.innerHTML = `<div class="overlay" data-a="fpCloseBg"><div class="sheet" role="dialog" aria-modal="true" aria-labelledby="fs-t">${fingerSheetHtml(f)}</div></div>`;
}
// One "Save" for the name ("Finger Names") and the access entry, each only when changed; done when the ESP reports
// both (the name in "Finger Names", the entry in "Access Program").
function saveFinger() {
  const f = FP.sheet;
  if (!f || fpSaveBlocked(f)) return;
  const id = f.id; const a = f.acc; const key = `finger:${id}`;
  const newName = known(N.fpNames) ? cleanFingerName(fpNameDraft(f)) : null;
  const nameChange = newName !== null && newName !== (fpNameOf(id) || '');
  const acc = fpAccChange(a);
  if (acc && acc.timed && acc.text === 'none' && !a.ed.confirmEmpty) { a.ed.confirmEmpty = true; renderFingerSheet(); return; }
  if (!nameChange && !acc) { closeFinger(); toast(tr.nothingChanged); return; }
  if (a) a.ed.confirmEmpty = false;
  const before = ACC.progs[key];   // every answer is a new object: an older one never confirms this save
  const accPart = acc && [acc.rights !== a.orig && tr.partRights, acc.timed && acc.text !== a.origText && tr.partAccess].filter(Boolean).join(', ');
  const parts = [
    nameChange && [() => tr.partName, () => (fpNameOf(id) || '') === newName],
    acc && [() => accPart || tr.partRights, () => { const p = ACC.progs[key]; return !!p && p !== before && p.rights === acc.rights && (!acc.timed || (!!p.week && programText(p.week) === acc.text)); }],
  ].filter(Boolean);
  watchSave(fpSaveKey(id), { ms: 10000, key: acc ? key : null, okText: nameChange && acc ? tr.fpSaved : acc ? tr.accSaved : tr.fpNameSaved,
    ok: () => parts.every(([, ok]) => ok()),
    fail: () => tr.notConfirmed(parts.filter(([, ok]) => !ok()).map(([w]) => w()).join(', ')),
    done: (ok) => { if (ok && FP.sheet && FP.sheet.id === id) { FP.sheet = null; clearTimeout(T.accRead); } fingerSheetChanged(); } });
  renderFingerSheet();
  let m = null;
  if (nameChange) { m = fingerNames(); if (newName) m.set(id, newName); else m.delete(id); }
  exclusive(async () => {
    if (m) await saveFingerNames(m);
    if (acc) {
      await post(N.accKey, 'set', { value: key });
      await post(N.accRights, 'set', { option: RIGHTS[acc.rights].opt });
      await post(N.accProgText, 'set', { value: acc.text });
      await sleep(300); await press(N.bAccSave);
    }
  }).catch((e) => failSave(fpSaveKey(id), e));
}

/* ---------- Access entries (component eqiva_access, optional) ----------
   The ESP itself decides for openers the lock does not know (a finger, a Home Assistant user): each key
   ("finger:3", "ha:dirk") has rights Permanent, Timed (own week program, lock user-program grammar) or Blocked.
   "Access Entries": "key=L;key=L" in slot order, L = P|T|B; empty = no entries.
   "Access Program": "<key>=<L>: <program>" of the last saved or read key (L = U: no entry, program "none").
   "Access Event": allowed:<key> | denied:<key>:blocked|time|notime|unknown | error:<key> (a save was refused).
   The web UI edits only fingers' entries (in the finger sheet); other keys are managed via YAML / Home Assistant.
   Programs are read only when a finger sheet opens: each read is a new state of the same text sensor, and
   web_server coalesces successive states when its send buffer is backed up. */
const ACC = { progs: {}, event: null };   // progs: key -> { rights, week }; event: the last "Access Event"
const ACC_LETTER = { P: 'PERMANENT', T: 'TIMED', B: 'BLOCKED' };
function accessEntries() {   // key -> PERMANENT | TIMED | BLOCKED
  const m = new Map();
  for (const part of st(N.accEntries).split(';')) {
    const i = part.indexOf('=');
    const r = i > 0 ? ACC_LETTER[part.slice(i + 1).trim()] : null;
    if (r) m.set(part.slice(0, i).trim(), r);
  }
  return m;
}
function onAccessEntries() {   // a program of a removed key or of other rights is outdated
  const e = accessEntries();
  for (const k of Object.keys(ACC.progs)) if (e.get(k) !== ACC.progs[k].rights) delete ACC.progs[k];
}
function onAccessProgram(listing) {
  // Also the replay of the listing: the ESP's store is the source, the last answer stays valid as long as the
  // entry keeps its rights (onAccessEntries).
  const m = /^([^=]+)=([PTBU]): (.*)$/.exec(st(N.accProgram));
  if (!m) return;
  const key = m[1];
  if (m[2] === 'U') delete ACC.progs[key];
  else ACC.progs[key] = { rights: ACC_LETTER[m[2]], week: m[2] === 'T' ? parseProgramText(m[3]) : emptyWeek() };
  if (!listing) accSheetAnswer(key, m[2]);
}
// Keys contain ":" - the verdict is the text before the first ":", a denial's reason the text after the last.
function parseAccessEvent(s) {
  const i = s.indexOf(':');
  if (i <= 0) return null;
  const verdict = s.slice(0, i); const rest = s.slice(i + 1);
  if (verdict === 'denied') {
    const j = rest.lastIndexOf(':');
    return j > 0 ? { verdict, key: rest.slice(0, j), reason: rest.slice(j + 1) } : null;
  }
  return verdict === 'allowed' || verdict === 'error' ? { verdict, key: rest, reason: '' } : null;
}
function onAccessEvent(listing) {
  const e = parseAccessEvent(st(N.accEvent));
  ACC.event = e ? Object.assign(e, { at: listing ? 0 : Date.now() }) : null;   // the listing repeats the last one
  // The ESP refused the finger sheet's save (invalid program, list full): no need to wait for the timeout.
  const k = !listing && e && e.verdict === 'error' && Object.keys(SAVES).find((s) => /^fp\d+$/.test(s) && SAVES[s].key === e.key);
  if (k) {
    const id = +e.key.slice(7);   // the key is "finger:<id>"
    finishSave(k, false, tr.accError(fpNameOf(id) || tr.fpIdName(id)));
  }
}
const accReason = (r) => tr.accReasons[r] || r;
/* Access state of a finger sheet (FP.sheet.acc): { key, exists, orig, origText, rights, rightsTouched, reading,
   unreadable, ed } - exists/orig: the entry as last known (Access Entries at the open, then the read); ed: weekEditor
   state. The week editor stays locked until the ESP answers a read ("Read Access"). */
const ACC_RIGHTS = ['PERMANENT', 'TIMED', 'BLOCKED'];
function newAccState(key) {
  const rights = accessEntries().get(key) || null;   // null: no entry, starts as Permanent
  const p = ACC.progs[key];
  const week = p && p.week && p.rights === rights ? copyWeek(p.week) : emptyWeek();   // shown until the read answers
  return { key, exists: !!rights, orig: rights, origText: null, rights: rights || 'PERMANENT', rightsTouched: false,
    reading: false, unreadable: false,
    ed: { days: week, daysDirty: false, known: false, sel: [0, 1, 2, 3, 4], tmpl: defaultTmpl(week), tmplTouched: false, err: '', confirmEmpty: false } };
}
// The access state of the open finger sheet, null without one.
const accState = () => (FP.sheet && FP.sheet.acc) || null;
// "Read Access" for the open finger sheet's key; the answer is the next live "Access Program" of that key.
function readAccess() {
  const sh = accState();
  if (!sh || sh.reading) return;
  sh.reading = true; clearTimeout(T.accRead);
  const key = sh.key;
  const giveUp = () => { if (accState() === sh && sh.reading) { sh.reading = false; fingerSheetChanged(); } };
  exclusive(async () => { await post(N.accKey, 'set', { value: key }); await sleep(300); await press(N.bAccRead); })
    .then(() => { if (accState() === sh && sh.reading) T.accRead = setTimeout(giveUp, 4000); })
    .catch((e) => { giveUp(); toast(tr.error(e.message)); });
  fingerSheetChanged();
}
// Answer to the sheet's read (letter P|T|B|U): rights and week of the entry; editing may start.
function accSheetAnswer(key, letter) {
  const sh = accState();
  if (!sh || sh.key !== key || !sh.reading) return;
  sh.reading = false; clearTimeout(T.accRead);
  const r = ACC_LETTER[letter] || null;
  sh.exists = !!r; sh.orig = r;
  if (!sh.rightsTouched) sh.rights = r || 'PERMANENT';   // U: no entry (any more) - same default as a new key
  const p = ACC.progs[key]; const ed = sh.ed;
  if (letter === 'T' && !(p && p.week)) {   // a program the page cannot parse: never overwritten by a blind save
    sh.unreadable = true; ed.known = false;
  } else {
    const w = p && p.week ? p.week : emptyWeek();
    sh.unreadable = false; ed.known = true;
    sh.origText = letter === 'T' ? programText(w) : null;
    if (!ed.daysDirty) { ed.days = copyWeek(w); if (!ed.tmplTouched) ed.tmpl = defaultTmpl(ed.days); }
  }
  fingerSheetChanged();
}
// Rights (segmented control) and, for Timed, the access times of a finger sheet's access state.
function accFields(sh) {
  const ed = sh.ed;
  const status = sh.reading ? tr.accStReading : sh.unreadable ? tr.accStBad : !ed.known ? tr.stNotRead : tr.accStRead;
  return `<div class="field"><span class="label">${tr.rightsLabel}</span>
        <div class="seg" role="group" aria-label="${tr.rightsLabel}">${ACC_RIGHTS.map((k) => `<button data-a="accRights" data-v="${k}" aria-pressed="${sh.rights === k}">${tr.rights[k].label}</button>`).join('')}</div>
        <p class="hint">${tr.accRightsDesc[sh.rights]}</p></div>
      ${sh.rights === 'TIMED' ? `<div class="access">
        <div class="card-head"><span class="label">${tr.accessTimes}</span>
          <button class="btn sm" data-a="accRead" ${sh.reading ? 'disabled' : ''}>${ico('refresh', 16)} ${tr.read}</button></div>
        <p class="hint access-state">${status}</p>
        ${weekGrid(ed.days)}
        ${weekEditor(ed, { hint: tr.accApplyHint })}
      </div>` : ''}`;
}

/* ---------- Tab: Zeitplan ---------- */
function renderZeitplan() {
  return `${offlineNote()}
  ${F.night() ? renderNightCard() : ''}
  ${F.relock() ? renderRelockCard() : ''}`;
}
function renderNightCard() {
  const on = isOn(N.nightOn);
  const nf = timeVal('nightFrom', 22 * 60); const nu = timeVal('nightUntil', 6 * 60);
  const active = isOn(N.nightActive);
  const delay = num(N.nightDelay) !== null ? Math.round(num(N.nightDelay)) : 30;
  const door = F.doorSet();   // without a door sensor the night lock goes by time only: no delay
  return `<section class="card">
    <div class="card-head"><h2>${tr.night}</h2><span class="tag">ESP</span></div>
    <div class="card-head">
      <span><strong>${on ? tr.switchedOn : tr.switchedOff}</strong><br><span class="hint">${!on ? tr.nightNoAuto : active ? tr.activeUntil(fmtEnd(nu)) : tr.startsAt(fmt(nf))}</span></span>
      <button class="switch" role="switch" aria-checked="${on}" data-a="nightToggle" aria-label="${tr.night}"><span></span></button>
    </div>
    <div class="${on ? '' : 'dim'}" style="display:flex;flex-direction:column;gap:12px">
      <div class="pair2">
        <div class="field"><label for="n-from">${tr.from}</label><input id="n-from" class="input mono" type="time" value="${fmt(nf)}" data-night="nightFrom"></div>
        <div class="field"><label for="n-until">${tr.until}</label><input id="n-until" class="input mono" type="time" value="${fmt(nu)}" data-night="nightUntil"></div>
      </div>
      ${door && known(N.nightDelay) ? `<div class="field"><label for="n-delay">${tr.nightDelay}</label>
        <input id="n-delay" class="input mono" type="number" inputmode="numeric" min="5" max="600" step="5" value="${delay}"></div>` : ''}
      <div class="bar ${on ? '' : 'off'}">${segs(windowSegs(nf, nu))}${nowMark()}</div>
      ${ticks()}
      <p class="hint">${door ? tr.nightHintDoor(fmt(nf), fmtEnd(nu), delay) : tr.nightHintNoDoor(fmt(nf))}</p>
    </div>
  </section>`;
}
function renderRelockCard() {
  const rm = relockMode();
  const stored = st(N.program); const sw = windowOf(stored);
  if (!S.draft) S.draft = sw ? { from: sw[0], until: sw[1], mode: null } : { from: timeVal('relockFrom', 22 * 60), until: timeVal('relockUntil', 6 * 60), mode: null };
  const d = S.draft;
  // The mode buttons only choose; the lock gets mode and window with "Save to lock".
  const want = d.mode || rm; const prog = want === 'PROGRAM';
  const modeChanged = !!(d.mode && d.mode !== rm);
  const storedText = !stored || stored === 'unknown' ? tr.notReadYet : stored === 'always' ? tr.allDay : stored === 'none' ? tr.noWindow : stored.replace(/-/g, '–');
  const changed = modeChanged || !sw || d.from !== sw[0] || d.until !== sw[1];
  const text = d.from === d.until ? tr.allDayCap : tr.everyDay(fmt(d.from), fmt(d.until), d.from > d.until);
  const stepper = (f, l) => `<div class="stepper"><span class="label">${l}</span><div class="val">
      <button data-a="step" data-f="${f}" data-d="-15" aria-label="${tr.earlier(l)}">${ico('minus', 18)}</button>
      <output>${fmt(d[f])}</output>
      <button data-a="step" data-f="${f}" data-d="15" aria-label="${tr.later(l)}">${ico('plus', 18)}</button></div></div>`;
  return `<section class="card">
    <div class="card-head"><h2>${tr.autoLock}</h2><span class="tag lockside">${tr.tagLock}</span></div>
    <div class="seg" role="group" aria-label="${tr.mode}">
      ${Object.keys(RELOCK).map((k) => `<button data-a="relockMode" data-v="${k}" aria-pressed="${want === k}" ${SAVES.relock ? 'disabled' : ''}>${tr.relock[k].label}</button>`).join('')}
    </div>
    <p class="hint">${want ? tr.relock[want].desc : tr.modeNotRead}${modeChanged ? tr.onlyWithSave : ''}</p>
    <div class="${prog ? '' : 'dim'}" style="display:flex;flex-direction:column;gap:12px">
      <span class="label">${tr.timeWindow}${prog ? '' : tr.onlyInSchedule}</span>
      <div class="pair2">${stepper('from', tr.from)}${stepper('until', tr.until)}</div>
      <div class="bar ${prog ? '' : 'off'}">${segs(windowSegs(d.from, d.until))}${nowMark()}</div>
      ${ticks()}
      <p class="hint">${tr.windowHint(text)}</p>
    </div>
    <div class="row"><span class="hint grow">${tr.inLock(rm ? tr.relock[rm].label : '–', esc(storedText))}</span>
      <button class="icon-btn" data-a="refreshProgram" aria-label="${tr.readWindowAgain}" title="${tr.readWindowAgain}">${ico('refresh', 18)}</button>
      ${saveButton('relock', 'btn primary', `data-a="saveProgram" ${changed ? '' : 'disabled'}`, tr.saveToLock)}</div>
    <div class="note warn">${ico('warn', 20)}<p>${tr.lockNoDoor}</p></div>
  </section>`;
}
/* ---------- Tab: Einstellungen ----------
   An overview with one row per part; each part has its own page and address (#einstellungen/<id>, see PAGES). */
const DIR_OPT = { L: 'Left', R: 'Right' }; const POS_OPT = { V: 'Vertical', H: 'Horizontal' };
function seg(key, opts, current, labels) {
  return `<div class="seg" role="group">${opts.map((o) => `<button data-a="mount" data-k="${key}" data-v="${o}" aria-pressed="${current === o}">${labels ? labels[o] : o}</button>`).join('')}</div>`;
}
const mountFields = (m) => `<div class="field"><span class="label">${tr.closingDir}</span>${seg('dir', ['L', 'R'], m.known ? m.dir : '', tr.dir)}</div>
    <div class="field"><span class="label">${tr.keyPos}</span>${seg('pos', ['V', 'H'], m.known ? m.pos : '', tr.pos)}</div>
    <div class="field"><span class="label">${tr.turnsToLock}</span>${seg('turns', ['1', '2', '3', '4'], m.known ? String(m.turns) : '')}</div>`;
const CARD_RE = /^M([0-9A-F]{12})K([0-9A-F]{32})/i;
const parseCard = (v) => { const m = CARD_RE.exec((v || '').trim()); return m ? { mac: m[1].toUpperCase().match(/../g).join(':') } : null; };
const normMac = (v) => String(v || '').trim().toUpperCase();
// The card's MAC decides which lock is paired (the component takes it from the card key).
const cardHint = (v, mac) => {
  if (!v.trim()) return tr.cardEmpty;
  const c = parseCard(v);
  if (!c) return tr.cardBad;
  return tr.cardOk(c.mac, !!normMac(mac) && normMac(mac) !== c.mac);
};
const cardClass = (v) => (!v.trim() ? '' : parseCard(v) ? 'good' : 'bad');
const MAC_RE = /^[0-9A-Fa-f]{2}(:[0-9A-Fa-f]{2}){5}$/;
const macHint = (v) => (!v.trim() ? tr.macEmpty : MAC_RE.test(v.trim()) ? tr.macOk : tr.macBad);
const macClass = (v) => (!v.trim() ? '' : MAC_RE.test(v.trim()) ? 'good' : 'bad');
const doorText = () => (!doorKnown() ? '–' : isOn(N.door) ? tr.doorOpen : tr.doorClosed);
const doorKv = () => `<dl class="kv"><dt>${tr.door}</dt><dd>${doorText()}</dd><dt>${tr.battery}</dt><dd>${num(N.doorBattery) !== null ? `${Math.round(num(N.doorBattery))} %` : '–'}</dd></dl>
    ${F.doorSet() && !doorKnown() ? `<p class="hint">${tr.doorWait}</p>` : ''}`;
// "Connect" does nothing in the ESP while a connection is being built up - unless MAC, user no. or key were edited here.
const connectOff = () => meta.online && BLE_LINKING.includes(st(N.bleState)) && !connEdited();
// Typed here and not reported by the ESP yet: a render must not put its old value back ("Connect" sends the fields).
const connVal = (k) => (S.connDraft[k] != null ? S.connDraft[k] : k !== 'userId' ? st(N[k]) : num(N.userId) !== null ? String(Math.round(num(N.userId))) : '');
// connBase: the values before the first edit since the last "Connect" (null: that one failed).
const connEdited = () => Object.keys(S.connBase).some((k) => S.connBase[k] === null || connVal(k).trim() !== S.connBase[k]);
const connPost = (k, value) => { if (S.connSent[k]) S.connSent[k].push(value); return post(N[k], 'set', { value }); };   // also the pairing card
// The ESP reports a value: it ends the draft, unless it is an earlier entry of this page that arrives late.
function connReported(k, v, listed) {
  const sent = S.connSent[k]; const i = sent.indexOf(v); const own = sent.lastIndexOf((S.connDraft[k] || '').trim());
  if (i < 0 || (own >= 0 && i >= own)) delete S.connDraft[k];
  if (!listed) sent.splice(0, i + 1);   // reports come in the order of sending
}
function syncConnect() { const b = appEl.querySelector('[data-a="connect"]'); if (b) b.disabled = connectOff(); }
function renderConnectionCard() {
  const ble = st(N.bleState);
  return `<section class="card" data-card="connection">
    <div class="card-head"><h2>${tr.connHead}</h2><span class="chip ${BLE_CONNECTED.includes(ble) ? 'ok' : ''}">${ico('ble', 16)} ${esc(bleText(ble))}</span></div>
    <div class="field"><label for="f-mac">${tr.mac}</label><input id="f-mac" class="input mono" data-ent="mac" value="${esc(connVal('mac'))}" autocomplete="off" spellcheck="false"></div>
    <div class="row" style="align-items:flex-end">
      <div class="field" style="width:96px"><label for="f-uid">${tr.userNo}</label><input id="f-uid" class="input mono" data-ent="userId" type="number" min="0" max="7" value="${esc(connVal('userId'))}"></div>
      <div class="field grow"><label for="f-key">${tr.userKey}</label>
        <div class="row" style="flex-wrap:nowrap"><input id="f-key" class="input mono" data-ent="userKey" type="${S.showKey ? 'text' : 'password'}" value="${esc(connVal('userKey'))}" autocomplete="off" spellcheck="false">
        <button class="icon-btn" data-a="showKey" aria-label="${tr.keyToggle(S.showKey)}" aria-pressed="${S.showKey}">${ico('eye', 18)}</button></div></div>
    </div>
    <div class="row"><button class="btn primary grow" data-a="connect" ${connectOff() ? 'disabled' : ''}>${tr.connect}</button><button class="btn grow" data-a="disconnect">${tr.disconnect}</button></div>
    ${known(N.bReset) ? `<button class="btn danger" data-a="resetLock">${ico('trash', 18)} ${tr.resetConn}</button>
    <p class="hint">${tr.resetHint}</p>` : ''}
  </section>`;
}
function renderDoorCard() {
  const smac = S.smacDraft != null ? S.smacDraft : st(N.shellyMac);   // an invalid entry stays visible with its hint
  return `<section class="card" data-card="door">
    <div class="card-head"><h2>${tr.doorSensor}</h2><span class="tag">ESP</span></div>
    ${known(N.shellyMac) ? `<div class="field"><label for="f-smac">${tr.doorMac}</label><input id="f-smac" class="input mono" data-ent="shellyMac" value="${esc(smac)}" placeholder="AA:BB:CC:DD:EE:FF" autocomplete="off" spellcheck="false">
      <span class="counter ${macClass(smac)}" id="smac-state">${esc(macHint(smac))}</span></div>` : ''}
    ${doorKv()}
    <p class="hint">${tr.doorHint}</p>
  </section>`;
}
// The drawing is the one of the lock tab (see mountScene); without known values it would show made-up ones.
function renderMountingCard() {
  const m = mount(); const lm = lockMount();
  const lockLine = !lm ? '' : sameMount(m, lm)
    ? `<p class="counter good" style="margin:0">${tr.fromLock}</p>`
    : `<p class="counter bad" style="margin:0">${tr.mountDiffers(tr.dir[lm.dir], tr.pos[lm.pos], lm.turns)}</p>`;
  return `<section class="card" data-card="mounting">
    <div class="card-head"><h2>${tr.mounting}</h2><span class="tag lockside">${tr.tagLock}</span></div>
    ${m.known ? '<div id="scene-slot"></div>' : ''}
    ${mountFields(m)}
    ${lockLine}
    <div class="note warn">${ico('warn', 20)}<p>${tr.mountWarn}</p></div>
    ${saveButton('mount', 'btn', 'data-a="saveMount"', tr.saveToLock)}
    <p class="hint">${tr.mountHint}</p>
  </section>`;
}
function renderGeneralCard() {
  const up = num(N.uptime);
  return `<section class="card" data-card="general">
    <div class="card-head"><h2>${tr.general}</h2></div>
    <dl class="kv"><dt>${tr.name}</dt><dd>${esc(meta.title || '–')}</dd><dt>${tr.uptime}</dt><dd>${up !== null ? duration(up) : '–'}</dd><dt>${tr.page}</dt><dd>${meta.online ? tr.live : tr.disconnected}</dd></dl>
    <div class="field"><span class="label">${tr.language}</span>
      <div class="seg" role="group" aria-label="${tr.language}">${['auto', ...LANG_CODES].map((l) => `<button data-a="lang" data-v="${l}" aria-pressed="${langPref === l}">${l === 'auto' ? tr.langAuto : LANG_NAMES[l]}</button>`).join('')}</div></div>
  </section>`;
}

/* One entry per page. name: key of TXT, or a product name. shown: the YAML has the part. value: what the overview
   shows at the right, [text, class] - a problem takes the place of the normal value, so it fits a narrow phone. */
const PAGES = {
  connection: { icon: 'ble', name: 'connHead', shown: () => true, card: renderConnectionCard, value: () => {
    const b = st(N.bleState); const idle = b === 'IDLE' && st(N.powerMode) === 'Eco';   // disconnected on purpose
    return [esc(bleText(b)), b && !idle && ![...BLE_CONNECTED, ...BLE_PASSING].includes(b) ? 'warn' : ''];
  } },
  mounting: { icon: 'key', name: 'mounting', shown: F.mount, card: renderMountingCard, value: () => {
    const m = mount(); const lm = lockMount();
    if (!m.known) return ['–'];
    return lm && !sameMount(m, lm) ? [tr.unsaved, 'bad'] : [`${tr.dir[m.dir]}, ${tr.posLower[m.pos]}, ${m.turns}×`];
  } },
  door: { icon: 'door', name: 'doorSensor', shown: F.door, card: renderDoorCard, value: () => {
    const b = num(N.doorBattery);
    return b !== null && b <= 20 ? [`${tr.battery} ${tr.batteryLow.toLowerCase()}`, 'warn'] : [doorText()];
  } },
  log: { icon: 'list', name: 'log', shown: F.log, card: renderLogCard },
  homekit: { icon: 'home', name: 'Apple Home', shown: F.homekit, card: renderHomekitCard, value: () => [hkText()] },
  matter: { icon: 'home', name: 'Matter', shown: F.matter, card: renderMatterCard, value: () => [mtText()] },
  general: { icon: 'sliders', name: 'general', shown: () => true, card: renderGeneralCard },
  firmware: { icon: 'upload', name: 'firmware', shown: () => F.fwUpload() || F.fwUrl(), card: renderFirmwareCard,
    value: () => [FW.phase ? `${FW.pct} %` : ''] },
};
const PAGE_GROUPS = [['lockDoor', ['connection', 'mounting', 'door', 'log']], ['Smart Home', ['homekit', 'matter']], ['thisDevice', ['general', 'firmware']]];
// '' = overview, also for a part this YAML does not have (judged once the first state listing is complete).
const currentSub = () => (S.sub && (!meta.listed || PAGES[S.sub].shown()) ? S.sub : '');
// The row and the "back" button have the same id: render() hands the keyboard focus from one to the other.
function settingsRow(id) {
  const p = PAGES[id]; const [text, cls] = p.value ? p.value() : [''];
  return `<button id="set-${id}" class="set" data-a="sub" data-v="${id}">${ico(p.icon, 22)}<span>${tr[p.name] || p.name}</span> <span class="v ${cls || ''}">${text}</span>${ico('chev', 18)}</button>`;
}
function renderEinstellungen() {
  const sub = currentSub();
  if (sub) return `${offlineNote()}
  <button id="set-${sub}" class="back" data-a="subUp">${ico('back', 20)}${tr.backSettings}</button>
  ${PAGES[sub].shown() ? PAGES[sub].card() : ''}`;
  return offlineNote() + PAGE_GROUPS.map(([title, ids]) => {
    const rows = ids.filter((id) => PAGES[id].shown()).map(settingsRow).join('');
    return rows && `<section class="group"><h2>${tr[title] || title}</h2><div class="card">${rows}</div></section>`;
  }).join('');
}
/* A row adds one history entry with a state (kept over a reload): the overview is then the entry before it, and
   going up is a step back - also for the phone's back key. A page opened by its address is replaced instead.
   T.up: a second tap must not go back twice; a browser that lost the entry before (restored page) gets the replacement. */
function openSub(id) { history.pushState(1, '', `#einstellungen/${id}`); route(); }
function subUp() {
  if (T.up) return;
  const replace = () => location.replace('#einstellungen');
  if (!history.state) { replace(); return; }
  T.up = setTimeout(replace, 500); history.back();
}

const LOG_ICON = { L: 'lock', U: 'unlock', O: 'door', '?': 'clock' };
const LOG_RES_CLS = { '!': 'warn', x: 'bad', '?': '' };
function logWhen(stamp) {
  if (!stamp) return tr.noTime;
  const y = 2000 + +stamp.slice(0, 2); const mo = +stamp.slice(2, 4); const d = +stamp.slice(4, 6);
  const hm = `${stamp.slice(6, 8)}:${stamp.slice(8, 10)}`;
  const now = new Date();
  const days = Math.round((new Date(now.getFullYear(), now.getMonth(), now.getDate()) - new Date(y, mo - 1, d)) / 86400000);
  return tr.when({ days, hm, y, mo, d, wd: new Date(y, mo - 1, d).getDay(), sameYear: y === now.getFullYear() });
}
function logWho(src) {
  if (/^[0-7]$/.test(src)) { const u = users().find((x) => x.slot === +src); return u ? u.name : tr.user(src); }
  return tr.logSrc[src] || tr.logSrc['?'];
}
function renderLogCard() {
  const head = `<div class="card-head"><h2>${tr.log}</h2><span class="tag lockside">${tr.tagLock}</span></div>`;
  if (adminKnownNo()) return `<section class="card" data-card="log" aria-label="${tr.log}">${head}<p class="hint">${tr.logAdminOnly}</p></section>`;
  const list = LOG.entries || [];
  const rows = (LOG.expanded ? list : list.slice(0, 8)).map((e) => {
    const act = LOG_ICON[e.act] ? e.act : '?';
    const res = tr.logRes[e.res];
    return `<li class="log-row"><span class="log-ico ${act === '?' ? '' : act}">${ico(LOG_ICON[act], 18)}</span>`
      + `<span class="log-main"><strong>${tr.logAct[act]}${res ? `<span class="log-res ${LOG_RES_CLS[e.res]}">${res}</span>` : ''}</strong><span class="log-who">${esc(logWho(e.src))}</span></span>`
      + `<span class="log-time">${logWhen(e.stamp)}</span></li>`;
  }).join('');
  const busy = LOG.reading || LOG.wait;
  const state = busy ? tr.loading : LOG.readAt ? `${tr.asOf(`<span data-ago="${LOG.readAt}">${ago(LOG.readAt)}</span>`)}${LOG.newer ? tr.newEntries : ''}` : tr.notLoaded;
  const off = busy || !meta.online ? 'disabled' : '';
  const auto = isOn(N.logAuto);
  return `<section class="card" data-card="log" aria-label="${tr.log}">${head}
    ${known(N.logAuto) ? `<div class="card-head">
      <span><strong>${tr.autoCheck}</strong><br><span class="hint">${auto ? tr.autoOn : tr.autoOff}</span></span>
      <button class="switch" role="switch" aria-checked="${auto}" data-a="logAutoToggle" aria-label="${tr.autoAria}" ${meta.online ? '' : 'disabled'}><span></span></button>
    </div>` : ''}
    <div class="card-head"><span class="chip ${LOG.readAt && !busy && !LOG.newer ? 'ok' : ''}">${ico('clock', 16)} ${state}</span>
      <button class="btn sm" data-a="logShow" ${off}>${ico('refresh', 18)} ${tr.show}</button></div>
    ${LOG.error ? `<p class="hint">${esc(LOG.error)}</p>` : ''}
    ${LOG.entries === null ? `<p class="hint">${tr.logIdle}</p>`
      : list.length ? `<ul class="log-list">${rows}</ul>` : `<p class="hint">${tr.logEmpty}</p>`}
    <div class="row">${list.length > 8 ? `<button class="btn sm" data-a="logMore">${LOG.expanded ? tr.less : tr.showAll(list.length)}</button>` : ''}
      ${known(N.bLogRead) ? `<button class="btn sm ghost" data-a="logRead" ${off}>${tr.readFromLock}</button>` : ''}</div>
  </section>`;
}

/* ---------- Apple Home and Matter (Settings) ----------
   "HomeKit Setup" is the content of the QR code, always 20 characters: X-HM://, 9 base 36 digits (the setup code is
   in the lower 27 bits) and a 4 character id. That is exactly a version 1 QR code (21 x 21) with error correction M.
   "Matter Setup" has 22 characters: MT: and 19 base 38 digits; version 1 takes them with error correction L. */
function qrPath(text) {   // up to 25 characters of the QR alphabet -> SVG path of the dark modules
  const n = 21; const ABC = '0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ $%*+-./:';
  const low = text.length > 20; const size = low ? 19 : 16; const ecc = 26 - size;   // level L or M: data and check bytes
  let bits = '0010' + text.length.toString(2).padStart(9, '0');   // alphanumeric mode, length
  for (const [a, b] of text.match(/..?/g)) bits += (b ? ABC.indexOf(a) * 45 + ABC.indexOf(b) : ABC.indexOf(a)).toString(2).padStart(b ? 11 : 6, '0');
  bits = bits.padEnd(Math.min(Math.ceil((bits.length + 4) / 8), size) * 8, '0');   // end mark: 4 zeros (fewer if full), whole bytes
  const data = bits.match(/.{8}/g).map((b) => parseInt(b, 2));
  for (let pad = 0xec; data.length < size; pad ^= 0xec ^ 0x11) data.push(pad);   // filled up with 0xec, 0x11 in turns
  // Reed-Solomon bytes over GF(256), polynomial 0x11d
  const mul = (a, b) => { let x = 0; for (; b; b >>= 1) { if (b & 1) x ^= a; a = (a << 1) ^ (a & 128 ? 0x11d : 0); } return x; };
  let gen = [1];
  for (let i = 0, root = 1; i < ecc; i++, root = mul(root, 2)) gen = [...gen, 0].map((c, k) => c ^ (k ? mul(gen[k - 1], root) : 0));
  const rest = [...data, ...Array(ecc).fill(0)];
  for (let i = 0; i < size; i++) { const f = rest[i]; gen.forEach((g, k) => { rest[i + k] ^= mul(g, f); }); }
  const stream = [...data, ...rest.slice(size)].map((b) => b.toString(2).padStart(8, '0')).join('');
  const grid = Array.from({ length: n }, () => Array(n).fill(null));
  for (const [y0, x0] of [[0, 0], [0, n - 7], [n - 7, 0]]) {   // finder patterns with their light border
    for (let y = -1; y < 8; y++) for (let x = -1; x < 8; x++) {
      if (grid[y0 + y] && x0 + x >= 0 && x0 + x < n) { const d = Math.max(Math.abs(y - 3), Math.abs(x - 3)); grid[y0 + y][x0 + x] = +(d !== 2 && d < 4); }
    }
  }
  for (let i = 8; i < n - 8; i++) grid[6][i] = grid[i][6] = +(i % 2 === 0);   // timing
  [...(low ? '111011111000100' : '101010000010010')].forEach((f, i) => {   // format, twice: level L or M, mask 0
    if (i < 8) grid[8][i < 6 ? i : i + 1] = +f; else grid[i === 8 ? 7 : 14 - i][8] = +f;
    if (i < 7) grid[n - 1 - i][8] = +f; else grid[8][n - 15 + i] = +f;
  });
  grid[n - 8][8] = 1;
  let k = 0;   // data: two columns at a time from the right, up and down in turns
  for (let right = n - 1, up = true; right > 0; right -= right === 8 ? 3 : 2, up = !up) {
    for (let i = 0; i < n; i++) for (const x of [right, right - 1]) {
      const y = up ? n - 1 - i : i;
      if (grid[y][x] === null) grid[y][x] = +stream[k++] ^ +((y + x) % 2 === 0);
    }
  }
  return grid.map((row, y) => row.map((d, x) => (d ? `M${x} ${y}h1v1h-1z` : '')).join('')).join('');
}
// QR code (qr: its content, '' = none) with the code to type in below it
const setupCode = (qr, label, code) => `<div class="hk">${qr ? `<svg class="qr" viewBox="-2 -2 25 25" shape-rendering="crispEdges" role="img" aria-label="QR-Code"><path d="${qrPath(qr)}" fill="#000"/></svg>` : ''}
      ${code ? `<div><span class="label">${label}</span><strong class="code mono">${code}</strong></div>` : ''}</div>`;
// The options of both cards, each only if the YAML has its switch. The id keeps the keyboard focus in render().
const optionSwitch = (key, name, hint) => (known(N[key]) ? `<div class="card-head">
      <span><strong>${name}</strong><br><span class="hint">${hint}</span></span>
      <button class="switch" role="switch" id="sw-${key}" aria-checked="${isOn(N[key])}" data-a="optToggle" data-v="${key}" aria-label="${name}" ${meta.online ? '' : 'disabled'}><span></span></button>
    </div>` : '');
const optionSwitches = (c) => optionSwitch(`${c}Door`, tr.optDoor, tr.optDoorHint) + optionSwitch(`${c}Latch`, tr.optLatch, tr.optLatchHint)
  + optionSwitch(`${c}Bell`, tr.optBell, tr[`${c}BellHint`]);
const hkOpen = () => st(N.hkSetup).startsWith('X-HM://');
const hkOff = () => known(N.hkOn) && !isOn(N.hkOn);
const hkText = () => (hkOff() ? tr.off : hkOpen() ? tr.pairOpen : tr.hkPaired);
const mtText = () => (isOn(N.mtWindow) ? tr.pairOpen : tr.mtClosed);
function renderHomekitCard() {
  if (hkOff()) return `<section class="card" data-card="homekit" aria-label="Apple Home">
    <div class="card-head"><h2>Apple Home</h2><span class="chip">${hkText()}</span></div>
    ${optionSwitch('hkOn', tr.optOn, tr.optOnHint)}
  </section>`;
  const uri = st(N.hkSetup); const open = hkOpen();
  const code = open ? String(parseInt(uri.slice(7, 16), 36) % 2 ** 27).padStart(8, '0').replace(/(...)(..)(...)/, '$1-$2-$3') : '';
  const restart = known(N.bHkRestart) ? `<button class="btn" data-a="restartHk">${ico('refresh', 18)} ${open ? tr.hkNewCode : tr.hkRestart}</button>` : '';
  return `<section class="card" data-card="homekit" aria-label="Apple Home">
    <div class="card-head"><h2>Apple Home</h2><span class="chip ${open ? '' : 'ok'}">${hkText()}</span></div>
    ${open ? `${setupCode(/^X-HM:..[0-9A-Z]{13}$/.test(uri) ? uri : '', tr.hkCode, code)}
    ${restart}
    <p class="hint">${tr.hkHow}</p><p class="hint">${tr.hkOnce}</p>` : `<p class="hint">${tr.hkPairedHint}</p>
    ${restart}`}
    ${optionSwitch('hkOn', tr.optOn, tr.optOnHint)}${optionSwitches('hk')}
    ${!open && known(N.bHkReset) ? `<button class="btn danger" data-a="resetHk">${ico('trash', 18)} ${tr.hkReset}</button>` : ''}
  </section>`;
}
// The window can be open with the lock already in an app, and closed with it in none: the card says only what is open.
function renderMatterCard() {
  const qr = st(N.mtSetup); const code = esc(st(N.mtCode)); const open = isOn(N.mtWindow);   // both codes: '' right after the start
  return `<section class="card" data-card="matter" aria-label="Matter">
    <div class="card-head"><h2>Matter</h2><span class="chip ${open ? '' : 'ok'}">${mtText()}</span></div>
    ${open ? `${setupCode(/^MT:[0-9A-Z.-]{19}$/.test(qr) ? qr : '', tr.mtCode, code)}
    <p class="hint">${tr.mtHow}</p>` : `<p class="hint">${tr.mtClosedHint}</p>
    ${known(N.bMtOpen) ? `<button class="btn" data-a="openMt">${ico('plus', 18)} ${tr.mtAllow}</button>` : ''}`}
    ${optionSwitches('mt')}${optionSwitch('mtBattery', tr.optBattery, tr.optBatteryHint)}
    ${known(N.bMtReset) ? `<button class="btn danger" data-a="resetMt">${ico('trash', 18)} ${tr.mtReset}</button>` : ''}
  </section>`;
}

/* ---------- Firmware (Settings) ----------
   Upload: the chosen .bin goes to POST /update (ota platform web_server) as multipart field "update"; the
   device answers "Update Successful!" / "Update Failed!" and restarts 100 ms after a success.
   URL: "Firmware URL" (without .bin) + "Firmware Update" (ota platform http_request): the device loads
   <url>.bin, checks it against <url>.md5 and restarts. Its main loop is blocked meanwhile, so no pings come;
   its log lines still do ("Progress: x%", errors).
   Done = a ping's uptime is shorter than the time since the start; a ping without restart more than 8 s
   into the waiting phase = the update failed (the loop runs again). */
const FW = { file: null, phase: null, pct: 0, at: 0, phaseAt: 0, result: null, urlDraft: null, confirm: null, timer: 0 };
let fwFileEl = null;   // hidden <input type=file> outside #main: a re-render must not drop the chosen file
const mb = (n) => (n < 1048576 ? `${Math.ceil(n / 1024)} KB` : `${new Intl.NumberFormat(LANG, { maximumFractionDigits: 2 }).format(n / 1048576)} MB`);
const fwText = (r) => (typeof tr[r.key] === 'function' ? tr[r.key](r.arg) : tr[r.key]);
const FW_URL_RE = /^https?:\/\/\S+$/i;
const fwUrlClean = (v) => String(v || '').trim().replace(/\.(bin|md5)$/i, '');   // the device adds .bin / .md5
function fwUrlHint(v) {
  const u = fwUrlClean(v);
  if (!u) return { cls: '', text: tr.fwUrlEmpty };
  if (!FW_URL_RE.test(u)) return { cls: 'bad', text: tr.fwUrlBad };
  if (u.length > 255) return { cls: 'bad', text: tr.fwUrlLong };
  const tail = u.slice(u.lastIndexOf('/') + 1) || u;
  return { cls: 'good', text: tr.fwUrlFiles(`${tail}.bin`, `${tail}.md5`) };
}
const fwUrlOk = (v) => fwUrlHint(v).cls === 'good';
// The first bytes tell the app image (0xE9) from the "Factory format": bootloader + partition table, whose
// entries at 0x8000 and 0x8020 start with AA 50 (on the ESP32 the file starts with 0xFF before the bootloader).
async function fwPick(file) {
  let problem = '';
  try {
    if (!file.size) problem = 'fwEmpty';
    else {
      const b = new Uint8Array(await file.slice(0, 0x8022).arrayBuffer());
      const pt = (o) => b[o] === 0xAA && b[o + 1] === 0x50;
      problem = pt(0x8000) && pt(0x8020) ? 'fwFactory' : b[0] !== 0xE9 ? 'fwNotImage' : '';
    }
  } catch (e) { problem = ''; }   // not readable here: the device checks the image itself
  FW.file = { f: file, name: file.name, size: file.size, problem };
  FW.result = null;
  schedule();
}
function fwPhase(phase) {
  FW.phase = phase; FW.phaseAt = Date.now();
  clearTimeout(FW.timer);
  FW.timer = setTimeout(() => { if (FW.phase) fwEnd(false, 'fwNoAnswer'); }, 5 * 60000);
  schedule();
}
function fwEnd(ok, key, arg) {
  clearTimeout(FW.timer);
  FW.phase = null; FW.pct = 0;
  FW.result = { ok, key, arg };
  toast(fwText(FW.result));
  ask([]);   // goes on with the questions the loading stopped
  schedule();
}
// The ESP is busy receiving the firmware: hardly any events, or none, until it restarts.
const fwLoading = () => FW.phase === 'upload' || (FW.phase === 'url' && FW.pct < 100);
function fwUpload() {
  const file = FW.file && FW.file.f;
  if (!file || FW.phase) return;
  Object.assign(FW, { pct: 0, at: Date.now(), result: null });
  fwPhase('upload');
  const x = new XMLHttpRequest();
  x.open('POST', '/update');
  x.upload.onprogress = (e) => { if (e.lengthComputable && e.total) { FW.pct = Math.min(100, Math.round((e.loaded * 100) / e.total)); schedule(); } };
  x.onload = () => {
    const t = x.responseText || '';
    if (x.status === 200 && /Successful/i.test(t)) { FW.file = null; FW.pct = 100; fwPhase('reboot'); return; }
    fwEnd(false, /in progress/i.test(t) ? 'fwBusy' : x.status === 200 ? 'fwRejected' : 'fwFailed', `HTTP ${x.status}`);
  };
  // All bytes sent but no answer (the restart can cut it off): the next ping decides.
  x.onerror = () => { if (FW.phase !== 'upload') return; if (FW.pct >= 100) fwPhase('reboot'); else fwEnd(false, 'fwBroken'); };
  x.onabort = x.onerror;
  const fd = new FormData();
  fd.append('update', file, file.name);
  x.send(fd);
}
function fwFlashUrl(url) {
  if (FW.phase) return;
  Object.assign(FW, { pct: 0, at: Date.now(), result: null });
  fwPhase('url');
  (async () => {
    if (url !== st(N.fwUrl)) { await post(N.fwUrl, 'set', { value: url }); await sleep(300); }
    await press(N.bFwUpdate);
  })().catch((e) => { if (FW.phase === 'url') fwEnd(false, 'fwFailed', e.message); });
}
function fwPing(up) {
  if (FW.phase !== 'url' && FW.phase !== 'reboot') return;
  if (up <= (Date.now() - FW.at) / 1000 + 1) fwEnd(true, 'fwDone');
  else if (Date.now() - FW.phaseAt > 8000) fwEnd(false, 'fwNoRestart');
}
// Log lines of http_request while the device loads the firmware: progress, errors.
function fwLog(line) {
  const m = /\[([EWID])\]\[(http_request[^\]:]*)[^\]]*\]:?\s*(.*)$/.exec(line);
  if (!m) return;
  const p = /^Progress: ([\d.]+)%/.exec(m[3]);
  if (p) { FW.pct = Math.min(100, Math.round(+p[1])); schedule(); }
  else if (m[1] === 'E' || (m[1] === 'W' && m[2] === 'http_request.ota')) fwEnd(false, 'fwFailed', m[3].trim());
}
function renderFirmwareCard() {
  const busy = !!FW.phase;
  const f = FW.file;
  const url = FW.urlDraft != null ? FW.urlDraft : st(N.fwUrl);
  const h = fwUrlHint(url);
  const status = FW.phase === 'upload' ? tr.fwUploading(FW.pct)
    : FW.phase === 'reboot' || (FW.phase === 'url' && FW.pct >= 100) ? tr.fwRebooting
      : FW.phase === 'url' ? tr.fwDownloading(FW.pct) : '';
  const bar = fwLoading();
  return `<section class="card" data-card="firmware" aria-label="${tr.firmware}">
    <div class="card-head"><h2>${tr.firmware}</h2><span class="tag">ESP</span></div>
    ${F.fwUpload() ? `<div class="field"><span class="label">${tr.fwFile}</span>
      <div class="row"><button class="btn sm" data-a="fwPick" ${busy ? 'disabled' : ''}>${ico('upload', 18)} ${tr.fwChoose}</button>
        <span class="counter grow" style="overflow-wrap:anywhere">${f ? `${esc(f.name)} · ${mb(f.size)}` : tr.fwNoFile}</span></div>
      ${f && f.problem ? `<span class="counter bad">${tr[f.problem]}</span>` : ''}</div>
    <button class="btn primary" data-a="fwInstall" ${!f || f.problem || busy ? 'disabled' : ''}>${tr.fwInstall}</button>
    <p class="hint">${tr.fwFileHint}</p>` : ''}
    ${F.fwUrl() ? `<div class="field"><label for="fw-url">${tr.fwUrl}</label><input id="fw-url" class="input mono" type="url" value="${esc(url)}" placeholder="https://…" maxlength="259" autocomplete="off" spellcheck="false" ${busy ? 'disabled' : ''}>
      <span class="counter ${h.cls}" id="fw-url-state">${esc(h.text)}</span></div>
    <button class="btn" data-a="fwUrlFlash" ${!fwUrlOk(url) || busy ? 'disabled' : ''}>${tr.fwFromUrl}</button>` : ''}
    ${busy ? `${bar ? `<div class="fp-progress"><i style="width:${Math.max(3, FW.pct)}%"></i></div>` : ''}<p class="hint" role="status">${status}</p>` : ''}
    ${!busy && FW.result ? `<div class="note ${FW.result.ok ? 'ok' : 'danger'}">${ico(FW.result.ok ? 'shield' : 'warn', 20)}<p>${esc(fwText(FW.result))}</p></div>` : ''}
  </section>`;
}

/* ---------- User sheet ---------- */
function nameState(name) {
  const b = bytes(name.trim());
  if (!name.trim()) return { ok: false, msg: tr.nameEmpty, b };
  if (b > 20) return { ok: false, msg: tr.nameLong, b };
  return { ok: true, msg: '', b };
}
function openUser(slot) {
  const u = users().find((x) => x.slot === slot);
  if (!u) return;
  if (FP.sheet) closeFinger();   // one sheet at a time
  const p = PROGRAMS[slot];
  // The editor writes a whole week, so it starts only from the lock's current week: a read that
  // arrives while the sheet is open, or the week this page just saved (its read-back is pending).
  const justSaved = savingNow() && savePending.slot === slot && p && p.week;
  S.sheet = { slot, orig: u, name: u.name, rights: u.rights, confirmRemove: false,
    days: p && p.week ? copyWeek(p.week) : emptyWeek(), daysDirty: false, known: !!justSaved, sel: [0, 1, 2, 3, 4],
    tmpl: [[8 * 60, 17 * 60]], tmplTouched: false, err: '', confirmEmpty: false };
  S.sheet.tmpl = defaultTmpl(S.sheet.days);
  if (u.rights === 'TIMED' && !justSaved && F.access()) enqueueRead(slot);
  renderSheet();
}
function accessEditor(sh) {
  const p = PROGRAMS[sh.slot];
  const busy = reading(sh.slot); const noAdmin = adminKnownNo();
  // Same structure in every state: a read changes only the status words, the values and whether the
  // editor is enabled - nothing jumps. Editing starts only from the lock's week ("Save" replaces
  // all days).
  const status = noAdmin ? tr.stNoAdmin
    : busy ? tr.stReading
    : !sh.known ? tr.stNotRead
    : p && p.unconfirmed ? tr.stSent
    : tr.stRead;
  return `<div class="access" id="access">
      <div class="card-head"><span class="label">${tr.accessTimes}</span>
        <button class="btn sm" data-a="readProgram" ${busy || noAdmin ? 'disabled' : ''}>${ico('refresh', 16)} ${tr.read}</button></div>
      <p class="hint access-state">${status}</p>
      ${p && p.truncated ? `<p class="err">${tr.tooManyBlocked}</p>` : ''}
      ${weekGrid(sh.days)}
      ${weekEditor(sh)}
    </div>`;
}
/* Week editor (Mo-Su, up to 3 periods per day) of a sheet. Its state `ed` is the sheet's own object:
   { days, daysDirty, sel, tmpl, tmplTouched, known, err, confirmEmpty } - known: the stored week has
   arrived (the editor stays disabled before). Its clicks and time inputs go to activeEditor().
   opts.hint: the text under "Apply" (default tr.applyHint). */
function weekEditor(ed, opts = {}) {
  const tooMany = ed.days.some((ps) => ps.length > 3);
  const D = tr.days;
  return `<fieldset class="access-edit" ${ed.known ? '' : 'disabled'}>
      ${tooMany ? `<p class="err">${tr.fourPeriods}</p>` : ''}
      ${!tooMany && dayErrors(ed) ? `<p class="err">${esc(tr.setDayAgain(dayErrors(ed)))}</p>` : ''}
      <span class="label">${tr.editDays}</span>
      <div class="days">${D.map((d, i) => `<button data-a="day" data-i="${i}" aria-pressed="${ed.sel.includes(i)}">${d}</button>`).join('')}</div>
      <div class="quick"><button data-a="quick" data-v="wd">${D[0]}–${D[4]}</button><button data-a="quick" data-v="we">${D[5]}+${D[6]}</button><button data-a="quick" data-v="all">${tr.daily}</button></div>
      <span class="label">${tr.periods}</span>
      ${ed.tmpl.map((q, k) => `<div class="period">
        <input class="input mono" type="time" step="300" value="${fmt(q[0])}" data-k="${k}" data-f="0" aria-label="${tr.periodFrom(k + 1)}">
        <span class="hint">${tr.to}</span>
        <input class="input mono" type="time" step="300" value="${fmt(q[1] % 1440)}" data-k="${k}" data-f="1" aria-label="${tr.periodUntil(k + 1)}">
        <button class="icon-btn" data-a="delPeriod" data-k="${k}" aria-label="${tr.periodDelete(k + 1)}">${ico('trash', 18)}</button></div>`).join('')}
      ${ed.tmpl.length < 3 ? `<button class="btn ghost sm" data-a="addPeriod">${ico('plus', 16)} ${tr.period}</button>` : ''}
      ${ed.err ? `<p class="err">${esc(ed.err)}</p>` : ''}
      <button class="btn" data-a="apply" ${ed.sel.length ? '' : 'disabled'}>${ed.sel.length ? tr.applyTo(dayLabel(ed.sel)) : tr.chooseDays}</button>
      <p class="hint">${opts.hint || tr.applyHint}</p>
      </fieldset>`;
}
// The open sheet whose week editor gets the clicks and time inputs: { ed, render } or null.
function activeEditor() {
  if (S.sheet) return { ed: S.sheet, render: renderSheet };
  if (FP.sheet && FP.sheet.acc && FP.sheet.acc.rights === 'TIMED') return { ed: FP.sheet.acc.ed, render: renderFingerSheet };
  return null;
}
// A click inside the week editor (data-a day, quick, addPeriod, delPeriod, apply): changes only `ed`.
function editorAction(ed, a, el) {
  switch (a) {
    case 'day': { const i = +el.dataset.i; ed.sel = ed.sel.includes(i) ? ed.sel.filter((x) => x !== i) : [...ed.sel, i].sort(); return; }
    case 'quick': { const v = el.dataset.v; ed.sel = v === 'wd' ? [0, 1, 2, 3, 4] : v === 'we' ? [5, 6] : [0, 1, 2, 3, 4, 5, 6]; return; }
    case 'addPeriod': {
      const last = ed.tmpl[ed.tmpl.length - 1];
      const f = last ? Math.min((last[1] % 1440) + 60, 22 * 60) : 8 * 60;
      ed.tmpl.push([f, Math.min(f + 120, 23 * 60 + 55)]); ed.tmplTouched = true; return;
    }
    case 'delPeriod': ed.tmpl.splice(+el.dataset.k, 1); ed.tmplTouched = true; ed.err = ''; return;
    case 'apply': {
      const r = validPeriods(ed.tmpl);
      if (r.err) { ed.err = r.err; return; }
      ed.err = ''; ed.confirmEmpty = false; ed.daysDirty = true;
      ed.sel.forEach((i) => { ed.days[i] = r.ps.map((p) => p.slice()); });
      return;
    }
    default:
  }
}
// First day whose periods the component would reject (e.g. stored by another tool), as a message.
function dayErrors(ed) {
  for (let i = 0; i < 7; i++) {
    if (!ed.days[i].length) continue;
    const r = validPeriods(ed.days[i]);
    if (r.err) return `${tr.days[i]}: ${r.err}`;
  }
  return '';
}
// Saving the week is blocked: not read yet, a day the component rejects, or (user sheet) a truncated read.
const programBlocked = (ed) => !ed.known || ed.days.some((ps) => ps.length > 3) || !!dayErrors(ed) ||
  (ed.slot !== undefined && !!(PROGRAMS[ed.slot] && PROGRAMS[ed.slot].truncated));
function sheetHtml(sh) {
  const own = sh.slot === ownSlot();
  const ns = nameState(sh.name);
  const saving = !!SAVES[`user${sh.slot}`];
  return `<div class="sheet-head"><div><h3 id="sh-t">${esc(sh.orig.name || tr.noName)}</h3><span class="hint">${tr.slot(sh.slot)}${own ? ` · ${tr.thisDevice}` : ''}</span></div>
        <button class="icon-btn" data-a="close" aria-label="${tr.close}">${ico('x', 18)}</button></div>
      <fieldset class="sheet-form" ${saving ? 'disabled' : ''}>
      <div class="field"><label for="sh-name">${tr.name}</label><input id="sh-name" class="input" value="${esc(sh.name)}" autocomplete="off">
        <span class="counter ${ns.ok ? '' : 'bad'}" id="sh-count">${ns.ok ? tr.bytes(ns.b) : esc(ns.msg)}</span></div>
      <div class="field"><span class="label">${tr.rightsLabel}</span>
        <div class="seg" role="group" aria-label="${tr.rightsLabel}">${Object.keys(RIGHTS).map((k) => `<button data-a="rights" data-v="${k}" aria-pressed="${sh.rights === k}" ${own ? 'disabled' : ''}>${tr.rights[k].label}</button>`).join('')}</div>
        <p class="hint">${tr.rights[sh.rights].desc}</p></div>
      ${own ? `<div class="note info">${ico('shield', 20)}<p>${tr.ownNote}</p></div>` : ''}
      ${sh.rights === 'TIMED' && F.access() ? accessEditor(sh) : ''}
      ${sh.confirmEmpty ? `<div class="note danger">${ico('warn', 20)}<p>${tr.noAccessConfirm(esc(sh.orig.name || tr.thisUser))}</p></div>` : ''}
      </fieldset>
      ${saveButton(`user${sh.slot}`, 'btn primary', `data-a="saveUser" id="sh-save" ${ns.ok && !(sh.rights === 'TIMED' && sh.daysDirty && programBlocked(sh)) ? '' : 'disabled'}`, sh.confirmEmpty ? tr.saveAnyway : tr.save)}
      ${own || saving ? '' : sh.confirmRemove
        ? `<div class="note danger">${ico('warn', 20)}<p>${tr.removeWarn}</p></div>
           <div class="row"><button class="btn grow" data-a="cancelRemove">${tr.cancel}</button><button class="btn danger solid grow" data-a="remove">${tr.removeForever}</button></div>`
        : `<button class="btn danger" data-a="remove">${ico('trash', 18)} ${tr.removeUser}</button>`}`;
}
// Updates of an open sheet (read results, edits) replace only its content: the overlay and the sheet
// stay, so the slide-in animation does not replay and the scroll position is kept (no flicker).
function renderSheet() {
  const box = document.getElementById('sheet');
  const sh = S.sheet;
  if (!sh) { box.innerHTML = ''; delete box.dataset.slot; return; }
  const el = box.querySelector('.sheet');
  if (el && box.dataset.slot === String(sh.slot)) {
    const top = el.scrollTop;
    el.innerHTML = sheetHtml(sh);
    el.scrollTop = top;
    return;
  }
  box.dataset.slot = String(sh.slot);
  box.innerHTML = `<div class="overlay" data-a="closeBg">
    <div class="sheet" role="dialog" aria-modal="true" aria-labelledby="sh-t">${sheetHtml(sh)}</div></div>`;
}

/* ---------- Pairing ---------- */
// Only the card goes to the ESP: the component pairs with the card's MAC and on_pair_success stores
// MAC, user id and user key once the lock confirms.
function startPairing(card) {
  if (S.wizard && S.wizard.step === 'pair') {
    Object.assign(S.wizard, { pairingSince: Date.now(), lateShown: false, started: false, found: false, refused: false,
      cardMac: (parseCard(card) || {}).mac || '' });
    wizardChanged();
  }
  run(tr.pairStartedToast, async () => {
    await post(N.card, 'set', { value: card });
    await sleep(300); await press(N.bPair);
  });
}
// Confirm dialogs: reset the connection; the card belongs to another lock than the stored MAC.
function renderDialog() {
  const box = document.getElementById('dialog');
  if (FW.confirm) {   // install firmware (file or URL)
    const c = FW.confirm;
    box.innerHTML = `<div class="overlay" data-a="fwCancelBg">
    <div class="sheet" role="alertdialog" aria-modal="true" aria-labelledby="fd-t">
      <div class="sheet-head"><h3 id="fd-t">${tr.fwConfirmTitle}</h3>
        <button class="icon-btn" data-a="fwCancel" aria-label="${tr.cancel}">${ico('x', 18)}</button></div>
      <p>${c.kind === 'file' ? tr.fwConfirmFile(esc(c.name)) : tr.fwConfirmUrl(esc(c.name))}</p>
      <div class="note warn">${ico('warn', 20)}<p>${tr.fwConfirmWarn}</p></div>
      <div class="row"><button class="btn grow" data-a="fwCancel" id="fd-cancel">${tr.cancel}</button><button class="btn primary grow" data-a="fwConfirm">${tr.fwInstall}</button></div>
    </div></div>`;
    document.getElementById('fd-cancel').focus();
    return;
  }
  if (S.resetConfirm) {   // true: the connection to the lock, 'hk': Apple Home, 'mt': Matter
    const [title, text, warn] = S.resetConfirm === 'hk' ? [tr.hkResetTitle, tr.hkResetText, tr.hkResetWarn]
      : S.resetConfirm === 'mt' ? [tr.mtResetTitle, tr.mtResetText, tr.mtResetWarn] : [tr.resetTitle, tr.resetText, tr.resetWarn];
    box.innerHTML = `<div class="overlay" data-a="resetCancelBg">
    <div class="sheet" role="alertdialog" aria-modal="true" aria-labelledby="rd-t">
      <div class="sheet-head"><h3 id="rd-t">${title}</h3>
        <button class="icon-btn" data-a="resetCancel" aria-label="${tr.cancel}">${ico('x', 18)}</button></div>
      <p>${text}</p>
      <div class="note warn">${ico('warn', 20)}<p>${warn}</p></div>
      <div class="row"><button class="btn grow" data-a="resetCancel" id="rd-cancel">${tr.cancel}</button><button class="btn danger solid grow" data-a="resetConfirm">${tr.reset}</button></div>
    </div></div>`;
    document.getElementById('rd-cancel').focus();
    return;
  }
  const d = S.pairConfirm;
  if (!d) { box.innerHTML = ''; return; }
  box.innerHTML = `<div class="overlay" data-a="pairCancelBg">
    <div class="sheet" role="alertdialog" aria-modal="true" aria-labelledby="pd-t">
      <div class="sheet-head"><h3 id="pd-t">${tr.pairOtherTitle}</h3>
        <button class="icon-btn" data-a="pairCancel" aria-label="${tr.cancel}">${ico('x', 18)}</button></div>
      <p>${tr.pairOtherText(esc(d.cardMac), esc(d.stored))}</p>
      <div class="note warn">${ico('warn', 20)}<p>${tr.pairOtherWarn}</p></div>
      <div class="row"><button class="btn grow" data-a="pairCancel" id="pd-cancel">${tr.cancel}</button><button class="btn primary grow" data-a="pairConfirm">${tr.pair}</button></div>
    </div></div>`;
  document.getElementById('pd-cancel').focus();   // keyboard: Enter/Space cancels, Escape closes
}

/* ---------- Setup wizard ----------
   Opens by itself when the page starts without user key or user id (after the state listing): pair with
   the key card, then the mounting values, then the door sensor - the last two only when the YAML has
   them. "Later" hides it until the next reload. */
const WIZ_ORDER = ['pair', 'mount', 'door'];
const wizSteps = () => WIZ_ORDER.filter((s) => (s === 'pair' ? true : s === 'mount' ? F.mount() : known(N.shellyMac)));
const wizNext = (cur) => { const l = wizSteps(); return l[l.indexOf(cur) + 1] || null; };
const WIZ_PAIR_MS = 90000;
const needsPairing = () => F.pairing() && known(N.userKey) && known(N.userId) && (!st(N.userKey).trim() || num(N.userId) === null);
function maybeStartWizard() {
  if (S.wizard || S.wizardDismissed || !meta.online || meta.listing) return;
  if (needsPairing()) { S.wizard = { step: 'pair', pairingSince: 0, auto: true }; wizardChanged(); }
}
function onWizardState() {
  const w = S.wizard;
  if (!w) { maybeStartWizard(); return; }
  if (w.step === 'pair' && w.pairingSince && !needsPairing()) {   // on_pair_success stored key and id
    const next = wizNext('pair');
    if (next) { w.step = next; w.pairingSince = 0; } else { S.wizard = null; S.wizardDismissed = true; }
    toast(tr.paired);
  }
  wizardChanged();
}
// Re-render the wizard, but not while one of its inputs is being edited (on blur instead).
function wizardChanged() {
  if (hold(wizardChanged)) return;   // not while a press is down (pointer gate)
  const a = document.activeElement;
  const w = S.wizard;
  if (w && a && a.tagName === 'INPUT' && a.closest('#wizard')) { w.needsRender = true; return; }
  // Opened by itself, then the ESP says it is paired (from elsewhere): closed, unless a card was typed or "Pair" pressed.
  if (w && w.auto && w.step === 'pair' && !w.pairingSince && !w.typed && !S.pairConfirm && !needsPairing()) S.wizard = null;
  renderWizard();
}
function wizardBody(w) {
  if (w.step === 'pair') {
    const card = st(N.card);
    const elapsed = w.pairingSince ? Date.now() - w.pairingSince : 0;
    const waiting = w.pairingSince && elapsed < WIZ_PAIR_MS && !w.refused;
    const late = w.pairingSince && elapsed >= WIZ_PAIR_MS;
    const ble = st(N.bleState);
    const found = w.found || ['DISCOVERED', 'READY_TO_CONNECT', 'CONNECTING', 'CONNECTED', 'ESTABLISHED'].includes(ble);
    const connected = BLE_CONNECTED.includes(ble);
    const notFound = waiting && !found && elapsed > 20000;
    const stepCls = (done, active) => (done ? 'done' : active ? 'active' : '');
    const progress = !w.pairingSince ? '' : `<ol class="pair-steps" aria-live="polite">
        <li class="${stepCls(true, false)}">${tr.pStarted(w.cardMac ? esc(w.cardMac) : '')}</li>
        <li class="${stepCls(found, !found)}">${found ? tr.pFound : tr.pSearching}</li>
        <li class="${stepCls(connected, found && !connected)}">${connected ? tr.pConnected : tr.pConnect}</li>
        <li class="${stepCls(false, connected && waiting)}">${tr.pConfirm}</li>
      </ol>
      ${waiting ? `<div class="pair-bar"><span class="save-bar" style="animation-duration:${WIZ_PAIR_MS}ms;animation-delay:-${elapsed}ms"></span></div>
        <p class="hint">${tr.pElapsed(Math.round(elapsed / 1000), WIZ_PAIR_MS / 1000)}</p>` : ''}
      ${notFound ? `<div class="note warn">${ico('warn', 20)}<p>${tr.pNotFound}</p></div>` : ''}
      ${w.refused ? `<div class="note warn">${ico('warn', 20)}<p>${tr.pRefused}</p></div>` : ''}`;
    return `<p class="hint">${tr.notPaired}</p>
      <ol class="steps"><li>${tr.wiz1}</li><li>${tr.wiz2}</li><li>${tr.wiz3}</li></ol>
      <div class="field"><label for="w-card">${tr.cardKey}</label><input id="w-card" class="input mono" data-ent="card" value="${esc(card)}" placeholder="M001A22…K…" autocomplete="off" spellcheck="false">
        <span class="counter ${cardClass(card)}" id="w-card-state">${esc(cardHint(card, st(N.mac)))}</span></div>
      ${progress}
      ${late ? `<div class="note warn">${ico('warn', 20)}<p>${tr.pNoConfirm}</p></div>` : ''}
      <button class="btn primary" data-a="pair" data-src="w-card" ${waiting && !notFound ? 'disabled' : ''}>${waiting && !notFound ? tr.pairing : w.pairingSince ? tr.tryAgain : tr.pair}</button>`;
  }
  if (w.step === 'mount') {
    const next = wizNext('mount');
    const go = next ? `data-a="wizardNext" data-v="${next}"` : 'data-a="wizardDone"';
    return `<p class="hint">${tr.mountIntro}</p>
      ${mountFields(mount())}
      <div class="note warn">${ico('warn', 20)}<p>${tr.mountWarn}</p></div>
      ${saveButton('mount', 'btn', 'data-a="saveMount"', tr.saveToLock)}
      <div class="row"><button class="btn grow" ${go}>${tr.skip}</button><button class="btn primary grow" ${go}>${next ? tr.next : tr.done}</button></div>`;
  }
  const smac = S.smacDraft != null ? S.smacDraft : st(N.shellyMac);
  return `<p class="hint">${tr.doorIntro}</p>
      <div class="field"><label for="w-smac">${tr.doorMacWiz}</label><input id="w-smac" class="input mono" data-ent="shellyMac" value="${esc(smac)}" placeholder="AA:BB:CC:DD:EE:FF" autocomplete="off" spellcheck="false">
        <span class="counter ${macClass(smac)}" id="w-smac-state">${esc(macHint(smac))}</span></div>
      ${doorKv()}
      <button class="btn primary" data-a="wizardDone">${tr.done}</button>`;
}
function renderWizard() {
  const box = document.getElementById('wizard');
  const w = S.wizard;
  if (!w) { box.innerHTML = ''; return; }
  const steps = wizSteps();
  const html = `<div class="sheet-head"><div><h3 id="wz-t">${tr.setup}</h3><span class="hint">${tr.stepOf(steps.indexOf(w.step) + 1, steps.length, tr.wizSteps[w.step])}</span></div>
      <button class="btn sm" data-a="wizardClose">${tr.laterBtn}</button></div>
    ${wizardBody(w)}`;
  const el = box.querySelector('.sheet');
  if (el) { const top = el.scrollTop; el.innerHTML = html; el.scrollTop = top; return; }   // in place: no replayed animation
  box.innerHTML = `<div class="overlay"><div class="sheet" role="dialog" aria-modal="true" aria-labelledby="wz-t">${html}</div></div>`;
}
// Pairing timeout of the wizard: show the hint when no confirmation came.
setInterval(() => { if (S.wizard && S.wizard.step === 'pair' && S.wizard.pairingSince) wizardChanged(); }, 1000);
// Pairing progress from the ESP log stream (all levels arrive): pairing start, lock seen by the scanner, refusal.
function wizardLog(line) {
  const w = S.wizard;
  if (!w || w.step !== 'pair' || !w.pairingSince) return;
  let x;
  if (/\[eqiva_key_ble[^\]]*\]:?\s*Pairing with lock/.test(line)) w.started = true;
  else if ((x = /Found Eqiva device \(MAC: ([0-9A-Fa-f:]{17})\)/.exec(line)) && normMac(x[1]) === w.cardMac) w.found = true;
  else if (/Lock answered NOT OK without session/.test(line)) w.refused = true;
  else return;
  wizardChanged();
}

/* ---------- Render ---------- */
let appEl;
function render() {
  appEl.dataset.state = lockStatus();
  appEl.dataset.mode = S.mode;
  const tab = currentTab();
  document.getElementById('top').innerHTML = renderTop();
  const nav = document.getElementById('nav');
  nav.innerHTML = renderNav(); nav.setAttribute('aria-label', tr.navLabel);
  const focused = document.activeElement && document.activeElement.closest('#main button[id]');   // drawn anew: gets the keyboard focus back
  document.getElementById('main').innerHTML =
    tab === 'benutzer' ? renderBenutzer() : tab === 'zeitplan' ? renderZeitplan() : tab === 'einstellungen' ? renderEinstellungen() : renderSchloss();
  const again = focused && document.getElementById(focused.id);
  if (again) again.focus({ preventScroll: true });
  mountScene();
  if (S.wizard) wizardChanged();   // save progress, door state, mounting values
}
// Batched re-render; while an input in the page has focus the render waits for blur.
let queued = false; let waiting = false;
// An open select is replaced by a render too (its list closes): it waits for blur like an input.
const editing = () => { const a = document.activeElement; return !!(a && (a.tagName === 'INPUT' || a.tagName === 'SELECT') && a.closest('#main')); };
function schedule() {
  if (queued) return;
  queued = true;
  requestAnimationFrame(() => { queued = false; if (hold(schedule)) return; if (editing()) { waiting = true; syncConnect(); return; } render(); });
}
/* Pointer gate: a render between pointerdown and click replaces the pressed button, the click then lands on
   a detached element and is lost. While a press inside the app is down, renders caused by the device (state,
   ping, read answers, the focusout flush) wait; the click of that press releases them (window capture phase,
   before any handler), as do pointercancel (a touch scroll), window blur and a safety timeout, so a lost
   pointerup can never freeze rendering. Each waiting render then runs once. */
let pressing = false; let pressTimer = 0; const held = new Set();
// true: fn waits for the end of the press and runs once afterwards
const hold = (fn) => { if (!pressing) return false; held.add(fn); return true; };
function pressStart(ev) {
  if (ev.button !== 0) return;   // a right / middle press fires no click
  pressing = true; clearTimeout(pressTimer); pressTimer = setTimeout(pressEnd, 3000);
}
// pointerup without a click (released elsewhere): give the click a moment, then release
function pressUp() { if (pressing) { clearTimeout(pressTimer); pressTimer = setTimeout(pressEnd, 500); } }
function pressEnd() {
  if (!pressing) return;
  pressing = false; clearTimeout(pressTimer);
  setTimeout(() => {   // after the click's own handlers
    if (pressing) return;   // a new press already: it releases them
    const fns = [...held]; held.clear();
    // each on its own: one render that throws must not drop the others
    fns.forEach((fn) => { try { fn(); } catch (e) { console.error(e); } });
  }, 0);
}
function tick() {
  const t = new Date(); const c = document.getElementById('clock');
  if (c) c.textContent = `${pad(t.getHours())}:${pad(t.getMinutes())}`;
  document.querySelectorAll('[data-ago]').forEach((el) => { el.textContent = ago(+el.dataset.ago); });
}

/* ---------- Events from the ESP ---------- */
let lastLogToast = 0;
// [W]/[E] lines of eqiva_key_ble come from the ESP, not from the lock: known ones get a short text,
// Bluetooth transport warnings one summary per minute, background log reads none.
const TRANSPORT = Symbol('transport');
const LOG_TOASTS = [
  [/refused: this ESP is not an admin/, () => tr.tNotAdmin],
  [/Lock answered NOT OK/, () => tr.tRefused],
  [/Pending (open|unlock) dropped: lock not reachable/, (x) => tr.tDropped(x[1] === 'open')],
  [/writes not sent within/, () => tr.tNotSent],
  [/Log read dropped/, () => null],
  [/Write timeout|No fragment ack|Incomplete frame|Unexpected fragment|Write failed|Nonce timeout|No nonce answer/, () => TRANSPORT],
];
let lastTransportToast = 0;
function onLog(raw) {
  const line = String(raw).replace(/\x1b\[[0-9;]*m/g, '');
  wizardLog(line);
  if (FW.phase === 'url') fwLog(line);
  const m = /\[(E|W)\]\[eqiva_key_ble[^\]]*\]:?\s*(.*)$/.exec(line);
  if (!m) return;
  const text = m[2].trim();
  let msg = tr.espReports(text);
  for (const [re, f] of LOG_TOASTS) { const x = re.exec(text); if (x) { msg = f(x); break; } }
  const now = Date.now();
  if (msg === null || now - lastLogToast < 4000) return;
  if (msg === TRANSPORT) {
    if (now - lastTransportToast < 60000) return;
    lastTransportToast = now;
    msg = tr.transport;
  }
  lastLogToast = now;
  toast(msg);
}
/* The ESP sends "retry: 30000" with every connect, so the browser would wait 30 s after a drop
   (tab in the background, phone locked). The page reconnects itself instead: right away when it
   becomes visible again, otherwise after 1, 2, 4 … max 10 s. While hidden the stream is closed,
   which also frees one of the ESP's few web server sockets. */
let es = null; let retryTimer = 0; let retryDelay = 1000;
let heardAt = 0;      // last event of the stream, or the start of the connection attempt
let restartAt = 0;    // a button restarts the ESP: when it was pressed, 0 = no restart expected
const restarting = () => restartAt && Date.now() - restartAt < 30000;
function closeEvents() {
  clearTimeout(retryTimer); clearTimeout(listTimer); clearTimeout(askTimer); clearTimeout(tabTimer); asks.list = [];
  LOG.wait = null;   // a log read that waits for the listing: not by itself after the next connect, maybe hours later
  if (es) { es.close(); es = null; }
}
function streamLost() {
  meta.online = false; meta.connectingSince = 0;
  closeEvents();
  if (document.visibilityState !== 'hidden') {
    retryTimer = setTimeout(connectEvents, restarting() ? 2000 : retryDelay);
    if (!restarting()) retryDelay = Math.min(retryDelay * 2, 10000);
  }
  schedule();
}
/* The ESP first lists all states to a new client and drops live updates for it until that is done, without saying
   when: the listing counts as over 1 s after its last event; what waits for it goes on 15 s after the connect at the
   latest. A value that changed after its turn stays old here until its next change, so the ones that would mislead
   are asked once (first those a pairing or a save waits for). */
const ASK_LISTED = ['bleState', 'lockState', 'userId', 'userKey', 'mac', 'mountOptions', 'users', 'statusUptime', 'lowBattery',
  'door', 'doorBattery', 'dir', 'pos', 'turns', 'mtWindow', 'mtSetup', 'mtCode', 'hkSetup'].map((k) => N[k]);
let listTimer = 0; let askTimer = 0; let tabTimer = 0; let listMax = 0;
function listingFor(ms) {
  const left = listMax - Date.now();
  if (left > 0) { meta.listing = true; clearTimeout(listTimer); listTimer = setTimeout(listingDone, Math.min(ms, left)); }
  clearTimeout(askTimer); askTimer = setTimeout(() => ask(ASK_LISTED.filter(known)), ms);
  clearTimeout(tabTimer); tabTimer = setTimeout(tabsKnown, ms + 5000);
}
// Hiding a tab must not be a guess: a live update (the ESP sends none before the end of the listing) or a long silence.
function tabsKnown() { if (!meta.listed) { meta.listed = true; schedule(); } }
function listingDone() {
  meta.listing = false;
  pumpReads(); maybeStartWizard();   // no user key / id -> setup wizard
  const wait = LOG.wait; LOG.wait = null; if (wait) wait();
  schedule();
}
// Asks for single states, one at a time. A failed request is skipped, the stream brings the next change.
const asks = { list: [], running: false, bleAt: 0 };   // bleAt: last question for a passing Bluetooth state
async function ask(ids) {
  asks.list = [...new Set([...ids, ...asks.list])];
  if (asks.running) return;
  asks.running = true;
  while (asks.list.length && !fwLoading()) {
    const id = asks.list.shift(); const src = es; const at = Date.now();
    if (E[id].live && id !== N.bleState) continue;   // the stream has delivered it since the listing
    const stop = new AbortController(); const timer = setTimeout(() => stop.abort(), 8000);
    try {
      const r = await fetch(urlFor(id), { signal: stop.signal });
      const d = r.ok ? await r.json() : null;
      if (d && d.id === id && es === src && E[id].at < at) onState(d, true);   // not over a newer event
    } catch (e) { /* see above */ }
    clearTimeout(timer);
  }
  asks.running = false;
}
/* An ESP that restarts or loses its Wi-Fi does not close the connection: the browser keeps the dead stream and
   reports no error. The ESP pings every 10 s, so 25 s without any event count as an error, and so does an attempt
   without an answer (each one gets more time, for a slow ESP). An open stream may be silent while firmware loads. */
setInterval(() => {
  if (!es) return;
  if (es.readyState && fwLoading()) heardAt = Date.now();
  else if (meta.online && !meta.listing && BLE_PASSING.includes(st(N.bleState))
    && Date.now() - Math.max(E[N.bleState].at, asks.bleAt) > 5000) { asks.bleAt = Date.now(); ask([N.bleState]); }
  if (Date.now() - heardAt > (es.readyState ? 25000 : 5000 + retryDelay)) streamLost();
}, 1000);
// After a button that restarts the ESP: no waiting for the silence. Until a ping shows the new start (or 30 s
// are over) every connection is dropped again, it is still the old run.
function awaitRestart() { restartAt = Date.now(); retryDelay = 1000; streamLost(); }
// listed: from the state listing at every (re)connect (carries name / domain, live updates only id / value / state) or
// an answer to ask(): a value, but no new event.
function onState(d, listed) {
  const before = val(d.id);
  E[d.id] = Object.assign(E[d.id] || {}, d, { at: Date.now(), live: !listed });
  if (d.id === N.uptime && num(N.uptime) !== null) meta.uptimeRef = { up: num(N.uptime), at: Date.now() };
  if (d.id === N.lockState || d.id === N.dir || d.id === N.pos || d.id === N.turns) onLockChange();
  if (d.id === N.program && S.draft && !S.draftDirty) S.draft = null;
  if (d.id === N.userProgram) onUserProgram(listed);
  if (d.id === N.lockLog) onLockLog(listed);
  if (d.id === N.lastLogEntry) onLastLogEntry(listed);
  if (d.id === N.fpEvent) onFingerEvent(listed);
  if (d.id === N.accEntries) onAccessEntries();
  if (d.id === N.accProgram) onAccessProgram(listed);
  if (d.id === N.accEvent) onAccessEvent(listed);
  if (d.id === N.fpNames && FP.sheet) fingerSheetChanged();
  checkSaves();
  if (S.wizard || ((d.id === N.userKey || d.id === N.userId) && !listed)) onWizardState();
  if (d.id === N.shellyMac) S.smacDraft = null;   // a new value from the device replaces an unsaved entry
  if (d.id === N.fwUrl) FW.urlDraft = null;
  // A new value ends the draft, also one from the listing (changed elsewhere meanwhile); the old one repeated does not.
  if (!listed || String(d.value) !== String(before)) Object.keys(S.connSent).forEach((k) => { if (d.id === N[k]) connReported(k, String(d.value), listed); });
  if (d.id === N.door || d.id === N.doorBattery) onDoorSensor(d.id, listed);
  schedule();
}
function connectEvents() {
  closeEvents();
  if (document.visibilityState === 'hidden') return;
  meta.connectingSince = Date.now();
  setTimeout(schedule, RECONNECT_QUIET_MS + 100);  // show the banner if it takes longer
  const src = new EventSource('/events');
  es = src; heardAt = Date.now();
  ['open', 'ping', 'state', 'log'].forEach((type) => src.addEventListener(type, () => { if (es === src) heardAt = Date.now(); }));
  src.addEventListener('open', () => {
    if (es !== src) return;
    retryDelay = 1000; meta.online = true; meta.everOnline = true; meta.connectingSince = 0;
    listMax = Date.now() + 15000; listingFor(5000);
    // Once the listing is over, a read cut off by the reconnect and the read-back of a running save are asked again.
    if (readQ.current !== null) { readQ.list.unshift(readQ.current); readQ.current = null; clearTimeout(readQ.timer); }
    if (savePending) enqueueRead(savePending.slot);
    // An output cut off by the reconnect is asked again from the cache (no Bluetooth).
    const logCut = LOG.reading && !(LOG.fresh && LOG.pages.length === 0);   // a fresh read publishes only at its end
    if (logCut) { LOG.reading = false; clearTimeout(LOG.timer); LOG.wait = () => readLog(false); }   // only an output that was asked for
    schedule();
  });
  src.addEventListener('ping', (ev) => {
    if (es !== src) return;
    meta.online = true; meta.everOnline = true; meta.connectingSince = 0;
    try {
      const d = JSON.parse(ev.data);
      if (d && d.title) { meta.title = d.title; document.title = displayName(); }
      if (d && typeof d.ota === 'boolean') meta.ota = d.ota;   // only in the first ping of a connection
      if (d && typeof d.uptime === 'number') {
        if (restarting() && d.uptime > (Date.now() - restartAt) / 1000 + 1) { streamLost(); return; }
        restartAt = 0;
        meta.uptimeRef = { up: d.uptime, at: Date.now() }; fwPing(d.uptime);
      }
    } catch (e) { /* keep-alive ping without JSON */ }
    schedule();
  });
  src.addEventListener('state', (ev) => {
    let d; try { d = JSON.parse(ev.data); } catch (e) { return; }
    if (!d || !d.id) return;
    const listed = 'name' in d || 'domain' in d;
    if (es === src) { if (listed) listingFor(1000); else tabsKnown(); }
    onState(d, listed);
  });
  src.addEventListener('log', (ev) => onLog(ev.data));
  src.onerror = () => { if (es === src) streamLost(); };
}
document.addEventListener('visibilitychange', () => {
  if (document.visibilityState === 'hidden') {   // no stream while hidden; pages of a running output are lost
    closeEvents(); meta.online = false;
    if (LOG.reading) { LOG.reading = false; clearTimeout(LOG.timer); }
    return;
  }
  retryDelay = 1000; meta.online = false;
  connectEvents(); schedule();
});
window.addEventListener('pageshow', (ev) => { if (ev.persisted) { retryDelay = 1000; connectEvents(); } });  // back/forward cache
window.addEventListener('online', () => { if (!meta.online) { retryDelay = 1000; connectEvents(); } });

/* ---------- User input ---------- */
function bindEvents() {
  appEl.addEventListener('click', (ev) => {
    const el = ev.target.closest('[data-a]');
    if (!el || el.disabled || el.matches(':disabled')) return;   // also controls disabled through a fieldset
    const a = el.dataset.a; const v = el.dataset.v; const sh = S.sheet;
    if ((a === 'closeBg' || a === 'pairCancelBg' || a === 'resetCancelBg' || a === 'fpCloseBg' || a === 'fwCancelBg') && ev.target !== el) return;
    switch (a) {
      case 'tab':
        if (v === 'einstellungen' && location.hash.startsWith(`#${v}/`)) subUp();   // on one of its pages: the overview
        else if (location.hash !== `#${v}`) location.hash = v; else { S.tab = v; render(); }
        return;
      case 'sub': openSub(v); return;
      case 'subUp': subUp(); return;
      case 'mode': S.mode = v; try { localStorage.setItem('eqiva-ui-mode', v); } catch (e) { /* no storage */ } render(); return;
      case 'lang': setLang(v); return;
      case 'refresh': run(tr.reqStatus, () => press(N.bStatus)); return;
      case 'cmd': {
        if (v === 'open' && !S.confirmOpen) { S.confirmOpen = true; clearTimeout(T.open); T.open = setTimeout(() => { S.confirmOpen = false; schedule(); }, 4000); render(); return; }
        S.confirmOpen = false; clearTimeout(T.open);
        const target = { lock: 'LOCKED', unlock: 'UNLOCKED', open: 'OPENED' }[v];
        S.pending = { target, at: Date.now() };
        render();
        run(tr.sent[v], () => post(N.lock, v));
        return;
      }
      case 'refreshUsers': run(tr.readingUsers, () => press(N.bUsers)); return;
      case 'editUser': openUser(+el.dataset.slot); return;
      case 'close': case 'closeBg': S.sheet = null; renderSheet(); return;
      case 'rights':
        sh.rights = v;
        if (v === 'TIMED' && !sh.known && F.access()) enqueueRead(sh.slot);   // the editor needs this user's current week
        renderSheet(); return;
      case 'readProgram': enqueueRead(sh.slot); renderSheet(); return;
      case 'saveUser': {
        const name = sh.name.trim(); const slot = sh.slot;
        const newName = name !== sh.orig.name ? name : null;
        const newRights = sh.rights !== sh.orig.rights ? sh.rights : null;
        const cached = PROGRAMS[slot] && PROGRAMS[slot].week ? programText(PROGRAMS[slot].week) : null;
        const text = programText(sh.days);
        const newProgram = sh.rights === 'TIMED' && sh.daysDirty && text !== cached ? text : null;
        if (newProgram === 'none' && !sh.confirmEmpty) { sh.confirmEmpty = true; renderSheet(); return; }
        if (newName === null && newRights === null && newProgram === null) { S.sheet = null; renderSheet(); toast(tr.nothingChanged); return; }
        const key = `user${slot}`; if (SAVES[key]) return;
        sh.confirmEmpty = false;
        let prevEntry;
        if (newProgram !== null) {
          // skip: a read of this slot is already under way; its answer predates the save (see onUserProgram)
          savePending = { slot, until: Date.now() + 15000, skip: readQ.current === slot };
          prevEntry = PROGRAMS[slot];
          // Reopening starts from what was sent; "unconfirmed" until the lock's read-back arrives.
          PROGRAMS[slot] = { week: copyWeek(sh.days), truncated: false, unconfirmed: true };
          setTimeout(() => { if (PROGRAMS[slot] && PROGRAMS[slot].unconfirmed) enqueueRead(slot); }, 15500);
        }
        // Confirmed when the lock's read-backs (user list, program) show what was sent.
        const entry = () => users().find((x) => x.slot === slot);
        const parts = [
          newName !== null && [() => tr.partName, () => !!entry() && entry().name === newName],
          newRights !== null && [() => tr.partRights, () => !!entry() && entry().rights === newRights],
          newProgram !== null && [() => tr.partAccess, () => !!(PROGRAMS[slot] && PROGRAMS[slot].week && !PROGRAMS[slot].unconfirmed && programText(PROGRAMS[slot].week) === newProgram)],
        ].filter(Boolean);
        watchSave(key, { ms: 30000, ok: () => parts.every(([, ok]) => ok()),
          fail: () => tr.notConfirmed(parts.filter(([, ok]) => !ok()).map(([w]) => w()).join(', ')),
          done: (ok) => { if (ok && S.sheet && S.sheet.slot === slot) S.sheet = null; sheetChanged(); } });
        renderSheet();
        const restore = () => {   // a POST failed: the save may or may not have reached the ESP
          if (newProgram !== null && PROGRAMS[slot] && PROGRAMS[slot].unconfirmed) {
            // previous week, marked stale ("last read"): the user sheet reads it again when it opens
            if (prevEntry) PROGRAMS[slot] = Object.assign({}, prevEntry, { stale: true, unconfirmed: false }); else delete PROGRAMS[slot];
            savePending = null;
          }
          schedule();
        };
        exclusive(async () => {
          await post(N.adminSlot, 'set', { value: slot });
          let previous = false;   // one administration action at a time
          if (newName !== null) { await post(N.adminName, 'set', { value: newName }); await sleep(300); await press(N.bRename); previous = true; }
          if (newRights !== null) {
            if (previous) await sleep(2500);
            await post(N.adminRights, 'set', { option: RIGHTS[newRights].opt }); await sleep(300); await press(N.bRights); previous = true;
          }
          if (newProgram !== null) {
            if (previous) await sleep(2500);
            await post(N.userProgText, 'set', { value: newProgram }); await sleep(300); await press(N.bUserProgSave);
          }
        }).catch((e) => { restore(); failSave(key, e); });
        return;
      }
      case 'remove': {
        if (!sh.confirmRemove) { sh.confirmRemove = true; renderSheet(); return; }
        const slot = sh.slot; S.sheet = null; renderSheet();
        run(tr.clearing(slot), () => exclusive(async () => {
          await post(N.adminSlot, 'set', { value: slot });
          await post(N.removeArmed, 'turn_on'); await sleep(300); await press(N.bRemove);
        }));
        return;
      }
      case 'day': case 'quick': case 'addPeriod': case 'delPeriod': case 'apply': {   // week editor
        const w = activeEditor(); if (!w) return;
        editorAction(w.ed, a, el); w.render(); return;
      }
      case 'cancelRemove': sh.confirmRemove = false; renderSheet(); return;
      case 'nightToggle': {
        const on = isOn(N.nightOn);
        run(tr.nightSwitched(!on), () => post(N.nightOn, on ? 'turn_off' : 'turn_on'));
        return;
      }
      case 'relockMode':   // only chosen here; sent with "Save to lock"
        if (S.draft) { S.draft.mode = v === relockMode() ? null : v; S.draftDirty = true; schedule(); }
        return;
      case 'logAutoToggle': {
        const on = isOn(N.logAuto);
        run(tr.logAutoSwitched(!on), () => post(N.logAuto, on ? 'turn_off' : 'turn_on'));
        return;
      }
      case 'logShow': readLog(false); return;
      case 'logRead': readLog(true); return;
      case 'logMore': LOG.expanded = !LOG.expanded; schedule(); return;
      case 'step': { const f = el.dataset.f; S.draft[f] = (S.draft[f] + +el.dataset.d + 1440) % 1440; S.draftDirty = true; render(); return; }
      case 'refreshProgram': S.draftDirty = false; S.draft = null; run(tr.readingWindow, () => press(N.bProgRefresh)); return;
      case 'saveProgram': {
        const d = S.draft; if (!d || SAVES.relock) return;
        const rm = relockMode(); const sw = windowOf(st(N.program));
        const wantMode = d.mode || rm;
        const modeChanged = !!(d.mode && d.mode !== rm);
        const winChanged = !sw || d.from !== sw[0] || d.until !== sw[1];
        if (!modeChanged && !winChanged) return;
        const { from, until } = d;
        // the component's text: "22:00-24:00" for an end at midnight, "always" for from == until
        const expected = from === until ? 'always' : `${fmt(from)}-${until === 0 ? '24:00' : fmt(until)}`;
        const winOk = () => !winChanged || st(N.program) === expected;
        const modeOk = () => !modeChanged || relockMode() === wantMode;
        watchSave('relock', { ms: 20000, ok: () => winOk() && modeOk(),
          fail: () => tr.relockFail([!modeOk() && tr.failMode(relockMode() ? tr.relock[relockMode()].label : '–'),
            !winOk() && tr.failWindow(st(N.program) || '–')].filter(Boolean)),
          done: (ok) => { if (ok) { S.draft = null; S.draftDirty = false; } } });
        (async () => {
          if (winChanged) {
            await post(N.relockFrom, 'set', { value: `${fmt(from)}:00` });
            await post(N.relockUntil, 'set', { value: `${fmt(until)}:00` });
            await sleep(300); await press(N.bProgSave);
            if (modeChanged) await waitUntil(winOk, 8000);   // the lock takes one change at a time
          }
          if (modeChanged) await post(N.relockMode, 'set', { option: RELOCK[wantMode].opt });
        })().catch((e) => failSave('relock', e));
        return;
      }
      case 'mount': {
        const k = el.dataset.k;
        const opt = k === 'dir' ? DIR_OPT[v] : k === 'pos' ? POS_OPT[v] : v;
        run('', () => post({ dir: N.dir, pos: N.pos, turns: N.turns }[k], 'set', { option: opt }));
        return;
      }
      case 'saveMount': {
        if (SAVES.mount) return;
        const m = mount(); const want = { dir: m.dir, pos: m.pos, turns: m.turns };
        watchSave('mount', { ms: 15000,
          ok: () => { const lm = lockMount(); return !!lm && lm.dir === want.dir && lm.pos === want.pos && lm.turns === want.turns; },
          fail: () => { const lm = lockMount(); return tr.mountFail(lm ? `${tr.dir[lm.dir]}, ${tr.pos[lm.pos]}, ${lm.turns}` : ''); },
          okText: tr.mountOk });
        press(N.bMount).catch((e) => failSave('mount', e));
        return;
      }
      case 'showKey': S.showKey = !S.showKey; render(); return;
      case 'connect': {   // the fields are read at the click: a render between the requests replaces them
        const [mac, uid, key] = ['f-mac', 'f-uid', 'f-key'].map((id) => document.getElementById(id).value.trim());
        S.connBase = {};
        run(tr.connecting, async () => {
          try {
            await connPost('mac', mac);
            await connPost('userId', uid);
            await connPost('userKey', key);
            await sleep(300); await press(N.bConnect);
          } catch (e) { S.connBase.mac = null; schedule(); throw e; }   // not sent: may be pressed again
        });
        return;
      }
      case 'disconnect': run(tr.disconnecting, () => press(N.bDisconnect)); return;
      case 'pair': {
        const src = el.dataset.src || 'f-card';
        const card = (document.getElementById(src) || { value: '' }).value.trim();
        if (!card) { toast(tr.pasteCard); return; }
        const c = parseCard(card);
        if (!c) { toast(tr.cardUnknown); return; }
        const macEl = src === 'f-card' ? document.getElementById('f-mac') : null;   // the field the hint compares with (may be unsaved)
        const stored = normMac(macEl ? macEl.value : st(N.mac));
        if (stored && stored !== c.mac) { S.pairConfirm = { card, cardMac: c.mac, stored }; renderDialog(); return; }
        startPairing(card);
        return;
      }
      case 'pairCancel': case 'pairCancelBg': S.pairConfirm = null; renderDialog(); return;
      case 'resetLock': S.resetConfirm = true; renderDialog(); return;
      case 'restartHk': run(st(N.hkSetup) === 'PAIRED' ? tr.hkRestartDone : tr.hkNewCodeDone, () => press(N.bHkRestart)); return;
      case 'resetHk': S.resetConfirm = 'hk'; renderDialog(); return;
      case 'optToggle': {   // Apple Home / Matter: shows what the ESP reports, not the click
        const on = isOn(N[v]);
        run(tr.optSwitched(tr[`opt${v.slice(2)}`], !on), () => post(N[v], on ? 'turn_off' : 'turn_on'));
        return;
      }
      case 'openMt': run(tr.mtAllowDone, () => press(N.bMtOpen)); return;
      case 'resetMt': S.resetConfirm = 'mt'; renderDialog(); return;
      case 'resetCancel': case 'resetCancelBg': S.resetConfirm = false; renderDialog(); return;
      case 'resetConfirm':
        if (S.resetConfirm !== true) {   // Apple Home or Matter
          const mt = S.resetConfirm === 'mt';
          S.resetConfirm = false; renderDialog();
          if (mt) run(tr.mtResetDone, async () => { await press(N.bMtReset); awaitRestart(); });   // only this one restarts the ESP
          else run(tr.hkResetDone, () => press(N.bHkReset));
          return;
        }
        S.resetConfirm = false; renderDialog();
        press(N.bReset).then(() => {
          toast(tr.resetDone);
          if (F.pairing()) { S.wizardDismissed = false; S.wizard = { step: 'pair', pairingSince: 0 }; wizardChanged(); }
        }).catch((e) => toast(tr.error(e.message)));
        return;
      case 'wizardClose': case 'wizardDone': S.wizard = null; S.wizardDismissed = true; renderWizard(); schedule(); return;
      case 'wizardNext': if (S.wizard) { S.wizard.step = v; renderWizard(); } return;
      case 'pairConfirm': { const card = S.pairConfirm && S.pairConfirm.card; S.pairConfirm = null; renderDialog(); if (card) startPairing(card); return; }
      // --- Fingerprint sensor ---
      case 'fpOpen': openFinger(+el.dataset.id); return;
      case 'fpClose': case 'fpCloseBg': closeFinger(); return;
      case 'fpSave': saveFinger(); return;
      case 'fpDelete': {
        if (!FP.sheet || fpSaveRunning()) return;
        if (!FP.sheet.confirmDelete) { FP.sheet.confirmDelete = true; renderFingerSheet(); return; }
        const id = FP.sheet.id; const label = fpNameOf(id) || tr.fpIdName(id);
        closeFinger();
        run(tr.fpDeleted(label), async () => {
          await post(N.fpId, 'set', { value: id }); await sleep(300); await press(N.bFpDelete);
          const m = fingerNames(); if (m.delete(id) && known(N.fpNames)) await saveFingerNames(m);
        });
        return;
      }
      case 'fpDeleteCancel': FP.sheet.confirmDelete = false; renderFingerSheet(); return;
      case 'fpEnroll': {
        const g = (i) => document.getElementById(i);
        const id = parseInt(g('fp-id').value, 10); const scans = parseInt(g('fp-scans').value, 10);
        if (!Number.isInteger(id) || id < 0 || id > fpMaxId()) { toast(tr.fpIdRange(fpMaxId())); return; }
        const n = Number.isInteger(scans) ? Math.min(10, Math.max(1, scans)) : 3;
        // The name is stored when the sensor reports "enrolled:<id>" (see onFingerEvent).
        FP.pending = known(N.fpNames) ? { id, name: cleanFingerName(g('fp-name') ? g('fp-name').value : '') || tr.fpIdName(id) } : null;
        FP.form = null;
        run(tr.fpEnrollStarted, async () => {
          await post(N.fpId, 'set', { value: id }); await post(N.fpScans, 'set', { value: n });
          await sleep(300); await press(N.bFpEnroll);
        });
        return;
      }
      case 'fpCancel': run(tr.fpCancelled, async () => { await press(N.bFpCancel); FP.enroll = null; FP.pending = null; schedule(); }); return;
      case 'fpDeleteAll':
        if (!FP.confirmAll) { FP.confirmAll = true; clearTimeout(T.fpAll); T.fpAll = setTimeout(() => { FP.confirmAll = false; schedule(); }, 10000); render(); return; }
        FP.confirmAll = false; clearTimeout(T.fpAll);
        run(tr.fpAllDeleted, async () => { await press(N.bFpDeleteAll); if (known(N.fpNames)) await post(N.fpNames, 'set', { value: '' }); });
        render(); return;
      case 'fpDeleteAllCancel': FP.confirmAll = false; clearTimeout(T.fpAll); render(); return;
      case 'fpColor': run('', async () => { await post(N.fpLedColor, 'set', { option: v }); await sleep(200); await press(N.bFpLed); }); return;
      // --- Access entry of the open finger sheet ---
      case 'accRights': {
        const s2 = accState(); if (!s2) return;
        s2.rights = v; s2.rightsTouched = true; s2.ed.confirmEmpty = false;
        if (v === 'TIMED' && !s2.ed.known && !s2.unreadable) readAccess();   // the editor needs the stored week
        renderFingerSheet(); return;
      }
      case 'accRead': readAccess(); return;
      // --- Firmware ---
      case 'fwPick': if (fwFileEl) fwFileEl.click(); return;
      case 'fwInstall': if (FW.file && !FW.file.problem && !FW.phase) { FW.confirm = { kind: 'file', name: FW.file.name }; renderDialog(); } return;
      case 'fwUrlFlash': {
        const inp = document.getElementById('fw-url');
        const url = fwUrlClean(inp ? inp.value : st(N.fwUrl));
        if (!fwUrlOk(url) || FW.phase) return;
        FW.confirm = { kind: 'url', name: `${url}.bin`, url }; renderDialog();
        return;
      }
      case 'fwCancel': case 'fwCancelBg': FW.confirm = null; renderDialog(); return;
      case 'fwConfirm': {
        const c = FW.confirm; FW.confirm = null; renderDialog();
        if (c && c.kind === 'file') fwUpload(); else if (c) fwFlashUrl(c.url);
        return;
      }
      default:
    }
  });
  appEl.addEventListener('input', (ev) => {
    const t = ev.target;
    if (['f-mac', 'f-uid', 'f-key'].includes(t.id)) {
      const k = t.dataset.ent;
      if (!(k in S.connBase)) S.connBase[k] = connVal(k).trim();
      S.connDraft[k] = t.value; syncConnect();
    }
    if (t.id === 'sh-name' && S.sheet) {
      S.sheet.name = t.value;
      const ns = nameState(t.value); const c = document.getElementById('sh-count');
      c.textContent = ns.ok ? tr.bytes(ns.b) : ns.msg; c.classList.toggle('bad', !ns.ok);
      const sh = S.sheet;
      document.getElementById('sh-save').disabled = !ns.ok || (sh.rights === 'TIMED' && sh.daysDirty && programBlocked(sh));
    } else if (t.id === 'fs-name' && FP.sheet) {   // like sh-name: the draft survives re-renders
      FP.sheet.name = t.value;
      const ns = fpNameState(FP.sheet.id, t.value); const c = document.getElementById('fs-count');
      if (c) { c.textContent = ns.text; c.classList.toggle('bad', !ns.ok); }
      const b = document.getElementById('fs-save'); if (b && !SAVES[fpSaveKey(FP.sheet.id)]) b.disabled = fpSaveBlocked(FP.sheet);
    } else if (t.id === 'f-card' || t.id === 'f-mac') {   // the hint compares the card's MAC with the field
      const cardEl = document.getElementById('f-card'); const macEl = document.getElementById('f-mac');
      const s = document.getElementById('card-state');
      if (cardEl && s) { s.textContent = cardHint(cardEl.value, macEl ? macEl.value : st(N.mac)); s.className = `counter ${cardClass(cardEl.value)}`; }
    } else if (t.id === 'f-smac' || t.id === 'w-smac') {
      const s = document.getElementById(t.id === 'f-smac' ? 'smac-state' : 'w-smac-state'); s.textContent = macHint(t.value); s.className = `counter ${macClass(t.value)}`;
    } else if (t.id === 'fp-name' || t.id === 'fp-id' || t.id === 'fp-scans') {   // the enroll form survives re-renders
      const g = (i) => document.getElementById(i);
      FP.form = { name: g('fp-name') ? g('fp-name').value : '', id: g('fp-id').value, scans: g('fp-scans').value };
      if (t.id === 'fp-id') { const h = g('fp-id-hint'); if (h) h.innerHTML = fpIdHint(parseInt(t.value, 10), fingerNames()); }
    } else if (t.id === 'w-card') {
      if (S.wizard) S.wizard.typed = true;
      const s = document.getElementById('w-card-state'); s.textContent = cardHint(t.value, st(N.mac)); s.className = `counter ${cardClass(t.value)}`;
    } else if (t.id === 'fw-url') {
      const h = fwUrlHint(t.value); const s = document.getElementById('fw-url-state');
      if (s) { s.textContent = h.text; s.className = `counter ${h.cls}`; }
      const b = appEl.querySelector('[data-a="fwUrlFlash"]'); if (b) b.disabled = h.cls !== 'good' || !!FW.phase;
    }
  });
  appEl.addEventListener('change', (ev) => {
    const t = ev.target;
    const w = activeEditor();
    if (w && t.type === 'time' && t.dataset.k !== undefined) {   // period inputs of the week editor
      const m = parseHm(t.value);
      if (m !== null && w.ed.tmpl[+t.dataset.k]) { w.ed.tmpl[+t.dataset.k][+t.dataset.f] = m; w.ed.tmplTouched = true; }
      return;
    }
    if (t.dataset.night) {
      const m = parseHm(t.value);
      if (m !== null) run(tr.savedTime(t.dataset.night === 'nightFrom', fmt(m)), () => post(N[t.dataset.night], 'set', { value: `${fmt(m)}:00` }));
    } else if (t.id === 'f-smac' || t.id === 'w-smac') {
      const v = t.value.trim().toUpperCase();
      if (v && !MAC_RE.test(v)) { S.smacDraft = t.value; return; }   // not sent; stays with its hint
      S.smacDraft = null;
      S.doorUnknown = true;   // the ESP resets the door state; web_server reports binary sensors only as ON/OFF
      run(v ? tr.doorMacSaved(v) : tr.doorOff, () => post(N.shellyMac, 'set', { value: v }));
    } else if (t.id === 'n-delay') {
      const n = parseFloat(t.value); const cur = num(N.nightDelay);
      if (!Number.isFinite(n)) { t.value = cur !== null ? Math.round(cur) : 30; return; }   // empty: keep the stored value
      const x = Math.min(600, Math.max(5, Math.round(n / 5) * 5));   // the number's range and step
      t.value = x;
      run(tr.delay(x), () => post(N.nightDelay, 'set', { value: x }));
    } else if (t.id === 'fw-url') {   // saved without .bin / .md5; an invalid entry is not sent and stays with its hint
      const v = fwUrlClean(t.value);
      if (v && !fwUrlOk(v)) { FW.urlDraft = t.value; return; }
      FW.urlDraft = null; t.value = v;
      if (v !== st(N.fwUrl)) run(tr.fwUrlSaved, () => post(N.fwUrl, 'set', { value: v }));
    } else if (t.id === 'fp-mode') {   // fingerprint LED when idle
      run('', async () => { await post(N.fpLedState, 'set', { option: t.value }); await sleep(200); await press(N.bFpLed); });
    } else if (t.dataset.ent) {
      const key = t.dataset.ent;
      if (key === 'userId' && !/^[0-7]$/.test(t.value.trim())) { delete S.connDraft.userId; schedule(); return; }   // the ESP would refuse it without a report
      run('', () => connPost(key, t.value.trim()));
    }
  });
  // Focus left an input: the renders deferred while typing run now (keyboard), or after the click when a
  // press moved the focus (the blur comes with mousedown, before the button's mouseup).
  document.addEventListener('focusout', () => {
    const later = (fn) => { if (!hold(fn)) setTimeout(fn, 0); };
    if (waiting) { waiting = false; later(schedule); }
    if (S.sheet && S.sheet.needsRender) { S.sheet.needsRender = false; later(sheetChanged); }
    if (FP.sheet && FP.sheet.needsRender) { FP.sheet.needsRender = false; later(fingerSheetChanged); }
    if (S.wizard && S.wizard.needsRender) { S.wizard.needsRender = false; later(wizardChanged); }
  });
  appEl.addEventListener('pointerdown', pressStart, true);
  window.addEventListener('pointerup', pressUp, true);
  window.addEventListener('click', pressEnd, true);
  window.addEventListener('pointercancel', pressEnd, true);
  window.addEventListener('blur', pressEnd);
  document.addEventListener('keydown', (ev) => {
    if (ev.key !== 'Escape') return;
    if (FW.confirm) { FW.confirm = null; renderDialog(); return; }
    if (FP.sheet) { closeFinger(); return; }
    if (S.resetConfirm) { S.resetConfirm = false; renderDialog(); return; }
    if (S.pairConfirm) { S.pairConfirm = null; renderDialog(); return; }
    if (S.sheet) { S.sheet = null; renderSheet(); }
  });
}

/* ---------- Start ---------- */
function route() {
  const [h, sub] = location.hash.slice(1).split('/'); S.tab = TABS.includes(h) ? h : 'schloss';
  S.sub = S.tab === 'einstellungen' && Object.keys(PAGES).includes(sub) ? sub : '';
  clearTimeout(T.up); T.up = 0;
  if (S.tab !== 'zeitplan') { S.draft = null; S.draftDirty = false; }
  S.smacDraft = null; FW.urlDraft = null; S.connDraft = {};   // an unsaved entry does not outlive the tab or page
  if (S.pairConfirm || S.resetConfirm || FW.confirm) { S.pairConfirm = FW.confirm = null; S.resetConfirm = false; renderDialog(); }
  render(); window.scrollTo(0, 0);
}
// Language chosen under Settings -> General ("auto" = browser); everything open is drawn again.
function setLang(pref) {
  langPref = pref;
  try { localStorage.setItem('eqiva-ui-lang', pref); } catch (e) { /* no storage */ }
  applyLang();
  render(); renderSheet(); renderWizard(); renderFingerSheet();
  if (S.resetConfirm || S.pairConfirm || FW.confirm) renderDialog();
}
function start() {
  document.head.insertAdjacentHTML('beforeend',
    `<meta name="viewport" content="width=device-width, initial-scale=1, maximum-scale=1, user-scalable=no, viewport-fit=cover"><meta name="color-scheme" content="light dark"><title>eqiva</title><style>${CSS}</style>`);
  const old = document.querySelector('esp-app');
  if (old) old.remove();
  document.body.insertAdjacentHTML('beforeend', `<div class="app" id="app" data-mode="auto" data-state="UNKNOWN">
    <header class="top" id="top"></header><main class="wrap" id="main"></main><nav class="nav" id="nav" aria-label="${tr.navLabel}"></nav>
    <div id="sheet"></div><div id="fsheet"></div><div id="wizard"></div><div id="dialog"></div><div class="toast" id="toast" role="status" aria-live="polite" hidden></div></div>`);
  appEl = document.getElementById('app'); toastEl = document.getElementById('toast');
  fwFileEl = document.createElement('input');
  Object.assign(fwFileEl, { type: 'file', hidden: true, tabIndex: -1 });
  fwFileEl.addEventListener('change', () => { const f = fwFileEl.files && fwFileEl.files[0]; if (f) fwPick(f); fwFileEl.value = ''; });
  document.body.appendChild(fwFileEl);
  bindEvents();
  // No pinch zoom on iOS (Safari ignores user-scalable=no since iOS 10; it honours a cancelled gesture).
  document.addEventListener('gesturestart', (ev) => ev.preventDefault(), { passive: false });
  window.addEventListener('hashchange', route);
  window.addEventListener('languagechange', () => { if (langPref === 'auto') setLang('auto'); });
  route();
  connectEvents();
  setInterval(() => { tick(); }, 15000);
  setInterval(() => { if (S.tab === 'zeitplan' || S.tab === 'schloss') schedule(); }, 60000);  // "now" marker, night status
}
if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', start); else start();
})();
