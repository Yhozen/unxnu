#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# Rebuild kernel (with Gabriel's x86 kwemu), the x86 guests and the rootfs; copy into demo/kernel.
set -eu
W=/workspace/xnu-unkernel
cd $W/xu && . ./env.sh
KWEMU=${KWEMU:-$W/yhozen-unkernel/zig-out/lib/libkwemu.a}
# the kernel's build date (uname -v, About This Mac). env.sh pins SOURCE_DATE_EPOCH to xu's last commit, which says
# nothing about the kernel: use xnu-src's last commit (still reproducible), or now if xnu-src has local changes.
if [ -z "$(git -C $W/xu/xnu-src status --porcelain --untracked-files=no)" ]; then
	XNU_BUILD_DATE=$(TZ=UTC LC_ALL=C git -C $W/xu/xnu-src log -1 --date=format-local:'%a %b %d %H:%M:%S UTC %Y' --format=%cd)
else
	XNU_BUILD_DATE=$(TZ=UTC LC_ALL=C date '+%a %b %d %H:%M:%S UTC %Y')
fi
export XNU_BUILD_DATE
[ "${SKIP_KERNEL:-}" ] || { KWEMU=$KWEMU python3 scripts/kbuild.py > $W/logs-kbuild-last.txt 2>&1 || { grep -B2 -A8 error: build/kernel/logs/compile.log | head -40; tail -5 $W/logs-kbuild-last.txt; exit 1; }; }
$W/x86guest/build.sh ${GUESTS:-}
$W/x86guest/libc-tests/build.sh ${LIBC_TESTS:-hello-musl sigtest}
$W/x86guest/universal/build.sh >/dev/null
for s in tour race mixpipe lifted clear; do install -m 755 $W/x86guest/$s.zsh $W/x86guest/root/usr/bin/$s; done
for b in $W/xu/build/guest-ports-x86_64/busybox/busybox $W/xu/build/userland-x86_64/busybox/busybox; do [ -x $b ] && { cp $b $W/x86guest/root/usr/bin/busybox-x86_64; break; }; done
$W/x86guest/coremark/build.sh >/dev/null
[ "${SKIP_PORTS:-}" ] || $W/x86guest/ports/build.sh >/dev/null
[ "${SKIP_PISETTA:-}" ] || [ ! -x $W/pisco-src/target/release/lifter ] || $W/pisetta/programs.sh >/dev/null
[ "${SKIP_MACAPP:-}" ] || $W/macapp/build.sh >/dev/null   # the desktop, Calculator.app, Life.app (macapp/root)
python3 scripts/rootfs.py --extra $W/x86guest/root --extra $W/macapp/root ${EXTRA:+--extra $EXTRA} --output $W/demo/kernel/rootfs-x86.cpio >/dev/null
cp build/kernel/xnu.wasm $W/demo/kernel/xnu-x86.wasm
ls -la $W/demo/kernel/xnu-x86.wasm $W/demo/kernel/rootfs-x86.cpio
