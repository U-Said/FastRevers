// Builds the FastRevers browser extension from extension/:
//   build/extension/chrome/    — for Chrome, Edge, Opera, Yandex Browser, Brave (load it unpacked to try)
//   build/extension/firefox/   — for Firefox (background scripts instead of a service worker, gecko id)
//   build/extension/FastRevers-Extension-<version>-chrome.zip and -firefox.zip — the packages for the stores
// core-data.js (word lists and tables) is generated from core/ls_core.c on every build.
// Needs only Node.js, no packages: node tools/extension/build.mjs
import { readFileSync, writeFileSync, mkdirSync, rmSync, readdirSync, statSync } from 'node:fs';
import { deflateRawSync } from 'node:zlib';
import path from 'node:path';
import { ROOT, EXT_SRC, parseCore, coreDataJs } from './lib.mjs';

const OUT = path.join(ROOT, 'build', 'extension');
const SKIP = new Set(['STORE.md']);

function listFiles(dir, base = dir) {
  const out = [];
  for (const name of readdirSync(dir).sort()) {
    const p = path.join(dir, name);
    if (statSync(p).isDirectory()) out.push(...listFiles(p, base));
    else if (!SKIP.has(name)) out.push(path.relative(base, p).split(path.sep).join('/'));
  }
  return out;
}

const manifest = JSON.parse(readFileSync(path.join(EXT_SRC, 'manifest.json'), 'utf8'));
const version = manifest.version;

function firefoxManifest(m) {
  const f = structuredClone(m);
  f.background = { scripts: ['background.js'] };
  f.browser_specific_settings = {
    gecko: {
      id: 'fastrevers@fastrevers.com',
      strict_min_version: '140.0',
      data_collection_permissions: { required: ['none'] },
    },
  };
  return f;
}

// ------------------------------------------------------------------ zip (deflate, "/" paths, fixed dates)
const CRC = new Uint32Array(256).map((_, n) => {
  let c = n;
  for (let k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320 ^ (c >>> 1) : c >>> 1;
  return c >>> 0;
});
function crc32(buf) {
  let c = 0xFFFFFFFF;
  for (const b of buf) c = CRC[(c ^ b) & 0xFF] ^ (c >>> 8);
  return (c ^ 0xFFFFFFFF) >>> 0;
}
function zip(entries) {
  const DOS_TIME = 0, DOS_DATE = ((2026 - 1980) << 9) | (1 << 5) | 1;   // 2026-01-01 00:00, so builds are identical
  const parts = [], central = [];
  let offset = 0;
  for (const { name, data } of entries) {
    const nameBuf = Buffer.from(name, 'utf8'), packed = deflateRawSync(data, { level: 9 }), crc = crc32(data);
    const local = Buffer.alloc(30);
    local.writeUInt32LE(0x04034b50, 0); local.writeUInt16LE(20, 4); local.writeUInt16LE(0x0800, 6);
    local.writeUInt16LE(8, 8); local.writeUInt16LE(DOS_TIME, 10); local.writeUInt16LE(DOS_DATE, 12);
    local.writeUInt32LE(crc, 14); local.writeUInt32LE(packed.length, 18); local.writeUInt32LE(data.length, 22);
    local.writeUInt16LE(nameBuf.length, 26); local.writeUInt16LE(0, 28);
    parts.push(local, nameBuf, packed);
    const c = Buffer.alloc(46);
    c.writeUInt32LE(0x02014b50, 0); c.writeUInt16LE(20, 4); c.writeUInt16LE(20, 6); c.writeUInt16LE(0x0800, 8);
    c.writeUInt16LE(8, 10); c.writeUInt16LE(DOS_TIME, 12); c.writeUInt16LE(DOS_DATE, 14);
    c.writeUInt32LE(crc, 16); c.writeUInt32LE(packed.length, 20); c.writeUInt32LE(data.length, 24);
    c.writeUInt16LE(nameBuf.length, 28); c.writeUInt32LE(offset, 42);
    central.push(c, nameBuf);
    offset += 30 + nameBuf.length + packed.length;
  }
  const cd = Buffer.concat(central), end = Buffer.alloc(22);
  end.writeUInt32LE(0x06054b50, 0); end.writeUInt16LE(entries.length, 8); end.writeUInt16LE(entries.length, 10);
  end.writeUInt32LE(cd.length, 12); end.writeUInt32LE(offset, 16);
  return Buffer.concat([...parts, cd, end]);
}

// ------------------------------------------------------------------ build
const coreData = Buffer.from(coreDataJs(parseCore()), 'utf8');
const files = listFiles(EXT_SRC).filter(f => f !== 'manifest.json');
rmSync(OUT, { recursive: true, force: true });

for (const [target, m] of [['chrome', manifest], ['firefox', firefoxManifest(manifest)]]) {
  const dir = path.join(OUT, target);
  const entries = [
    { name: 'manifest.json', data: Buffer.from(JSON.stringify(m, null, 2) + '\n', 'utf8') },
    { name: 'core-data.js', data: coreData },
    ...files.map(name => ({ name, data: readFileSync(path.join(EXT_SRC, name)) })),
  ].sort((a, b) => a.name.localeCompare(b.name));
  for (const { name, data } of entries) {
    const p = path.join(dir, name);
    mkdirSync(path.dirname(p), { recursive: true });
    writeFileSync(p, data);
  }
  const zipName = `FastRevers-Extension-${version}-${target}.zip`;
  const z = zip(entries);
  writeFileSync(path.join(OUT, zipName), z);
  console.log(`${zipName}: ${entries.length} files, ${z.length} bytes`);
}
