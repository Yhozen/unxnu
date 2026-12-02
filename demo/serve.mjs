#!/usr/bin/env node
// SPDX-License-Identifier: BSD-2-Clause
// Static server for demo/web (+ the kernel and rootfs from demo/kernel). node serve.mjs [port]
import http from 'node:http'; import fs from 'node:fs'; import path from 'node:path'; import { fileURLToPath } from 'node:url';
const here = path.dirname(fileURLToPath(import.meta.url));
const port = +(process.argv[2] || 8642);
const types = { '.html': 'text/html', '.js': 'text/javascript', '.mjs': 'text/javascript', '.css': 'text/css',
  '.wasm': 'application/wasm', '.cpio': 'application/octet-stream', '.png': 'image/png', '.mp4': 'video/mp4', '.ttf': 'font/ttf', '.txt': 'text/plain' };
http.createServer((req, res) => {
  let p = decodeURIComponent(new URL(req.url, 'http://x').pathname);
  if (p === '/') p = '/index.html';
  const name = path.basename(p);
  let file = path.join(here, 'web', path.normalize(p));
  if (p.startsWith('/unkernel/')) file = path.join(here, '..', 'linux-side', 'package', 'dist', path.normalize(p.slice(10)));
  else if (p.startsWith('/ports/')) file = path.join(here, '..', 'x86guest', 'ports', /\.(sql|lua|js|py)$/.test(name) ? '' : 'out', name);
  else if (p.startsWith('/proof/')) file = path.join(here, 'proof', path.basename(p));
  else if (p.startsWith('/lifted/')) file = path.join(here, '..', 'pisetta', `out-${name}.linux-arm64`);   // pisetta, Linux side
  else if (/\.(wasm|cpio)$/.test(name)) file = path.join(here, 'kernel', name);
  if (!file.startsWith(path.dirname(here))) { res.writeHead(403); return res.end(); }
  fs.readFile(file, (err, data) => {
    if (err) { res.writeHead(404); return res.end('not found'); }
    res.writeHead(200, { 'content-type': types[path.extname(file)] || 'application/octet-stream', 'cache-control': 'no-store',
      // cross-origin isolated: unkernel's Linux runs its CPUs in Workers with shared memory
      'cross-origin-opener-policy': 'same-origin', 'cross-origin-embedder-policy': 'require-corp' });
    res.end(data);
  });
}).listen(port, '127.0.0.1', () => console.log(`XNU-in-a-tab demo: http://127.0.0.1:${port}/`));
