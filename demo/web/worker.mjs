// SPDX-License-Identifier: BSD-2-Clause
// Copyright 2026 Gabriel Perez (from LakoMoor/xnu-unkernel web/worker.mjs, BSD-2-Clause)
// Boots XNU/wasm in a Web Worker; reports timing marks to the page.
import { Machine } from './core.mjs';

let machine;
const pendingInput = [];
const t0 = performance.now();
const mark = (name) => postMessage({ type: 'mark', name, ms: performance.now() - t0 });
let seen = '', sawBanner = false, sawLaunchd = false, sawPrompt = false;

async function readImage(name) {
  const response = await fetch(new URL(name, import.meta.url));
  if (!response.ok) throw new Error(`${name}: HTTP ${response.status}`);
  const buf = await response.arrayBuffer();
  postMessage({ type: 'size', name, bytes: buf.byteLength });
  return buf;
}

function watch(text) {
  if (sawPrompt) return;
  seen = (seen + text).slice(-4096);
  if (!sawBanner && seen.includes('Darwin Kernel Version')) { sawBanner = true; mark('banner'); }
  if (!sawLaunchd && seen.includes('load_init_program')) { sawLaunchd = true; mark('launchd'); }
  if (seen.includes('localhost# ')) { sawPrompt = true; mark('prompt'); }
}

async function boot(files) {
  const [kernel, initrd] = await Promise.all([readImage(files.kernel), readImage(files.initrd)]);
  mark('fetched');
  const dec = new TextDecoder();
  machine = new Machine({
    kernel,
    initrd: new Uint8Array(initrd),
    write: (_, data) => { watch(dec.decode(data, { stream: true })); postMessage({ type: 'output', data }, [data.buffer]); },
    exit: (code) => postMessage({ type: 'exit', code }),
    log: (text) => postMessage({ type: 'log', text }),
    jit: files.jit !== false,
  });
  setInterval(() => postMessage({ type: 'jit', on: files.jit !== false, stats: machine.jitStats }), 1000);
  for (const data of pendingInput.splice(0)) machine.input(data);
  mark('start');
  await machine.boot();
}

onmessage = ({ data: message }) => {
  if (message.type === 'boot') {
    boot(message.files).catch((error) => postMessage({ type: 'error', text: error.message }));
  } else if (message.type === 'input') {
    if (machine) machine.input(message.data);
    else pendingInput.push(message.data);
  }
};
