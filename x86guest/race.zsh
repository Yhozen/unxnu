#!/bin/zsh
# SPDX-License-Identifier: BSD-2-Clause
# Copyright 2026 Gabriel Perez
# CoreMark, same source, both ISAs, one after the other (short runs: not valid CoreMark scores).
for a in arm64 x86_64; do
  n=${${a:#arm64}:+${CM_X86:-300}}; n=${n:-${CM_ARM:-2000}}
  print -n "coremark-$a  $n iterations: "
  out=$(coremark-$a 0x0 0x0 0x66 $n)
  r=${${(M)${(f)out}:#Iterations/Sec*}##*: }; c=${${(M)${(f)out}:#seedcrc*}##*: }
  printf "%8.1f it/s  seedcrc %s\n" $r $c
done
