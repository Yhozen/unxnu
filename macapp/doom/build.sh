#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright 2026 Gabriel Perez
# Builds Doom.app (doomgeneric, GPL-2.0, + doomgeneric_xnu.c) as an arm64 Mach-O into ../root/Applications/Doom.app,
# with an episode-1 cut of the Freedoom IWAD (BSD-3-Clause). DOOM=0 in ../build.sh skips it.
set -eu
here=$(cd "$(dirname "$0")" && pwd); W=$(cd "$here/../.." && pwd)
. $W/xu/env.sh
D=$W/ports-src/doomgeneric
[ -d $D ] || git clone -q https://github.com/ozkl/doomgeneric $D
git -C $D checkout -q e257a09527062bfb986b6e5e0780839b6cbd5b71
F=$W/ports-src/freedoom-0.13.0
if [ ! -f $F/freedoom1.wad ]; then
	(cd $W/ports-src && { [ -f freedoom-0.13.0.zip ] || curl -sfLO https://github.com/freedoom/freedoom/releases/download/v0.13.0/freedoom-0.13.0.zip; } && unzip -oq freedoom-0.13.0.zip freedoom-0.13.0/freedoom1.wad freedoom-0.13.0/COPYING.txt)
fi
O=$here/../build-doom; mkdir -p $O
A=$W/xu/scripts/xnu-cc
SRCS=$(sed -n 's/^SRC_DOOM = //p' $D/doomgeneric/Makefile | tr ' ' '\n' | grep -v xlib | sed 's/\.o$//')
for s in $SRCS; do o=$O/$s.o; [ -f $o ] && [ $o -nt $D/doomgeneric/$s.c ] || echo $s; done | \
	xargs -r -P $(nproc) -I{} $A -O2 -w -DNORMALUNIX -DLINUX -D_DEFAULT_SOURCE -I$D/doomgeneric -c $D/doomgeneric/{}.c -o $O/{}.o
B=$here/../root/Applications/Doom.app/Contents; mkdir -p $B/MacOS $B/Resources
$A -O2 -w -I$D/doomgeneric -I$here/.. -o $B/MacOS/Doom $here/doomgeneric_xnu.c $(for s in $SRCS; do echo $O/$s.o; done) -lm
[ -f $B/Resources/freedoom1.wad ] && [ $B/Resources/freedoom1.wad -nt $here/strip-wad.py ] || python3 $here/strip-wad.py $F/freedoom1.wad $B/Resources/freedoom1.wad
cp $F/COPYING.txt $B/Resources/Freedoom-COPYING.txt; cp $D/LICENSE $B/Resources/doomgeneric-LICENSE
cat > $B/Info.plist <<PL
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
	<key>CFBundleName</key><string>Doom</string>
	<key>CFBundleExecutable</key><string>Doom</string>
	<key>CFBundleIdentifier</key><string>org.garox.xnu-unkernel.doom</string>
	<key>CFBundlePackageType</key><string>APPL</string>
	<key>LSArchitecturePriority</key><array><string>arm64</string></array>
</dict></plist>
PL
ls -la $B/MacOS/Doom $B/Resources/freedoom1.wad
