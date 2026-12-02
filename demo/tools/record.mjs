// SPDX-License-Identifier: BSD-2-Clause
// Copyright 2026 Gabriel Perez
// Drive the demo page in headless Chromium: screenshots + a screencast video + the terminal text.
//   node record.mjs [--url U] [--out DIR] [--cmd 'c'...] [--tour] [--video] [--wait s]
import puppeteer from 'puppeteer-core';
import fs from 'node:fs'; import path from 'node:path'; import { spawn } from 'node:child_process';
const a = process.argv.slice(2);
let typeMs = 0, pause = 0, url = 'http://127.0.0.1:8642/console.html', out = '../proof', cmds = [], tour = false, video = false, wait = 60, tag = 'run';
for (let i = 0; i < a.length; i++) {
  if (a[i] === '--url') url = a[++i]; else if (a[i] === '--out') out = a[++i]; else if (a[i] === '--cmd') cmds.push(a[++i]);
  else if (a[i] === '--tour') tour = true; else if (a[i] === '--video') video = true; else if (a[i] === '--wait') wait = +a[++i];
  else if (a[i] === '--tag') tag = a[++i]; else if (a[i] === '--type') typeMs = +a[++i]; else if (a[i] === '--pause') pause = +a[++i];
}
fs.mkdirSync(out, { recursive: true });
const t0 = Date.now(); const ts = () => ((Date.now() - t0) / 1000).toFixed(2);
const browser = await puppeteer.launch({ executablePath: process.env.CHROME || ['/opt/ungoogled-chromium/chrome', '/opt/google/chrome/chrome'].find((p) => fs.existsSync(p)), headless: 'new',
  args: ['--no-sandbox', '--window-size=1600,1000', '--js-flags=--experimental-wasm-jspi'], defaultViewport: { width: 1600, height: 1000 } });
const page = await browser.newPage();
page.on('console', (m) => console.log(`[${ts()}] console: ${m.text()}`));
page.on('pageerror', (e) => console.log(`[${ts()}] pageerror: ${e.message}`));
let frames = [], cdp;
if (video) {
  // CDP screencast: frames arrive on change with a timestamp; durations rebuilt for ffmpeg's concat demuxer
  cdp = await page.createCDPSession();
  cdp.on('Page.screencastFrame', ({ data, metadata, sessionId }) => {
    frames.push({ data, t: metadata.timestamp }); cdp.send('Page.screencastFrameAck', { sessionId }).catch(() => {});
  });
  await cdp.send('Page.startScreencast', { format: 'jpeg', quality: 85, maxWidth: 1600, maxHeight: 1000, everyNthFrame: 1 });
}
await page.goto(url, { waitUntil: 'load' });
console.log(`[${ts()}] page loaded`);
await page.waitForFunction(() => window.__xnu && window.__xnu.ready, { timeout: wait * 1000 });
const marks = await page.evaluate(() => [...document.querySelectorAll('#marks tr')].map((r) => r.innerText.replace(/\t/, ': ')));
console.log(`[${ts()}] READY`, JSON.stringify(marks));
await page.screenshot({ path: path.join(out, `${tag}-01-booted.png`) });
const termText = () => page.evaluate(() => { const b = window.__xnuTerm; return document.querySelector('.xterm-rows')?.innerText || ''; });
const waitIdle = async (secs) => { // wait for a new prompt at the end of the buffer
  const start = Date.now();
  await new Promise((r) => setTimeout(r, 800));
  while (Date.now() - start < secs * 1000) {
    const t = await termText(); const lines = t.trim().split('\n');
    if (/localhost# ?$/.test(lines[lines.length - 1] || '')) return true;
    await new Promise((r) => setTimeout(r, 400));
  }
  return false;
};
const all = [...cmds, ...(tour ? ['tour'] : [])];
let n = 2;
for (const c of all) {
  if (c === ':clear') { await page.evaluate(() => { window.__xnu.clear(); window.__xnu.send('\n'); }); await new Promise((r) => setTimeout(r, 500)); continue; }
  console.log(`[${ts()}] $ ${c}`);
  if (typeMs) { for (const ch of c) { await page.evaluate((ch) => window.__xnu.send(ch), ch); await new Promise((r) => setTimeout(r, typeMs)); }
    await page.evaluate(() => window.__xnu.send('\n')); }
  else await page.evaluate((c) => window.__xnu.send(c + '\n'), c);
  const ok = await waitIdle(wait);
  console.log(`[${ts()}] ${ok ? 'prompt back' : 'TIMEOUT'}`);
  if (pause) await new Promise((r) => setTimeout(r, pause * 1000));
  await page.screenshot({ path: path.join(out, `${tag}-${String(n++).padStart(2, '0')}-${c.split(' ')[0].replace(/[^a-z0-9_-]/gi, '')}.png`) });
}
await new Promise((r) => setTimeout(r, 1000));
const buffer = await page.evaluate(() => window.__xnuDump ? window.__xnuDump() : '');
fs.writeFileSync(path.join(out, `${tag}-terminal.txt`), buffer);
if (video) {
  await cdp.send('Page.stopScreencast');
  const dir = path.join(out, `${tag}-frames`); fs.mkdirSync(dir, { recursive: true });
  let list = 'ffconcat version 1.0\n';
  frames.forEach((f, i) => {
    const name = `f${String(i).padStart(5, '0')}.jpg`; fs.writeFileSync(path.join(dir, name), Buffer.from(f.data, 'base64'));
    const d = i + 1 < frames.length ? frames[i + 1].t - f.t : 2;
    list += `file '${name}'\nduration ${Math.max(0.01, d).toFixed(3)}\n`;
  });
  list += `file 'f${String(frames.length - 1).padStart(5, '0')}.jpg'\n`;
  fs.writeFileSync(path.join(dir, 'list.ffconcat'), list);
  await new Promise((r) => spawn('ffmpeg', ['-y', '-loglevel', 'error', '-f', 'concat', '-safe', '0', '-i', path.join(dir, 'list.ffconcat'),
    '-vf', 'fps=15,scale=1600:-2,format=yuv420p', '-c:v', 'libx264', '-preset', 'medium', '-crf', '22', path.join(out, `${tag}.mp4`)], { stdio: 'inherit' }).on('close', r));
  fs.rmSync(dir, { recursive: true });
  console.log(`[${ts()}] video: ${frames.length} frames, ${(frames.at(-1).t - frames[0].t).toFixed(1)} s`);
}
await browser.close();
console.log(`[${ts()}] done`);
