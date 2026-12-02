#!/usr/bin/env node
// SPDX-License-Identifier: BSD-2-Clause
// Static server for demo/web (+ the kernel and rootfs from demo/kernel). node serve.mjs [port]
import http from 'node:http'; import fs from 'node:fs'; import path from 'node:path'; import { fileURLToPath } from 'node:url';
const here = path.dirname(fileURLToPath(import.meta.url));
const port = +(process.argv[2] || 8642);
const types = { '.html': 'text/html', '.js': 'text/javascript', '.mjs': 'text/javascript', '.css': 'text/css',
  '.wasm': 'application/wasm', '.cpio': 'application/octet-stream', '.png': 'image/png', '.mp4': 'video/mp4' };
http.createServer((req, res) => {
  let p = decodeURIComponent(new URL(req.url, 'http://x').pathname);
  if (p === '/') p = '/index.html';
  const name = path.basename(p);
  let file = path.join(here, 'web', path.normalize(p));
  if (/\.(wasm|cpio)$/.test(name)) file = path.join(here, 'kernel', name);
  if (!file.startsWith(here)) { res.writeHead(403); return res.end(); }
  fs.readFile(file, (err, data) => {
    if (err) { res.writeHead(404); return res.end('not found'); }
    res.writeHead(200, { 'content-type': types[path.extname(file)] || 'application/octet-stream', 'cache-control': 'no-store' });
    res.end(data);
  });
}).listen(port, '127.0.0.1', () => console.log(`XNU-in-a-tab demo: http://127.0.0.1:${port}/`));
