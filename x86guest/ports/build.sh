#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# Copyright 2026 Gabriel Perez
# SQLite (public domain), Lua 5.4 (MIT), QuickJS (MIT) and MicroPython (MIT) from source: universal Mach-O for XNU,
# plus a static aarch64 Linux ELF of each for the Linux pane (unkernel) of duo.html.
set -eu
cd "$(dirname "$0")"
. /workspace/xnu-unkernel/xu/env.sh
P=/workspace/xnu-unkernel/ports-src S=/workspace/xnu-unkernel/xu/scripts
SQ=$P/sqlite-amalgamation-3500400 LU=$P/lua-5.4.7/src
SQF="-O2 -DSQLITE_THREADSAFE=0 -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_DEFAULT_MEMSTATUS=0"
LUAC=$(ls $LU/*.c | grep -v -e '/luac\.c$')
QD=$P/quickjs-2026-06-04
[ -f $QD/repl.c ] || (cd $QD && make -j8 qjsc >/dev/null && ./qjsc -s -c -o repl.c -m repl.js)   # host qjsc compiles repl.js
QJ="$QD/qjs.c $QD/repl.c $QD/quickjs.c $QD/dtoa.c $QD/libregexp.c $QD/libunicode.c $QD/cutils.c $QD/quickjs-libc.c"
QF="-O2 -D_GNU_SOURCE -DCONFIG_VERSION=\"$(cat $QD/VERSION)\" -include malloc.h -w"
mkdir -p out ../root/usr/bin
for a in arm64 x86_64; do
  cc=$S/xnu-cc; [ $a = x86_64 ] && cc=$S/xnu-cc-x86_64
  $cc $SQF -w $SQ/shell.c $SQ/sqlite3.c -o out/sqlite3.$a -lm
  $cc -O2 -DLUA_USE_POSIX -w $LUAC -o out/lua.$a -lm
  $cc $QF $QJ dlstub.c -o out/qjs.$a -lm &
done
wait
# MicroPython's unix port: setjmp NLR/GC registers (its x86-64 asm assumes Apple's leading '_' only
# under __APPLE__, which xnu-cc undefines); no ffi/ssl/btree; ld64.lld takes -dead_strip, not -Map/--gc-sections
MP=$P/micropython-1.29.0
[ -x $MP/mpy-cross/build/mpy-cross ] || make -C $MP/mpy-cross -j8 >/dev/null
MPF="STRIP=true SIZE=true MICROPY_PY_FFI=0 MICROPY_PY_BTREE=0 MICROPY_PY_SSL=0 MICROPY_SSL_MBEDTLS=0"
for a in arm64 x86_64; do
  cc=$S/xnu-cc; [ $a = x86_64 ] && cc=$S/xnu-cc-x86_64
  rm -f $MP/ports/unix/build-$a/micropython.$a   # relink against the current libc
  make -C $MP/ports/unix -j8 BUILD=build-$a PROG=micropython.$a CC=$cc $MPF LDFLAGS_ARCH=-Wl,-dead_strip \
    CFLAGS_EXTRA="-DMICROPY_GCREGS_SETJMP=1 -DMICROPY_NLR_SETJMP=1" >/dev/null
  cp $MP/ports/unix/build-$a/micropython.$a out/micropython.$a
done
make -C $MP/ports/unix -j8 BUILD=build-linux-arm64 PROG=micropython.linux-arm64 CC=$PWD/zigcc-linux-arm64 $MPF \
  LDFLAGS_ARCH=-Wl,--gc-sections LDFLAGS_EXTRA="-static -s" >/dev/null
cp $MP/ports/unix/build-linux-arm64/micropython.linux-arm64 out/
for p in sqlite3 lua qjs micropython; do $LLVM/llvm-lipo -create out/$p.arm64 out/$p.x86_64 -output ../root/usr/bin/$p; done
# the same sources as static Linux ELF (aarch64, musl) for unkernel's Linux
$ZIG cc -target aarch64-linux-musl $SQF -w $SQ/shell.c $SQ/sqlite3.c -o out/sqlite3.linux-arm64 -lm -static -s
$ZIG cc -target aarch64-linux-musl -O2 -DLUA_USE_POSIX -w $LUAC -o out/lua.linux-arm64 -lm -static -s
$ZIG cc -target aarch64-linux-musl $QF $QJ -o out/qjs.linux-arm64 -lm -lpthread -static -s
mkdir -p ../root/usr/share/demo && cp demo.sql demo.lua demo.js demo.py ../root/usr/share/demo/
ls -la out ../root/usr/bin/sqlite3 ../root/usr/bin/lua ../root/usr/bin/qjs ../root/usr/bin/micropython
