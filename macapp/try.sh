#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright 2026 Gabriel Perez
# Rebuild the desktop, pack it into the rootfs, run a scene headless (demo/tools/fb-node.mjs) and keep the PNGs.
#   try.sh SCENE OUTDIR [max seconds]     (scenes: scene.py NAME)
set -eu
here=$(cd "$(dirname "$0")" && pwd); W=$(cd "$here/.." && pwd)
$here/build.sh >/dev/null
. $W/xu/env.sh
(cd $W/xu && python3 scripts/rootfs.py --extra $W/x86guest/root --extra $here/root --output $W/demo/kernel/rootfs-x86.cpio >/dev/null)
python3 $here/scene.py "$1" > /tmp/scene-$1.json
rm -rf "$2"; cd $W/demo/tools
node fb-node.mjs --run "${DENV:-} TZ='<-03>3' desktop --open $(python3 $here/scene.py "$1" --open)" --tag "$1" --out "$2" --events /tmp/scene-$1.json --max "${3:-30}"
