#!/usr/bin/env node
// SPDX-License-Identifier: BSD-2-Clause
// Copyright 2026 Gabriel Perez
// Headless XNU display: boots XNU/wasm in Node, runs a program that draws to /dev/fb0 (kwfb), reads the frames out
// of the machine's memory and writes PNGs; can play input events (mouse, keys) into the kernel's input ring.
//   node fb-node.mjs --run 'fbtest 60' [--until REGEX] [--out DIR] [--tag NAME] [--every MS] [--events FILE.json]
//   events: [{"at": ms after first frame, "type": 1|2|3|4, "code": n, "x": n, "y": n, "buttons": n, "shot": true}]
import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';
const here = path.dirname(new URL(import.meta.url).pathname), demo = path.join(here, '..');
const { Machine } = await import(path.join(demo, 'host/core.mjs'));
const arg = (k, d) => { const i = process.argv.indexOf(k); return i > 0 ? process.argv[i + 1] : d; };
const run = arg('--run', 'fbtest 60'), until = new RegExp(arg('--until', 'localhost# ')), out = arg('--out', path.join(demo, 'proof'));
const tag = arg('--tag', 'fb'), every = +arg('--every', 0), events = arg('--events') ? JSON.parse(fs.readFileSync(arg('--events'), 'utf8')) : [];
const maxS = +arg('--max', 120);
fs.mkdirSync(out, { recursive: true });
const t0 = performance.now(), ts = () => ((performance.now() - t0) / 1000).toFixed(2);
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const strip = (s) => s.replace(/\x1b\[[0-9;?]*[A-Za-z]/g, '').replace(/\x1b\][^\x07]*\x07/g, '').replace(/\r/g, '');
let acc = '', line = '';
const m = new Machine({ kernel: fs.readFileSync(path.join(demo, 'kernel/xnu-x86.wasm')), initrd: new Uint8Array(fs.readFileSync(path.join(demo, 'kernel/rootfs-x86.cpio'))),
  memMB: 256, bootargs: process.env.KW_BOOTARGS || '', jit: true, log: () => {}, exit: (c) => console.log(`exit ${c}`),
  write: (_, b) => { const s = new TextDecoder().decode(b); acc += s; line += strip(s); const ls = line.split('\n'); line = ls.pop(); for (const l of ls) console.log(`[${ts()}] ${l}`); } });
m.boot().catch((e) => { console.error(e); process.exit(1); });
const wait = async (re, from = 0, ms = 90000) => { const e = Date.now() + ms; while (Date.now() < e) { if (re.test(strip(acc.slice(from)))) return; await sleep(20); } throw new Error(`timed out waiting for ${re}`); };
await wait(/localhost# /);
const fbm = /\x1b\]kwfb;([0-9a-f]+);(\d+);(\d+)\x07/.exec(acc);
if (!fbm) { console.log('no kwfb line in the boot log'); process.exit(1); }
const fb = { base: parseInt(fbm[1], 16), w: +fbm[2], h: +fbm[3] };
console.log(`[${ts()}] [node] kwfb ${fb.w}x${fb.h} at 0x${fb.base.toString(16)}`);
const hdr = () => new DataView(m.memory.buffer, fb.base, 8192);
function png(file) {
  const h = hdr(), px = Number(h.getBigUint64(32, true)), src = new Uint8Array(m.memory.buffer, px, fb.w * fb.h * 4);
  const raw = Buffer.alloc((fb.w * 3 + 1) * fb.h);
  for (let y = 0, o = 0; y < fb.h; y++) { raw[o++] = 0; for (let x = 0; x < fb.w; x++) { const i = (y * fb.w + x) * 4; raw[o++] = src[i + 2]; raw[o++] = src[i + 1]; raw[o++] = src[i]; } }
  const chunk = (t, d) => { const b = Buffer.alloc(12 + d.length); b.writeUInt32BE(d.length, 0); b.write(t, 4); d.copy(b, 8); b.writeUInt32BE(zlib.crc32(b.subarray(4, 8 + d.length)), 8 + d.length); return b; };
  const ih = Buffer.alloc(13); ih.writeUInt32BE(fb.w, 0); ih.writeUInt32BE(fb.h, 4); ih[8] = 8; ih[9] = 2;
  fs.writeFileSync(file, Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', ih), chunk('IDAT', zlib.deflateSync(raw, { level: 6 })), chunk('IEND', Buffer.alloc(0))]));
  console.log(`[${ts()}] [node] ${path.relative(process.cwd(), file)} (frame ${h.getUint32(16, true)})`);
}
function input(e) {
  const h = hdr(); let head = h.getUint32(20, true); const o = 40 + (head % 256) * 16;
  h.setUint16(o, e.type, true); h.setUint16(o + 2, e.code || 0, true); h.setInt32(o + 4, e.x | 0, true); h.setInt32(o + 8, e.y | 0, true); h.setUint32(o + 12, e.buttons | 0, true);
  h.setUint32(20, (head + 1) >>> 0, true);
}
const from = acc.length;
m.input(new TextEncoder().encode(run + '\n'));
const deadline = Date.now() + maxS * 1000;
let shots = 0, next = every, ei = 0, done = false;
wait(until, from + run.length + 2, maxS * 1000).then(() => { done = true; }, () => { done = true; });
while (hdr().getUint32(16, true) === 0 && !done && Date.now() < deadline) await sleep(10);   // console-only commands end on --until
const tf = performance.now(); if (hdr().getUint32(16, true)) console.log(`[${ts()}] [node] first frame`);
while (!done && Date.now() < deadline) {
  const t = performance.now() - tf;
  while (ei < events.length && events[ei].at <= t) { const e = events[ei++]; if (e.type) input(e); if (e.shot) png(path.join(out, `${tag}-${String(++shots).padStart(2, '0')}.png`)); }
  if (every && t >= next) { png(path.join(out, `${tag}-${String(++shots).padStart(2, '0')}.png`)); next += every; }
  await sleep(10);
}
png(path.join(out, `${tag}-last.png`));
console.log(`[${ts()}] [node] done, ${hdr().getUint32(16, true)} frames presented`);
process.exit(0);
