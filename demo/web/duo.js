// SPDX-License-Identifier: BSD-2-Clause
// Copyright 2026 Gabriel Perez
import { createKernel } from '/unkernel/web.mjs';
const $ = (s) => document.querySelector(s);
const mk = (el) => { const t = new Terminal({ theme: { background: '#08090b' }, fontFamily: 'ui-monospace, monospace', fontSize: 13, scrollback: 4000 });
  const f = new FitAddon.FitAddon(); t.loadAddon(f); t.open(el); new ResizeObserver(() => f.fit()).observe(el); f.fit(); return t; };
const tl = mk($('#tl')), td = mk($('#td'));
const enc = new TextEncoder(), t0 = performance.now(), secs = () => ((performance.now() - t0) / 1000).toFixed(2) + ' s';
const state = { linux: false, darwin: false }, mute = { darwin: false };
const acc = { linux: '', darwin: '' }, dec = new TextDecoder(), dec2 = new TextDecoder();
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

// Darwin: the same worker as the main page
const dw = new Worker(new URL('./worker.mjs', location.href), { type: 'module' });
const dsend = (s) => { const data = enc.encode(s); dw.postMessage({ type: 'input', data }, [data.buffer]); };
dw.onmessage = ({ data: m }) => {
  if (m.type === 'output') { if (!mute.darwin) td.write(m.data); acc.darwin += dec.decode(m.data, { stream: true }); }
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
let hole;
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
  hole = new MemoryFs();   // a live file channel between the page and Linux, both ways (teleport snapshots)
  await vm.mount('/opt/hole', hole, { readOnly: false });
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

// TELEPORT: a running process moves between kernels. lua-lifted is one x86-64 Linux ELF, lifted once by pisco; the
// XNU side runs its arm64 Mach-O build, the Linux side its aarch64 ELF build of the same C. "!teleport" on its stdin
// snapshots the guest (registers, writable image pages, stack, heap) at that read; the snapshot crosses the page and
// the other side's lifted Lua goes on from it, with every variable, table and closure it had.
const untilIn = async (side, re, from, ms = 30000) => { for (let i = 0; i < ms / 100; i++) { if (re.test(strip(acc[side].slice(from)))) return; await sleep(100); } throw new Error(`timeout on ${side}: ${re}`); };
const lua = async (side, lines) => { const send = side === 'linux' ? (x) => vm.write(x) : dsend;
  for (const l of lines) { const from = acc[side].length; send(l + '\n'); await untilIn(side, /\n> $/, from, 20000).catch(() => {}); await sleep(250); } };
const b64 = (u8) => { let s = ''; for (let i = 0; i < u8.length; i += 0x8000) s += String.fromCharCode(...u8.subarray(i, i + 0x8000)); return btoa(s); };
const unb64 = (t) => Uint8Array.from(atob(t.replace(/\s+/g, '')), (c) => c.charCodeAt(0));
async function pasteDarwin(text, file) {   // fast typing into XNU: echo off, cat > file, lines in small bursts, ^D
  dsend(`stty -echo; cat > ${file}; stty echo\n`); await sleep(400);
  const lines = text.match(/.{1,76}/g);
  for (let i = 0; i < lines.length; i += 8) { dsend(lines.slice(i, i + 8).join('\n') + '\n'); await sleep(40); }
  await sleep(300); dsend('\x04'); await sleep(400);
}
async function teleport() {
  const r = { hops: [] };
  // 1. a Lua on Darwin builds some state
  let from = acc.darwin.length;
  dsend('clear; PISETTA_SNAP=/tmp/t.snap lua-lifted\n'); await untilIn('darwin', /\n> $/, from);
  await lua('darwin', ['who = {"XNU"}; x = 6*7; t = {} for i = 1, 1000 do t[i] = i*i end',
    'function where() return table.concat(who, " -> ") end',
    'print("built on " .. who[1] .. ":", x, #t, t[1000], where())']);
  // 2. snapshot it there; carry it out through the terminal (gzip, md5, base64)
  from = acc.darwin.length; dsend('!teleport\n'); await untilIn('darwin', /teleport snapshot of/, from); await sleep(500);
  mute.darwin = true;   // the base64 goes to the page, not onto the screen
  const out = await capture('darwin', 'gzip -9c /tmp/t.snap > /tmp/t.gz; md5sum < /tmp/t.gz; base64 /tmp/t.gz').finally(() => (mute.darwin = false));
  const [md5, ...rest] = out.split('\n'), gz = unb64(rest.join(''));
  r.hops.push({ from: 'darwin', gz: gz.length, md5: md5.slice(0, 32) });
  td.write(`\r\n\x1b[35m[page] ${gz.length} bytes of gzip'd snapshot carried out of XNU's terminal (md5 ${md5.slice(0, 8)}…), into Linux's /opt/hole\x1b[0m\r\n`);
  // 3. into Linux through /opt/hole; check it, and go on there
  hole.writeFile('t.gz', gz);
  from = acc.linux.length;
  vm.write(`clear; [ "$(md5sum < /opt/hole/t.gz | cut -c1-32)" = "${md5.slice(0, 32)}" ] && echo "md5 ok: $((6*7))" && gunzip -c /opt/hole/t.gz > /tmp/t.snap && PISETTA_SNAP=/tmp/t.snap PISETTA_RESTORE=/tmp/t.snap lua-lifted\n`);
  await untilIn('linux', /md5 ok: 42[\s\S]*teleported/, from);
  await lua('linux', ['', 'who[#who + 1] = "Linux"; print("on Linux now:", x, #t, t[1000], where())']);
  // 4. and back: snapshot on Linux, out through /opt/hole, typed into XNU, resumed there
  from = acc.linux.length; vm.write('!teleport\n'); await untilIn('linux', /teleport snapshot of/, from); await sleep(300);
  from = acc.linux.length; vm.write(`gzip -9c /tmp/t.snap > /opt/hole/back.gz; echo "back $((6*7))"\n`); await untilIn('linux', /back 42/, from); await sleep(200);
  const back = hole.readFile('back.gz'); r.hops.push({ from: 'linux', gz: back.length });
  mute.darwin = true; await pasteDarwin(b64(back), '/tmp/t.b64').finally(() => (mute.darwin = false));
  td.write(`\r\n\x1b[35m[page] ${back.length} bytes of gzip'd snapshot from Linux's /opt/hole, typed into XNU\x1b[0m\r\n`);
  from = acc.darwin.length;
  dsend('base64 -d /tmp/t.b64 | gunzip > /tmp/t.snap && PISETTA_SNAP=/tmp/t.snap PISETTA_RESTORE=/tmp/t.snap lua-lifted\n');
  await untilIn('darwin', /teleported/, from);
  await lua('darwin', ['', 'who[#who + 1] = "XNU"; print("home again:", x, #t, t[1000], where())']);
  return r;
}
window.__duo.teleport = teleport;
$('#tp').onclick = () => teleport().catch((e) => console.log('teleport', e.message));
$('#db').onclick = () => dbhole().catch((e) => console.log(e.message));
$('#wh').onclick = () => wormhole().catch((e) => console.log(e.message));
