#!/usr/bin/env node
// SPDX-License-Identifier: BSD-2-Clause
// Copyright 2026 Gabriel Perez
// The hero recording (~30 s): boot log → desktop → apps launched from the Dock (Calculator, Doom) → an Intel app (Life)
// → Activity Monitor showing which is which. Real CDP mouse and keyboard input into the page; story captions on the page.
//   node record-hero.mjs [--out DIR] [--tag hero] [--video] [--url URL] [--size 1440x900]
import fs from 'node:fs';
import path from 'node:path';
import { spawnSync } from 'node:child_process';
import puppeteer from 'puppeteer-core';
const arg = (k, d) => { const i = process.argv.indexOf(k); return i > 0 ? process.argv[i + 1] : d; };
const here = path.dirname(new URL(import.meta.url).pathname);
const out = path.resolve(arg('--out', path.join(here, '..', 'proof'))), tag = arg('--tag', 'hero'), video = process.argv.includes('--video');
const url = arg('--url', 'http://127.0.0.1:8642/?open=about'), [VW, VH] = arg('--size', '1440x900').split('x').map(Number);
fs.mkdirSync(out, { recursive: true });
const t0 = Date.now(), ts = () => ((Date.now() - t0) / 1000).toFixed(2).padStart(6), sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const chrome = process.env.CHROME || ['/opt/ungoogled-chromium/chrome', '/opt/google/chrome/chrome'].find((p) => fs.existsSync(p));
const browser = await puppeteer.launch({ executablePath: chrome, headless: 'new', args: ['--no-sandbox', `--window-size=${VW},${VH}`], defaultViewport: { width: VW, height: VH } });
const page = await browser.newPage();
page.on('pageerror', (e) => console.log(`[${ts()}] pageerror: ${e.message}`));
const frames = []; let cdp;
if (video) { cdp = await page.createCDPSession();
  cdp.on('Page.screencastFrame', ({ data, metadata, sessionId }) => { frames.push({ data, t: metadata.timestamp }); cdp.send('Page.screencastFrameAck', { sessionId }).catch(() => {}); });
  await cdp.send('Page.startScreencast', { format: 'jpeg', quality: 90, maxWidth: VW, maxHeight: VH }); }
await page.goto(url, { waitUntil: 'load' });
const cap = (h) => page.evaluate((h) => { document.querySelector('#caption').classList.add('story'); window.__mac.caption(h); }, h);
await cap('Apple\'s open-source <b>XNU</b> kernel, compiled to WebAssembly, booting in this tab');
let n = 1;
const shot = async (name) => { const f = path.join(out, `${tag}-${String(n++).padStart(2, '0')}-${name}.png`); await page.screenshot({ path: f }); console.log(`[${ts()}] ${path.relative(process.cwd(), f)}`); };
await sleep(700); await shot('boot');
try { await page.waitForFunction(() => window.__mac && window.__mac.live, { timeout: 120000 }); }
catch (e) {   // keep XNU's console: a boot that never reaches the desktop is evidence too
  fs.writeFileSync(path.join(out, `${tag}-console.txt`), await page.evaluate(() => window.__mac ? window.__mac.dump() : '(no page state)'));
  console.log(`[${ts()}] never live: ${e.message}; console in ${tag}-console.txt`); await browser.close(); process.exit(1);
}
const marks = await page.evaluate(() => window.__mac.marks);
console.log(`[${ts()}] live: ${JSON.stringify(Object.fromEntries(Object.entries(marks).map(([k, v]) => [k, +(v / 1000).toFixed(2)])))}`);
await cap('<b>launchd → zsh → desktop</b>: a native arm64 Mach-O drawing on XNU\'s <span class="mono">/dev/fb0</span>');
await sleep(1600); await shot('desktop');
const r = await page.evaluate(() => { const b = document.querySelector('#fb').getBoundingClientRect(); return { x: b.left, y: b.top, w: b.width, h: b.height }; });
const P = (x, y) => [r.x + x * r.w / 1024, r.y + y * r.h / 640];
const move = async (x, y, steps = 16) => page.mouse.move(...P(x, y), { steps });
const click = async (x, y) => { await move(x, y); await sleep(110); await page.mouse.down(); await sleep(80); await page.mouse.up(); };
const DOCKX = (1024 - (10 + 8 * 58)) / 2, dock = (i) => [DOCKX + 10 + i * 58 + 24, 640 - 76 + 8 + 24];   // Finder, Terminal, Activity, Calculator, Life, Doom, Sketch, About
const hold = async (k, ms) => { await page.keyboard.down(k); await sleep(ms); await page.keyboard.up(k); };
// Calculator.app
await cap('Apps are separate processes from <span class="mono">/Applications/*.app</span>: <b>Calculator</b>');
await click(...dock(3)); await sleep(1100); await page.keyboard.type('12*3.5=', { delay: 120 }); await sleep(900); await shot('calculator');
// Doom.app
await cap('<b>Doom</b> (doomgeneric + Freedoom, built from source) as an arm64 Mac app on XNU');
await click(...dock(5)); await sleep(2200);
for (let i = 0; i < 4; i++) { await page.keyboard.press('Enter'); await sleep(420); }
await sleep(900);
await hold('ArrowUp', 1300); await hold('Control', 160); await sleep(250); await hold('ArrowRight', 420); await hold('ArrowUp', 900);
await hold('Control', 160); await sleep(300); await hold('ArrowLeft', 650); await hold('ArrowUp', 700); await shot('doom');
// Life.app, an Intel app
await cap('<b>Life</b> prefers x86_64 in its Info.plist: it runs as an <b>Intel app</b> on kwemu\'s x86-64 front end');
await click(...dock(4)); await sleep(2600); await shot('life-intel');
// Activity Monitor
await cap('<b>Activity Monitor</b> reads XNU\'s process table: Kind comes from the kernel (Apple = arm64, Intel = x86-64)');
await click(...dock(2)); await sleep(2800); await shot('activity');
await move(560, 300, 10); await sleep(1200);
fs.writeFileSync(path.join(out, `${tag}-console.txt`), await page.evaluate(() => window.__mac.dump()));
const info = await page.evaluate(() => ({ frames: window.__mac.frames, status: document.querySelector('#status').textContent, jit: document.querySelector('#jit').textContent }));
console.log(`[${ts()}] ${JSON.stringify(info)}`);
if (video) { await cdp.send('Page.stopScreencast'); const dir = fs.mkdtempSync('/tmp/hero-frames-'); let list = '';
  frames.forEach((f, i) => { const p = path.join(dir, `f${String(i).padStart(5, '0')}.jpg`); fs.writeFileSync(p, Buffer.from(f.data, 'base64'));
    const dur = i + 1 < frames.length ? Math.max(0.02, frames[i + 1].t - f.t) : 1.5; list += `file '${p}'\nduration ${dur.toFixed(3)}\n`; });
  list += `file '${path.join(dir, `f${String(frames.length - 1).padStart(5, '0')}.jpg`)}'\n`; fs.writeFileSync(path.join(dir, 'list.txt'), list);
  const v = spawnSync('ffmpeg', ['-y', '-loglevel', 'error', '-f', 'concat', '-safe', '0', '-i', path.join(dir, 'list.txt'), '-vf', `fps=30,scale=${VW}:${VH}:force_original_aspect_ratio=decrease,pad=${VW}:${VH}:(ow-iw)/2:(oh-ih)/2,format=yuv420p`, '-c:v', 'libx264', '-crf', '19', '-movflags', '+faststart', path.join(out, `${tag}.mp4`)]);
  console.log(`[${ts()}] video: ${frames.length} frames, ffmpeg exit ${v.status} ${v.stderr}`);
  fs.rmSync(dir, { recursive: true }); }
await browser.close(); console.log(`[${ts()}] done`);
