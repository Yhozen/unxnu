// SPDX-License-Identifier: BSD-2-Clause
// Copyright 2026 Gabriel Perez
(() => {
  const $ = (s) => document.querySelector(s);
  const status = $('#status');
  const params = new URLSearchParams(location.search);
  if (typeof WebAssembly.Suspending !== 'function') { status.textContent = 'This browser needs WebAssembly JSPI (Chrome 137+).'; return; }
  const term = new Terminal({ theme: { background: '#08090b', foreground: '#ecebe6' }, fontFamily: 'ui-monospace, "JetBrains Mono", monospace',
    fontSize: +(params.get('fs') || 13), cursorBlink: true, scrollback: 5000 });
  const fit = new FitAddon.FitAddon(); term.loadAddon(fit); term.open($('#terminal'));
  new ResizeObserver(() => fit.fit()).observe($('#terminal')); fit.fit();
  const enc = new TextEncoder();
  const worker = new Worker(new URL('./worker.mjs', location.href), { type: 'module' });
  const send = (text) => { const data = enc.encode(text); worker.postMessage({ type: 'input', data }, [data.buffer]); };
  term.onData(send);
  let ready = false, queue = [];
  // the terminal size goes to XNU's console tty in band (bsd/dev/wasm/km.c): winsize + SIGWINCH
  const sendSize = () => { if (ready) send(`\x1b]kw;${term.rows};${term.cols}\x07`); };
  term.onResize(sendSize);
  const buttons = [...document.querySelectorAll('#demos button')];
  buttons.forEach((b) => { b.disabled = true; b.onclick = () => { term.focus(); send(b.dataset.cmd + '\n'); }; });
  const fmt = (ms) => (ms / 1000).toFixed(2) + ' s';
  worker.onmessage = ({ data: m }) => {
    if (m.type === 'output') term.write(m.data);
    else if (m.type === 'size') $(m.name.includes('wasm') ? '#s-kernel' : '#s-initrd').textContent = (m.bytes / 1048576).toFixed(2) + ' MiB';
    else if (m.type === 'mark') {
      const el = $('#m-' + m.name); if (el) el.textContent = fmt(m.ms);
      if (m.name === 'start') status.textContent = 'booting XNU…';
      if (m.name === 'prompt') {
        ready = true; $('#dot').classList.add('on'); status.textContent = `Darwin up in ${fmt(m.ms)} · type, or pick a demo`;
        buttons.forEach((b) => (b.disabled = false)); sendSize();
        document.title = 'READY · ' + document.title;
        for (const c of queue) send(c + '\n');
      }
    } else if (m.type === 'jit') $('#m-jit').textContent = m.on ? `${m.stats.compiles} blocks, ${(m.stats.bytes / 1024).toFixed(0)} KiB` : 'off';
    else if (m.type === 'log') term.writeln(m.text);
    else if (m.type === 'exit') status.textContent = `XNU exited (${m.code})`;
    else if (m.type === 'error') status.textContent = 'error: ' + m.text;
  };
  for (const c of params.getAll('cmd')) queue.push(c);
  if (params.has('tour')) queue.push('tour');
  status.textContent = 'fetching kernel + rootfs…';
  worker.postMessage({ type: 'boot', files: { kernel: params.get('kernel') || 'xnu-x86.wasm', initrd: params.get('initrd') || 'rootfs-x86.cpio', jit: params.get('jit') !== '0' } });
  window.__xnu = { send, clear: () => term.clear(), get ready() { return ready; } };
  window.__xnuDump = () => { const b = term.buffer.active; const out = []; for (let i = 0; i < b.length; i++) out.push(b.getLine(i).translateToString(true)); return out.join('\n').replace(/\n+$/, '\n'); };
})();
