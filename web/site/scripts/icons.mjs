// Before each build: download a Material Symbols font holding only the icons the page uses, into
// src/fonts/material-symbols.woff2 (about 4 KB instead of 1 MB for the whole font).
// Icon names are not tracked by hand: every quoted snake_case word in src/ and every word written inside a
// material-symbols-outlined element is sent. Google ignores the words that are not icons, and an extra real
// icon costs a few hundred bytes. Without a connection the font already in src/fonts stays.
import { readdirSync, readFileSync, writeFileSync, statSync } from 'node:fs';
import { join } from 'node:path';

const src = new URL('../src/', import.meta.url).pathname.replace(/^\/([A-Za-z]:)/, '$1');
const out = join(src, 'fonts', 'material-symbols.woff2');

function files(dir) {
  return readdirSync(dir).flatMap((n) => {
    const p = join(dir, n);
    if (statSync(p).isDirectory()) return n === 'fonts' ? [] : files(p);
    return /\.(svelte|js)$/.test(n) ? [p] : [];
  });
}

const names = new Set();
for (const f of files(src)) {
  const text = readFileSync(f, 'utf8');
  for (const m of text.matchAll(/['"`]([a-z][a-z0-9_]{1,40})['"`]/g)) names.add(m[1]);
  for (const m of text.matchAll(/material-symbols-outlined[^>]*>\s*([a-z][a-z0-9_]{1,40})\s*</g)) names.add(m[1]);
}
const list = [...names].sort(); // Google wants them sorted

const css = 'https://fonts.googleapis.com/css2?family=Material+Symbols+Outlined:opsz,wght,FILL,GRAD@24,400,0,0' +
  '&icon_names=' + list.join(',') + '&display=block';
// A desktop Chrome User-Agent, so the stylesheet links a woff2.
const ua = 'Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/109.0 Safari/537.36';
try {
  const sheet = await (await fetch(css, { headers: { 'User-Agent': ua } })).text();
  const url = sheet.match(/url\((https:\/\/fonts\.gstatic\.com\/[^)]+)\)/)?.[1];
  if (!url) throw new Error('no font in the stylesheet');
  const font = Buffer.from(await (await fetch(url)).arrayBuffer());
  if (font.subarray(0, 4).toString('latin1') !== 'wOF2') throw new Error('not a woff2');
  writeFileSync(out, font);
  console.log(`icons: ${list.length} words checked, font ${font.length} bytes`);
} catch (e) {
  console.warn(`icons: could not download (${e.message}); keeping the font in src/fonts`);
}
