// Shared helpers for the browser extension build and tests.
// The word lists, letter sets, layout tables and self-test cases live in core/ls_core.c;
// they are read from there so that the extension never carries a hand-made copy.
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import path from 'node:path';

export const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..', '..');
export const EXT_SRC = path.join(ROOT, 'extension');

// Reads consecutive C string literals starting at `from` up to the terminating `;` or `}`.
function literals(src, from, stop) {
  const out = [];
  let i = from;
  while (i < src.length) {
    const c = src[i];
    if (c === stop) break;
    if (c === '/' && src[i + 1] === '*') { i = src.indexOf('*/', i + 2) + 2; continue; }
    if (c === '/' && src[i + 1] === '/') { i = src.indexOf('\n', i); continue; }
    if (c === '"') {
      let s = '';
      i++;
      while (src[i] !== '"') {
        if (src[i] === '\\') {
          const e = src[i + 1];
          s += e === 'n' ? '\n' : e === 't' ? '\t' : e;
          i += 2;
        } else {
          s += src[i++];
        }
      }
      i++;
      out.push(s);
      continue;
    }
    i++;
  }
  return out;
}

function stringConst(src, name) {
  const head = `static const char ${name}[] =`;
  const at = src.indexOf(head);
  if (at < 0) throw new Error(`${name} not found in ls_core.c`);
  return literals(src, at + head.length, ';').join('');
}

export function parseCore(src = readFileSync(path.join(ROOT, 'core', 'ls_core.c'), 'utf8')) {
  const data = {};
  for (const name of ['COMMON_EN', 'COMMON_RU', 'ONSETS', 'CODAS', 'BAD_EN', 'TAB_EN', 'TAB_RU'])
    data[name] = stringConst(src, name);

  // enum { S_RUV, ... S_COUNT } gives the order of SET_SRC.
  const en = /enum\s*\{([^}]*S_COUNT[^}]*)\}/.exec(src);
  const names = en[1].split(',').map(s => s.trim()).filter(s => s && s !== 'S_COUNT');
  const setAt = src.indexOf('SET_SRC[S_COUNT] = {');
  const sets = literals(src, src.indexOf('{', setAt) + 1, '}');
  if (sets.length !== names.length) throw new Error('SET_SRC does not match the enum');
  data.SETS = Object.fromEntries(names.map((n, i) => [n, sets[i]]));

  const casesAt = src.indexOf('static const tcase CASES[] = {');
  const casesEnd = src.indexOf('};', casesAt);
  data.CASES = [...src.slice(casesAt, casesEnd).matchAll(/\{\s*"((?:[^"\\]|\\.)*)"\s*,\s*(\d)\s*,\s*(\d)\s*\}/g)]
    .map(m => [m[1].replace(/\\(.)/g, '$1'), +m[2], +m[3]]);
  if (data.CASES.length < 30) throw new Error('self-test cases not found');
  return data;
}

export function coreDataJs(data) {
  return '// Generated from core/ls_core.c by tools/extension/build.mjs. Do not edit: change ls_core.c instead.\n' +
    '// Source: https://github.com/U-Said/FastRevers/blob/main/core/ls_core.c\n' +
    'globalThis.FR_CORE_DATA = ' + JSON.stringify(data, null, 1) + ';\n';
}
