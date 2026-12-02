#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# CoreMark (eembc/coremark, Apache-2.0) as an arm64 and an x86_64 Mach-O for XNU/wasm.
set -eu
cd "$(dirname "$0")"
. /workspace/xnu-unkernel/xu/env.sh
CM=/workspace/xnu-unkernel/coremark
S="$CM/core_list_join.c $CM/core_main.c $CM/core_matrix.c $CM/core_state.c $CM/core_util.c $CM/posix/core_portme.c"
F="-O2 -I$CM -I$CM/posix -DPERFORMANCE_RUN=1 -DITERATIONS=${ITER:-0} -DUSE_CLOCK=0 -DSEED_METHOD=SEED_ARG -DMEM_METHOD=MEM_MALLOC -DMULTITHREAD=1"

/workspace/xnu-unkernel/xu/scripts/xnu-cc $F -DFLAGS_STR=\"-O2\" $S -o coremark-arm64
/workspace/xnu-unkernel/xu/scripts/xnu-cc-x86_64 $F -DFLAGS_STR=\"-O2\" $S -o coremark-x86_64
mkdir -p ../root/usr/bin && cp coremark-arm64 coremark-x86_64 ../root/usr/bin/
ls -la coremark-arm64 coremark-x86_64
