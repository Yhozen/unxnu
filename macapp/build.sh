#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright 2026 Gabriel Perez
# Builds macapp into root/ (packed into the rootfs by try.sh or rebuild.sh EXTRA=macapp/root):
#   usr/bin/desktop                                    the desktop / window server (arm64 Mach-O)
#   Applications/Calculator.app/Contents/MacOS/...     universal (arm64 + x86_64) Mach-O
#   Applications/Life.app/Contents/MacOS/Life          x86_64-only Mach-O (an "Intel app")
#   usr/bin/fbtest                                     the /dev/fb0 test pattern
# LVGL v9.3 (MIT) is compiled once per architecture into build-lvgl-<arch>/.
set -eu
here=$(cd "$(dirname "$0")" && pwd); W=$(cd "$here/.." && pwd)
. $W/xu/env.sh
L=$W/ports-src/lvgl-9.3
[ -d $L ] || git clone -q --depth 1 --branch release/v9.3 https://github.com/lvgl/lvgl.git $L
CFLAGS="-O2 -w -DLV_CONF_INCLUDE_SIMPLE -I$here/desktop -I$L -I$here"
lib() {   # lib ARCH CC → build-lvgl-ARCH/liblvgl.a and font objects
	O=$here/build-lvgl-$1; mkdir -p $O
	if [ ! -f $O/liblvgl.a ] || [ $here/desktop/lv_conf.h -nt $O/liblvgl.a ]; then
		find $L/src -name '*.c' | sed "s|$L/src/||" | xargs -P $(nproc) -I{} sh -c 'mkdir -p "$(dirname "$0/$1")" && '"$2 $CFLAGS"' -c "$3/src/$1" -o "$0/$1.o"' $O {} "$2" $L
		rm -f $O/liblvgl.a; find $O -name '*.o' ! -name 'font-*' | xargs $LLVM/llvm-ar rcs $O/liblvgl.a
	fi
	for f in $here/fonts/*.c; do o=$O/font-$(basename $f .c).o; [ -f $o ] && [ $o -nt $f ] || $2 $CFLAGS -c $f -o $o; done
}
A=$W/xu/scripts/xnu-cc X=$W/xu/scripts/xnu-cc-x86_64
lib arm64 $A & lib x86_64 $X & wait
R=$here/root; mkdir -p $R/usr/bin
link() {  # link ARCH CC OUT SOURCES...
	arch=$1 cc=$2 out=$3; shift 3
	$cc $CFLAGS -o $out "$@" $here/build-lvgl-$arch/font-*.o $here/build-lvgl-$arch/liblvgl.a -lm
}
python3 $here/icons/make-icons.py $here/icons/icons.c >/dev/null
link arm64 $A $R/usr/bin/desktop $here/desktop/desktop.c $here/icons/icons.c
$A -O2 -I$here -o $R/usr/bin/fbtest $here/fbtest.c
$A -O1 -fno-omit-frame-pointer -I$here -o $R/usr/bin/crashtest $here/crashtest.c
bundle() {  # bundle NAME ARCHS... → Applications/NAME.app
	name=$1; shift
	B=$R/Applications/$name.app/Contents; mkdir -p $B/MacOS
	src=$here/apps/$(echo $name | tr A-Z a-z).c; parts=
	for a in "$@"; do
		cc=$A; [ $a = x86_64 ] && cc=$X
		link $a $cc $here/build-lvgl-$a/$name.$a $src $here/appkit.c; parts="$parts $here/build-lvgl-$a/$name.$a"
	done
	if [ $# = 1 ]; then cp $parts $B/MacOS/$name; else $LLVM/llvm-lipo -create $parts -output $B/MacOS/$name; fi
	cat > $B/Info.plist <<PL
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
	<key>CFBundleName</key><string>$name</string>
	<key>CFBundleExecutable</key><string>$name</string>
	<key>CFBundleIdentifier</key><string>org.garox.xnu-unkernel.$(echo $name | tr A-Z a-z)</string>
	<key>CFBundlePackageType</key><string>APPL</string>
	<key>LSArchitecturePriority</key><array>$(for a in "$@"; do printf '<string>%s</string>' $a; done)</array>
</dict></plist>
PL
}
bundle Calculator arm64 x86_64
bundle Life x86_64 arm64     # universal; Info.plist prefers x86_64, so the desktop runs it as an Intel app
mkdir -p $R/usr/share/tests && cp $here/tests/*.sh $R/usr/share/tests/
[ "${DOOM:-1}" = 0 ] || [ ! -f $here/doom/build.sh ] || sh $here/doom/build.sh
ls -la $R/usr/bin/desktop $R/Applications/*.app/Contents/MacOS/*
file $R/Applications/*.app/Contents/MacOS/* 2>/dev/null || true
