#!/usr/bin/env node
// SPDX-License-Identifier: BSD-2-Clause
// Copyright 2026 Gabriel Perez
// Quick probe of index.html: boot, wait for the desktop, optionally click a chip, wait, screenshot and dump the console.
//   node probe-mac.mjs [--url URL] [--chip d-pisetta] [--wait 60000] [--out /tmp/probe] [--size 1440x900] [--until REGEX]
import fs from 'node:fs';
import puppeteer from 'puppeteer-core';
const arg = (k, d) => { const i = process.argv.indexOf(k); return i > 0 ? process.argv[i + 1] : d; };
const out = arg('--out', '/tmp/probe'), [VW, VH] = arg('--size', '1440x900').split('x').map(Number), until = arg('--until');
fs.mkdirSync(out, { recursive: true });
const t0 = Date.now(), ts = () => ((Date.now() - t0) / 1000).toFixed(2), sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const browser = await puppeteer.launch({ executablePath: process.env.CHROME || ['/opt/ungoogled-chromium/chrome', '/opt/google/chrome/chrome'].find((p) => fs.existsSync(p)), headless: 'new', args: ['--no-sandbox'], defaultViewport: { width: VW, height: VH } });
const page = await browser.newPage();
page.on('pageerror', (e) => console.log(`[${ts()}] pageerror: ${e.message}`));
await page.goto(arg('--url', 'http://127.0.0.1:8642/'), { waitUntil: 'load' });
await page.waitForFunction(() => window.__mac && window.__mac.live, { timeout: 120000 });
console.log(`[${ts()}] live`); await sleep(1500);
await page.screenshot({ path: `${out}/desktop.png` });
const chip = arg('--chip');
if (chip) { await page.click('#' + chip); console.log(`[${ts()}] clicked ${chip}`); }
const wait = +arg('--wait', 3000), tEnd = Date.now() + wait;
while (Date.now() < tEnd) { await sleep(1000); if (until && new RegExp(until).test(await page.evaluate(() => window.__mac.dump()))) { console.log(`[${ts()}] matched ${until}`); break; } }
await page.screenshot({ path: `${out}/after.png` });
fs.writeFileSync(`${out}/console.txt`, await page.evaluate(() => window.__mac.dump()));
console.log(`[${ts()}] frames ${await page.evaluate(() => window.__mac.frames)}`);
await browser.close();
