// SPDX-License-Identifier: MIT
// Copyright 2026 Gabriel Perez
// The page: boots XNU/wasm in a worker (worker.mjs), shows its boot log, then launches the desktop (an arm64 Mach-O,
// macapp/desktop) and draws XNU's /dev/fb0 frames on the canvas; mouse and keys go back into the kernel's input ring.
const $ = (s) => document.querySelector(s);
const params = new URLSearchParams(location.search);
const status = $('#status'), dot = $('#dot'), fb = $('#fb'), ctx = fb.getContext('2d');
const t0 = performance.now(), secs = (ms) => (ms / 1000).toFixed(2) + ' s';
if (typeof WebAssembly.Suspending !== 'function') { status.textContent = 'needs WebAssembly JSPI (Chrome 137+)'; throw new Error('no JSPI'); }

// the console: XNU's serial console in xterm, in a glass card
const term = new Terminal({ theme: { background: 'rgba(0,0,0,0)', foreground: '#ededed', cursor: '#45d483' }, allowTransparency: true,
  fontFamily: '"Geist Mono", ui-monospace, monospace', fontSize: 12.5, cursorBlink: true, scrollback: 5000 });
const fit = new FitAddon.FitAddon(); term.loadAddon(fit); term.open($('#term'));
const enc = new TextEncoder(), dec = new TextDecoder();
const worker = new Worker(new URL('./worker.mjs', location.href), { type: 'module' });
const send = (text) => { const data = enc.encode(text); worker.postMessage({ type: 'input', data }, [data.buffer]); };
term.onData(send);
const consoleEl = $('#console');
const showConsole = (on) => { consoleEl.classList.toggle('open', on); $('#tb-console').setAttribute('aria-pressed', on); if (on) { fit.fit(); term.focus(); } else fb.focus(); };
$('#tb-console').onclick = () => showConsole(!consoleEl.classList.contains('open'));
$('#c-close').onclick = () => showConsole(false);
new ResizeObserver(() => { if (consoleEl.classList.contains('open')) fit.fit(); }).observe($('#term'));
let ready = false;
term.onResize(() => { if (ready) send(`\x1b]kw;${term.rows};${term.cols}\x07`); });

// the boot log, streamed over the display until the first frame
const bootlog = $('#bootlog'), boot = $('#boot'); let logText = '', rawLog = '', live = false, sentCmd = '';
const strip = (s) => s.replace(/\x1b\][^\x07]*\x07/g, '').replace(/\x1b\[[0-9;?]*[A-Za-z]/g, '').replace(/\x1b[()][A-Z0-9]/g, '').replace(/\r/g, '');
function bootLine(text) {
  if (live) return;
  rawLog = (rawLog + text).slice(-24000);                 /* escapes can span chunks: strip the whole tail */
  let t = strip(rawLog).replace(/[\x00-\x08\x0b-\x1f\x7f]/g, '');
  /* from the first prompt on, zsh's line editor redraws (PROMPT_SP padding, echo): show the command the page sent */
  const p = t.indexOf('localhost# ');
  if (p >= 0) t = t.slice(0, t.lastIndexOf('\n', p) + 1) + `localhost# ${sentCmd || ''}`;
  const fit = Math.max(8, Math.floor((boot.clientHeight - 64) / (parseFloat(getComputedStyle(bootlog).lineHeight) || 16)));
  logText = t.split('\n').slice(-fit).join('\n');
  bootlog.innerHTML = logText.replace(/[&<]/g, (c) => (c === '&' ? '&amp;' : '&lt;'))
    .replace(/^(Darwin Kernel Version.*)$/m, '<span class="hl">$1</span>').replace(/^(kwfb: .*)$/m, '<span class="k">$1</span>')
    .replace(/^(load_init_program.*)$/m, '<span class="hl">$1</span>');
}
const tick = setInterval(() => { if (!live) $('#boot-t').textContent = secs(performance.now() - t0); }, 50);

// the display
const marks = {};
function onFrame(m) {
  ctx.putImageData(new ImageData(new Uint8ClampedArray(m.pixels), m.width, m.height), 0, 0);
  frames++;
  if (!live) {
    live = true; clearInterval(tick); marks.frame = performance.now() - t0;
    fb.classList.add('live'); boot.classList.add('gone'); fb.focus();
    status.textContent = `Darwin up in ${secs(marks.prompt)} · desktop in ${secs(marks.frame)}`;
    document.title = 'LIVE · ' + document.title;
  }
}
let frames = 0;

// input: the canvas's pointer and keys, as kwfb events (macapp/kwfb.h)
const fbin = (events) => worker.postMessage({ type: 'fbinput', events });
let buttons = 0, pendingMove = null;
const at = (e) => { const r = fb.getBoundingClientRect(); return { x: Math.round((e.clientX - r.left) * 1024 / r.width), y: Math.round((e.clientY - r.top) * 640 / r.height) }; };
fb.addEventListener('pointermove', (e) => { pendingMove = at(e); });
const flushMove = () => { if (pendingMove) { fbin([{ type: 1, ...pendingMove, buttons }]); pendingMove = null; } };
(function raf() { flushMove(); requestAnimationFrame(raf); })();
fb.addEventListener('pointerdown', (e) => { fb.focus(); fb.setPointerCapture(e.pointerId); pendingMove = at(e); flushMove(); buttons = 1; fbin([{ type: 1, ...at(e), buttons }]); e.preventDefault(); });
fb.addEventListener('pointerup', (e) => { pendingMove = at(e); flushMove(); buttons = 0; fbin([{ type: 1, ...at(e), buttons }]); });
fb.addEventListener('contextmenu', (e) => e.preventDefault());
const KEYS = { Enter: 13, Backspace: 8, Escape: 27, Tab: 9, ArrowLeft: 0xE001, ArrowRight: 0xE002, ArrowUp: 0xE003, ArrowDown: 0xE004,
  Control: 0xE010, Shift: 0xE011, Alt: 0xE012 };   // bare modifiers only reach apps that want them (Doom)
const held = new Map();   // e.code → the code sent on key down, so the key up matches it
fb.addEventListener('keydown', (e) => {
  let code = KEYS[e.key];
  // desktop shortcuts (macapp/kwfb.h KWFB_K_CMD): ⌘-letter, ⌃Space / ⌘Space (Spotlight), F3 / ⌃↑ (Mission Control)
  if ((e.metaKey || e.ctrlKey) && e.key === ' ') code = 0xE120;
  else if (e.key === 'F3' || (e.ctrlKey && e.key === 'ArrowUp')) code = 0xE180;
  else if (e.metaKey && e.key.length === 1) code = 0xE100 + e.key.toLowerCase().charCodeAt(0);
  if (!code && e.key.length === 1) code = e.ctrlKey && /[a-z]/i.test(e.key) ? e.key.toUpperCase().charCodeAt(0) & 31 : e.key.codePointAt(0);
  if (!code || (e.metaKey && code < 0xE100)) return;
  held.set(e.code, code); e.preventDefault(); fbin([{ type: 2, code }]);
});
fb.addEventListener('keyup', (e) => { const code = held.get(e.code); if (code) { held.delete(e.code); fbin([{ type: 3, code }]); } });
fb.addEventListener('blur', () => { const up = [...held.values()].map((code) => ({ type: 3, code })); held.clear(); if (up.length) fbin(up); });

// demos
const tz = (() => { const o = -new Date().getTimezoneOffset() / 60; return `<${o < 0 ? '-' : '+'}${String(Math.abs(o)).padStart(2, '0')}>${-o}`; })();
const desktopCmd = (open) => `TZ='${tz}' desktop --open ${open} &!\n`; // in the background: the console keeps its zsh
let desktopRunning = false;
function launchDesktop(open = params.get('open') || 'about,life') {
  if (desktopRunning) { fb.focus(); return; }
  desktopRunning = true; status.textContent = 'starting the desktop…'; send(desktopCmd(open));
  sentCmd = desktopCmd(open).trim(); bootLine('');
}
$('#d-desktop').onclick = () => launchDesktop();
$('#d-console').onclick = () => showConsole(true);
$('#d-pisetta').onclick = () => {
  showConsole(true); send('lifted\n'); // runs next to the desktop; Activity Monitor shows the lifted processes
};

worker.onmessage = ({ data: m }) => {
  if (m.type === 'output') { const s = dec.decode(m.data, { stream: true }); term.write(m.data); bootLine(s); }
  else if (m.type === 'frame') onFrame(m);
  else if (m.type === 'mark') {
    marks[m.name] = m.ms;
    if (m.name === 'fetched') $('#boot-what').textContent = 'booting XNU 12377.121.6 (wasm64, kwemu arm64 + x86-64 JIT)…';
    if (m.name === 'start') { status.textContent = 'booting'; dot.className = 'dot busy'; }
    if (m.name === 'prompt') {
      ready = true; dot.className = 'dot on';
      status.textContent = `Darwin up in ${secs(m.ms)}`;
      $('#boot-what').textContent = `launchd → zsh in ${secs(m.ms)}; starting the desktop (arm64 Mach-O)…`;
      document.querySelectorAll('.chip[disabled]').forEach((b) => (b.disabled = false));
      send(`\x1b]kw;${term.rows};${term.cols}\x07`);
      if (params.get('auto') !== '0') launchDesktop();
    }
  } else if (m.type === 'jit') $('#jit').textContent = m.on ? `JIT ${m.stats.compiles} blocks` : 'JIT off';
  else if (m.type === 'exit') { status.textContent = `XNU exited (${m.code})`; dot.className = 'dot'; }
  else if (m.type === 'error') { status.textContent = 'error: ' + m.text; dot.className = 'dot'; }
};
status.textContent = 'fetching';
worker.postMessage({ type: 'boot', files: { kernel: params.get('kernel') || 'xnu-x86.wasm', initrd: params.get('initrd') || 'rootfs-x86.cpio', jit: params.get('jit') !== '0' } });
const capEl = $('#caption');
function caption(html) {   // the recorder's story captions (fade between them)
  capEl.style.opacity = 0;
  setTimeout(() => { capEl.innerHTML = html; capEl.style.opacity = 1; }, 180);
}
window.__mac = { send, fbin, marks, caption, get frames() { return frames; }, get ready() { return ready; }, get live() { return live; }, showConsole, launchDesktop,
  dump: () => { const b = term.buffer.active; const out = []; for (let i = 0; i < b.length; i++) out.push(b.getLine(i).translateToString(true)); return out.join('\n'); } };
