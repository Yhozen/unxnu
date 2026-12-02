#!/usr/bin/env node
// SPDX-License-Identifier: BSD-2-Clause
// Copyright 2026 Gabriel Perez
// Records the page (index.html): boot, the desktop, a scripted tour with the real mouse and keyboard (CDP input),
// screenshots, the console text and (--video) an mp4 from the CDP screencast.
//   node record-mac.mjs [--out DIR] [--tag desktop] [--video] [--url URL] [--size 1440x900]
import fs from 'node:fs';
import path from 'node:path';
import { spawnSync } from 'node:child_process';
import puppeteer from 'puppeteer-core';
const arg = (k, d) => { const i = process.argv.indexOf(k); return i > 0 ? process.argv[i + 1] : d; };
const here = path.dirname(new URL(import.meta.url).pathname);
const out = path.resolve(arg('--out', path.join(here, '..', 'proof'))), tag = arg('--tag', 'desktop'), video = process.argv.includes('--video');
const url = arg('--url', 'http://127.0.0.1:8642/'), [VW, VH] = arg('--size', '1440x900').split('x').map(Number);
fs.mkdirSync(out, { recursive: true });
const t0 = Date.now(), ts = () => ((Date.now() - t0) / 1000).toFixed(2).padStart(6), sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const browser = await puppeteer.launch({ executablePath: process.env.CHROME || ['/opt/ungoogled-chromium/chrome', '/opt/google/chrome/chrome'].find((p) => fs.existsSync(p)), headless: 'new',
  args: ['--no-sandbox', `--window-size=${VW},${VH}`], defaultViewport: { width: VW, height: VH } });
const page = await browser.newPage();
page.on('console', (m) => console.log(`[${ts()}] console: ${m.text()}`));
page.on('pageerror', (e) => console.log(`[${ts()}] pageerror: ${e.message}`));
const frames = []; let cdp;
if (video) { cdp = await page.createCDPSession();
  cdp.on('Page.screencastFrame', ({ data, metadata, sessionId }) => { frames.push({ data, t: metadata.timestamp }); cdp.send('Page.screencastFrameAck', { sessionId }).catch(() => {}); });
  await cdp.send('Page.startScreencast', { format: 'jpeg', quality: 88, maxWidth: VW, maxHeight: VH }); }
await page.goto(url, { waitUntil: 'load' });
console.log(`[${ts()}] page loaded; crossOriginIsolated=${await page.evaluate(() => crossOriginIsolated)}`);
let n = 1;
const shot = async (name) => { const f = path.join(out, `${tag}-${String(n++).padStart(2, '0')}${name ? '-' + name : ''}.png`); await page.screenshot({ path: f }); console.log(`[${ts()}] ${path.relative(process.cwd(), f)}`); };
await sleep(900); await shot('booting');
await page.waitForFunction(() => window.__mac && window.__mac.live, { timeout: 120000 });
const marks = await page.evaluate(() => window.__mac.marks);
console.log(`[${ts()}] live: ${JSON.stringify(Object.fromEntries(Object.entries(marks).map(([k, v]) => [k, +(v / 1000).toFixed(2)])))}`);
console.log(`[${ts()}] status: ${await page.evaluate(() => document.querySelector('#status').textContent)}`);
await sleep(1200); await shot('desktop');
// the display's coordinates → the page's
const r = await page.evaluate(() => { const b = document.querySelector('#fb').getBoundingClientRect(); return { x: b.left, y: b.top, w: b.width, h: b.height }; });
const P = (x, y) => [r.x + x * r.w / 1024, r.y + y * r.h / 640];
const move = async (x, y, steps = 14) => page.mouse.move(...P(x, y), { steps });
const click = async (x, y) => { await move(x, y); await sleep(120); await page.mouse.down(); await sleep(90); await page.mouse.up(); };
const DOCKX = (1024 - (10 + 7 * 58)) / 2, dock = (i) => [DOCKX + 10 + i * 58 + 24, 640 - 76 + 8 + 24];   // Finder, Terminal, Activity, Calculator, Life, Sketch, About
const typ = async (s) => page.keyboard.type(s, { delay: 55 });
await move(560, 330, 20); await sleep(1500); await shot('life');
await click(...dock(3)); await sleep(1800); await typ('12*3.5='); await sleep(1200); await shot('calculator');
await click(...dock(1)); await sleep(1600);
await typ('uname -sr; sysctl -n kern.ostype hw.memsize'); await page.keyboard.press('Enter'); await sleep(1500);
await typ('ls /Applications/*/Contents/MacOS'); await page.keyboard.press('Enter'); await sleep(1800); await shot('terminal');
const [tx, ty] = [230 + 230, 160 + 15];
await move(tx, ty); await page.mouse.down(); await move(tx + 120, ty + 60, 30); await page.mouse.up(); await sleep(500); await shot('dragged');
await click(...dock(0)); await sleep(900); await click(120 + 60, 110 + 30 + 32 + 12); await sleep(1400); await shot('finder');
await click(...dock(5)); await sleep(900);
await move(480, 250); await page.mouse.down();
for (let i = 0; i <= 70; i++) await page.mouse.move(...P(530 + 110 * Math.cos(i / 11), 260 + 70 * Math.sin(i / 11)));
await page.mouse.up(); await sleep(700); await shot('sketch');
await click(...dock(2)); await sleep(2500); await shot('activity');
await click(...dock(6)); await sleep(1500); await shot('about');
await page.click('#tb-console'); await sleep(1500); await shot('console');
await page.click('#tb-console'); await sleep(1200);
fs.writeFileSync(path.join(out, `${tag}-console.txt`), await page.evaluate(() => window.__mac.dump()));
const info = await page.evaluate(() => ({ frames: window.__mac.frames, status: document.querySelector('#status').textContent, jit: document.querySelector('#jit').textContent }));
console.log(`[${ts()}] ${JSON.stringify(info)}`);
if (video) { await cdp.send('Page.stopScreencast'); const dir = fs.mkdtempSync('/tmp/mac-frames-'); let list = '';
  frames.forEach((f, i) => { const p = path.join(dir, `f${String(i).padStart(5, '0')}.jpg`); fs.writeFileSync(p, Buffer.from(f.data, 'base64'));
    const dur = i + 1 < frames.length ? Math.max(0.02, frames[i + 1].t - f.t) : 1.5; list += `file '${p}'\nduration ${dur.toFixed(3)}\n`; });
  list += `file '${path.join(dir, `f${String(frames.length - 1).padStart(5, '0')}.jpg`)}'\n`; fs.writeFileSync(path.join(dir, 'list.txt'), list);
  const v = spawnSync('ffmpeg', ['-y', '-loglevel', 'error', '-f', 'concat', '-safe', '0', '-i', path.join(dir, 'list.txt'), '-vf', `fps=30,scale=${VW}:${VH}:force_original_aspect_ratio=decrease,pad=${VW}:${VH}:(ow-iw)/2:(oh-ih)/2,format=yuv420p`, '-c:v', 'libx264', '-crf', '20', '-movflags', '+faststart', path.join(out, `${tag}.mp4`)]);
  console.log(`[${ts()}] video: ${frames.length} frames, ffmpeg exit ${v.status} ${v.stderr}`);
  fs.rmSync(dir, { recursive: true }); }
await browser.close(); console.log(`[${ts()}] done`);
