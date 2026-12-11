// End-to-end test of the built extension in real browsers, with throw-away profiles:
//   node tools/extension/build.mjs && node tools/extension/e2e.mjs [chrome] [firefox]
// Chrome: CDP over --remote-debugging-pipe, the extension is loaded with Extensions.loadUnpacked
//         (--load-extension no longer works in branded Chrome). Keys are sent with their physical code, so the
//         Russian layout is simulated without touching the system layouts.
// Firefox: WebDriver BiDi, a temporary install with webExtension.install.
// Paths: CHROME_PATH / FIREFOX_PATH, or the standard install folders. Exit code: the number of failures.
import { spawn } from 'node:child_process';
import { StringDecoder } from 'node:string_decoder';
import { readFileSync, mkdtempSync, rmSync, writeFileSync, existsSync, cpSync } from 'node:fs';
import http from 'node:http';
import os from 'node:os';
import path from 'node:path';
import vm from 'node:vm';
import { ROOT, EXT_SRC, parseCore } from './lib.mjs';

const BUILD = path.join(ROOT, 'build', 'extension');
const which = process.argv.slice(2).length ? process.argv.slice(2) : ['chrome', 'firefox'];
const FIREFOX_UUID = '6a8f5e0c-1b7d-4c2a-9e3f-5d4b8a7c2e10';
const sleep = ms => new Promise(r => setTimeout(r, ms));

// Stops the browser with all its child processes and deletes its temporary folders.
async function cleanup(proc, dirs) {
  if (proc.exitCode === null) {
    if (process.platform === 'win32') spawn('taskkill', ['/PID', String(proc.pid), '/T', '/F'], { stdio: 'ignore' });
    else proc.kill();
  }
  for (let i = 0; i < 20 && proc.exitCode === null && proc.signalCode === null; i++) await sleep(250);
  for (const d of dirs) {
    for (let i = 0; i < 30; i++) {
      try { rmSync(d, { recursive: true, force: true }); break; } catch { await sleep(500); }
    }
    if (existsSync(d)) console.log(`note: could not delete ${d}`);
  }
}

// The key table of the extension itself, to turn text into physical keys.
const ctx = vm.createContext({ FR_CORE_DATA: parseCore() });
ctx.globalThis = ctx;
vm.runInContext(readFileSync(path.join(EXT_SRC, 'core.js'), 'utf8'), ctx);
const KEYS = ctx.FRCore.KEYS;

// ------------------------------------------------------------------ key events
// A step is {key, code, shift?, ctrl?} for a press, or {down|up: 'Shift'} for a lone Shift.
function keysFor(text, layout) {
  const col = layout === 'ru' ? 2 : 0, out = [];
  for (const ch of text) {
    if (ch === ' ') { out.push({ key: ' ', code: 'Space' }); continue; }
    const hit = Object.entries(KEYS).find(([, k]) => k[col] === ch || k[col + 1] === ch);
    if (!hit) throw new Error(`no key for ${ch} in ${layout}`);
    out.push({ key: ch, code: hit[0], shift: hit[1][col] !== ch });
  }
  return out;
}
const en = t => keysFor(t, 'en'), ru = t => keysFor(t, 'ru');
const SPACE = [{ key: ' ', code: 'Space' }];
const BACKSPACE = [{ key: 'Backspace', code: 'Backspace' }];
const PAUSE = [{ key: 'Pause', code: 'Pause' }];
const SHIFT_PAUSE = [{ key: 'Pause', code: 'Pause', shift: true }];
const DOUBLE_SHIFT = [{ down: 'Shift' }, { up: 'Shift' }, { down: 'Shift' }, { up: 'Shift' }];
// A key of another layout (the Ukrainian і on the S key): the word is then left alone.
const UKR_I = [{ key: '\u0456', code: 'KeyS' }];
// The FastRevers desktop app fixing a word itself: it swallows the Space, erases the word with Backspace and types
// the new text as Unicode characters (SendInput KEYEVENTF_UNICODE: no key code), then a Space.
const back = n => Array.from({ length: n }, () => BACKSPACE[0]);
const packet = t => [...t].map(ch => ({ key: ch, code: '' }));

const VK = { Space: 32, Backspace: 8, Pause: 19, Backquote: 192, Minus: 189, Equal: 187, BracketLeft: 219,
  BracketRight: 221, Backslash: 220, Semicolon: 186, Quote: 222, Comma: 188, Period: 190, Slash: 191, IntlBackslash: 226 };
const vk = code => VK[code] ?? (code.startsWith('Key') ? code.charCodeAt(3) : code.startsWith('Digit') ? code.charCodeAt(5) : 0);

// ------------------------------------------------------------------ the cases
// field: the element id ('inner' is inside the iframe); setup: storage values to set first; select: select all.
const CASES = [
  { name: 'EN layout, Russian word: ghbdtn → привет', field: 'in1', steps: [en('ghbdtn'), SPACE], want: 'привет ' },
  { name: 'RU layout, English word: руддщ → hello', field: 'in1', steps: [ru('руддщ'), SPACE], want: 'hello ', ruLayout: true },
  { name: 'Capital letter and punctuation: Ghbdtn? → Привет,', field: 'in1', steps: [en('Ghbdtn?'), SPACE], want: 'Привет, ' },
  { name: 'English word stays: hello', field: 'in1', steps: [en('hello'), SPACE], want: 'hello ' },
  { name: 'Russian word stays: привет', field: 'in1', steps: [ru('привет'), SPACE], want: 'привет ', ruLayout: true },
  { name: 'Abbreviation stays: HTTP', field: 'in1', steps: [en('HTTP'), SPACE], want: 'HTTP ' },
  { name: 'Sentence, one-letter word after a fix: ghbdtn d vjcrdt → привет в москве', field: 'ta',
    steps: [en('ghbdtn'), SPACE, en('d'), SPACE, en('vjcrdt'), SPACE], want: 'привет в москве ' },
  { name: 'Without a fix before it, a one-letter word stays: d', field: 'in1', steps: [en('d'), SPACE], want: 'd ' },
  { name: 'Backspace inside the word', field: 'in1', steps: [en('ghbdtx'), BACKSPACE, en('n'), SPACE], want: 'привет ' },
  { name: 'Undo with Pause right after a fix, then the word is an exception', field: 'in1',
    steps: [en('vjcrdf'), SPACE, PAUSE, en('vjcrdf'), SPACE], want: 'vjcrdf vjcrdf ', clearsExceptions: true },
  { name: 'Pause fixes the last word by hand', field: 'in1', steps: [en('ckjy'), PAUSE], want: 'слон' },
  { name: 'Double Shift fixes the last word by hand', field: 'in1', steps: [en('ckjy'), DOUBLE_SHIFT], want: 'слон' },
  { name: 'Shift+Pause fixes the selected text', field: 'in1', value: 'ghbdtn vbh', select: true, steps: [SHIFT_PAUSE], want: 'привет мир' },
  { name: 'Context menu item fixes the selected text', field: 'ta', value: 'Руддщб цщкдв', select: true, menu: true, steps: [], want: 'Hello, world' },
  { name: 'Password field is left alone', field: 'pw', steps: [en('ghbdtn'), SPACE], want: 'ghbdtn ' },
  { name: 'Terminal on a page is left alone', field: 'term', steps: [en('ghbdtn'), SPACE], want: 'ghbdtn ' },
  { name: 'contenteditable', field: 'ce', steps: [en('ghbdtn'), SPACE, en('vbh'), SPACE], want: 'привет мир ' },
  { name: 'Field inside an iframe', field: 'inner', steps: [en('ghbdtn'), SPACE], want: 'привет ' },
  { name: 'Page that keeps its own copy of the value (like React)', field: 'react', steps: [en('ghbdtn'), SPACE],
    want: 'привет ', check: 'window.reactState' },
  { name: 'Another layout (Ukrainian і) is left alone', field: 'in1', steps: [ru('прив'), UKR_I, ru('т'), SPACE],
    want: 'привіт ', ruLayout: true },
  { name: 'Site switched off with @127.0.0.1', field: 'in1', setup: { exceptions: '@127.0.0.1\n' },
    steps: [en('ghbdtn'), SPACE], want: 'ghbdtn ' },
  { name: 'Site switched off: keys are not kept, Pause has no word to fix', field: 'in1', setup: { exceptions: '@127.0.0.1\n' },
    steps: [en('ckjy'), PAUSE], want: 'ckjy' },
  { name: 'Site switched off: Shift+Pause still fixes the selected text', field: 'in1', setup: { exceptions: '@127.0.0.1\n' },
    value: 'ghbdtn vbh', select: true, steps: [SHIFT_PAUSE], want: 'привет мир' },
  { name: 'Auto-switching off: no fix, Pause still works', field: 'in1', setup: { auto: false },
    steps: [en('ghbdtn'), SPACE, en('vbh'), PAUSE], want: 'ghbdtn мир' },
  { name: 'Double Shift off', field: 'in1', setup: { doubleShift: false }, steps: [en('ckjy'), DOUBLE_SHIFT], want: 'ckjy' },
  { name: 'With the desktop app: it fixes the word first, the extension leaves it', field: 'in1',
    steps: [en('ghbdtn'), back(6), packet('привет'), SPACE, en('vbh'), back(3), packet('мир'), SPACE], want: 'привет мир ' },
  { name: 'With the desktop app: its undo by double Shift is not doubled', field: 'in1',
    steps: [en('ghbdtn'), back(6), packet('привет'), SPACE, DOUBLE_SHIFT], want: 'привет ' },
  { name: 'With the desktop app: both fix the word by double Shift, the result is the same', field: 'in1',
    steps: [en('ckjy'), DOUBLE_SHIFT, back(4), packet('слон')], want: 'слон' },
];
const DEFAULTS = { auto: true, doubleShift: true, exceptions: '' };

// ------------------------------------------------------------------ test page server
function serve() {
  const page = readFileSync(path.join(ROOT, 'tools', 'extension', 'testpage.html'));
  const server = http.createServer((req, res) => {
    res.writeHead(200, { 'content-type': 'text/html; charset=utf-8' });
    res.end(page);
  });
  return new Promise(r => server.listen(0, '127.0.0.1', () => r(server)));
}

const fieldExpr = id => id === 'inner'
  ? "document.getElementById('fr').contentDocument.getElementById('inner')"
  : `document.getElementById('${id}')`;
const prepareExpr = (c) => `(() => {
  const el = ${fieldExpr(c.field)};
  if (el.isContentEditable) el.textContent = ${JSON.stringify(c.value || '')}; else el.value = ${JSON.stringify(c.value || '')};
  window.reactState = '';
  el.focus();
  if (${!!c.select}) {
    if (el.isContentEditable) getSelection().selectAllChildren(el); else el.setSelectionRange(0, el.value.length);
  } else if (el.isContentEditable) {
    const sel = getSelection(); sel.selectAllChildren(el); sel.collapseToEnd();   // a caret, as after a click
  } else {
    el.setSelectionRange(el.value.length, el.value.length);
  }
  return true;
})()`;
const valueExpr = c => c.check ||
  `(() => { const el = ${fieldExpr(c.field)}; return (el.isContentEditable ? el.textContent : el.value).replace(/\\u00a0/g, ' '); })()`;

const LOG_EXPR = `(() => {
  window.__frLog = [];
  for (const t of ['keydown', 'keyup'])
    addEventListener(t, e => __frLog.push([t, JSON.stringify(e.key), e.code, 'repeat=' + e.repeat, 'trusted=' + e.isTrusted,
      'shift=' + e.shiftKey, 'ctrl=' + e.ctrlKey, 'alt=' + e.altKey, 'meta=' + e.metaKey,
      'defaultPrevented=' + e.defaultPrevented, Math.round(performance.now())].join(' ')), true);
  return true;
})()`;

async function runCases(name, drv) {
  let failed = 0;
  // FR_E2E_ONLY=<part of a case name> runs only matching cases; FR_E2E_LOG=1 prints the key events the page saw.
  const only = process.env.FR_E2E_ONLY, log = process.env.FR_E2E_LOG;
  for (const c of CASES) {
    if (only && !c.name.includes(only)) continue;
    if (c.ruLayout && !drv.ruLayout) { console.log(`skip ${name}: ${c.name} (${drv.ruLayoutNote})`); continue; }
    if (c.menu && !drv.menuConvert) { console.log(`skip ${name}: ${c.name} (${drv.menuNote})`); continue; }
    try {
      await drv.setStorage({ ...DEFAULTS, ...(c.setup || {}) });
      await drv.front();
      await drv.eval(prepareExpr(c));
      if (log) await drv.eval(LOG_EXPR);
      await sleep(60);
      if (c.menu) await drv.menuConvert();
      for (const step of c.steps.flat()) await drv.key(step);
      await sleep(120);
      const got = await drv.eval(valueExpr(c));
      const ok = got === c.want;
      if (!ok) failed++;
      console.log(`${ok ? 'ok  ' : 'FAIL'} ${name}: ${c.name}${ok ? '' : ` — got ${JSON.stringify(got)}, want ${JSON.stringify(c.want)}`}`);
      if (log) console.log(await drv.eval("window.__frLog.join('\\n')"));
    } catch (e) {
      failed++;
      console.log(`FAIL ${name}: ${c.name} — ${e.message}`);
    }
  }
  await drv.setStorage(DEFAULTS);
  return failed;
}

// ------------------------------------------------------------------ Chrome (CDP over a pipe)
function chromePath() {
  for (const p of [process.env.CHROME_PATH, 'C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe',
    'C:\\Program Files (x86)\\Google\\Chrome\\Application\\chrome.exe', '/usr/bin/google-chrome',
    '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome']) if (p && existsSync(p)) return p;
  return null;
}

async function chrome(url) {
  const exe = chromePath();
  if (!exe) { console.log('skip Chrome: not found (set CHROME_PATH)'); return 0; }
  const profile = mkdtempSync(path.join(os.tmpdir(), 'fr-e2e-chrome-'));
  const proc = spawn(exe, ['--headless=new', '--remote-debugging-pipe', '--enable-unsafe-extension-debugging',
    `--user-data-dir=${profile}`, '--no-first-run', '--no-default-browser-check', '--disable-background-networking',
    '--disable-component-update', '--disable-sync', '--disable-features=Translate,MediaRouter', 'about:blank'],
  { stdio: ['ignore', 'ignore', 'ignore', 'pipe', 'pipe'] });
  const out = proc.stdio[3], inp = proc.stdio[4], dec = new StringDecoder('utf8');
  let id = 0, buf = '';
  const pending = new Map();
  inp.on('data', d => {
    buf += dec.write(d);
    let i;
    while ((i = buf.indexOf('\0')) >= 0) {
      const msg = JSON.parse(buf.slice(0, i));
      buf = buf.slice(i + 1);
      if (msg.id && pending.has(msg.id)) {
        const p = pending.get(msg.id);
        pending.delete(msg.id);
        msg.error ? p.rej(new Error(`${p.method}: ${msg.error.message}`)) : p.res(msg.result);
      }
    }
  });
  const send = (method, params = {}, sessionId) => new Promise((res, rej) => {
    const n = ++id;
    pending.set(n, { res, rej, method });
    out.write(JSON.stringify({ id: n, method, params, ...(sessionId ? { sessionId } : {}) }) + '\0');
    setTimeout(() => { if (pending.delete(n)) rej(new Error(`${method}: timeout`)); }, 20000);
  });
  try {
    const { id: extId } = await send('Extensions.loadUnpacked', { path: path.join(BUILD, 'chrome') });
    const open = async u => {
      const { targetId } = await send('Target.createTarget', { url: u });
      const { sessionId } = await send('Target.attachToTarget', { targetId, flatten: true });
      return { targetId, sessionId };
    };
    const evalIn = async (sessionId, expression) => {
      const r = await send('Runtime.evaluate', { expression, awaitPromise: true, returnByValue: true }, sessionId);
      if (r.exceptionDetails) throw new Error(r.exceptionDetails.exception?.description || r.exceptionDetails.text);
      return r.result.value;
    };
    const extPage = await open(`chrome-extension://${extId}/options.html`);
    const page = await open(url);
    await send('Emulation.setFocusEmulationEnabled', { enabled: true }, page.sessionId);
    for (let i = 0; i < 50 && (await evalIn(page.sessionId, 'document.readyState')) !== 'complete'; i++) await sleep(100);
    await sleep(300);
    let mods = 0;
    const drv = {
      ruLayout: true,
      eval: e => evalIn(page.sessionId, e),
      front: () => send('Target.activateTarget', { targetId: page.targetId }),
      setStorage: s => evalIn(extPage.sessionId, `chrome.storage.local.set(${JSON.stringify(s)}).then(() => true)`).then(() => sleep(60)),
      menuConvert: () => evalIn(extPage.sessionId,
        "chrome.tabs.query({}).then(ts => Promise.all(ts.map(t => chrome.tabs.sendMessage(t.id, {type: 'convertSelection'}, {frameId: 0}).catch(() => 0)))).then(() => true)"),
      async key(s) {
        if (s.down || s.up) {
          const down = !!s.down;
          mods = down ? 8 : 0;
          return send('Input.dispatchKeyEvent', { type: down ? 'rawKeyDown' : 'keyUp', key: 'Shift', code: 'ShiftLeft',
            windowsVirtualKeyCode: 16, location: 1, modifiers: mods }, page.sessionId);
        }
        const m = (s.shift ? 8 : 0) | (s.ctrl ? 2 : 0);
        if (s.shift) await send('Input.dispatchKeyEvent', { type: 'rawKeyDown', key: 'Shift', code: 'ShiftLeft', windowsVirtualKeyCode: 16, location: 1, modifiers: 8 }, page.sessionId);
        if (s.ctrl) await send('Input.dispatchKeyEvent', { type: 'rawKeyDown', key: 'Control', code: 'ControlLeft', windowsVirtualKeyCode: 17, location: 1, modifiers: 2 }, page.sessionId);
        const text = s.key.length === 1 && !s.ctrl ? s.key : undefined;
        const base = { key: s.key, code: s.code, windowsVirtualKeyCode: vk(s.code), modifiers: m };
        await send('Input.dispatchKeyEvent', { type: text ? 'keyDown' : 'rawKeyDown', ...base, ...(text ? { text, unmodifiedText: text } : {}),
          }, page.sessionId);
        await send('Input.dispatchKeyEvent', { type: 'keyUp', ...base }, page.sessionId);
        if (s.ctrl) await send('Input.dispatchKeyEvent', { type: 'keyUp', key: 'Control', code: 'ControlLeft', windowsVirtualKeyCode: 17, location: 1, modifiers: 0 }, page.sessionId);
        if (s.shift) await send('Input.dispatchKeyEvent', { type: 'keyUp', key: 'Shift', code: 'ShiftLeft', windowsVirtualKeyCode: 16, location: 1, modifiers: 0 }, page.sessionId);
      },
    };
    return await runCases('Chrome', drv);
  } finally {
    try { await send('Browser.close'); } catch {}
    await sleep(500);
    await cleanup(proc, [profile]);
  }
}

// ------------------------------------------------------------------ Firefox (WebDriver BiDi)
function firefoxPath() {
  for (const p of [process.env.FIREFOX_PATH, 'C:\\Program Files\\Mozilla Firefox\\firefox.exe',
    'C:\\Program Files (x86)\\Mozilla Firefox\\firefox.exe', '/usr/bin/firefox',
    '/Applications/Firefox.app/Contents/MacOS/firefox']) if (p && existsSync(p)) return p;
  return null;
}

async function firefox(url) {
  const exe = firefoxPath();
  if (!exe) { console.log('skip Firefox: not found (set FIREFOX_PATH)'); return 0; }
  const profile = mkdtempSync(path.join(os.tmpdir(), 'fr-e2e-firefox-'));
  // A fixed internal id, so the extension's own page has a known moz-extension:// address.
  writeFileSync(path.join(profile, 'user.js'),
    `user_pref("extensions.webextensions.uuids", ${JSON.stringify(JSON.stringify({ 'fastrevers@fastrevers.com': FIREFOX_UUID }))});\n`);
  const proc = spawn(exe, ['--headless', '--no-remote', '--profile', profile, '--remote-debugging-port', '0', 'about:blank'],
    { stdio: ['ignore', 'ignore', 'pipe'] });
  let err = '';
  proc.stderr.on('data', d => { err += d; });
  const wsUrl = await new Promise((res, rej) => {
    const t = setTimeout(() => rej(new Error('Firefox did not start BiDi: ' + err.slice(-500))), 30000);
    proc.stderr.on('data', () => {
      const m = /WebDriver BiDi listening on (ws:\/\/\S+)/.exec(err);
      if (m) { clearTimeout(t); res(m[1]); }
    });
  });
  const ws = new WebSocket(wsUrl + '/session');
  await new Promise((res, rej) => { ws.onopen = res; ws.onerror = rej; });
  let id = 0;
  const pending = new Map();
  ws.onmessage = ev => {
    const msg = JSON.parse(ev.data);
    if (msg.id && pending.has(msg.id)) {
      const p = pending.get(msg.id);
      pending.delete(msg.id);
      msg.type === 'error' ? p.rej(new Error(`${p.method}: ${msg.error} ${msg.message}`)) : p.res(msg.result);
    }
  };
  const send = (method, params = {}) => new Promise((res, rej) => {
    const n = ++id;
    pending.set(n, { res, rej, method });
    ws.send(JSON.stringify({ id: n, method, params }));
    setTimeout(() => { if (pending.delete(n)) rej(new Error(`${method}: timeout`)); }, 60000);
  });
  // BiDi may not open moz-extension:// pages, so the test copy of the extension lets the test page embed its
  // exceptions page in a frame; the test sets storage from there. The shipped manifest has no such entry.
  const extDir = mkdtempSync(path.join(os.tmpdir(), 'fr-e2e-ffext-'));
  cpSync(path.join(BUILD, 'firefox'), extDir, { recursive: true });
  const m = JSON.parse(readFileSync(path.join(extDir, 'manifest.json'), 'utf8'));
  m.web_accessible_resources = [{ resources: ['options.html'], matches: ['http://127.0.0.1/*'] }];
  writeFileSync(path.join(extDir, 'manifest.json'), JSON.stringify(m, null, 2));
  try {
    await send('session.new', { capabilities: {} });
    await send('webExtension.install', { extensionData: { type: 'path', path: extDir } });
    const tree = await send('browsingContext.getTree', {});
    const page = tree.contexts[0].context;
    await send('browsingContext.navigate', { context: page, url, wait: 'complete' });
    const evalIn = async (context, expression) => {
      const r = await send('script.evaluate', { expression, target: { context }, awaitPromise: true });
      if (r.type === 'exception') throw new Error(r.exceptionDetails.text);
      return r.result.value;
    };
    await evalIn(page, `new Promise(r => { const f = document.createElement('iframe'); f.id = 'frExt';
      f.src = 'moz-extension://${FIREFOX_UUID}/options.html'; f.onload = () => r(true); setTimeout(() => r(false), 5000);
      document.body.append(f); })`);
    await sleep(300);
    const sub = (await send('browsingContext.getTree', { root: page })).contexts[0].children;
    const extFrame = sub.find(c => c.url.startsWith('moz-extension://'));
    if (!extFrame) throw new Error('the extension page did not load in the frame: ' + JSON.stringify(sub.map(c => c.url)));
    const extPage = extFrame.context;
    // Does a Cyrillic key arrive with its physical code? If not, the Russian-layout cases are skipped.
    const RAW = { ' ': '\uE00D', Backspace: '\uE003', Pause: '\uE00B', Shift: '\uE008', Control: '\uE009' };
    const act = steps => send('input.performActions', { context: page, actions: [{ type: 'key', id: 'kb', actions: steps }] });
    const keyActions = s => {
      if (s.down) return [{ type: 'keyDown', value: RAW.Shift }];
      if (s.up) return [{ type: 'keyUp', value: RAW.Shift }];
      const v = RAW[s.key] || (s.key === ' ' ? RAW[' '] : s.key);
      const a = [{ type: 'keyDown', value: v }, { type: 'keyUp', value: v }];
      if (s.ctrl) return [{ type: 'keyDown', value: RAW.Control }, ...a, { type: 'keyUp', value: RAW.Control }];
      if (s.shift) return [{ type: 'keyDown', value: RAW.Shift }, ...a, { type: 'keyUp', value: RAW.Shift }];
      return a;
    };
    await evalIn(page, `(() => { window.__codes = []; addEventListener('keydown', e => __codes.push(e.code), true);
      document.getElementById('in1').focus(); return true; })()`);
    await act(keyActions({ key: '\u0440' }));
    const codes = await evalIn(page, 'JSON.stringify(window.__codes)');
    const ruLayout = codes === JSON.stringify(['KeyH']);
    const drv = {
      ruLayout,
      ruLayoutNote: `WebDriver BiDi gives the code ${codes} for the Cyrillic р`,
      eval: e => evalIn(page, e),
      front: () => send('browsingContext.activate', { context: page }),
      setStorage: s => evalIn(extPage, `browser.storage.local.set(${JSON.stringify(s)}).then(() => true)`).then(() => sleep(60)),
      // An extension page inside a web page's frame gets no browser.tabs in Firefox: the menu item, which only
      // sends a message to the page, is checked in Chrome and by hand.
      menuNote: 'browser.tabs is not available to the test in Firefox',
      key: s => act(keyActions(s)),
    };
    return await runCases('Firefox', drv);
  } catch (e) {
    if (process.env.FR_E2E_LOG) console.log('Firefox log:\n' + err.slice(-3000));
    throw e;
  } finally {
    try { await send('browser.close'); } catch {}
    try { ws.close(); } catch {}
    await sleep(800);
    await cleanup(proc, [profile, extDir]);
  }
}

// ------------------------------------------------------------------ main
if (!existsSync(path.join(BUILD, 'chrome', 'manifest.json'))) {
  console.log('Build the extension first: node tools/extension/build.mjs');
  process.exit(1);
}
const server = await serve();
const url = `http://127.0.0.1:${server.address().port}/test.html`;
let failed = 0;
try {
  if (which.includes('chrome')) failed += await chrome(url);
  if (which.includes('firefox')) failed += await firefox(url);
} catch (e) {
  console.log('FAIL ' + (e.stack || e));
  failed++;
} finally {
  server.close();
}
console.log(failed ? `${failed} failed` : 'all passed');
process.exit(failed);
