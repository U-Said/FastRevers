/* FastRevers for browsers — the part that runs in web pages.
 * Works like the FastRevers program (windows/main.cpp): it keeps the keys of the current word (physical keys,
 * KeyboardEvent.code, like scan codes in the program), asks the detector on Space and retypes the word in the
 * other layout when it was typed in the wrong one. Pause or double Shift fixes the last word by hand, and right
 * after an automatic fix undoes it and remembers the word as an exception; Shift+Pause fixes the selected text.
 * Differences from the program: the system layout cannot be switched from a browser, so after a fix the next
 * one-letter word typed in the same wrong layout is fixed too ("sticky" mode); selected text is read from the
 * field directly, the clipboard is not used. Nothing is sent anywhere: there is no network code. */
(() => {
  'use strict';
  if (globalThis.__fastRevers) return;
  globalThis.__fastRevers = true;

  const api = globalThis.browser ?? globalThis.chrome;
  const C = globalThis.FRCore;
  const MAX_KEYS = 100;           // the program keeps at most 100 keys of a word
  const TAP_MAX_HOLD = 400;       // ms, like kTapMaxHold
  const DOUBLE_TAP_GAP = 400;     // ms, like kDoubleTapGap
  const RU_ONE = new Set(['а', 'в', 'и', 'к', 'о', 'с', 'у', 'я']); // а в и к о с у я
  const EN_ONE = new Set(['a', 'i']);

  // ------------------------------------------------------------------ settings
  let opts = { auto: true, doubleShift: true };
  let exc = C.parseExceptions('');
  const host = (() => {
    try {
      const o = self.origin;   // about:blank and srcdoc frames inherit the page's origin
      return (o && o !== 'null' ? new URL(o).hostname : location.hostname).toLowerCase();
    } catch {
      return location.hostname.toLowerCase();
    }
  })();
  const siteOff = () => {
    for (const s of exc.sites) if (host === s || host.endsWith('.' + s)) return true;
    return false;
  };

  function applySettings(s) {
    if ('auto' in s) opts.auto = s.auto !== false;
    if ('doubleShift' in s) opts.doubleShift = s.doubleShift !== false;
    if ('exceptions' in s) exc = C.parseExceptions(s.exceptions || '');
  }
  api.storage.local.get({ auto: true, doubleShift: true, exceptions: '' }).then(applySettings, () => {});
  api.storage.onChanged.addListener((changes, area) => {
    if (area !== 'local') return;
    const s = {};
    for (const k of ['auto', 'doubleShift', 'exceptions']) if (k in changes) s[k] = changes[k].newValue;
    applySettings(s);
  });

  // Adds the word to the exceptions (as typed, lowercase), like AddException in the program.
  function learn(word) {
    if (!word || word.length > C.MAXW || exc.words.has(word)) return;
    exc.words.add(word);
    api.storage.local.get({ exceptions: '' }).then(({ exceptions }) => {
      if (C.parseExceptions(exceptions).words.has(word)) return;
      const text = exceptions && !exceptions.endsWith('\n') ? exceptions + '\n' : exceptions;
      return api.storage.local.set({ exceptions: text + word + '\n' });
    }).catch(() => {});
  }

  // ------------------------------------------------------------------ editable fields
  const TEXT_INPUTS = new Set(['text', 'search', 'url', 'tel']);

  // The field a key goes to, or null: password fields, read-only fields and terminals on web pages are left alone.
  function fieldOf(node) {
    let t = node;
    if (t && t.nodeType === 3) t = t.parentElement;
    if (!t || t.nodeType !== 1) return null;
    if (t.closest('.xterm, .terminal-wrapper')) return null;
    if (t.tagName === 'TEXTAREA') return t.readOnly || t.disabled ? null : t;
    if (t.tagName === 'INPUT') {
      const type = (t.getAttribute('type') || 'text').toLowerCase();
      return TEXT_INPUTS.has(type) && !t.readOnly && !t.disabled ? t : null;
    }
    if (t.isContentEditable) {
      while (t.parentElement && t.parentElement.isContentEditable) t = t.parentElement;
      return t;
    }
    return null;
  }
  const fieldOfEvent = e => fieldOf(e.composedPath ? e.composedPath()[0] : e.target);

  function focusedField() {
    let a = document.activeElement;
    while (a && a.shadowRoot && a.shadowRoot.activeElement) a = a.shadowRoot.activeElement;
    if (a && a.tagName === 'IFRAME') return null;     // the frame's own script handles it
    return fieldOf(a);
  }

  const isPlain = f => f.tagName === 'INPUT' || f.tagName === 'TEXTAREA';
  function selectionFor(f) {
    const root = f.getRootNode();
    return (root && root !== document && typeof root.getSelection === 'function' ? root.getSelection() : null) ||
      document.getSelection();
  }
  const norm = s => s.replace(/ /g, ' ');

  // One edit through the browser's own editing, so that sites (React, Vue…) see the change.
  function insertText(text) {
    try {
      return document.execCommand('insertText', false, text);
    } catch {
      return false;
    }
  }
  // The fallback for an input or textarea where execCommand is not available.
  function setText(f, text, from, to) {
    f.setRangeText(text, from, to, 'end');
    f.dispatchEvent(new InputEvent('input', { bubbles: true, inputType: 'insertReplacementText', data: text }));
  }

  // Replaces `expected`, which must stand right before the caret, with `text` as one edit.
  // Returns false and changes nothing if the field does not hold exactly that text before the caret:
  // in editors that keep text their own way (Google Docs and the like) the word is simply not fixed.
  function replaceBefore(f, expected, text) {
    if (isPlain(f)) {
      const pos = f.selectionStart;
      if (pos == null || pos !== f.selectionEnd || pos < expected.length) return false;
      const from = pos - expected.length;
      if (f.value.slice(from, pos) !== expected) return false;
      f.setSelectionRange(from, pos);
      if (!insertText(text)) setText(f, text, from, pos);
      return true;
    }
    const sel = selectionFor(f);
    if (!sel || !sel.rangeCount || !sel.isCollapsed || typeof sel.modify !== 'function') return false;
    for (let i = 0; i < expected.length; i++) sel.modify('extend', 'backward', 'character');
    if (norm(sel.toString()) !== expected || !f.contains(sel.anchorNode)) {
      sel.collapseToEnd();
      return false;
    }
    if (!insertText(text)) {
      sel.collapseToEnd();
      return false;
    }
    return true;
  }

  // ------------------------------------------------------------------ the current word
  let field = null;        // the field the word is typed in
  let buf = [];            // keys: {code, shift, caps, key}; a Space is {code: 'Space', key: ' '}
  let bufLayout = null;    // after our own fix: the layout the word is shown in ('en' or 'ru')
  let lastAuto = null;     // the last automatic fix, as typed and lowercase (for undo + learning)
  let sticky = null;       // {field, typedEn}: a word was just fixed here, the system layout is still the wrong one

  function resetWord() {
    buf = [];
    bufLayout = null;
    lastAuto = null;
  }
  function resetAll() {
    resetWord();
    sticky = null;
    field = null;
    cancelTaps();
  }

  // Which layout a key's character came from: 'en', 'ru', 'both' (the same in both) or null (another layout).
  function keyLayout(k) {
    const en = C.keyChar(k.code, k.shift, k.caps, false), ru = C.keyChar(k.code, k.shift, k.caps, true);
    if (k.key === en && k.key === ru) return 'both';
    if (k.key === en) return 'en';
    if (k.key === ru) return 'ru';
    return null;
  }
  // The layout the word was typed in, or null when it is unclear (digits only, or a layout other than US/Russian).
  function wordLayout(keys) {
    let en = true, ru = true;
    for (const k of keys) {
      if (k.code === 'Space') continue;
      const l = keyLayout(k);
      if (l !== 'both') { en = en && l === 'en'; ru = ru && l === 'ru'; }
    }
    return en && !ru ? 'en' : ru && !en ? 'ru' : null;
  }

  // What the field should show for the kept keys: as typed, or in the other layout after our own fix.
  const shownText = () => (bufLayout ? C.render(buf, bufLayout === 'ru') : buf.map(k => k.key).join(''));

  // The n characters right before the caret, or null when they cannot be read cheaply.
  function textBeforeCaret(f, n) {
    if (isPlain(f)) {
      const pos = f.selectionStart;
      if (pos == null || pos !== f.selectionEnd) return null;
      return f.value.slice(Math.max(0, pos - n), pos);
    }
    const sel = selectionFor(f);
    if (!sel || !sel.rangeCount || !sel.isCollapsed) return null;
    const node = sel.focusNode;
    if (!node || node.nodeType !== 3 || sel.focusOffset < n) return null;
    return norm(node.data.slice(sel.focusOffset - n, sel.focusOffset));
  }

  // False when the page changed the text by itself (cleared the field, autocomplete…): the kept keys are stale.
  function inSync() {
    if (!buf.length || !field) return true;
    const shown = shownText(), before = textBeforeCaret(field, shown.length);
    return before === null || before === shown;
  }

  // Right after a fix the next one-letter word typed in the same wrong layout is fixed too: d → в, f → а, ф → a.
  function stickyOneLetter(en, ru, typedEn) {
    if (!sticky || sticky.field !== field || sticky.typedEn !== typedEn) return false;
    const cur = typedEn ? en : ru, alt = typedEn ? ru : en;
    if (/[0-9]/.test(cur) || exc.words.has(C.lower(cur))) return false;
    const letters = (s, lat) => [...C.lower(s)].filter(ch => (lat ? C.isLatCode : C.isCyrCode)(ch.charCodeAt(0)));
    const a = letters(cur, typedEn), b = letters(alt, !typedEn);
    return a.length === 1 && b.length === 1 && (typedEn ? RU_ONE : EN_ONE).has(b[0]);
  }

  // Space after a word: fix it if it was typed in the wrong layout. True when fixed (the Space is then part of it).
  function tryAuto() {
    if (!opts.auto || siteOff() || !field) return false;
    const layout = wordLayout(buf);
    if (!layout) return false;
    const typedEn = layout === 'en';
    const en = C.render(buf, false), ru = C.render(buf, true);
    let fix = C.shouldSwitch(en, ru, typedEn, exc.words);
    if (!fix && stickyOneLetter(en, ru, typedEn)) fix = true;
    if (!fix) {
      sticky = null;
      return false;
    }
    const typed = typedEn ? en : ru, alt = typedEn ? ru : en;
    if (!replaceBefore(field, typed, alt + ' ')) return false;
    buf.push({ code: 'Space', key: ' ' });
    bufLayout = typedEn ? 'ru' : 'en';
    lastAuto = C.lower(typed);
    sticky = { field, typedEn };
    return true;
  }

  // Pause or double Shift: the last word into the other layout; right after an automatic fix this is the undo,
  // and the word is remembered as an exception. With no word, the selected text is fixed.
  function manualConvert(f) {
    if (!f) return false;
    if (f !== field || !buf.some(k => k.code !== 'Space')) return convertSelection(f);
    const cur = bufLayout || wordLayout(buf);
    if (!cur) return false;
    const next = cur === 'ru' ? 'en' : 'ru';
    const shown = C.render(buf, cur === 'ru'), text = C.render(buf, next === 'ru');
    if (!replaceBefore(f, shown, text)) return false;
    bufLayout = next;
    if (lastAuto) learn(lastAuto);
    lastAuto = null;
    sticky = null;
    return true;
  }

  // Shift+Pause or the context menu: the selected text into the other layout (to Russian when Latin letters win).
  function convertSelection(f) {
    if (!f) return false;
    resetWord();
    if (isPlain(f)) {
      const s = f.selectionStart, e = f.selectionEnd;
      if (s == null || s === e) return false;
      const text = f.value.slice(s, e), out = C.convertText(text);
      if (out === text) return false;
      f.setSelectionRange(s, e);
      if (!insertText(out)) setText(f, out, s, e);
      f.setSelectionRange(s, s + out.length);
      return true;
    }
    const sel = selectionFor(f);
    if (!sel || !sel.rangeCount || sel.isCollapsed) return false;
    const text = sel.toString(), out = C.convertText(text);
    if (out === text) return false;
    return insertText(out);
  }

  // ------------------------------------------------------------------ double Shift
  let shiftDown = null;     // {code, at}
  let firstTapUp = 0;
  function cancelTaps() {
    shiftDown = null;
    firstTapUp = 0;
  }

  // ------------------------------------------------------------------ keys
  function onKeyDown(e) {
    if (!e.isTrusted) return;
    if (e.isComposing || e.keyCode === 229) {   // an input method (IME) is composing text
      resetWord();
      return;
    }
    const key = e.key, code = e.code;
    if (key === 'Shift') {
      if (e.repeat) return;
      if (shiftDown || e.ctrlKey || e.altKey || e.metaKey) cancelTaps();
      else shiftDown = { code, at: performance.now() };
      return;
    }
    cancelTaps();
    if (key === 'CapsLock' || key === 'Control' || key === 'Alt' || key === 'AltGraph' || key === 'Meta' || key === 'OS')
      return;

    const f = fieldOfEvent(e);
    if (code === 'Pause' && !e.ctrlKey && !e.altKey && !e.metaKey) {
      if (!f) return;
      e.preventDefault();
      e.stopImmediatePropagation();
      if (e.shiftKey) convertSelection(f);
      else manualConvert(f);
      return;
    }
    // No field, or a site the user switched off: no keys are kept. The selection can still be fixed by hand.
    if (!f || siteOff()) {
      resetAll();
      return;
    }
    if (f !== field) {
      resetWord();
      sticky = null;
      field = f;
    }
    if (e.ctrlKey || e.altKey || e.metaKey) {      // shortcuts, AltGr
      resetWord();
      return;
    }
    if (!inSync()) resetWord();
    if (key === 'Backspace') {
      buf.pop();
      lastAuto = null;
      return;
    }
    if (code === 'Space' && key === ' ') {
      if (!buf.length) return;
      if (buf[buf.length - 1].code !== 'Space' && tryAuto()) {
        e.preventDefault();
        e.stopImmediatePropagation();
        return;
      }
      buf.push({ code: 'Space', key: ' ' });
      return;
    }
    if (C.KEYS[code] && key.length === 1) {
      const k = { code, shift: e.shiftKey, caps: e.getModifierState('CapsLock'), key };
      const prev = wordLayout(buf), now = keyLayout(k);
      // A new word starts after a Space; a full buffer or a layout switch in the middle of a word starts over.
      if ((buf.length && buf[buf.length - 1].code === 'Space') || buf.length >= MAX_KEYS ||
          (prev && now && now !== 'both' && now !== prev))
        buf = [];
      lastAuto = null;
      bufLayout = null;
      buf.push(k);
      return;
    }
    resetWord();     // Enter, Tab, arrows, Esc, Delete, Home/End, F-keys, numpad, dead keys
  }

  function onKeyUp(e) {
    if (!e.isTrusted || e.key !== 'Shift') return;
    const d = shiftDown;
    shiftDown = null;
    if (!d || d.code !== e.code) return;
    const now = performance.now();
    if (now - d.at > TAP_MAX_HOLD) {
      firstTapUp = 0;
      return;
    }
    if (firstTapUp && now - firstTapUp <= DOUBLE_TAP_GAP) {
      firstTapUp = 0;
      if (opts.doubleShift) manualConvert(focusedField());
    } else {
      firstTapUp = now;
    }
  }

  addEventListener('keydown', onKeyDown, true);
  addEventListener('keyup', onKeyUp, true);
  addEventListener('mousedown', resetAll, true);
  addEventListener('blur', e => { if (e.target === window) resetAll(); }, true);
  addEventListener('focusin', e => { if (fieldOfEvent(e) !== field) resetAll(); }, true);
  addEventListener('compositionstart', resetWord, true);

  // The context menu item and the popup.
  api.runtime.onMessage.addListener((msg, sender, reply) => {
    if (!msg) return;
    if (msg.type === 'convertSelection') {
      convertSelection(focusedField());
    } else if (msg.type === 'host' && window === window.top) {
      reply({ host });
    }
  });
})();
