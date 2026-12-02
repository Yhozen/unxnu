#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# Copyright 2026 Gabriel Perez
# SQLite (public domain) and Lua 5.4 (MIT) from source: universal Mach-O for XNU,
# plus a static aarch64 Linux ELF of each for the Linux pane (unkernel) of duo.html.
set -eu
cd "$(dirname "$0")"
. /workspace/xnu-unkernel/xu/env.sh
P=/workspace/xnu-unkernel/ports-src S=/workspace/xnu-unkernel/xu/scripts
SQ=$P/sqlite-amalgamation-3500400 LU=$P/lua-5.4.7/src
SQF="-O2 -DSQLITE_THREADSAFE=0 -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_DEFAULT_MEMSTATUS=0"
LUAC=$(ls $LU/*.c | grep -v -e '/luac\.c$')
mkdir -p out ../root/usr/bin
for a in arm64 x86_64; do
  cc=$S/xnu-cc; [ $a = x86_64 ] && cc=$S/xnu-cc-x86_64
  $cc $SQF -w $SQ/shell.c $SQ/sqlite3.c -o out/sqlite3.$a -lm
  $cc -O2 -DLUA_USE_POSIX -w $LUAC -o out/lua.$a -lm
done
for p in sqlite3 lua; do $LLVM/llvm-lipo -create out/$p.arm64 out/$p.x86_64 -output ../root/usr/bin/$p; done
# the same sources as static Linux ELF (aarch64, musl) for unkernel's Linux
$ZIG cc -target aarch64-linux-musl $SQF -w $SQ/shell.c $SQ/sqlite3.c -o out/sqlite3.linux-arm64 -lm -static -s
$ZIG cc -target aarch64-linux-musl -O2 -DLUA_USE_POSIX -w $LUAC -o out/lua.linux-arm64 -lm -static -s
mkdir -p ../root/usr/share/demo && cp demo.sql demo.lua ../root/usr/share/demo/
ls -la out ../root/usr/bin/sqlite3 ../root/usr/bin/lua
