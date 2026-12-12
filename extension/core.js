/* FastRevers — the word detector, a line-by-line JavaScript port of core/ls_core.c.
 * Word lists, letter sets and layout tables come from core-data.js, which the build generates from ls_core.c.
 * tools/extension/test-core.mjs checks that this port decides exactly like the C core.
 * Strings are handled as UTF-16 code units, like ls_char in the C core. */
(function () {
  'use strict';
  const D = globalThis.FR_CORE_DATA;
  const MAXW = 128;

  // ------------------------------------------------------------------ characters
  const lowerCode = u =>
    (u >= 0x41 && u <= 0x5A) || (u >= 0x410 && u <= 0x42F) ? u + 32 : u >= 0x400 && u <= 0x40F ? u + 80 :
    u === 0x490 ? 0x491 : u;
  const upperCode = u =>
    (u >= 0x61 && u <= 0x7A) || (u >= 0x430 && u <= 0x44F) ? u - 32 : u >= 0x450 && u <= 0x45F ? u - 80 :
    u === 0x491 ? 0x490 : u;
  const isLatCode = u => u >= 0x61 && u <= 0x7A;
  const isCyrCode = u => (u >= 0x430 && u <= 0x44F) || u === 0x451;

  function lower(s) {
    let out = '';
    for (let i = 0; i < s.length; i++) out += String.fromCharCode(lowerCode(s.charCodeAt(i)));
    return out;
  }

  function latinWins(s) {
    let lat = 0, cyr = 0;
    for (let i = 0; i < s.length; i++) {
      const c = s.charCodeAt(i);
      if ((c >= 0x41 && c <= 0x5A) || (c >= 0x61 && c <= 0x7A)) lat++;
      else if ((c >= 0x400 && c <= 0x45F) || c === 0x490 || c === 0x491 || (c >= 0x5D0 && c <= 0x5EA)) cyr++;
    }
    return lat >= cyr;
  }

  // ------------------------------------------------------------------ word sets
  // Space-separated words; the empty word is added too (it matters for onsets/codas), as in wset_add_words.
  function words(list) {
    const set = new Set(['']);
    for (const w of list.split(' ')) if (w) set.add(w.slice(0, MAXW));
    return set;
  }
  const COMMON_EN = words(D.COMMON_EN), COMMON_RU = words(D.COMMON_RU);
  const ONSETS = words(D.ONSETS), CODAS = words(D.CODAS), BAD_EN = words(D.BAD_EN);
  // g_sets keeps at most 15 letters of each set.
  const SETS = Object.fromEntries(Object.entries(D.SETS).map(([k, v]) => [k, v.slice(0, 15)]));
  const inSet = (name, c) => c !== '' && SETS[name].includes(c);

  // ------------------------------------------------------------------ Russian rules
  const RU_SOFT = 'ь', RU_HARD = 'ъ', RU_Y = 'ы', RU_J = 'й', RU_JO = 'ё',
        RU_SHCH = 'щ', RU_CH = 'ч', RU_ZH = 'ж', RU_SH = 'ш', RU_TS = 'ц',
        RU_F = 'ф', RU_E = 'э';

  // p — previous letter, c — current one: true when the pair does not occur in Russian.
  function badRu(p, c) {
    const pv = inSet('S_RUV', p);
    if (c === RU_SOFT || c === RU_HARD) return pv || p === RU_J || p === RU_SOFT || p === RU_HARD || p === '-';
    if (p === '-') return false;
    if (p === RU_HARD) return !inSet('S_AFTER_HARD', c);
    if (p === RU_SOFT) return inSet('S_AFTER_SOFT', c);
    if (c === RU_Y) return pv || inSet('S_BEFORE_Y', p);
    if (p === RU_JO) return inSet('S_RUV', c);
    if (p === RU_J) return inSet('S_AFTER_J', c);
    if (c === RU_SHCH) return inSet('S_BEFORE_SHCH', p);
    if (p === RU_SHCH) return !inSet('S_AFTER_SHCH', c);
    if (p === RU_CH) return inSet('S_AFTER_CH', c);
    if (p === RU_ZH) return inSet('S_AFTER_ZH', c);
    if (p === RU_SH) return inSet('S_AFTER_SH', c);
    if (p === RU_TS) return inSet('S_AFTER_TS', c);
    if (p === RU_F) return inSet('S_AFTER_F', c);
    if (p === RU_E) return c === RU_E;
    return false;
  }

  function ruPlausible(w) {
    const n = w.length;
    if (n < 3) return false;
    if (inSet('S_SOFT_HARD_Y', w[0]) || w[n - 1] === RU_HARD) return false;
    let hasV = false, run = 0, p = '', pp = '';
    for (let i = 0; i < n; i++) {
      const c = w[i];
      if (c === '-') {
        if (i === 0 || i === n - 1) return false;
        run = 0;
      } else {
        if (!isCyrCode(c.charCodeAt(0))) return false;
        if (inSet('S_RUV', c)) {
          hasV = true;
          run = 0;
        } else if (c !== RU_SOFT && c !== RU_HARD) {
          if (++run > 5) return false;
        }
        if (i > 0) {
          if (badRu(p, c)) return false;
          if (i > 1 && p === c && pp === c) return false;
        }
      }
      pp = p;
      p = c;
    }
    return hasV;
  }

  // ------------------------------------------------------------------ English rules
  const isEnVowel = c => c === 'a' || c === 'e' || c === 'i' || c === 'o' || c === 'u' || c === 'y';

  function enPlausibleWord(w) {
    const n = w.length;
    if (n <= 0) return false;
    let first = -1, last = -1, run = 0, strong = false;
    for (let i = 0; i < n; i++) {
      const c = w[i];
      if (!isLatCode(w.charCodeAt(i))) return false;
      if (isEnVowel(c)) {
        if (first < 0) first = i;
        last = i;
        run = 0;
        if (c !== 'y') strong = true;
      } else if (++run > 5) {
        return false;
      }
      if (i < n - 1) {
        const d = w[i + 1];
        if (c === 'q' && d !== 'u') return false;
        if (c === 'j' && !isEnVowel(d)) return false;
        if (BAD_EN.has(w.substr(i, 2))) return false;
      } else if (c === 'q' || c === 'j') {
        return false;
      }
    }
    if (!strong) return false;
    return ONSETS.has(w.slice(0, first)) && CODAS.has(w.slice(last + 1));
  }

  // A token like "file.txt" or "don't": split on non-letters.
  function enPlausibleToken(t) {
    const n = t.length;
    let any = false, start = -1;
    for (let i = 0; i <= n; i++) {
      if (i < n && isLatCode(t.charCodeAt(i))) {
        if (start < 0) start = i;
        continue;
      }
      if (start < 0) continue;
      const len = i - start;
      if (enPlausibleWord(t.slice(start, i))) {
        if (len >= 2) any = true;
      } else if (len > 3) {
        return false;
      }
      start = -1;
    }
    return any;
  }

  function trimTo(s, cyr) {
    const ok = u => (cyr ? isCyrCode(u) : isLatCode(u));
    let a = 0, b = s.length - 1;
    while (a <= b && !ok(s.charCodeAt(a))) a++;
    while (b >= a && !ok(s.charCodeAt(b))) b--;
    return s.slice(a, b + 1);
  }

  function allLat(s) {
    if (s.length <= 0) return false;
    for (let i = 0; i < s.length; i++) if (!isLatCode(s.charCodeAt(i))) return false;
    return true;
  }

  // ------------------------------------------------------------------ the decision
  // en, ru: what the same keys give in the English and in the Russian layout; curIsEn: which one was typed.
  // exc: a Set of exception words, lowercase (see parseExceptions).
  function shouldSwitch(enIn, ruIn, curIsEn, exc) {
    if (!enIn.length || !ruIn.length || enIn.length > MAXW || ruIn.length > MAXW) return false;
    const cur = curIsEn ? enIn : ruIn;
    let letters = 0, hasLower = false;
    for (let i = 0; i < cur.length; i++) {
      const c = cur.charCodeAt(i);
      if (c >= 0x30 && c <= 0x39) return false;
      if (upperCode(c) !== lowerCode(c)) {
        letters++;
        if (c !== upperCode(c)) hasLower = true;
      }
    }
    if (letters >= 2 && !hasLower) return false;          // ABBREVIATIONS are left alone

    const en = lower(enIn), ru = lower(ruIn);
    if (exc.has(curIsEn ? en : ru)) return false;
    const ec = trimTo(en, false), rc = trimTo(ru, true);

    if (curIsEn) {
      if (rc.length < 2) return false;
      if (exc.has(ec) || COMMON_EN.has(ec)) return false;
      if (COMMON_RU.has(rc)) return true;
      return ruPlausible(rc) && !enPlausibleToken(ec);
    }
    if (ec.length < 2 || !allLat(ec)) return false;
    if (exc.has(rc) || COMMON_RU.has(rc)) return false;
    if (COMMON_EN.has(ec)) return true;
    return ec.length >= 3 && !ruPlausible(rc) && enPlausibleWord(ec);
  }

  // ------------------------------------------------------------------ exceptions
  // The format of exceptions.txt: one word per line, "@name" lines exclude a program (here: a site), "#" comments.
  function parseExceptions(text) {
    const words = new Set(), sites = new Set();
    let t = text || '';
    if (t.charCodeAt(0) === 0xFEFF) t = t.slice(1);
    for (const raw of t.split('\n')) {
      const line = raw.replace(/^[ \t\r]+|[ \t\r]+$/g, '');
      if (!line || line[0] === '#') continue;
      if (line[0] === '@') {
        const site = lower(line.slice(1)).slice(0, MAXW);
        if (site) sites.add(site);
      } else {
        words.add(lower(line.slice(0, MAXW)));
      }
    }
    return { words, sites };
  }

  // ------------------------------------------------------------------ layouts
  // The standard US and Russian (ЙЦУКЕН) layouts by physical key (KeyboardEvent.code):
  // [US, US+Shift, Russian, Russian+Shift]. The same 74 pairs as TAB_EN/TAB_RU in ls_core.c.
  const KEYS = {
    Backquote: '`~ёЁ', Digit1: '1!1!', Digit2: '2@2"', Digit3: '3#3№', Digit4: '4$4;',
    Digit5: '5%5%', Digit6: '6^6:', Digit7: '7&7?', Digit8: '8*8*', Digit9: '9(9(', Digit0: '0)0)',
    Minus: '-_-_', Equal: '=+=+',
    KeyQ: 'qQйЙ', KeyW: 'wWцЦ', KeyE: 'eEуУ', KeyR: 'rRкК',
    KeyT: 'tTеЕ', KeyY: 'yYнН', KeyU: 'uUгГ', KeyI: 'iIшШ',
    KeyO: 'oOщЩ', KeyP: 'pPзЗ', BracketLeft: '[{хХ', BracketRight: ']}ъЪ',
    Backslash: '\\|\\/',
    KeyA: 'aAфФ', KeyS: 'sSыЫ', KeyD: 'dDвВ', KeyF: 'fFаА',
    KeyG: 'gGпП', KeyH: 'hHрР', KeyJ: 'jJоО', KeyK: 'kKлЛ',
    KeyL: 'lLдД', Semicolon: ';:жЖ', Quote: '\'"эЭ',
    KeyZ: 'zZяЯ', KeyX: 'xXчЧ', KeyC: 'cCсС', KeyV: 'vVмМ',
    KeyB: 'bBиИ', KeyN: 'nNтТ', KeyM: 'mMьЬ',
    Comma: ',<бБ', Period: '.>юЮ', Slash: '/?.,', IntlBackslash: '\\|\\/',
  };
  const isLetter = ch => { const u = ch.charCodeAt(0); return upperCode(u) !== lowerCode(u); };

  // The character a key gives: ru = false for US, true for Russian. CapsLock flips the case of letters only.
  function keyChar(code, shift, caps, ru) {
    const k = KEYS[code];
    if (!k) return null;
    const base = k[ru ? 2 : 0], shifted = k[ru ? 3 : 1];
    if (caps && isLetter(base)) return shift ? base : shifted;
    return shift ? shifted : base;
  }

  // keys: [{code, shift, caps}], a "Space" code gives ' '.
  function render(keys, ru) {
    let s = '';
    for (const k of keys) s += k.code === 'Space' ? ' ' : keyChar(k.code, k.shift, k.caps, ru);
    return s;
  }

  // Converts selected text, like ls_map_text with the TAB_EN/TAB_RU pairs: to Russian when Latin letters win.
  const TAB_EN = D.TAB_EN, TAB_RU = D.TAB_RU;
  function pairMap(from, to) {
    const m = new Map();
    for (let i = 0; i < from.length && i < to.length; i++) if (!m.has(from[i])) m.set(from[i], to[i]);
    return m;
  }
  const EN_TO_RU = pairMap(TAB_EN, TAB_RU), RU_TO_EN = pairMap(TAB_RU, TAB_EN);
  function mapText(s, toRu) {
    const m = toRu ? EN_TO_RU : RU_TO_EN;
    let out = '';
    for (const ch of s) out += m.has(ch) ? m.get(ch) : ch;
    return out;
  }
  function convertText(s) { return mapText(s, latinWins(s)); }

  globalThis.FRCore = {
    MAXW, shouldSwitch, parseExceptions, lower, latinWins, mapText, convertText, keyChar, render, KEYS,
    isLatCode, isCyrCode, COMMON_EN, COMMON_RU,
  };
})();
