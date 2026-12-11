// Store screenshots 1280×800 of the built extension, in Russian and English:
//   node tools/extension/build.mjs && node tools/extension/shots.mjs
// Everything shown is the real extension: the words are typed as key presses and fixed by it, the popup and
// the exceptions page are its own pages. A throw-away Chrome profile; the page is served as example.com locally.
// Output: build/extension/screenshots/<ru|en>-<1..3>.png
import { spawn } from 'node:child_process';
import { StringDecoder } from 'node:string_decoder';
import { readFileSync, mkdtempSync, rmSync, writeFileSync, mkdirSync, existsSync } from 'node:fs';
import http from 'node:http';
import os from 'node:os';
import path from 'node:path';
import vm from 'node:vm';
import { ROOT, EXT_SRC, parseCore } from './lib.mjs';

const BUILD = path.join(ROOT, 'build', 'extension');
const OUT = path.join(BUILD, 'screenshots');
const sleep = ms => new Promise(r => setTimeout(r, ms));

const ctx = vm.createContext({ FR_CORE_DATA: parseCore() });
ctx.globalThis = ctx;
vm.runInContext(readFileSync(path.join(EXT_SRC, 'core.js'), 'utf8'), ctx);
const KEYS = ctx.FRCore.KEYS;
// Keys that give `text` in the other layout, typed in `layout` ('en' or 'ru').
function wrongLayout(text, layout) {
  const typed = layout === 'ru' ? 2 : 0, want = layout === 'ru' ? 0 : 2;
  return [...text].map(ch => {
    if (ch === ' ') return { key: ' ', code: 'Space' };
    const hit = Object.entries(KEYS).find(([, k]) => k[want] === ch || k[want + 1] === ch);
    if (!hit) throw new Error(`no key for ${ch}`);
    const shift = hit[1][want] !== ch;
    return { key: hit[1][typed + (shift ? 1 : 0)], code: hit[0], shift };
  });
}
const VK = { Space: 32, Backquote: 192, Minus: 189, Equal: 187, BracketLeft: 219, BracketRight: 221, Backslash: 220,
  Semicolon: 186, Quote: 222, Comma: 188, Period: 190, Slash: 191 };
const vk = c => VK[c] ?? (c.startsWith('Key') ? c.charCodeAt(3) : c.startsWith('Digit') ? c.charCodeAt(5) : 0);

const TEXT = {
  ru: {
    layout: 'en', phrase: 'Привет, как дела? Завтра встречаемся в шесть ',
    toL: 'Кому', to: 'Анна', subjL: 'Тема', subj: 'Встреча', send: 'Отправить',
    exceptions: '# Исключения FastRevers. Одно слово в строке — оно не будет автоисправляться.\n# Строка вида @example.com отключает автопереключение на этом сайте.\nvjcrdf\nckjy\n@docs.example.org\n',
    shots: [
      { h: 'Набрали <em>не в той раскладке?</em>', sub: 'Нажмите пробел — FastRevers исправит слово сам. Pause или двойной Shift сразу после этого отменят исправление.',
        wasLabel: 'набрано', nowLabel: 'в поле' },
      { h: 'Всё <em>в одном окне</em>', sub: 'Автопереключение, двойной Shift, отключение на текущем сайте и список исключений. Настройки хранятся только в этом браузере.' },
      { h: 'Исключения — <em>простой список</em>', sub: 'Отменённое исправление запоминается само. Строка @сайт выключает автоисправление на этом сайте.' },
    ],
  },
  en: {
    layout: 'ru', phrase: 'Thanks, see you tomorrow at the station ',
    toL: 'To', to: 'Anna', subjL: 'Subject', subj: 'Meeting', send: 'Send',
    exceptions: '# FastRevers exceptions. One word per line: it will not be fixed automatically.\n# A line like @example.com turns auto-switching off on that site.\nvjcrdf\nckjy\n@docs.example.org\n',
    shots: [
      { h: 'Typed in <em>the wrong layout?</em>', sub: 'Press Space and FastRevers fixes the word. Pause or double Shift right after it undoes the fix.',
        wasLabel: 'typed', nowLabel: 'in the field' },
      { h: 'All in <em>one place</em>', sub: 'Auto-switching, double Shift, turning it off on the current site and the exceptions list. Settings stay in this browser.' },
      { h: 'Exceptions are <em>a plain list</em>', sub: 'An undone fix is remembered by itself. A line @site turns auto-fixing off on that site.' },
    ],
  },
};

function serve() {
  const page = readFileSync(path.join(ROOT, 'tools', 'extension', 'shots.html'));
  const icon = readFileSync(path.join(EXT_SRC, 'icons', 'fr-48.png'));
  const server = http.createServer((req, res) => {
    const png = req.url === '/icon.png';
    res.writeHead(200, { 'content-type': png ? 'image/png' : 'text/html; charset=utf-8' });
    res.end(png ? icon : page);
  });
  return new Promise(r => server.listen(0, '127.0.0.1', () => r(server)));
}

function chromePath() {
  for (const p of [process.env.CHROME_PATH, 'C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe',
    'C:\\Program Files (x86)\\Google\\Chrome\\Application\\chrome.exe']) if (p && existsSync(p)) return p;
  throw new Error('Chrome not found (set CHROME_PATH)');
}

async function run(lang, port) {
  const T = TEXT[lang];
  const profile = mkdtempSync(path.join(os.tmpdir(), 'fr-shots-'));
  const proc = spawn(chromePath(), ['--headless=new', '--remote-debugging-pipe', '--enable-unsafe-extension-debugging',
    `--user-data-dir=${profile}`, `--lang=${lang === 'ru' ? 'ru' : 'en-US'}`, '--host-resolver-rules=MAP example.com 127.0.0.1',
    '--no-first-run', '--no-default-browser-check', '--disable-background-networking', '--disable-component-update',
    '--disable-sync', '--disable-features=Translate,MediaRouter', '--hide-scrollbars', 'about:blank'],
  { stdio: ['ignore', 'ignore', 'ignore', 'pipe', 'pipe'], env: { ...process.env, LANGUAGE: lang } });
  const out = proc.stdio[3], inp = proc.stdio[4], dec = new StringDecoder('utf8');
  let id = 0, buf = '';
  const pending = new Map();
  inp.on('data', d => {
    buf += dec.write(d);
    let i;
    while ((i = buf.indexOf('\0')) >= 0) {
      const msg = JSON.parse(buf.slice(0, i));
      buf = buf.slice(i + 1);
      const p = msg.id && pending.get(msg.id);
      if (p) { pending.delete(msg.id); msg.error ? p.rej(new Error(`${p.method}: ${msg.error.message}`)) : p.res(msg.result); }
    }
  });
  const send = (method, params = {}, sessionId) => new Promise((res, rej) => {
    const n = ++id;
    pending.set(n, { res, rej, method });
    out.write(JSON.stringify({ id: n, method, params, ...(sessionId ? { sessionId } : {}) }) + '\0');
    setTimeout(() => { if (pending.delete(n)) rej(new Error(`${method}: timeout`)); }, 20000);
  });
  const evalIn = async (s, expression) => {
    const r = await send('Runtime.evaluate', { expression, awaitPromise: true, returnByValue: true }, s);
    if (r.exceptionDetails) throw new Error(r.exceptionDetails.exception?.description || r.exceptionDetails.text);
    return r.result.value;
  };
  const open = async (url, w, h, before) => {
    const { targetId } = await send('Target.createTarget', { url: 'about:blank' });
    const { sessionId } = await send('Target.attachToTarget', { targetId, flatten: true });
    await send('Emulation.setDeviceMetricsOverride', { width: w, height: h, deviceScaleFactor: 1, mobile: false }, sessionId);
    await send('Emulation.setEmulatedMedia', { features: [{ name: 'prefers-color-scheme', value: 'light' }] }, sessionId);
    await send('Page.enable', {}, sessionId);
    if (before) await send('Page.addScriptToEvaluateOnNewDocument', { source: before }, sessionId);
    await send('Page.navigate', { url }, sessionId);
    for (let i = 0; i < 50 && (await evalIn(sessionId, 'document.readyState')) !== 'complete'; i++) await sleep(100);
    await sleep(400);
    tabs.set(sessionId, targetId);
    return { targetId, sessionId };
  };
  const tabs = new Map();
  const shoot = async (s, file, clip) => {
    await send('Target.activateTarget', { targetId: tabs.get(s) });
    await sleep(150);
    const { data } = await send('Page.captureScreenshot', { format: 'png', ...(clip ? { clip: { ...clip, scale: 1 } } : {}) }, s);
    if (file) writeFileSync(path.join(OUT, file), Buffer.from(data, 'base64'));
    return 'data:image/png;base64,' + data;
  };
  try {
    const { id: extId } = await send('Extensions.loadUnpacked', { path: path.join(BUILD, 'chrome') });
    const ext = `chrome-extension://${extId}`;
    const bg = await open(`${ext}/options.html`, 800, 600);
    await evalIn(bg.sessionId, `chrome.storage.local.set(${JSON.stringify({ auto: true, doubleShift: true, exceptions: T.exceptions })}).then(() => true)`);

    // 1: the words are typed in the wrong layout and fixed by the extension.
    const stage = await open(`http://example.com:${port}/`, 1280, 800);
    await send('Emulation.setFocusEmulationEnabled', { enabled: true }, stage.sessionId);
    const base = { toL: T.toL, to: T.to, subjL: T.subjL, subj: T.subj, send: T.send };
    await evalIn(stage.sessionId, `setup(${JSON.stringify({ ...base, ...T.shots[0], text: '' })}) && (document.getElementById('ta').focus(), true)`);
    const keys = wrongLayout(T.phrase, T.layout);
    const typed = keys.map(k => k.key).join('').trimEnd();
    for (const k of keys) {
      const mods = k.shift ? 8 : 0;
      if (k.shift) await send('Input.dispatchKeyEvent', { type: 'rawKeyDown', key: 'Shift', code: 'ShiftLeft', windowsVirtualKeyCode: 16, modifiers: 8 }, stage.sessionId);
      const b = { key: k.key, code: k.code, windowsVirtualKeyCode: vk(k.code), modifiers: mods };
      await send('Input.dispatchKeyEvent', { type: 'keyDown', ...b, text: k.key, unmodifiedText: k.key }, stage.sessionId);
      await send('Input.dispatchKeyEvent', { type: 'keyUp', ...b }, stage.sessionId);
      if (k.shift) await send('Input.dispatchKeyEvent', { type: 'keyUp', key: 'Shift', code: 'ShiftLeft', windowsVirtualKeyCode: 16, modifiers: 0 }, stage.sessionId);
    }
    await sleep(300);
    const got = await evalIn(stage.sessionId, "document.getElementById('ta').value");
    if (got !== T.phrase) throw new Error(`${lang}: the field has ${JSON.stringify(got)}, want ${JSON.stringify(T.phrase)}`);
    await evalIn(stage.sessionId, `setup(${JSON.stringify({ was: typed, now: T.phrase.trimEnd() })})`);
    await shoot(stage.sessionId, `${lang}-1.png`);

    // 2: the popup, opened over this page (its tab query is pointed at the example.com tab).
    const popup = await open(`${ext}/popup.html`, 330, 700,
      `{ const q = chrome.tabs.query.bind(chrome.tabs);
        chrome.tabs.query = async () => { for (const t of await q({})) {
          const r = await chrome.tabs.sendMessage(t.id, { type: 'host' }, { frameId: 0 }).catch(() => null);
          if (r && r.host === 'example.com') return [t]; } return []; }; }`);
    await sleep(300);
    const h = await evalIn(popup.sessionId, 'Math.ceil(document.documentElement.getBoundingClientRect().height)');
    const popupPng = await shoot(popup.sessionId, null, { x: 0, y: 0, width: 330, height: h });
    await evalIn(stage.sessionId, `(document.activeElement.blur(), setup(${JSON.stringify({ ...T.shots[1], was: '', shot: popupPng, shotClass: 'popup' })}))`);
    await sleep(200);
    await shoot(stage.sessionId, `${lang}-2.png`);

    // 3: the exceptions page in the window.
    const opts = await open(`${ext}/options.html`, 686, 550);
    // The field is resizable; a lower one leaves room for the links under it.
    await evalIn(opts.sessionId, "(document.getElementById('exceptions').style.minHeight = '250px', true)");
    const optsPng = await shoot(opts.sessionId, null, { x: 0, y: 0, width: 686, height: 550 });
    await evalIn(stage.sessionId, `setup(${JSON.stringify({ ...T.shots[2], url: 'FastRevers', shot: optsPng, shotClass: 'full' })})`);
    await sleep(200);
    await shoot(stage.sessionId, `${lang}-3.png`);
    console.log(`${lang}: typed ${JSON.stringify(typed)} → ${JSON.stringify(got)}; popup ${h}px`);
  } finally {
    try { await send('Browser.close'); } catch {}
    await sleep(500);
    if (proc.exitCode === null) spawn('taskkill', ['/PID', String(proc.pid), '/T', '/F'], { stdio: 'ignore' });
    for (let i = 0; i < 30; i++) { try { rmSync(profile, { recursive: true, force: true }); break; } catch { await sleep(500); } }
  }
}

mkdirSync(OUT, { recursive: true });
const server = await serve();
try {
  for (const lang of ['ru', 'en']) await run(lang, server.address().port);
} finally {
  server.close();
}
