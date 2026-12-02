#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright 2026 Gabriel Perez
# Builds the desktop: LVGL (ports-src/lvgl-9.3, MIT) and desktop.c as one static arm64 Mach-O for XNU/wasm (xnu-cc).
#   build.sh [out]      (default: ../root/usr/bin/desktop)
set -eu
here=$(cd "$(dirname "$0")" && pwd); W=$(cd "$here/../.." && pwd)
. $W/xu/env.sh
L=$W/ports-src/lvgl-9.3
[ -d $L ] || git clone -q --depth 1 --branch release/v9.3 https://github.com/lvgl/lvgl.git $L
CC="$W/xu/scripts/xnu-cc"; O=$here/build-lvgl; mkdir -p $O
CFLAGS="-O2 -w -DLV_CONF_INCLUDE_SIMPLE -I$here -I$L -I$here/.."
if [ ! -f $O/liblvgl.a ] || [ $here/lv_conf.h -nt $O/liblvgl.a ]; then
	find $L/src -name '*.c' | sed "s|$L/src/||" | xargs -P $(nproc) -I{} sh -c 'mkdir -p "$(dirname "$0/$1")" && '"$CC $CFLAGS"' -c "$2/src/$1" -o "$0/$1.o"' $O {} $L
	rm -f $O/liblvgl.a; find $O -name '*.o' | xargs $LLVM/llvm-ar rcs $O/liblvgl.a
fi
out=${1:-$here/../root/usr/bin/desktop}; mkdir -p "$(dirname "$out")"
for f in $here/../fonts/*.c; do o=$O/font-$(basename $f .c).o; [ -f $o ] && [ $o -nt $f ] || $CC $CFLAGS -c $f -o $o; done
$CC $CFLAGS -o "$out" $here/desktop.c $O/font-*.o $O/liblvgl.a -lm
ls -la "$out"
