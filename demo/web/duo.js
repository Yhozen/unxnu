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
  } catch (e) { $('#ls').textContent = 'error: ' + e.message; console.log('linux error', e.stack || e); }
})();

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
$('#wh').onclick = () => wormhole().catch((e) => console.log(e.message));
