// Rebuild terrain-fields.tsv coverage for the whole asset tree.
//
// The shipped index only ever scanned Bundles2/Content/... (the plain tree). The game's
// own _.index.bin resolves many areas - G1_5 included - to their Streaming/ copies, so
// those areas kept the native camera distance no matter what the F10 slider said.
// This scanner walks BOTH trees, finds every "far_plane" numeric slot (UTF-16LE first,
// UTF-8 fallback) inside each *.vworld.bundle.bin, and emits one row per archive whose
// lowest far_plane is below the 19,800 maximum. Rows already present in the shipped tsv
// are preserved byte-for-byte (path, stock hash, lowest, fields); new rows are appended
// sorted by path. Stock bytes = the .poe2tpc-terrain-original backup when present.
//
// Usage: node tools/build_terrain_index.mjs "<Bundles2 root>" "<out tsv>" [<existing tsv>]
import fs from 'node:fs';
import path from 'node:path';
import { createHash } from 'node:crypto';
import { pathToFileURL, fileURLToPath } from 'node:url';
const [root, outTsv, existingTsv] = process.argv.slice(2);
const here = path.dirname(fileURLToPath(import.meta.url));
const lib = pathToFileURL(path.join(here, 'node_modules/pathofexile-dat/dist/bundles.js')).href;
const { decompressedBundleSize, decompressSliceInBundle } = await import(lib);
const MAX_DISTANCE = 19800;
const MIN_WIDTH = 5; // "19800" must fit the recorded slot

const sha = b => createHash('sha256').update(b).digest('hex');
function walk(dir, acc) {
  if (!fs.existsSync(dir)) return acc;
  for (const e of fs.readdirSync(dir, { withFileTypes: true })) {
    const p = path.join(dir, e.name);
    if (e.isDirectory()) walk(p, acc);
    else if (e.name.endsWith('.vworld.bundle.bin')) acc.push(p);
  }
  return acc;
}
function decompress(file) {
  const buf = fs.readFileSync(file);
  const size = decompressedBundleSize(buf);
  const out = Buffer.alloc(size);
  decompressSliceInBundle(buf, 0, out);
  return out;
}
// Find every camera-distance value slot. The shipped index matched the "far_plane
// key PREFIX (so "far_plane_zoomed" counts too) and recorded, per slot:
//   offset = byte position right after the key's colon (leading padding included)
//   width  = the slot's character count (padding + digits/dot), NOT bytes
//   stride = 2 for utf16le, 1 for utf8
// and the value = the trimmed number. Slots below MIN_WIDTH characters cannot hold
// "19800" right-aligned and are skipped.
function farPlaneSlots(content, stride) {
  const needle = Buffer.from('"far_plane', stride === 2 ? 'utf16le' : 'utf8');
  const isColon = (p) => content[p] === 0x3a && (stride === 1 || content[p + 1] === 0x00);
  const isSpace = (p) => content[p] === 0x20 && (stride === 1 || content[p + 1] === 0x00);
  const isDigit = (p) => {
    const b = content[p];
    return (b >= 0x30 && b <= 0x39) || b === 0x2e; // 0-9 and '.'
  };
  const slots = [];
  let at = 0;
  while ((at = content.indexOf(needle, at)) !== -1) {
    // The key may continue (_zoomed, ...) before its colon; find that colon.
    let p = at + needle.length;
    const limit = p + 24 * stride;
    while (p < limit && !isColon(p)) p += stride;
    if (p >= limit) { at = p; continue; }
    p += stride; // skip ':'
    const start = p; // the slot starts here: padding spaces are part of it
    while (isSpace(p)) p += stride;
    while (isDigit(p)) p += stride;
    if (p > start) {
      const text = content.subarray(start, p).toString(stride === 2 ? 'utf16le' : 'utf8');
      const value = Number(text.trim());
      if (Number.isFinite(value) && value > 0) {
        slots.push({ offset: start, width: (p - start) / stride, stride, value });
      }
    }
    at = p > at ? p : at + needle.length;
  }
  return slots;
}
function scan(file) {
  // Stock bytes: prefer the pristine backup the launcher keeps next to a patched file.
  const pristine = file + '.poe2tpc-terrain-original';
  const use = fs.existsSync(pristine) ? pristine : file;
  const content = decompress(use);
  let slots = farPlaneSlots(content, 2);
  let stride = 2;
  if (slots.length === 0) { slots = farPlaneSlots(content, 1); stride = 1; }
  const valid = slots.filter(s => s.width >= MIN_WIDTH);
  const narrow = slots.length - valid.length;
  if (valid.length === 0) return { file, use, valid: [], narrow, skipped: 'no-fields' };
  const lowest = Math.min(...valid.map(s => s.value));
  if (lowest >= MAX_DISTANCE) return { file, use, valid, narrow, skipped: 'already-high' };
  return { file, use, valid, narrow, skipped: null, lowest };
}

// ---- collect ----
const plainDirs = [
  path.join(root, 'Content/data/balance/worldareas'),
  path.join(root, 'Content/data/worldareas'),
];
const streamDirs = [
  path.join(root, 'Streaming/Content/data/balance/worldareas'),
  path.join(root, 'Streaming/Content/data/worldareas'),
];
const stats = { scanned: 0, added: 0, alreadyHigh: 0, noFields: 0, narrow: 0, utf8: 0, errors: [] };
const found = [];
for (const [tree, dirs] of [['plain', plainDirs], ['streaming', streamDirs]]) {
  const files = [];
  for (const d of dirs) walk(d, files);
  for (const f of files) {
    stats.scanned++;
    try {
      const r = scan(f);
      if (r.narrow > 0) stats.narrow += r.narrow;
      if (r.skipped === 'no-fields') { stats.noFields++; continue; }
      if (r.skipped === 'already-high') { stats.alreadyHigh++; continue; }
      if (r.valid.some(s => s.stride === 1)) stats.utf8++;
      const rel = path.relative(root, f).replace(/\\/g, '/');
      found.push({
        rel,
        hash: sha(fs.readFileSync(r.use)),
        lowest: String(r.lowest),
        fields: r.valid.map(s => `${s.offset}:${s.width}:${s.stride}`).join(','),
        tree,
      });
    } catch (e) { stats.errors.push(rel0(f) + ': ' + e.message); }
  }
}
function rel0(f) { return path.relative(root, f); }

// ---- merge with the shipped tsv ----
const keep = existingTsv ? fs.readFileSync(existingTsv, 'utf8').split('\n').filter(l => l.trim()).map(l => l.split('\t')) : [];
// Loose environment overrides can supersede both .vworld trees in the asset index.
const {resolvedEnvironmentRows}=await import('./resolved_environment_fields.mjs');
const resolvedRows=resolvedEnvironmentRows(root);
for(const [rel,hash,lowest,fields] of resolvedRows){
  const prior=keep.findIndex(r=>r[0]===rel);
  if(prior>=0)keep[prior]=[rel,hash,lowest,fields];
  else found.push({rel,hash,lowest,fields,tree:'resolved'});
}
const keepPaths = new Set(keep.map(r => r[0]));
const newRows = found.filter(r => !keepPaths.has(r.rel));
const dropped = found.filter(r => keepPaths.has(r.rel) &&
  keep.find(k => k[0] === r.rel && k[1] === r.hash && k[3] === r.fields) === undefined);
newRows.sort((a, b) => a.rel.localeCompare(b.rel));
const lines = [...keep.map(r => r.join('\t')), ...newRows.map(r => [r.rel, r.hash, r.lowest, r.fields].join('\t'))];
fs.writeFileSync(outTsv, lines.join('\n') + '\n');

console.log(JSON.stringify({
  scanned: stats.scanned, rowsKept: keep.length, rowsAdded: newRows.length,
  alreadyHigh: stats.alreadyHigh, noFields: stats.noFields, narrowSlotsSkipped: stats.narrow,
  utf8Files: stats.utf8, errors: stats.errors.slice(0, 5),
  addedByTree: { plain: newRows.filter(r => r.tree === 'plain').length, streaming: newRows.filter(r => r.tree === 'streaming').length },
  sampleAdded: newRows.slice(0, 6).map(r => r.rel + ' lowest=' + r.lowest),
  hashMismatchOnKept: dropped.length,
}, null, 2));