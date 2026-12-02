#!/usr/bin/env node
// SPDX-License-Identifier: BSD-2-Clause
// Headless XNU/wasm runner: boots, waits for the shell prompt, types each
// command, waits for the prompt again, prints a timestamped transcript.
//   node --experimental-wasm-jspi headless.mjs [-k xnu.wasm] [-i rootfs.cpio] [-m MB] [--prompt RE] [--timeout s] -c 'cmd' -c 'cmd' ...
import fs from 'node:fs';
import { Machine } from './host/core.mjs';
const a = process.argv.slice(2);
let kernel = 'kernel/xnu.wasm', initrd = 'kernel/rootfs.cpio', memMB = 256, cmds = [], prompt = /localhost# /, timeout = 300, boot = '', raw = false, jit = true;
for (let i = 0; i < a.length; i++) {
  const x = a[i];
  if (x === '-k') kernel = a[++i]; else if (x === '-i') initrd = a[++i];
  else if (x === '-m') memMB = +a[++i]; else if (x === '-c') cmds.push(a[++i]);
  else if (x === '--prompt') prompt = new RegExp(a[++i]); else if (x === '--timeout') timeout = +a[++i];
  else if (x === '--boot') boot = a[++i]; else if (x === '--raw') raw = true; else if (x === '--nojit') jit = false;
}
const t0 = performance.now();
const ts = () => ((performance.now() - t0) / 1000).toFixed(2).padStart(7);
let buf = '', line = '';
const strip = (s) => s.replace(/\x1b\[[0-9;?]*[A-Za-z]/g, '').replace(/\r/g, '');
const out = (s) => {
  for (const ch of s) {
    if (ch === '\n') { process.stdout.write(`[${ts()}] ${raw ? line : strip(line)}\n`); line = ''; }
    else line += ch;
  }
};
let waiter = null;
const m = new Machine({
  kernel: fs.readFileSync(kernel), initrd: new Uint8Array(fs.readFileSync(initrd)), memMB, bootargs: boot, jit,
  write: (fd, b) => { const s = new TextDecoder().decode(b); buf += s; out(s); if (waiter) waiter(); },
  exit: (c) => { out('\n'); console.log(`[${ts()}] [machine exit ${c}]`); process.exit(c); },
  log: (s) => console.log(`[${ts()}] [host] ${s}`),
});
const waitPrompt = () => new Promise((res, rej) => {
  const check = () => { const s = strip(buf); if (prompt.test(s)) { buf = ''; waiter = null; res(); } };
  waiter = check; check();
});
const timer = setTimeout(() => { out('\n'); console.log(`[${ts()}] [timeout ${timeout}s]`); process.exit(2); }, timeout * 1000);
m.boot().catch((e) => { console.error(e); process.exit(1); });
(async () => {
  await waitPrompt();
  console.log(`[${ts()}] [first prompt]`);
  for (const c of cmds) {
    const s = performance.now();
    m.input(new TextEncoder().encode(c + '\n'));
    await waitPrompt();
    console.log(`[${ts()}] [done in ${((performance.now() - s) / 1000).toFixed(2)}s: ${c}]`);
  }
  out('\n'); clearTimeout(timer);
  const j = m.jitStats; console.log(`[${ts()}] [jit ${jit ? 'on' : 'off'}: ${j.compiles} compiles, ${(j.bytes / 1024).toFixed(0)} KiB, ${j.ms.toFixed(0)} ms compiling, ${j.frees} frees, ${j.failures} failures${j.errors.length ? ': ' + j.errors[0] : ''}]`);
  process.exit(0);
})();
