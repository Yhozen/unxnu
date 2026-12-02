#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# Copyright 2026 Gabriel Perez
# pisetta: an x86-64 Linux ELF -> pisco's lifter -> C -> an arm64 Mach-O for XNU.   build.sh prog.elf out
set -eu
here=$(cd "$(dirname "$0")" && pwd)
. /workspace/xnu-unkernel/xu/env.sh
elf=$(cd "$(dirname "$1")" && pwd)/$(basename "$1"); out=$2
w=$here/work/$(basename "$out"); mkdir -p "$w"
"$here/../pisco-src/target/release/lifter" "$elf" "$w/lifted.c" > "$w/lift.log" 2>&1 || { cat "$w/lift.log"; exit 1; }
printf '.section __DATA,__elf\n.globl _pisetta_elf\n.globl _pisetta_elf_end\n.p2align 4\n_pisetta_elf:\n.incbin "%s"\n_pisetta_elf_end:\n' "$elf" > "$w/elf.s"
S=/workspace/xnu-unkernel/xu/scripts
"$S/xnu-cc" -O2 -w -I "$here/rt" -I "$here/../pisco-src/rt" ${PISETTA_CFLAGS:-} "$w/lifted.c" "$here/rt/xnu.c" "$w/elf.s" \
  -o "$out" -lm -Wl,-pagezero_size,0x10000
grep -E "^lifted|not lifted" "$w/lift.log" || true
ls -l "$out"
