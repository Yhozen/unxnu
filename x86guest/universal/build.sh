#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# Universal (arm64 + x86_64) Mach-Os with llvm-lipo, and arch(1).
set -eu
cd "$(dirname "$0")"
. /workspace/xnu-unkernel/xu/env.sh
S=/workspace/xnu-unkernel/xu/scripts
for p in uhello arch winch threads tlv; do
  $S/xnu-cc -O2 $p.c -o $p.arm64
  $S/xnu-cc-x86_64 -O2 $p.c -o $p.x86_64
  $LLVM/llvm-lipo -create $p.arm64 $p.x86_64 -output $p
done
mkdir -p ../root/usr/bin && cp uhello uhello.x86_64 winch threads tlv ../root/usr/bin/ && mkdir -p ../root/bin && cp arch ../root/bin/arch
# the shells and busybox as universal binaries, when both builds exist (xu/scripts/build-userland.py, XNU_ARCH=x86_64)
A=/workspace/xnu-unkernel/xu/build/guest-ports X=/workspace/xnu-unkernel/xu/build/guest-ports-x86_64
for p in zsh/Src/zsh bash/bash busybox/busybox; do
  [ -x $A/$p ] && [ -x $X/$p ] || continue
  $LLVM/llvm-lipo -create $A/$p $X/$p -output ../root/bin/${p##*/}
done
file uhello arch ../root/bin/*
