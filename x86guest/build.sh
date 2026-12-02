#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# Build the x86-64 Mach-O guest programs (no libc, no SDK): clang + ld64.lld from LLVM 23.
set -eu
cd "$(dirname "$0")"
L=${LLVM:-/usr/lib/llvm-23/bin}
CF="--target=x86_64-apple-macos11 -O2 -ffreestanding -fno-stack-protector -fno-builtin -nostdlib -mcrc32 -mpopcnt"
$L/clang --target=x86_64-apple-macos11 -c start.S -o start.o
for p in ${*:-x86hello}; do
  $L/clang $CF -c $p.c -o $p.o
  $L/ld64.lld -arch x86_64 -platform_version macos 11.0 11.0 -e _start -no_pie -headerpad 0x400 -o $p.dyn start.o $p.o
  python3 macho-static-x64.py $p.dyn $p
  mkdir -p root/usr/bin && cp $p root/usr/bin/$p && chmod 755 root/usr/bin/$p
done
