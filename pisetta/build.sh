#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# Copyright 2026 Gabriel Perez
# pisetta: an x86-64 Linux ELF -> pisco's lifter -> C -> an arm64 Mach-O for XNU.   build.sh prog.elf out
set -eu
here=$(cd "$(dirname "$0")" && pwd)
. /workspace/xnu-unkernel/xu/env.sh
elf=$(cd "$(dirname "$1")" && pwd)/$(basename "$1"); out=$2
w=$here/work/$(basename "$elf" .elf); mkdir -p "$w"
[ "$w/lifted.c" -nt "$elf" ] || "$here/../pisco-src/target/release/lifter" "$elf" "$w/lifted.c" > "$w/lift.log" 2>&1 || { cat "$w/lift.log"; exit 1; }
# embed only the file bytes the PT_LOAD segments cover (offsets stay valid; debug info and symbols stay behind)
python3 -c 'import struct,sys
d=open(sys.argv[1],"rb").read(); po,pe,pn=struct.unpack_from("<Q",d,32)[0],*struct.unpack_from("<HH",d,54)
end=max(o+f for t,o,f in (struct.unpack_from("<I4xQ16xQ",d,po+i*pe) for i in range(pn)) if t==1)
open(sys.argv[2],"wb").write(d[:end])' "$elf" "$w/image.bin"
if [ "${PISETTA_TARGET:-xnu}" = linux-arm64 ]; then
  # the same lifted C and runtime as a static aarch64 Linux ELF (for unkernel's Linux); its own image sits at 1 GiB,
  # clear of the guest's
  printf '.section .rodata\n.globl pisetta_elf\n.globl pisetta_elf_end\n.p2align 4\npisetta_elf:\n.incbin "%s"\npisetta_elf_end:\n' "$w/image.bin" > "$w/elf-linux.s"
  $ZIG cc -target aarch64-linux-musl -O2 -w -I "$here/rt" -I "$here/../pisco-src/rt" ${PISETTA_CFLAGS:-} "$w/lifted.c" "$here/rt/xnu.c" \
    "$w/elf-linux.s" -o "$out" -lm -static -s -Wl,--image-base=0x40000000
else
printf '.section __DATA,__elf\n.globl _pisetta_elf\n.globl _pisetta_elf_end\n.p2align 4\n_pisetta_elf:\n.incbin "%s"\n_pisetta_elf_end:\n' "$w/image.bin" > "$w/elf.s"
S=/workspace/xnu-unkernel/xu/scripts
"$S/xnu-cc" -O2 -w -I "$here/rt" -I "$here/../pisco-src/rt" ${PISETTA_CFLAGS:-} "$w/lifted.c" "$here/rt/xnu.c" "$w/elf.s" \
  -o "$out" -lm -Wl,-pagezero_size,0x10000 -Wl,-S
fi
grep -E "^lifted|not lifted" "$w/lift.log" || true
ls -l "$out"
