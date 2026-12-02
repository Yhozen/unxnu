#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 Gabriel Perez
# Makes a smaller Freedoom IWAD for the XNU demo: episode 1 maps only, no sounds (the build has no audio); the title-loop
# demos stay (the engine needs demo1); music lumps kept as empty stubs (looked up by name). Graphics/textures unchanged.
#   strip-wad.py freedoom1.wad out.wad
import re, struct, sys
src, dst = sys.argv[1:3]
d = open(src, 'rb').read()
kind, n, off = struct.unpack('<4sii', d[:12])
MAPLUMPS = {'THINGS', 'LINEDEFS', 'SIDEDEFS', 'VERTEXES', 'SEGS', 'SSECTORS', 'NODES', 'SECTORS', 'REJECT', 'BLOCKMAP'}
out, dirs, inmap = bytearray(b'\0' * 12), [], None
for i in range(n):
    p, s, raw = struct.unpack('<ii8s', d[off + 16 * i: off + 16 * i + 16]); nm = raw.rstrip(b'\0').decode()
    if re.fullmatch(r'E\dM\d', nm): inmap = nm
    elif nm not in MAPLUMPS: inmap = None
    if inmap and not inmap.startswith('E1'): continue
    if re.match(r'D[SP]', nm): continue
    data = b'' if nm.startswith('D_') else d[p:p + s]
    dirs.append((len(out), len(data), raw)); out += data
diroff = len(out)
for p, s, raw in dirs: out += struct.pack('<ii8s', p, s, raw)
out[:12] = struct.pack('<4sii', kind, len(dirs), diroff)
open(dst, 'wb').write(out)
print(f'{dst}: {len(dirs)} lumps, {len(out)} bytes (from {n} lumps, {len(d)} bytes)')
