# XNU in a tab: Darwin on unkernel, arm64 and x86-64, next to Linux

Apple's open-source XNU kernel (xnu-12377.121.6, the same tag as xnulinux) is compiled to one wasm64
module and runs on **kwemu**, the user-mode CPU emulator from unkernel. It uses Gabriel's
`Yhozen/unkernel` branch `x64-memory-operands`, which provides the arm64 front end, the **x86-64 front
end** and the **JIT tier**. It boots `launchd` → zsh in about 0.3 s headless and about 0.7 s in Chromium.

**The headline: a running process teleports between Apple's kernel and Linux, in one browser tab.** On the duo
page (`duo.html`, button **teleport a running Lua ⇄**), the flow is:

1. A Lua interpreter that was compiled as an **x86-64 Linux ELF** and lifted to C by **pisco** runs on **XNU** and
   builds state: variables, a 1000-entry table and a closure.
2. Typing `!teleport` snapshots the live process at its read from stdin: registers, writable pages, stack and heap,
   about 20 KB gzipped.
3. The page carries the snapshot to the **unkernel Linux** pane, where the same lifted C, built as an aarch64 Linux
   ELF, resumes it mid-read. Every variable is still there.
4. It then teleports back to XNU and prints `home again: 42 1000 1000000 XNU -> Linux -> XNU`. The round trip takes
   about 9 s in Chromium (`demo/proof/teleport.mp4`).

No x86 emulator is involved on either side, and neither kernel knows the other exists.

**Underneath that: three ways to get x86-64 code onto Apple's kernel, in one wasm module.** The same CoreMark source
runs in one XNU boot as (a) an arm64 Mach-O, (b) an x86-64 Mach-O on kwemu's x86 front end, and (c) a **Linux x86-64
ELF lifted ahead of time by pisco** (Gabriel's static recompiler, built for PS5, Windows and Linux binaries) into an
arm64 Mach-O. That third path is called *pisetta* here. All three print `Correct operation validated` and seedcrc 0xe9f5:

```
native arm64 Mach-O               2397.0 it/s   ################################################
pisco-lifted Linux x86-64 ELF     1346.0 it/s   ###########################       4.7× the emulated x86, 56% of native
x86-64 Mach-O, kwemu x86 JIT       283.7 it/s   #####
```
(demo/proof/coremark-3way.log; the guest command `lifted` shows the same three-way race live, plus lifted SQLite, Lua and QuickJS.)

What is new here, on top of LakoMoor/xnu-unkernel:

1. **x86-64 Mach-O processes under XNU.**
   - A musl port for `x86_64-darwin`.
   - x86 syscall classes (Mach, Unix, MDEP).
   - x86 thread state in the Mach-O loader.
   - Signals delivered to x86 threads.
   - `hw.machine` per process.
2. **Universal (fat) binaries and `arch -x86_64`.**
   - These use XNU's own fat loader and `posix_spawnattr` binprefs.
   - One `uhello` file runs its arm64 or x86-64 slice on request.
   - `arch -x86_64 arch -arm64 arch` hops ISAs inside the guest.
3. **kwemu's JIT wired into the XNU host.**
   - Uses `kw_host_jit_*` and the exported table.
   - Each JIT'd function is installed behind an fpcast adapter.
   - CoreMark runs 2.2× faster on arm64 and 1.3× faster on x86-64.
4. **Universal zsh, bash and busybox, with sticky architecture like Rosetta.**
   - `/bin/zsh`, `/bin/bash` and `/bin/busybox` are fat binaries (arm64 + x86-64).
   - Open-source XNU's `fatfile_getbestarch()` ignores its `affinity` argument, because that part of Rosetta is closed.
     Under `__wasm__`, exec now sets `P_AFFINITY` for x86-64 images and the fat loader honours it.
   - After `arch -x86_64 zsh`, every universal child (`uname`, `arch`, `bash`, scripts) runs its x86-64 slice
     until `arch -arm64`, as on an Apple-silicon Mac.
5. **pthreads on XNU/wasm, for both ISAs.**
   - musl-darwin had no threads at all. It now uses libpthread's kernel half (`bsdthread_register/create/terminate`).
   - Threads created by an x86-64 thread start in x86-64.
   - `threads` runs 4 workers with a mutex, a condvar barrier, keys, join and detach.
6. **A real terminal.**
   - The shell now gets a controlling tty, so ^C, ^Z/fg and job control work.
   - The page's terminal size reaches XNU's console tty in band, followed by SIGWINCH, so long lines no longer garble.
   - The arm64 busybox `awk` crash is fixed: clang hoisted a `const` global (`-DBB_GLOBAL_CONST=`).
7. **Linux and Darwin side by side in one tab, with a wormhole.**
   - The left pane is upstream unkernel Linux 7.3 (npm package). The right pane is XNU.
   - Type once and the command runs on both kernels.
   - The *wormhole* carries gzip+base64 text out of one kernel's pipe, across the page, and into the
     other kernel's pipe. Linux's `/proc/version` is decoded on Darwin by an x86-64 Mach-O busybox.
     Darwin's `uname` and x86 `uhello` output is decoded on Linux.
8. **Real programs, one source, three binaries, one tab: SQLite 3.50.4 and Lua 5.4.7.**
   - `x86guest/ports/build.sh` builds each from upstream source three ways: an arm64 Mach-O and an x86-64 Mach-O
     (lipo'd into one universal `/usr/bin/sqlite3` and `/usr/bin/lua`), and a static aarch64-linux-musl ELF.
   - The duo page mounts the Linux ELFs into the Linux VM straight from page memory (unkernel `MemoryFs` +
     `vm.mount('/opt/ports')`). The **sqlite ×3** and **lua ×3** buttons then run the same SQL and Lua script on
     Linux arm64, Darwin arm64 and Darwin x86-64. All three give the same output.
   - Found along the way: clang's default `apple-m1` CPU emits DotProd (`udot`), which kwemu does not implement
     ("illegal hardware instruction" in SQLite's pager). `xnu-cc` now builds arm64 with
     `-mcpu=apple-m1+nodotprod+nordm+nofp16fml+nofp16`.

9. **QuickJS 2026-06-04 and MicroPython 1.29.0, plus `__thread`.**
   - Both are universal (arm64 + x86-64) and also built as Linux arm64 ELFs for the duo page (**js ×3**, **py ×3**).
   - Mach-O thread-local variables work without dyld. musl-darwin's `__init_tls` walks the image's `S_THREAD_LOCAL_*`
     sections, makes them the static TLS block, and points every TLV descriptor at a `__tlv_bootstrap` thunk (arm64
     and x86-64). MicroPython's `_thread` then works on both ISAs.
   - Fixes found on the way: `__sincos_stret`/`__exp10`, a Darwin `pthread_mutex_unlock` (no Linux robust list), and
     thread ids that no longer collide with musl's bit-30 owner flag.
10. **pisetta: Linux x86-64 ELFs → pisco → arm64 Mach-O on XNU (and aarch64 ELF on unkernel Linux).**
   - `pisetta/programs.sh` builds five programs from source as static x86-64 Linux ELFs (`zig cc -target
     x86_64-linux-musl -mcpu=x86_64`): hi, CoreMark, Lua, SQLite and QuickJS. `pisetta/build.sh` lifts each one with
     pisco's lifter (a local clone in `pisco-src/`, commit 2a1ed82, unmodified) to C. That is one C function per
     guest function, 0.86 M lines in total; for example SQLite becomes 409 k lines. The C is compiled with `xnu-cc`
     for arm64, together with `pisetta/rt/xnu.c`.
   - `rt/xnu.c` is the 260-line runtime. It maps the ELF's PT_LOAD image at its own addresses (the Mach-O is linked
     with a 64 KiB `__PAGEZERO`), builds a Linux stack and auxv, and translates about 50 Linux x86-64 syscalls to
     XNU's BSD syscalls in-process. It also answers CPUID, so `uname` says
     "Linux 6.0.0-pisetta x86_64 / #1 lifted by pisco, on Darwin 25.4.0".
   - `rt/wasm_simd128.h` is a portable shim, because pisco's SSE helpers are written with wasm SIMD intrinsics.
   - The lifted programs print exactly what the native builds print (demo.sql, demo.lua, demo.js, CoreMark CRCs).
   - The runtime is plain POSIX, so the same lifted C also builds as a static aarch64 Linux ELF
     (`PISETTA_TARGET=linux-arm64`) that runs on unkernel's Linux. The duo page's **pisetta ×2** buttons run hi, SQLite, Lua,
     QuickJS and CoreMark on both kernels at once. `hi-lifted` prints a crc32 of its own x86-64 code, and it is the
     same on the box natively, on Linux and on XNU (7767d190). Getting that match took a loader fix: map whole file
     pages as Linux does, not just the segment bytes.
   - What it took: build for baseline x86-64, because pisco's lifter does not do SSE4.1 `blendv`/`round` yet.
     QuickJS needs its switch-dispatch interpreter loop, because computed `goto *&&label` tables cannot be followed
     statically. The CPUID runtime also stops reporting SSE4.x.

11. **Teleport: snapshot a running lifted process on one kernel, resume it on the other.**
   - pisco makes the instruction after every `syscall` a resume point of its lifted function, beside the return
     addresses. So a lifted Linux program's whole state is its `Cpu` registers plus guest memory, at any syscall.
   - `rt/xnu.c` tracks that memory as regions: the image at its link address, plus the stack and every anonymous
     mmap. Under Linux these come from an arena right after the image. Under XNU the kernel picks them, because
     pages XNU/wasm places itself are much faster than pages at addresses the program chooses: lifted CoreMark ran
     1290–1490 it/s against 620–890 in an A/B in one boot. A restore maps every region at its old address first thing
     in `main`, with a hint only and never by clobbering.
   - With `PISETTA_SNAP=path`, a line `!teleport` read from stdin writes a snapshot with that read *pending*: registers,
     the writable image pages, the stack from RSP down to the red zone, and the mmaps, non-zero pages only. Lua with
     some state is about 650 KB raw and 20 KB gzipped.
   - `PISETTA_RESTORE=path` maps it all back, does the pending read on the new kernel, and enters the lifted code at
     the resume point. It can be snapshotted again, so hops chain.
   - The duo page moves snapshots XNU → page through the terminal (gzip + md5 + base64, muted on screen), page ⇄
     Linux through a live `MemoryFs` mount (`/opt/hole`), and page → XNU by pasting into `cat`.

Everything in the guest is built from source: XNU (APSL), musl, busybox, zsh, bash, SQLite, Lua, CoreMark and the
demo programs, plus QuickJS, MicroPython and the pisetta programs. No macOS installer, IPSW, dyld shared cache, kernelcache or Apple binary was downloaded or used.

## Run it

```sh
cd /workspace/xnu-unkernel/demo
node serve.mjs 8642 &                  # 127.0.0.1:8642, sends COOP/COEP (crossOriginIsolated)
#   http://127.0.0.1:8642/             XNU page: terminal, boot timeline, JIT stats, buttons
#   http://127.0.0.1:8642/?tour        runs the guided tour   (?jit=0 interpreter only, ?cmd=... autorun)
#   http://127.0.0.1:8642/?cmd=lifted  the pisetta showcase (also the purple button)
#   http://127.0.0.1:8642/duo.html     Linux | Darwin side by side: TELEPORT ⇄, pisetta ×2, wormhole ⇄, sqlite db ⇄, ×3s

# headless (Node 22+, JSPI):
node --experimental-wasm-jspi headless.mjs -k kernel/xnu-x86.wasm -i kernel/rootfs-x86.cpio \
     -c 'uname -srm' -c 'arch -x86_64 uhello' -c sigtest -c lifted    # --nojit, --timeout s

# recorded proof (headless Chromium 156 via puppeteer-core):
cd tools && node record.mjs --tour --video --tag tour
node record-duo.mjs --video
./make-proof.sh                        # re-records everything in demo/proof (about 2 min)
```

Guest commands to try: `lifted` (pisetta), `hi-lifted`, `sqlite3-lifted < /usr/share/demo/demo.sql`,
`qjs-lifted -e 'console.log(2n**64n)'`, `coremark-lifted 0 0 0x66 2000`, `tour`, `qjs /usr/share/demo/demo.js`,
`arch -x86_64 micropython /usr/share/demo/demo.py`, `tlv`, `arch -x86_64 zsh` (then `arch`, `uname -m`, `bash`, `exit`), `threads`,
`arch -x86_64 threads`, `sqlite3 < /usr/share/demo/demo.sql`, `arch -x86_64 lua /usr/share/demo/demo.lua`, `winch` (resize the window while it runs), `x86hello`, `uhello`, `arch -x86_64 uhello`, `arch; arch -x86_64 arch`,
`sigtest`, `busybox-x86_64 sha256sum /bin/zsh`, `mixpipe` (a pipeline that alternates arm64 and x86-64
stages), `race` (CoreMark on both ISAs), and `neofetch`.

## Rebuild from source

The prerequisites are listed in journey.md (11:42–11:51):
- zig 0.16.0 in `tools-host/`
- LLVM 23 (apt.llvm.org)
- gawk, bzip2
- `CC="gcc -D__LITTLE_ENDIAN__=1"` for migcom on x86_64 hosts

Steps:
- `xu/` is a LakoMoor/xnu-unkernel clone (my commits on top).
- `xu/xnu-src` is on branch `x86-macho`.
- `xu/tools/musl` is on branch `darwin`.
- `yhozen-unkernel/` is Gabriel's kwemu, branch `x64-memory-operands`; build it with `zig build -Dkwemu-jit=true`.
- `XNU_ARCH=x86_64 python3 xu/scripts/ulibc.py` builds the x86-64 sysroot (`xu/build/userland-x86_64`).
  - The compiler-rt builtins go into it via `zig cc -target x86_64-macos.11.0`.
  - busybox-x86_64 is LakoMoor's config with `CONFIG_SHA*_HWACCEL` off, built with `xnu-cc-x86_64`.
  - These two steps are done by hand; they are not scripted yet.
- `xu/scripts/build-userland.py` builds zsh, bash, busybox and ncurses; with `XNU_ARCH=x86_64` it builds the x86-64
  set in `build/guest-ports-x86_64`, and `x86guest/universal/build.sh` lipos the two sets together.
- `./rebuild.sh` (or `SKIP_KERNEL=1 ./rebuild.sh`) runs, in order:
  1. the kernel (with Yhozen kwemu, `--export-table`);
  2. the x86guest programs;
  3. CoreMark;
  4. SQLite + Lua (`x86guest/ports/build.sh`; sources are downloaded into `ports-src/`, sha256 in the script; `SKIP_PORTS=1` skips);
  5. QuickJS + MicroPython are in the same script;
  6. pisetta (`pisetta/programs.sh`, when `pisco-src/target/release/lifter` exists: `git clone /workspace/ps5web/pisco
     pisco-src && cargo build --release --manifest-path pisco-src/crates/lifter/Cargo.toml`; `SKIP_PISETTA=1` skips; about 3 min);
  7. `rootfs.py --extra x86guest/root`.

  It writes `demo/kernel/xnu-x86.wasm` and `demo/kernel/rootfs-x86.cpio`.
- For the Linux pane, unpack `npm pack unkernel@0.3.0-261130-3ef745b` into `linux-side/` (it is not committed).

Commits are local only, authored Gabriel Perez <gabriel@garox.org>. Nothing is pushed.

## Measurements (box: Linux x86_64; all numbers are from logs in this tree)

| What | Number |
|---|---|
| xnu-x86.wasm | 11.38 MB (3.41 MB gzip -9) |
| rootfs-x86.cpio (universal shells, 4 ports, 5 lifted programs) | 29.39 MB (13.70 MB gzip -9) |
| sqlite3 / lua / qjs / micropython (universal) | 2.91 / 0.79 / 2.33 / 1.44 MB |
| sqlite3 / lua / qjs / coremark / hi -lifted (arm64, image embedded) | 5.78 / 1.59 / 4.13 / 0.23 / 0.16 MB |
| pisco lift + compile, sqlite3 / qjs / all five | 81 s / 70 s / 2 min 46 s |
| **CoreMark, one boot, ≥10 s each: arm64 / pisco-lifted / x86-64** | **2397.0 / 1346.0 / 283.7 it/s**, all validated (proof/coremark-3way.log) |
| teleport round trip XNU → Linux → XNU (Chromium 156) | 8.3–9.5 s; snapshots 627–706 KB raw, 19.5 / 20.6 KB gzip |
| pisetta on unkernel Linux (Node): sqlite / lua / qjs demos, CoreMark 2000 | 0.97 / 0.78 / 0.98 s, 1284.5 it/s (seedcrc 0xe9f5) |
| demo.lua: arm64 / lifted / x86-64 Mach-O (headless) | 0.27 / 0.91–1.12 / 1.67 s |
| demo.sql: arm64 / lifted (headless) | 0.38 / 1.11 s |
| demo.js: arm64 / lifted / x86-64 Mach-O (headless) | 0.27 / 0.76–0.79 / 1.08 s |
| busybox-x86_64 / coremark-x86_64 / uhello (fat) | 636 KB / 70 KB / 137 KB |
| kernel build, full / incremental | 42 s / 60–75 s with Yhozen kwemu |
| x86-64 musl build (1258 sources) | about 6 s |
| headless boot → zsh prompt | 0.26 s `load_init_program`, 0.33 s prompt (proof/headless-boot.log) |
| Chromium 156, cold first load | fetched 1.10 s, banner 1.29 s, launchd 2.03 s, prompt 2.15 s |
| Chromium 156, warm | prompt 0.52–0.80 s |
| duo page | Linux shell 0.79–0.94 s and XNU zsh 0.72–0.80 s, in the same tab |
| CoreMark arm64 (no JIT / JIT) | 941.7 / **2103.3** it/s, "Correct operation validated" |
| CoreMark x86-64 (no JIT / JIT) | 168.7 / **214.9** it/s, validated; CRCs identical to arm64 |
| JIT during CoreMark | 104 compiles, 480 KiB code, 55 ms compiling, 0 failures |
| `arch -x86_64 zsh` start | 0.09–0.28 s (headless, JIT) |
| `threads` (4×20000 mutex ops + barrier) | arm64 0.05 s, x86-64 0.35 s, counter 80000/80000 |
| `sqlite3 < demo.sql` (Chromium, duo page) | Linux ELF 0.60–0.97 s, XNU arm64 0.73–0.94 s, XNU x86-64 1.74–2.34 s |
| `lua demo.lua` (Chromium, duo page) | Linux ELF 0.35–0.62 s, XNU arm64 0.30–0.60 s, XNU x86-64 1.80–2.47 s |
| tour (now with ports and pisetta) | 11.6 s JIT headless |

The CoreMark numbers are not official scores (EEMBC acceptable-use agreement). They come from runs of 10 s or more under emulation.

The last kernel line before userland is `load_init_program: attempting to load /sbin/launchd`. After it,
launchd starts zsh and the prompt `localhost# ` appears. The tour, sigtest, arch hops and CoreMark all run past that prompt.

## Proof (demo/proof/)
- **`teleport.mp4`, `teleport-01..06.png`, `teleport-{linux,darwin}-terminal.txt`: a running lifted Lua teleported
  XNU → Linux → XNU in Chromium 156, ending in `home again: 42 1000 1000000 XNU -> Linux -> XNU`.**
- **`lifted.mp4` (9.8 s), `lifted-01/02.png`, `lifted-terminal.txt`: the pisetta showcase (`lifted`) in Chromium 156,
  from page load to the three-way CoreMark bars, recorded in one take.**
- `coremark-3way.log`: validated ≥10 s CoreMark runs, arm64, pisco-lifted and x86-64, in one headless boot.
- `headless-boot.log`: full boot plus uname, arch hops, sigtest (5/5 pass) and date, with timestamps.
- `tour-01/02.png`, `tour.mp4`, `tour-terminal.txt`: guided tour in Chromium, JIT on.
- `reel-01..16.png`, `reel.mp4` (43 s), `reel-terminal.txt`: uname, x86hello, uhello, arch, `arch -x86_64 zsh`,
  threads, sqlite3, lua, mixpipe, sigtest, race, neofetch.
- `duo-01..08.png`, `duo.mp4`, `duo-{linux,darwin}-terminal.txt`: Linux and Darwin in one tab.
  - SQLite and Lua on Linux arm64 ELF, Darwin arm64 and Darwin x86-64, same output (`duo-07.png`).
  - The same sha256 on both (`seq 1 20000|grep 7|sha256sum` → `12e7ce86…`, matching the host).
  - The wormhole in both directions.
- `tty-probe.txt`: ^C (`$?`=130), ^Z + `jobs` + `kill %1`, and a live resize (3 SIGWINCH, 129×43) in Chromium.
- `../../logs-coremark-*.txt`: the CoreMark runs.

## How the earlier projects compare
- **AFK-surf/xnulinux** loads XNU 12377.121.6 as `xnu.ko` into an arm64 Linux kernel at EL1, with its own pmap.
  - That cannot run on unkernel: there is no EL1 or MMU there, and kwemu emulates EL0 only.
  - What I reused: the fact that XNU builds on Linux, and its map of what an open userland needs.
- **tsirysndr/unkernel** ports xnu-11417 to wasm64. It builds only on a Mac and boots the Mac's own closed userland and kexts, which the hard lines rule out.
- **0xJacky/unxnu** is a clean-room XNU *personality* (Track A) or xnulinux on krunkit (Track B), not real XNU on wasm.
- **LakoMoor/xnu-unkernel** is real XNU on wasm64, built on Linux, with an open musl/busybox/zsh userland. It is the base here.

## What does not work (honest list)
- x86-64 only covers **static** Mach-O. There is no dyld, no `LC_MAIN` dynamic binary and no x86 commpage.
- pisetta (lifted Linux ELFs):
  - Static, single-threaded programs only: there is no `clone`/futex, no signals (`rt_sigaction` is accepted, nothing
    is delivered), no `mmap` of files, no `getdents64` (no `ls`), and roughly 50 syscalls are translated; the rest return ENOSYS.
  - It is ahead-of-time only: code that is generated or reached through an untracked pointer stops with
    "indirect call … no lifted function". QuickJS had to be rebuilt with switch dispatch for that reason.
  - pisco's lifter leaves some x87 `fcmov` and `idiv` forms unlifted (3 in Lua and SQLite, 6 in QuickJS, all in
    long-double paths the demos don't hit). SSE4.x is avoided by building for baseline x86-64.
  - Each lifted binary carries its x86-64 image (code included), so it is 2–4× the size of a native build.
- Occasionally the kernel log shows `vm_page_claim_identity: page … busy`. The wasm pmap maps user pages 1:1 and found
  the page in flight; it waits and retries, and has never reached its panic threshold in these runs. Seen once, on a sqlite3-lifted start.
- Teleport:
  - Snapshots are taken only at a read from stdin. The process must be single-threaded, and only fds 0–2 carry
    over (they are the new terminal's).
  - Programs with file mmaps refuse to snapshot.
  - argv/env and the pid seen by the program stay those of the first process.
  - x87 registers travel as doubles.
  - The two lifted builds must come from the same ELF; the snapshot names it and restore checks the name.
  - A transfer through `gzip | base64` out of XNU once arrived corrupted. It was not reproduced in 6 later tries;
    the page checks an md5 before resuming.
- TLV covers the static executable only (no dlopen'd images), and `__tlv_atexit` destructors don't run.
- pthreads:
  - There are no scheduling policies (`pthread_attr_setschedpolicy` is accepted and ignored).
  - `pthread_kill` only works on the calling thread.
  - Workqueues and GCD are not wired up.
  - There is one CPU, so threads interleave rather than run in parallel.
  - The shells and busybox were linked before threads existed and don't use them.
- The x86 signal mcontext is arm64-shaped: GPRs are packed into the x0–x15 slots. x87 state is not saved across signals.
- Syscalls that return EJUSTRETURN leave `rax` equal to `rdi`.
- If posix_spawn rejects a CPU preference, it returns 0 instead of EBADARCH. `arch` works around this.
- XNU's `time` reports everything as system time (user 0.00 s): thread time on wasm is not split into user and system.
- SQLite is built with `SQLITE_THREADSAFE=0` and no extension loading (no dlopen).
- The arm64 shells and busybox were built before the `-mcpu` fix. An objdump scan finds no
  udot/sdot/sqrdml*/fmlal/fcmla in them, so they were not rebuilt.
- The terminal size comes from the page (`ESC ] kw;R;C BEL`). The headless runner doesn't send it, so headless stays at 80×24.
- Darwin's busybox `uname -a` prints "GNU/Linux" as the OS field, because it is a busybox compile-time string.
- The duo page uses the npm package's *prebuilt* Linux. The two kernels share no memory or devices. The
  wormhole is the page relaying terminal text.

## Licenses
| Part | License |
|---|---|
| XNU and the XNU patches | APSL-2.0 |
| LakoMoor scripts and host code | BSD-2-Clause |
| Gabriel's new code (x86guest/, demo/, rebuild.sh) | BSD-2-Clause |
| musl and the darwin-x86_64 port | MIT |
| busybox | GPL-2.0 |
| zsh | MIT-style |
| bash | GPL-3.0 |
| kwemu / Yhozen unkernel | GPL-2.0-or-later (SDK/page MIT) |
| npm unkernel | MIT AND GPL-2.0-only (not redistributed here) |
| SQLite | public domain |
| Lua | MIT |
| QuickJS | MIT |
| MicroPython | MIT |
| pisco lifter (used as a tool) and its `rt/cpu.h` (compiled into each lifted program) | GPL-2.0-or-later |
| pisetta runtime `pisetta/rt/xnu.c` (adapted from pisco's rt/linux-x64) | GPL-2.0-or-later; so the `*-lifted` binaries are GPL-2.0-or-later |
| CoreMark | Apache-2.0 plus the EEMBC acceptable-use agreement |
| xterm.js | MIT (vendored with LICENSE) |
| puppeteer-core | Apache-2.0 |
