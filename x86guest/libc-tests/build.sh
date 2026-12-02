#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# musl-linked x86-64 Mach-O test programs (xnu-cc-x86_64) -> ../root/usr/bin
set -eu
cd "$(dirname "$0")"
. /workspace/xnu-unkernel/xu/env.sh
CC=/workspace/xnu-unkernel/xu/scripts/xnu-cc-x86_64
for p in ${*:-hello-musl}; do
  $CC -O2 $p.c -o $p -lm
  mkdir -p ../root/usr/bin && cp $p ../root/usr/bin/$p
done
