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

// kwfb (XNU's /dev/fb0, xu/xnu-src/bsd/dev/wasm/kwfb.c): the kernel prints where its framebuffer is; the pixels
// and the input ring are then read and written straight in the machine's memory.
let fb = null, fbSeq = 0, fbNotified = 0;
function findFb(text) {
  const m = /\x1b\]kwfb;([0-9a-f]+);(\d+);(\d+)\x07/.exec(text);
  if (!m || fb) return;
  fb = { base: parseInt(m[1], 16), width: +m[2], height: +m[3] };
  postMessage({ type: 'fb', width: fb.width, height: fb.height });
  setInterval(pollFb, 16);
}
const HDR = { seq: 16, head: 20, tail: 24, pixels: 32, ring: 40, ringN: 256, ev: 16 };
function pollFb() {
  const mem = machine.memory.buffer, h = new DataView(mem, fb.base, 4096);
  const seq = h.getUint32(HDR.seq, true);
  if (seq === fbSeq) return;
  fbSeq = seq;
  const px = Number(h.getBigUint64(HDR.pixels, true)), n = fb.width * fb.height;
  const src = new Uint32Array(mem, px, n), out = new Uint32Array(n);
  for (let i = 0; i < n; i++) { const v = src[i]; out[i] = 0xff000000 | ((v & 0xff) << 16) | (v & 0xff00) | ((v >>> 16) & 0xff); }
  postMessage({ type: 'frame', seq, width: fb.width, height: fb.height, pixels: out.buffer }, [out.buffer]);
  if (!fbNotified++) mark('first frame');
}
function fbInput(events) {
  if (!fb) return;
  const h = new DataView(machine.memory.buffer, fb.base, 4096 + HDR.ring + HDR.ringN * HDR.ev);
  let head = h.getUint32(HDR.head, true);
  const tail = h.getUint32(HDR.tail, true);
  for (const e of events) {
    if (head - tail >= HDR.ringN) break;
    const o = HDR.ring + (head % HDR.ringN) * HDR.ev;
    h.setUint16(o, e.type, true); h.setUint16(o + 2, e.code || 0, true);
    h.setInt32(o + 4, e.x | 0, true); h.setInt32(o + 8, e.y | 0, true); h.setUint32(o + 12, e.buttons | 0, true);
    head = (head + 1) >>> 0;
  }
  h.setUint32(HDR.head, head, true);
}

function watch(text) {
  if (!fb) findFb((seen.slice(-256) + text));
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
  } else if (message.type === 'fbinput') {
    fbInput(message.events);
  }
};
