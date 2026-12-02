#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# Copyright 2026 Gabriel Perez
# The pisetta programs: each built from source as a static x86-64 Linux ELF (zig cc, musl, baseline x86-64: SSE2,
# as pisco's virtual CPU), lifted by pisco and compiled into an arm64 Mach-O: /usr/bin/<name>-lifted in the XNU rootfs.
set -eu
cd "$(dirname "$0")"
. /workspace/xnu-unkernel/xu/env.sh
ZX="$ZIG cc -target x86_64-linux-musl -mcpu=x86_64 -static -w"
keep() { if cmp -s $1.new $1; then rm $1.new; else mv $1.new $1; fi; }   # an unchanged ELF is not lifted again
P=/workspace/xnu-unkernel/ports-src CM=/workspace/xnu-unkernel/coremark
$ZX -O2 hi.c -o hi.elf.new && keep hi.elf
$ZX -O2 -I$CM -I$CM/posix -DPERFORMANCE_RUN=1 -DITERATIONS=0 -DUSE_CLOCK=0 -DSEED_METHOD=SEED_ARG -DMEM_METHOD=MEM_MALLOC \
  -DMULTITHREAD=1 -DFLAGS_STR=\"-O2\" $CM/core_list_join.c $CM/core_main.c $CM/core_matrix.c $CM/core_state.c $CM/core_util.c \
  $CM/posix/core_portme.c -o coremark.elf.new && keep coremark.elf
$ZX -O2 -DLUA_USE_POSIX $(ls $P/lua-5.4.7/src/*.c | grep -v '/luac\.c$') -o lua.elf.new -lm && keep lua.elf
SQ=$P/sqlite-amalgamation-3500400 QD=$P/quickjs-2026-06-04
$ZX -O2 -DSQLITE_THREADSAFE=0 -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_DEFAULT_MEMSTATUS=0 $SQ/shell.c $SQ/sqlite3.c -o sqlite3.elf.new -lm && keep sqlite3.elf
# QuickJS's interpreter loop uses computed gotos (&&label tables), which a static lifter cannot follow:
# build it the way its Emscripten build does, with the switch dispatch
mkdir -p work && sed 's/^#if defined(__EMSCRIPTEN__)$/#if 1 \/\* pisetta: switch dispatch \*\//' $QD/quickjs.c > work/quickjs-switch.c
$ZX -O2 -D_GNU_SOURCE -DCONFIG_VERSION=\"$(cat $QD/VERSION)\" -include malloc.h -I$QD $QD/qjs.c $QD/repl.c work/quickjs-switch.c \
  $QD/dtoa.c $QD/libregexp.c $QD/libunicode.c $QD/cutils.c $QD/quickjs-libc.c -o qjs.elf.new -lm -lpthread && keep qjs.elf
# each program twice from one lifted C: an arm64 Mach-O for XNU (/usr/bin/<p>-lifted) and a static aarch64 Linux ELF
# for unkernel's Linux (out-<p>.linux-arm64, served to duo.html as /lifted/<p>)
for p in ${PROGRAMS:-hi coremark lua sqlite3 qjs}; do
  ( ./build.sh $p.elf out-$p | grep "not lifted"; cp out-$p ../x86guest/root/usr/bin/$p-lifted
    PISETTA_TARGET=linux-arm64 ./build.sh $p.elf out-$p.linux-arm64 >/dev/null ) &
done
wait
