#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# Copyright 2026 Gabriel Perez
# The pisetta programs: each built from source as a static x86-64 Linux ELF (zig cc, musl, baseline x86-64: SSE2,
# as pisco's virtual CPU), lifted by pisco and compiled into an arm64 Mach-O: /usr/bin/<name>-lifted in the XNU rootfs.
set -eu
cd "$(dirname "$0")"
. /workspace/xnu-unkernel/xu/env.sh
ZX="$ZIG cc -target x86_64-linux-musl -mcpu=x86_64 -static -w"
P=/workspace/xnu-unkernel/ports-src CM=/workspace/xnu-unkernel/coremark
$ZX -O2 hi.c -o hi.elf
$ZX -O2 -I$CM -I$CM/posix -DPERFORMANCE_RUN=1 -DITERATIONS=0 -DUSE_CLOCK=0 -DSEED_METHOD=SEED_ARG -DMEM_METHOD=MEM_MALLOC \
  -DMULTITHREAD=1 -DFLAGS_STR=\"-O2\" $CM/core_list_join.c $CM/core_main.c $CM/core_matrix.c $CM/core_state.c $CM/core_util.c \
  $CM/posix/core_portme.c -o coremark.elf
$ZX -O2 -DLUA_USE_POSIX $(ls $P/lua-5.4.7/src/*.c | grep -v '/luac\.c$') -o lua.elf -lm
SQ=$P/sqlite-amalgamation-3500400 QD=$P/quickjs-2026-06-04
$ZX -O2 -DSQLITE_THREADSAFE=0 -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_DEFAULT_MEMSTATUS=0 $SQ/shell.c $SQ/sqlite3.c -o sqlite3.elf -lm
# QuickJS's interpreter loop uses computed gotos (&&label tables), which a static lifter cannot follow:
# build it the way its Emscripten build does, with the switch dispatch
mkdir -p work && sed 's/^#if defined(__EMSCRIPTEN__)$/#if 1 \/\* pisetta: switch dispatch \*\//' $QD/quickjs.c > work/quickjs-switch.c
$ZX -O2 -D_GNU_SOURCE -DCONFIG_VERSION=\"$(cat $QD/VERSION)\" -include malloc.h -I$QD $QD/qjs.c $QD/repl.c work/quickjs-switch.c \
  $QD/dtoa.c $QD/libregexp.c $QD/libunicode.c $QD/cutils.c $QD/quickjs-libc.c -o qjs.elf -lm -lpthread
for p in ${PROGRAMS:-hi coremark lua sqlite3 qjs}; do
  ./build.sh $p.elf out-$p | grep "not lifted"
  cp out-$p ../x86guest/root/usr/bin/$p-lifted
done
