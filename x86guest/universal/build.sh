#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# Universal (arm64 + x86_64) Mach-Os with llvm-lipo, and arch(1).
set -eu
cd "$(dirname "$0")"
. /workspace/xnu-unkernel/xu/env.sh
S=/workspace/xnu-unkernel/xu/scripts
for p in uhello arch; do
  $S/xnu-cc -O2 $p.c -o $p.arm64
  $S/xnu-cc-x86_64 -O2 $p.c -o $p.x86_64
  $LLVM/llvm-lipo -create $p.arm64 $p.x86_64 -output $p
done
mkdir -p ../root/usr/bin && cp uhello uhello.x86_64 ../root/usr/bin/ && mkdir -p ../root/bin && cp arch ../root/bin/arch
file uhello arch
