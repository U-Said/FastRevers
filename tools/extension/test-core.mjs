// Checks the extension's JavaScript detector (extension/core.js) against the C core.
//   node tools/extension/test-core.mjs [path\to\coretest.exe]
// 1. The 38 self-test cases of ls_core.c.
// 2. The key table in core.js gives exactly the TAB_EN/TAB_RU pairs of ls_core.c.
// 3. If coretest is given: the same decision as `coretest --decide` on every listed word and on tens of
//    thousands of generated ones, with and without an exceptions file.
// Exit code: the number of failed checks.
import { readFileSync, writeFileSync, mkdtempSync, rmSync } from 'node:fs';
import { spawnSync } from 'node:child_process';
import os from 'node:os';
import path from 'node:path';
import vm from 'node:vm';
import { parseCore, EXT_SRC } from './lib.mjs';

const data = parseCore();
const ctx = vm.createContext({ FR_CORE_DATA: data });
ctx.globalThis = ctx;
vm.runInContext(readFileSync(path.join(EXT_SRC, 'core.js'), 'utf8'), ctx, { filename: 'core.js' });
const C = ctx.FRCore;
let failed = 0;
const fail = msg => { failed++; console.log('FAIL ' + msg); };

// 1. Self-test cases.
let ok = 0;
for (const [typed, curIsEn, expect] of data.CASES) {
  const alt = C.mapText(typed, !!curIsEn);
  const got = curIsEn ? C.shouldSwitch(typed, alt, true, new Set()) : C.shouldSwitch(alt, typed, false, new Set());
  if (got !== !!expect) fail(`self-test ${typed} -> ${alt}: ${got ? 'switch' : 'keep'}`); else ok++;
}
console.log(`self-test: ${ok}/${data.CASES.length}`);

// 2. Key table vs TAB_EN/TAB_RU.
{
  const pairs = new Map();
  for (const k of Object.values(C.KEYS))
    for (const s of [0, 1]) if (k[s] !== k[2 + s] && !pairs.has(k[s])) pairs.set(k[s], k[2 + s]);
  const tab = new Map();
  for (let i = 0; i < data.TAB_EN.length; i++) if (!tab.has(data.TAB_EN[i])) tab.set(data.TAB_EN[i], data.TAB_RU[i]);
  let bad = 0;
  for (const [e, r] of tab) if (pairs.get(e) !== r) { bad++; fail(`key table: ${e} -> ${pairs.get(e)}, ls_core.c says ${r}`); }
  for (const [e, r] of pairs) if (tab.get(e) !== r) { bad++; fail(`key table has an extra pair ${e} -> ${r}`); }
  console.log(`key table: ${tab.size} pairs, ${bad} differences`);
}

// 3. Parity with the C core.
const coretest = process.argv[2];
if (!coretest) {
  console.log('parity: skipped (pass the path to coretest.exe)');
} else {
  // A deterministic generator, so a failure can be reproduced.
  let seed = 20261210;
  const rnd = n => { seed = (seed * 1103515245 + 12345) & 0x7fffffff; return seed % n; };
  const pick = a => a[rnd(a.length)];

  const lines = [];
  const add = (en, ru) => { lines.push(['E', en, ru], ['R', en, ru]); };
  const fromEn = w => add(w, C.mapText(w, true));
  const fromRu = w => add(C.mapText(w, false), w);
  const variants = w => [w, w[0].toUpperCase() + w.slice(1), w.toUpperCase(), w + ',', w + '?', '"' + w + '"'];

  for (const w of C.COMMON_EN) if (w) variants(w).forEach(fromEn);
  for (const w of C.COMMON_RU) if (w) variants(w).forEach(fromRu);
  for (const [typed, curIsEn] of data.CASES) (curIsEn ? fromEn : fromRu)(typed);

  // Random key sequences: mostly letters, some punctuation keys, digits now and then, Shift and CapsLock.
  const codes = Object.keys(C.KEYS);
  const letterCodes = codes.filter(c => c.startsWith('Key'));
  for (let i = 0; i < 40000; i++) {
    const n = 1 + rnd(12), caps = rnd(20) === 0, keys = [];
    for (let j = 0; j < n; j++) {
      const r = rnd(100);
      keys.push({ code: r < 80 ? pick(letterCodes) : pick(codes), shift: rnd(10) === 0, caps });
    }
    add(C.render(keys, false), C.render(keys, true));
  }

  // Pronounceable pseudo-words, so the spelling rules are exercised, not just rejected.
  const ruV = 'аеёиоуыэюя', ruC = 'бвгджзйклмнпрстфхцчшщьъ', enV = 'aeiouy', enC = 'bcdfghjklmnpqrstvwxz';
  const syll = (v, c) => { let s = ''; const k = 1 + rnd(4); for (let j = 0; j < k; j++) s += (rnd(3) ? pick(c) : '') + (rnd(4) ? pick(c) : '') + pick(v) + (rnd(3) ? '' : pick(c)); return s; };
  for (let i = 0; i < 20000; i++) fromRu(syll(ruV, ruC));
  for (let i = 0; i < 20000; i++) fromEn(syll(enV, enC));
  for (let i = 0; i < 2000; i++) fromEn(syll(enV, enC) + pick(["'", '.', '-', '/']) + syll(enV, enC));
  for (let i = 0; i < 2000; i++) fromRu(syll(ruV, ruC) + '-' + syll(ruV, ruC));
  fromEn('a'.repeat(128)); fromEn('ab'.repeat(65)); fromRu('а'.repeat(129));

  const input = lines.map(l => l.join('\t')).join('\n') + '\n';
  const dir = mkdtempSync(path.join(os.tmpdir(), 'fr-parity-'));
  try {
    // Exceptions: every 50th generated word typed in either layout, a few sites and comments.
    const excWords = [];
    for (let i = 0; i < lines.length; i += 50) excWords.push(lines[i][0] === 'E' ? lines[i][1] : lines[i][2]);
    const excText = '﻿# test\n@example.com\n' + excWords.map(w => '  ' + w.toUpperCase() + ' \r').join('\n') + '\n';
    const excFile = path.join(dir, 'exceptions.txt');
    writeFileSync(excFile, excText);
    const exc = C.parseExceptions(excText).words;

    for (const [label, args, set] of [['no exceptions', [], new Set()], ['with exceptions', [excFile], exc]]) {
      const r = spawnSync(coretest, ['--decide', ...args], { input, encoding: 'utf8', maxBuffer: 64 << 20 });
      if (r.status !== 0) { fail(`coretest exited with ${r.status}: ${r.stderr}`); continue; }
      const out = r.stdout.split(/\r?\n/);
      let diff = 0, switches = 0;
      lines.forEach(([cur, en, ru], i) => {
        const js = C.shouldSwitch(en, ru, cur === 'E', set) ? '1' : '0';
        if (js === '1') switches++;
        if (out[i] !== js) { if (++diff <= 20) fail(`${label}: ${cur} ${en} / ${ru}: C ${out[i]}, JS ${js}`); }
      });
      if (diff > 20) fail(`${label}: ${diff - 20} more differences`);
      console.log(`parity, ${label}: ${lines.length} cases, ${switches} switches, ${diff} differences`);
    }
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
}

console.log(failed ? `${failed} failed` : 'all passed');
process.exit(failed);
