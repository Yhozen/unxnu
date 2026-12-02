// SPDX-License-Identifier: BSD-2-Clause
// Copyright 2026 Gabriel Perez
// Checks ^C, ^Z/fg and live resize (SIGWINCH) on the XNU console in headless Chromium.
import fs from 'node:fs';
import puppeteer from 'puppeteer-core';
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const browser = await puppeteer.launch({ executablePath: process.env.CHROME || ['/opt/ungoogled-chromium/chrome', '/opt/google/chrome/chrome'].find((p) => fs.existsSync(p)), headless: 'new', args: ['--no-sandbox'], defaultViewport: { width: 1500, height: 950 } });
const page = await browser.newPage();
await page.goto('http://127.0.0.1:8642/console.html', { waitUntil: 'load' });
await page.waitForFunction(() => window.__xnu && window.__xnu.ready, { timeout: 60000 });
const send = (s) => page.evaluate((s) => window.__xnu.send(s), s);
const text = () => page.evaluate(() => window.__xnuDump ? window.__xnuDump() : document.querySelector('.xterm-rows').innerText);
const t0 = Date.now();
await sleep(500); await send('stty size; sleep 30; echo slept\n'); await sleep(1200); await send('\x03'); await sleep(800);
await send('echo after-ctrl-c $?\n'); await sleep(600);
await send('sleep 20\n'); await sleep(1000); await send('\x1a'); await sleep(800); await send('jobs; kill %1\n'); await sleep(800);
await send('winch 4\n'); await sleep(1000);
await page.setViewport({ width: 1100, height: 700 }); await sleep(1200);
await page.setViewport({ width: 1500, height: 950 }); await sleep(2500);
await send('stty size\n'); await sleep(800);
const t = await text();
console.log(t.split('\n').filter((l) => l.trim()).slice(-24).join('\n'));
console.log('elapsed', (Date.now() - t0) / 1000);
await browser.close();
