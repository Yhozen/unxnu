#!/bin/zsh
# SPDX-License-Identifier: BSD-2-Clause
# Copyright 2026 Gabriel Perez
# pisetta: Linux x86-64 ELFs, statically lifted to arm64 by pisco (Gabriel's PS5/Windows/Linux lifter), on Apple's XNU in wasm.
h() { print -P "\n%F{cyan}%B== $1%b%f"; }
n() { print -P "%F{244}$1%f"; }
h "pisetta: a Linux x86-64 program, lifted by pisco, as an arm64 Mach-O on XNU"
n "   on the box: zig cc -target x86_64-linux-musl  ->  pisco lifter (x86-64 -> C)  ->  xnu-cc arm64 Mach-O"
n "   Linux syscalls are translated in-process to XNU's BSD syscalls; no emulator, no Linux kernel"
n "   \$ hi-lifted a b"
hi-lifted a b
h "Real programs from source, lifted: SQLite, Lua, QuickJS (same output as their native builds)"
for p in sqlite3 lua qjs; do
  n "   $p-lifted: $(( $(wc -c < /usr/bin/$p-lifted) / 1024 )) KiB arm64 Mach-O, carrying the x86-64 Linux image it was lifted from"
done
n "   \$ sqlite3-lifted < demo.sql"
sqlite3-lifted < /usr/share/demo/demo.sql | head -1
n "   \$ lua-lifted demo.lua"
lua-lifted /usr/share/demo/demo.lua
n "   \$ qjs-lifted demo.js"
qjs-lifted /usr/share/demo/demo.js
h "One CoreMark source, three ways onto XNU (same seed, same checksum)"
typeset -A ips
run() { local out=$($2 0x0 0x0 0x66 ${3:-400} 2>&1); ips[$1]=${${(M)${(f)out}:#Iterations/Sec*}##*: }; local crc=${${(M)${(f)out}:#seedcrc*}##*: }
  printf "   %-34s %8.1f it/s  seedcrc %s\n" "$1" ${ips[$1]} $crc; }
run "x86-64 Mach-O, kwemu x86 front end" coremark-x86_64 300
run "x86-64 Linux ELF, lifted by pisco"   coremark-lifted
run "native arm64 Mach-O (xnu-cc)"        coremark-arm64
max=${ips[native arm64 Mach-O (xnu-cc)]}
for k in "x86-64 Mach-O, kwemu x86 front end" "x86-64 Linux ELF, lifted by pisco" "native arm64 Mach-O (xnu-cc)"; do
  integer w; (( w = 48.0 * ips[$k] / max )); printf "   %-14s %s %.0f\n" "${${${k/x86-64 Mach-O*/emulated x86}/x86-64 Linux*/pisco-lifted}/native*/native arm64}" "${(l:$w::#:)}" ${ips[$k]}
done
printf "   lifted vs emulated x86: %.1fx faster; %.0f%% of native arm64\n" $(( ips[x86-64 Linux ELF, lifted by pisco] / ips[x86-64 Mach-O, kwemu x86 front end] )) $(( 100.0 * ips[x86-64 Linux ELF, lifted by pisco] / max ))
