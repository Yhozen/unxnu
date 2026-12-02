// SPDX-License-Identifier: BSD-2-Clause
// Copyright 2026 Gabriel Perez
import { createKernel } from '/unkernel/web.mjs';
const $ = (s) => document.querySelector(s);
const mk = (el) => { const t = new Terminal({ theme: { background: '#08090b' }, fontFamily: 'ui-monospace, monospace', fontSize: 13, scrollback: 4000 });
  const f = new FitAddon.FitAddon(); t.loadAddon(f); t.open(el); new ResizeObserver(() => f.fit()).observe(el); f.fit(); return t; };
const tl = mk($('#tl')), td = mk($('#td'));
const enc = new TextEncoder(), t0 = performance.now(), secs = () => ((performance.now() - t0) / 1000).toFixed(2) + ' s';
const state = { linux: false, darwin: false };
const acc = { linux: '', darwin: '' }, dec = new TextDecoder(), dec2 = new TextDecoder();
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

// Darwin: the same worker as the main page
const dw = new Worker(new URL('./worker.mjs', location.href), { type: 'module' });
const dsend = (s) => { const data = enc.encode(s); dw.postMessage({ type: 'input', data }, [data.buffer]); };
dw.onmessage = ({ data: m }) => {
  if (m.type === 'output') { td.write(m.data); acc.darwin += dec.decode(m.data, { stream: true }); }
  else if (m.type === 'mark' && m.name === 'prompt' && !state.darwin) { state.darwin = true; dsend(`\x1b]kw;${td.rows};${td.cols}\x07`); $('#ds').textContent = `zsh prompt at ${secs()}`; }
  else if (m.type === 'error') $('#ds').textContent = 'error: ' + m.text;
};
dw.postMessage({ type: 'boot', files: { kernel: 'xnu-x86.wasm', initrd: 'rootfs-x86.cpio', jit: true } });
td.onData(dsend);
td.onResize(({ rows, cols }) => state.darwin && dsend(`\x1b]kw;${rows};${cols}\x07`));

// Linux: unkernel's SDK, base system (busybox), no distro download
let vm;
(async () => {
  try {
    vm = await createKernel();
    let seen = '';
    vm.onOutput((b) => { tl.write(b); acc.linux += dec2.decode(b, { stream: true }); if (!state.linux) { seen = (seen + new TextDecoder().decode(b)).slice(-2000);
      if (/~ # /.test(seen.replace(/\x1b\[[0-9;?]*[A-Za-z]/g, ''))) { state.linux = true; $('#ls').textContent = `shell at ${secs()}`; } } });
    tl.onData((s) => vm.write(s));
    vm.resize(tl.cols, tl.rows); tl.onResize(({ cols, rows }) => vm.resize(cols, rows));
    mountPorts().catch((e) => console.log('ports mount', e.message));
  } catch (e) { $('#ls').textContent = 'error: ' + e.message; console.log('linux error', e.stack || e); }
})();

// The same SQLite 3.50.4 / Lua 5.4.7 / QuickJS 2026-06-04 / MicroPython 1.29.0 sources, built three ways (x86guest/ports/build.sh): a static aarch64 Linux ELF,
// mounted into the Linux VM from page memory, and arm64 + x86_64 Mach-O slices already in the XNU rootfs.
async function mountPorts() {
  const get = async (n) => new Uint8Array(await (await fetch('/ports/' + n)).arrayBuffer());
  const fs = { bin: {}, share: {} };
  const [sq, lu, qj, mp, sql, lua, js, py] = await Promise.all(['sqlite3.linux-arm64', 'lua.linux-arm64', 'qjs.linux-arm64', 'micropython.linux-arm64', 'demo.sql', 'demo.lua', 'demo.js', 'demo.py'].map(get));
  const { MemoryFs } = await import('/unkernel/web.mjs');
  const m = new MemoryFs();
  m.writeFile('bin/sqlite3', sq, { mode: 0o755 }); m.writeFile('bin/lua', lu, { mode: 0o755 }); m.writeFile('bin/qjs', qj, { mode: 0o755 }); m.writeFile('bin/micropython', mp, { mode: 0o755 });
  m.writeFile('share/demo.sql', sql); m.writeFile('share/demo.lua', lua); m.writeFile('share/demo.js', js); m.writeFile('share/demo.py', py);
  // pisetta: the same x86-64 Linux ELFs, lifted by pisco; this side gets the aarch64 Linux build of each lifted C
  // (XNU has the arm64 Mach-O build of the same C in /usr/bin/*-lifted)
  const lifted = ['hi', 'sqlite3', 'lua', 'qjs', 'coremark'];
  (await Promise.allSettled(lifted.map((n) => get('../lifted/' + n)))).forEach((r, i) => {
    if (r.status === 'fulfilled' && r.value.length > 1000) m.writeFile(`bin/${lifted[i]}-lifted`, r.value, { mode: 0o755 }); });
  await vm.mount('/opt/ports', m, { readOnly: true });
  state.ports = true;
  vm.write('export PATH=/opt/ports/bin:$PATH; clear\n');
  $('#ls').textContent += ' · /opt/ports mounted';
}
const both = (l, d) => { if (vm) vm.write(l + '\n'); dsend(d + '\n'); };
$('#line').addEventListener('keydown', (e) => { if (e.key === 'Enter') { both(e.target.value, e.target.value); e.target.value = ''; } });
document.querySelectorAll('.cmd button').forEach((b) => (b.onclick = () => both(b.dataset.l || b.dataset.c, b.dataset.d || b.dataset.c)));
window.__duo = { both, get ready() { return state.linux && state.darwin; }, state,
  dump: () => [tl, td].map((t) => { const b = t.buffer.active, o = []; for (let i = 0; i < b.length; i++) o.push(b.getLine(i).translateToString(true)); return o.join('\n').replace(/\n+$/, '\n'); }) };

// The wormhole: text leaves one kernel's pipe, crosses the page, and enters the other kernel's pipe.
// Markers are printed by arithmetic ($((6*7)) -> 42) so the echoed command line never matches them.
const strip = (t) => t.replace(/\x1b\[[0-9;?]*[A-Za-z]/g, '').replace(/\r/g, '');
async function capture(side, cmd) {
  const send = side === 'linux' ? (x) => vm.write(x) : dsend;
  const from = acc[side].length;
  send(`echo WH-$((6*7)); ${cmd}; echo WH-$((7*7))\n`);
  for (let i = 0; i < 200; i++) { await sleep(100);
    const t = strip(acc[side].slice(from)), m = t.match(/\nWH-42\n([\s\S]*?)\nWH-49\n/); if (m) return m[1].trim(); }
  throw new Error('no reply from ' + side);
}
async function feed(side, b64, decode) {
  const send = side === 'linux' ? (x) => vm.write(x) : dsend;
  send('rm -f /tmp/wh\n'); await sleep(200);
  for (const chunk of b64.split(/\s+/).join('').match(/.{1,56}/g)) { send(`echo ${chunk} >> /tmp/wh\n`); await sleep(120); }
  send(decode + '\n');
}
async function wormhole() {
  const fromLinux = await capture('linux', 'cat /proc/version | gzip -9 | base64');
  await feed('darwin', fromLinux, "echo '--- arrived from Linux, decoded by an x86-64 Mach-O busybox:'; busybox-x86_64 base64 -d /tmp/wh | busybox-x86_64 gunzip");
  await sleep(1500);
  const fromDarwin = await capture('darwin', '{ uname -srm; arch -x86_64 uhello; } | gzip -9 | base64');
  await feed('linux', fromDarwin, "echo '--- arrived from Darwin, decoded by Linux busybox:'; base64 -d /tmp/wh | gunzip");
  return { fromLinux, fromDarwin };
}
window.__duo.wormhole = wormhole;

// One SQLite database file, three ISAs, two kernels: Linux (aarch64 ELF) creates it, it crosses the page,
// Darwin's x86-64 Mach-O and arm64 Mach-O each add a row, and it comes back to Linux, which reads all of it.
const Q = (sql) => `"${sql}"`;
async function dbhole() {
  const lsq = '/opt/ports/bin/sqlite3';
  const a = await capture('linux', `rm -f /tmp/w.db; ${lsq} /tmp/w.db ${Q("create table hop(n integer primary key, kernel, isa, binary); insert into hop(kernel,isa,binary) values('Linux 7.3', 'aarch64', 'ELF');")} && gzip -9c /tmp/w.db | base64`);
  await feed('darwin', a, `echo '--- w.db arrived from Linux:'; base64 -d /tmp/wh | gunzip > /tmp/w.db && ` +
    `arch -x86_64 sqlite3 /tmp/w.db ${Q("insert into hop(kernel,isa,binary) values('XNU 12377', 'x86_64', 'Mach-O');")} && ` +
    `sqlite3 /tmp/w.db ${Q("insert into hop(kernel,isa,binary) values('XNU 12377', 'arm64', 'Mach-O'); select * from hop;")}`);
  await sleep(2500);
  const b = await capture('darwin', 'gzip -9c /tmp/w.db | base64');
  await feed('linux', b, `echo '--- w.db came back from Darwin:'; base64 -d /tmp/wh | gunzip > /tmp/w.db && ` +
    `${lsq} -box /tmp/w.db ${Q("select n, kernel, isa, binary from hop order by n;")}`);
  return { toDarwin: a.length, toLinux: b.length };
}
window.__duo.dbhole = dbhole;
$('#db').onclick = () => dbhole().catch((e) => console.log(e.message));
$('#wh').onclick = () => wormhole().catch((e) => console.log(e.message));
