// SPDX-License-Identifier: BSD-2-Clause
// Copyright 2026 Gabriel Perez
// Linux (unkernel) and Darwin (XNU) side by side in one headless Chromium tab: screenshots, video, terminal text.
//   node record-duo.mjs [--video] [--out DIR] [--cmd 'c'...]   (--cmd 'L|||D' gives different commands per side)
import puppeteer from 'puppeteer-core';
import fs from 'node:fs'; import path from 'node:path'; import { spawnSync } from 'node:child_process';
const a = process.argv.slice(2);
let out = '../proof', tag = 'duo', video = false, cmds = [], url = 'http://127.0.0.1:8642/duo.html';
for (let i = 0; i < a.length; i++) { if (a[i] === '--out') out = a[++i]; else if (a[i] === '--tag') tag = a[++i]; else if (a[i] === '--video') video = true; else if (a[i] === '--cmd') cmds.push(a[++i]); else if (a[i] === '--url') url = a[++i]; }
if (!cmds.length) cmds = ['uname -a', 'echo hello from both kernels | sha256sum', 'seq 1 20000 | grep 7 | sha256sum', 'uname -m|||arch -x86_64 uhello',
  'time sqlite3 < /opt/ports/share/demo.sql|||time sqlite3 < /usr/share/demo/demo.sql; time arch -x86_64 sqlite3 < /usr/share/demo/demo.sql',
  'time lua /opt/ports/share/demo.lua|||time lua /usr/share/demo/demo.lua; time arch -x86_64 lua /usr/share/demo/demo.lua',
  'qjs /opt/ports/share/demo.js on Linux $(uname -m)|||qjs /usr/share/demo/demo.js on Darwin $(arch); arch -x86_64 qjs /usr/share/demo/demo.js on Darwin $(arch -x86_64 arch)',
  'micropython /opt/ports/share/demo.py on Linux $(uname -m)|||micropython /usr/share/demo/demo.py on Darwin $(arch); arch -x86_64 micropython /usr/share/demo/demo.py on Darwin $(arch -x86_64 arch)', ':wormhole', ':dbhole',
  'clear', 'hi-lifted', 'sqlite3-lifted < /opt/ports/share/demo.sql | head -1; lua-lifted /opt/ports/share/demo.lua; qjs-lifted /opt/ports/share/demo.js|||sqlite3-lifted < /usr/share/demo/demo.sql | head -1; lua-lifted /usr/share/demo/demo.lua; qjs-lifted /usr/share/demo/demo.js',
  "coremark-lifted 0x0 0x0 0x66 1500 | grep -E 'Iterations/Sec|seedcrc'"];
fs.mkdirSync(out, { recursive: true });
const t0 = Date.now(), ts = () => ((Date.now() - t0) / 1000).toFixed(2), sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const browser = await puppeteer.launch({ executablePath: process.env.CHROME || ['/opt/ungoogled-chromium/chrome', '/opt/google/chrome/chrome'].find((p) => fs.existsSync(p)), headless: 'new',
  args: ['--no-sandbox', '--window-size=1600,1000'], defaultViewport: { width: 1600, height: 1000 } });
const page = await browser.newPage();
page.on('console', (m) => console.log(`[${ts()}] console: ${m.text()}`));
page.on('pageerror', (e) => console.log(`[${ts()}] pageerror: ${e.message}`));
const frames = []; let cdp;
if (video) { cdp = await page.createCDPSession();
  cdp.on('Page.screencastFrame', ({ data, metadata, sessionId }) => { frames.push({ data, t: metadata.timestamp }); cdp.send('Page.screencastFrameAck', { sessionId }).catch(() => {}); });
  await cdp.send('Page.startScreencast', { format: 'jpeg', quality: 85, maxWidth: 1600, maxHeight: 1000 }); }
await page.goto(url, { waitUntil: 'load' });
console.log(`[${ts()}] page loaded; crossOriginIsolated=${await page.evaluate(() => crossOriginIsolated)}`);
await page.waitForFunction(() => window.__duo && window.__duo.ready, { timeout: 90000 }).catch(async (e) => console.log('not ready', JSON.stringify(await page.evaluate(() => window.__duo?.state))));
console.log(`[${ts()}] READY`, await page.evaluate(() => document.querySelector('#ls').textContent + ' | ' + document.querySelector('#ds').textContent));
if (cmds.some((c) => /sqlite|lua|qjs|micropython|dbhole|lifted|teleport/.test(c))) { await page.waitForFunction(() => window.__duo.state.ports, { timeout: 60000 }).catch(() => console.log('ports not mounted'));
  console.log(`[${ts()}] ports:`, await page.evaluate(() => document.querySelector('#ls').textContent)); }
await sleep(800);
await page.screenshot({ path: path.join(out, `${tag}-01-booted.png`) });
let n = 2;
for (const c of cmds) { const [l, d] = c.includes('|||') ? c.split('|||') : [c, c];
  if (c === ':wormhole') { console.log(`[${ts()}] wormhole`); const r = await page.evaluate(() => window.__duo.wormhole()); console.log(`[${ts()}] wormhole carried`, JSON.stringify(r)); await sleep(3000); }
  else if (c === ':teleport') { console.log(`[${ts()}] teleport`); const pr = page.evaluate(() => window.__duo.teleport().catch((e) => ({ error: e.message }))); let done = false; pr.then(() => (done = true));
    while (!done) { await sleep(1800); if (!done) await page.screenshot({ path: path.join(out, `${tag}-${String(n++).padStart(2, '0')}.png`) }); }
    const r = await pr; console.log(`[${ts()}] teleport:`, JSON.stringify(r)); await sleep(1500); }
  else if (c === ':dbhole') { console.log(`[${ts()}] dbhole`); const r = await page.evaluate(() => window.__duo.dbhole()); console.log(`[${ts()}] dbhole carried`, JSON.stringify(r)); await sleep(3000); }
  else { console.log(`[${ts()}] both: ${l}  /  ${d}`); await page.evaluate((l, d) => window.__duo.both(l, d), l, d); await sleep(/sqlite|lua|qjs|micropython|lifted/.test(c) ? 7000 : 3500); }
  await page.screenshot({ path: path.join(out, `${tag}-${String(n++).padStart(2, '0')}.png`) }); }
await sleep(800);
const [lt, dt] = await page.evaluate(() => window.__duo.dump());
fs.writeFileSync(path.join(out, `${tag}-linux-terminal.txt`), lt); fs.writeFileSync(path.join(out, `${tag}-darwin-terminal.txt`), dt);
if (video) { await cdp.send('Page.stopScreencast'); const dir = fs.mkdtempSync('/tmp/duo-frames-'); let list = '';
  frames.forEach((f, i) => { const p = path.join(dir, `f${String(i).padStart(5, '0')}.jpg`); fs.writeFileSync(p, Buffer.from(f.data, 'base64'));
    const dur = i + 1 < frames.length ? Math.max(0.02, frames[i + 1].t - f.t) : 1.5; list += `file '${p}'\nduration ${dur.toFixed(3)}\n`; });
  list += `file '${path.join(dir, `f${String(frames.length - 1).padStart(5, '0')}.jpg`)}'\n`; fs.writeFileSync(path.join(dir, 'list.txt'), list);
  const r = spawnSync('ffmpeg', ['-y', '-loglevel', 'error', '-f', 'concat', '-safe', '0', '-i', path.join(dir, 'list.txt'), '-vf', 'fps=25,format=yuv420p,scale=1600:-2', '-c:v', 'libx264', '-crf', '23', path.join(out, `${tag}.mp4`)]);
  console.log(`[${ts()}] video: ${frames.length} frames, ffmpeg exit ${r.status} ${r.stderr}`); }
await browser.close(); console.log(`[${ts()}] done`);
