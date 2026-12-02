// SPDX-License-Identifier: BSD-2-Clause
// Copyright 2026 Gabriel Perez
// Run lifted programs (aarch64 Linux ELFs) on unkernel's Linux in Node: node linux-test.mjs file... -- 'cmd' ...
import { readFileSync } from 'node:fs';
import { basename } from 'node:path';
const { createKernel, MemoryFs } = await import('../linux-side/package/dist/node.mjs');
const a = process.argv.slice(2), k = a.indexOf('--'), files = a.slice(0, k), cmds = a.slice(k + 1);
const t0 = performance.now(), ts = () => ((performance.now() - t0) / 1000).toFixed(2);
const vm = await createKernel({});
const m = new MemoryFs();
for (const f of files) m.writeFile(basename(f).replace(/^out-/, '').replace(/\.linux-arm64$/, ''), new Uint8Array(readFileSync(f)), { mode: 0o755 });
let out = '';
vm.onOutput((b) => { out += new TextDecoder().decode(b); });
const wait = async (re, ms = 60000, from = 0) => { const e = Date.now() + ms; while (Date.now() < e) { if (re.test(out.slice(from).replace(/\r/g, ''))) return true; await new Promise((r) => setTimeout(r, 50)); } return false; };
for (let i = 0; i < 300 && !/READY2/.test(out); i++) { vm.write('echo READY$((1+1))\n'); await wait(/READY2/, 1000); }
await vm.mount('/opt/l', m, { readOnly: true });
console.log(`[${ts()}] linux up, /opt/l mounted`);
for (const c of [...cmds, 'poweroff']) {
  const from = out.length; vm.write(`echo M$((6*7)); ${c}; echo M$((7*7))\n`);
  if (c === 'poweroff') break;
  const s = performance.now(); await wait(/\nM49\n/, 120000, from);
  const t = out.slice(from).replace(/\r/g, ''), mm = t.match(/\nM42\n([\s\S]*?)\nM49\n/);
  console.log(`[${ts()}] $ ${c}\n${mm ? mm[1] : t}\n[${((performance.now() - s) / 1000).toFixed(2)} s]`);
}
await Promise.race([vm.exited, new Promise((r) => setTimeout(r, 5000))]); process.exit(0);
