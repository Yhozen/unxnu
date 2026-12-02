#!/usr/bin/env node
// SPDX-License-Identifier: BSD-2-Clause
// Copyright 2026 Gabriel Perez
// Teleport, headless, no browser: XNU (demo/host/core.mjs) and unkernel Linux (npm unkernel) booted in one Node
// process. A lifted x86-64 Lua builds state on XNU, is snapshotted at a stdin read, resumes on Linux, and comes back.
//   node --experimental-wasm-jspi tools/teleport-node.mjs [--hops N]
import fs from 'node:fs';
import path from 'node:path';
import { gunzipSync } from 'node:zlib';
import { createHash } from 'node:crypto';
const here = path.dirname(new URL(import.meta.url).pathname), demo = path.join(here, '..');
const { Machine } = await import(path.join(demo, 'host/core.mjs'));
const { createKernel, MemoryFs } = await import(path.join(demo, '../linux-side/package/dist/node.mjs'));
const a = process.argv.slice(2); let hops = 2; for (let i = 0; i < a.length; i++) if (a[i] === '--hops') hops = +a[++i];
const t0 = performance.now(), ts = () => ((performance.now() - t0) / 1000).toFixed(2).padStart(6);
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const strip = (s) => s.replace(/\x1b\[[0-9;?]*[A-Za-z]/g, '').replace(/\x1b\][^\x07]*\x07/g, '').replace(/\r/g, '');
const acc = { xnu: '', linux: '' }, quiet = { xnu: false, linux: false }, part = { xnu: '', linux: '' };
const show = (side, s) => { acc[side] += s; if (quiet[side]) return; part[side] += strip(s);
  const ls = part[side].split('\n'); part[side] = ls.pop(); for (const l of ls) console.log(`[${ts()}] ${side === 'xnu' ? '  XNU' : 'Linux'} | ${l}`); };
const until = async (side, re, from, ms = 60000) => { const e = Date.now() + ms; while (Date.now() < e) { if (re.test(strip(acc[side].slice(from)))) return strip(acc[side].slice(from)); await sleep(50); } throw new Error(`${side}: timed out waiting for ${re}`); };
// XNU
const x = new Machine({ kernel: fs.readFileSync(path.join(demo, 'kernel/xnu-x86.wasm')), initrd: new Uint8Array(fs.readFileSync(path.join(demo, 'kernel/rootfs-x86.cpio'))),
  memMB: 256, bootargs: '', jit: true, write: (fd, b) => show('xnu', new TextDecoder().decode(b)), exit: (c) => console.log(`XNU exit ${c}`), log: () => {} });
x.boot().catch((e) => { console.error(e); process.exit(1); });
const xs = (s) => x.input(new TextEncoder().encode(s));
// Linux
quiet.xnu = true; quiet.linux = true;
const vm = await createKernel({}); vm.onOutput((b) => show('linux', new TextDecoder().decode(b)));
const ls = (s) => vm.write(s);
await until('xnu', /localhost# /, 0, 60000);
for (let i = 0; i < 200 && !/READY2/.test(acc.linux); i++) { ls('echo READY$((1+1))\n'); await sleep(200); }
const lifted = fs.readFileSync(path.join(demo, '../pisetta/out-lua.linux-arm64'));
const bin = new MemoryFs(); bin.writeFile('lua-lifted', new Uint8Array(lifted), { mode: 0o755 }); await vm.mount('/opt/l', bin, { readOnly: true });
const hole = new MemoryFs(); await vm.mount('/opt/hole', hole, { readOnly: false });
console.log(`[${ts()}] both kernels up: XNU (zsh) and Linux (busybox sh); lifted Lua mounted on Linux at /opt/l`);
quiet.xnu = false; quiet.linux = false;
const md5 = (b) => createHash('md5').update(b).digest('hex');
const lua = async (side, lines) => { const send = side === 'xnu' ? xs : ls;
  for (const l of lines) { const f = acc[side].length; send(l + '\n'); await until(side, /\n> $/, f, 30000); } };
const result = { hops: [] };
// 1. XNU builds state
let f = acc.xnu.length; xs('PISETTA_SNAP=/tmp/t.snap lua-lifted\n'); await until('xnu', /\n> $/, f);
await lua('xnu', ['who = {"XNU"}; x = 6*7; t = {} for i = 1, 1000 do t[i] = i*i end', 'function where() return table.concat(who, " -> ") end',
  'print("built on " .. who[1] .. ":", x, #t, t[1000], where())']);
let on = 'xnu';
for (let h = 0; h < hops; h++) {
  const to = on === 'xnu' ? 'linux' : 'xnu', t1 = performance.now();
  f = acc[on].length; (on === 'xnu' ? xs : ls)('!teleport\n'); await until(on, /teleport snapshot of[\s\S]*\n.*# $/, f);
  let gz;
  if (on === 'xnu') {   // out of XNU: through its terminal, as text
    quiet.xnu = true; f = acc.xnu.length;
    xs('echo B64-$((6*7)); gzip -9c /tmp/t.snap | base64; echo B64-$((7*7))\n');
    const t = await until('xnu', /\nB64-42\n[\s\S]*\nB64-49\n/, f); quiet.xnu = false;
    gz = Buffer.from(t.match(/\nB64-42\n([\s\S]*?)\nB64-49\n/)[1].replace(/\s+/g, ''), 'base64');
    console.log(`[${ts()}] [node] ${gz.length} bytes of gzip'd snapshot out of XNU's terminal (md5 ${md5(gz).slice(0, 8)}, gunzips to ${gunzipSync(gz).length})`);
  } else {               // out of Linux: through /opt/hole
    f = acc.linux.length; ls('gzip -9c /tmp/t.snap > /opt/hole/t.gz; echo OUT-$((6*7))\n'); await until('linux', /OUT-42/, f);
    gz = Buffer.from(hole.readFile('t.gz'));
    console.log(`[${ts()}] [node] ${gz.length} bytes of gzip'd snapshot out of Linux's /opt/hole (md5 ${md5(gz).slice(0, 8)})`);
  }
  f = acc[to].length;
  if (to === 'linux') { hole.writeFile('in.gz', new Uint8Array(gz)); ls(`[ "$(md5sum < /opt/hole/in.gz | cut -c1-32)" = ${md5(gz)} ] && echo "md5 ok $((6*7))" && gunzip -c /opt/hole/in.gz > /tmp/t.snap && PISETTA_SNAP=/tmp/t.snap PISETTA_RESTORE=/tmp/t.snap /opt/l/lua-lifted\n`); }
  else {                 // into XNU: typed (echo off), in bursts its tty takes
    quiet.xnu = true; xs('stty -echo; cat > /tmp/t.b64; stty echo\n'); await sleep(300);
    const lines = gz.toString('base64').match(/.{1,76}/g); for (let i = 0; i < lines.length; i += 8) { xs(lines.slice(i, i + 8).join('\n') + '\n'); await sleep(25); }
    await sleep(200); xs('\x04'); await until('xnu', /# $/, f); quiet.xnu = false;
    f = acc.xnu.length; xs(`base64 -d /tmp/t.b64 > /tmp/t.gz && [ "$(md5sum < /tmp/t.gz | cut -c1-32)" = ${md5(gz)} ] && echo "md5 ok $((6*7))" && gunzip -c /tmp/t.gz > /tmp/t.snap && PISETTA_SNAP=/tmp/t.snap PISETTA_RESTORE=/tmp/t.snap lua-lifted\n`);
  }
  await until(to, /md5 ok 42[\s\S]*teleported/, f);
  const name = to === 'xnu' ? 'XNU' : 'Linux';
  await lua(to, ['', `who[#who + 1] = "${name}"; print("now on ${name}:", x, #t, t[1000], where())`]);
  result.hops.push({ from: on, to, gz: gz.length, md5: md5(gz), s: +((performance.now() - t1) / 1000).toFixed(2) });
  on = to;
}
const line = strip(acc[on]).split('\n').filter((l) => /now on/.test(l)).pop();
console.log(`[${ts()}] [node] done: ${JSON.stringify(result)}\n[${ts()}] [node] last line: ${line}`);
process.exit(/42\s+1000\s+1000000/.test(line) ? 0 : 1);
