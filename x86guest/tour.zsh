#!/bin/zsh
# SPDX-License-Identifier: BSD-2-Clause
# Copyright 2026 Gabriel Perez
# The guided tour: one XNU kernel (wasm), two CPU front ends (kwemu arm64 + x86-64).
h() { print -P "\n%F{cyan}%B== $1%b%f"; }
n() { print -P "%F{244}$1%f"; }
h "1. The kernel: Apple's open-source XNU, compiled to WebAssembly"
uname -srvm
n "   sysctl kern.osrelease / hw.ncpu / hw.memsize:"
print "   $(sysctl -n kern.osrelease) / $(sysctl -n hw.ncpu) cpu / $(( $(sysctl -n hw.memsize) / 1048576 )) MiB"
h "2. An x86-64 Mach-O, no libc: cpuid, Mach traps, mach_msg2 IPC, MIG host_info"
x86hello
h "3. Universal binaries: one file, two slices; XNU's fat loader + arch(1)"
n "   \$ uhello                (kernel picks the arm64 slice)"
uhello
n "   \$ arch -x86_64 uhello    (posix_spawn binpref -> x86_64 slice)"
arch -x86_64 uhello
n "   \$ arch; arch -x86_64 arch; arch -x86_64 arch -arm64 arch"
arch; arch -x86_64 arch; arch -x86_64 arch -arm64 arch
h "4. musl libc for x86_64-darwin: stdio, malloc, long double (x87), fork"
hello-musl
h "5. Signals delivered to x86 code (handlers, siglongjmp, SIGCHLD, EINTR)"
sigtest
h "5b. pthreads (new): 4 workers, mutex, condvar barrier, keys, join, detach; both ISAs"
threads | tail -1; arch -x86_64 threads | tail -1
n "   __thread (Mach-O TLV without dyld: musl static TLS + __tlv_bootstrap):"
tlv | tail -1; arch -x86_64 tlv | tail -1
h "6. Mixed-architecture pipeline: x86_64 busybox | arm64 busybox | x86_64 busybox"
n "   \$ busybox-x86_64 seq 1 20000 | /bin/busybox grep 7 | busybox-x86_64 sha256sum"
busybox-x86_64 seq 1 20000 | /bin/busybox grep 7 | busybox-x86_64 sha256sum
h "7. Sticky arch, as under Rosetta: an x86-64 zsh's universal children pick x86-64 too"
n "   \$ arch -x86_64 zsh -c '...'     (/bin/zsh, /bin/busybox, /bin/bash are universal)"
arch -x86_64 zsh -c 'print "   zsh $ZSH_VERSION runs as: $(arch)";  print "   its child busybox uname -m: $(uname -m)"; print "   its child bash: $(bash -c "echo \$BASH_VERSION as \$(arch)")"; print "   arch -arm64 uname -m: $(arch -arm64 uname -m)   (arm64 reports wasm)"'
h "7b. Real programs from source: SQLite, Lua, QuickJS, MicroPython, universal, both slices"
n "   \$ sqlite3 < demo.sql              (recursive CTE, 20000 rows, aggregates)"
sqlite3 < /usr/share/demo/demo.sql | head -1
n "   \$ arch -x86_64 sqlite3 < demo.sql"
arch -x86_64 sqlite3 < /usr/share/demo/demo.sql | head -1
n "   \$ lua demo.lua; arch -x86_64 lua demo.lua"
lua /usr/share/demo/demo.lua; arch -x86_64 lua /usr/share/demo/demo.lua
n "   \$ qjs demo.js; arch -x86_64 qjs demo.js    (QuickJS: JavaScript in Darwin in wasm in JavaScript)"
qjs /usr/share/demo/demo.js; arch -x86_64 qjs /usr/share/demo/demo.js
n "   \$ micropython demo.py; arch -x86_64 micropython demo.py   (Python, _thread on bsdthreads)"
micropython /usr/share/demo/demo.py; arch -x86_64 micropython /usr/share/demo/demo.py
h "8. CoreMark, same source, three ways (short run; >=10 s runs are in the README)"
n "   arm64 :"; coremark-arm64 0x0 0x0 0x66 ${CM_ARM:-600} | grep -E "Iterations/Sec|Correct|seedcrc"
n "   x86_64:"; coremark-x86_64 0x0 0x0 0x66 ${CM_X86:-120} | grep -E "Iterations/Sec|Correct|seedcrc"
n "   x86-64 Linux ELF, lifted by pisco (pisetta):"; coremark-lifted 0x0 0x0 0x66 ${CM_LIFT:-400} | grep -E "Iterations/Sec|seedcrc"
h "9. pisetta: Linux x86-64 ELFs lifted to arm64 Mach-O by pisco (the full show: lifted)"
hi-lifted | head -3
n "   \$ sqlite3-lifted < demo.sql; lua-lifted demo.lua; qjs-lifted demo.js"
sqlite3-lifted < /usr/share/demo/demo.sql | head -1; lua-lifted /usr/share/demo/demo.lua; qjs-lifted /usr/share/demo/demo.js
h "Done. Try: lifted | arch -x86_64 uhello | busybox-x86_64 ls -la / | coremark-x86_64 0 0 0x66 300"
