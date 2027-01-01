/* Screenshot driver for screenshots.sh and smoke.sh: included by web_ui/demo/index.html, active only with
   ?shot=<name> in the page URL (the live demo never gets past the first statement). Runs the steps of one shot
   and logs "SHOT <name> ready h=<page height> posts=<requests answered by the mock> mock=<1 if fetch is the
   demo mock>", or "SHOT <name> MISSING <selector>" when an element is not there. A "crop" step logs
   "SHOT <name> crop=<top>,<height>" of the element's card (CSS px): headless Chrome captures the page from
   the top even after scrolling, so screenshots.sh shoots the whole page and cuts that card out. An "until"
   step waits for an element (e.g. one that appears with the mock's answer) and fails like a missing click target.
   /delay is root-relative and only served by web_ui/dev/serve.py: shot mode is local-only. */
(() => {
  const name = new URLSearchParams(location.search).get('shot'); if (!name) return;
  // Holds the page's load event: Chrome's --screenshot then captures after the steps below. Out of flow:
  // this script runs before eqiva-ui.js, so an inline image would sit above the app and push it down.
  const img = new Image(); img.style.cssText = 'position:absolute;width:0;height:0';
  img.src = '/delay?ms=6000'; document.body.appendChild(img);
  const SHOTS = {
    'lock': [{ hash: 'schloss' }],
    'lock-dark': [{ hash: 'schloss' }, { click: '[data-a=mode][data-v=dark]' }],
    'lock-de': [{ hash: 'einstellungen/general' }, { click: '[data-a=lang][data-v=de]' }, { hash: 'schloss' }],
    'users': [{ hash: 'benutzer' }],
    'user-editor': [{ hash: 'benutzer' }, { click: '[data-a=editUser][data-slot="2"]' }],
    'fingerprint': [{ hash: 'benutzer' }, { click: '[data-a=fpOpen][data-id="1"]' }],
    'schedule': [{ hash: 'zeitplan' }],
    // finger 2 is Timed: its sheet reads the entry first, the week editor unlocks with the answer of "Read Access"
    'finger-access': [{ hash: 'benutzer' }, { click: '[data-a=fpOpen][data-id="2"]' },
      { until: '#fsheet .access-edit:not([disabled])' }],
    // the overview, and its pages: the first one opened by its row, the others by their address
    'settings': [{ hash: 'einstellungen' }, { until: '#set-firmware' }],
    'connection': [{ hash: 'einstellungen' }, { click: '#set-connection' }, { crop: '[data-card=connection]' }],
    'mounting': [{ hash: 'einstellungen/mounting' }, { until: '[data-card=mounting] .scene' }, { crop: '[data-card=mounting]' }],
    'door': [{ hash: 'einstellungen/door' }, { crop: '[data-card=door]' }],
    'log': [{ hash: 'einstellungen/log' }, { click: '[data-a=logShow]' }, { crop: '[data-a=logShow]', wait: 2500 }],
    'homekit': [{ hash: 'einstellungen/homekit' }, { crop: '[data-card=homekit]' }],
    'matter': [{ hash: 'einstellungen/matter' }, { crop: '[data-card=matter]' }],
    'general': [{ hash: 'einstellungen/general' }, { crop: '[data-card=general]' }],
    'firmware': [{ hash: 'einstellungen/firmware' }, { crop: '[data-card=firmware]' }],
    'pairing': [{ hash: 'schloss' }],   // mock mode "unpaired": the setup wizard opens by itself
  };
  const READY = { pairing: '#wizard' };   // the element that shows the page is rendered (default: the tab bar)
  const steps = SHOTS[name];
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const waitFor = async (sel, ms) => {
    for (let t = 0; t < ms; t += 100) { const e = document.querySelector(sel); if (e) return e; await sleep(100); }
    return null;
  };
  (async () => {
    if (!steps) { console.log(`SHOT ${name} MISSING definition`); return; }
    const ready = READY[name] || '[data-a=tab]';
    if (!(await waitFor(ready, 4000))) { console.log(`SHOT ${name} MISSING ${ready}`); return; }
    for (const s of steps) {
      // hashchange is async and route() renders then (and scrolls to the top): wait after every step.
      if (s.hash) { location.hash = s.hash; await sleep(400); continue; }
      const sel = s.click || s.crop || s.until; const e = await waitFor(sel, 2000);
      if (!e) { console.log(`SHOT ${name} MISSING ${sel}`); return; }
      if (s.click) { e.click(); await sleep(400); continue; }
      if (s.until) continue;   // an element that only appears after an answer of the mock
      await sleep(s.wait || 600);   // let the card finish rendering (the log pages arrive one by one)
      // Query again: a re-render replaces the elements, and a detached one measures 0.
      const cur = document.querySelector(sel); const box = cur && (cur.closest('section') || cur);
      const r = box ? box.getBoundingClientRect() : { height: 0 };
      if (!r.height) { console.log(`SHOT ${name} MISSING ${sel} (not rendered)`); return; }
      console.log(`SHOT ${name} crop=${Math.round(r.top + window.scrollY)},${Math.round(r.height)}`);
    }
    await sleep(300);
    const posts = window.__mockPosts ? window.__mockPosts.length : -1;
    const mock = window.fetch && window.fetch.__demoMock ? 1 : 0;
    console.log(`SHOT ${name} ready h=${document.documentElement.scrollHeight} posts=${posts} mock=${mock}`);
  })();
})();
