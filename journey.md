# XNU on unkernel — journey

All times America/Santiago (UTC-3).

## 2026-12-02 11:32 — start
- Box: x86_64, 8 cores, 15 GiB RAM, 45 GB free, node v24.22.1, sudo ok, no zig, no nix, no unkernel build on the box.
- Cloned AFK-surf/xnulinux (HEAD 6065357, 2026-12-02).

## 11:40 — what xnulinux actually is
- NOT a userspace process and not UML. It is XNU (xnu-12377.121.6, built from source with a new `LINUX64`
  machine layer) loaded as a kernel module `xnu.ko` into a stock arm64 Linux kernel. Hosted XNU runs at EL1
  on real arm64 CPUs, drives the MMU itself (own pmap over a CMA carve-out), Linux forwards faults/exceptions
  via `fki.ko`. Needs arm64 host with PAC, 4K pages, 16 GB RAM.
- Licenses: fki-ko/linux/scripts/tools/docs GPL-2.0-only; xnu-ko, xnu-patches, kexts APSL-2.0; some kexts
  BSD-2-Clause-Patent.
- Consequence for unkernel: unkernel's Linux is compiled to wasm (arch/wasm) and kwemu only emulates arm64
  EL0 userspace. There is no EL1, no MMU, no arm64 kernel code path. `insmod xnu.ko` cannot work there:
  xnu.ko is arm64 kernel machine code expecting EL1 and system registers. So xnulinux is not a literal
  shortcut on unkernel.
- What *is* reusable from xnulinux: (1) the Linux-hosted XNU build recipe (Droid-VM toolchain: XNU builds
  on Linux without a Mac), (2) the **free-kc** path: a fully open-source userland — PureDarwin arm64
  (its own dyld, libSystem, launchd, zsh, toybox, built from Apple OSS by Nix) on an HFS+ disk built on
  Linux (`scripts/mk-puredarwin-disk.sh`), (3) the knowledge of what PureDarwin needs from the kernel.
- tsirysndr/unkernel already ports XNU xnu-11417.140.69 to wasm64 (`ARM64^WASM`, osfmk/wasm), userspace on
  kwemu, boots to launchd/zsh — but only on a Mac and only with the host Mac's own (closed) userland.
  That is exactly the gap: Linux-hosted build + open userland.

## 11:45 — the three existing XNU-on-unkernel efforts (read their code)
- **tsirysndr/unkernel** (`kernel/xnu.sh`, 24 XNU patches, `.agents/xnu.md`): xnu-11417.140.69 as wasm64, boots
  macOS's *own* closed userland (dyld, shared cache, launchd, zsh) + closed kexts from the Mac's kernelcache via a
  kext bridge. Builds only on a Mac (Xcode clang for MIG, hdiutil, host userland). Out of bounds for us
  (closed userland), but its docs are the best map of what XNU needs on wasm.
- **0xJacky/unxnu** Track A is *not* XNU: a clean-room "XNU personality" kernel in src/ plus PAC/Sv48 patches to
  kwemu. Track B is xnulinux on krunkit. Nothing to reuse for a real-XNU boot.
- **LakoMoor/xnu-unkernel** (created today; v0.1.1 at 07:01): real XNU xnu-12377.121.6 → one wasm64 module,
  built on Linux with LLVM 23 + MIG from bootstrap_cmds, userland = musl-for-Darwin static arm64 Mach-O
  (zsh, bash, busybox, neofetch), Node + browser host. BSD-2-Clause scripts, APSL-2.0 XNU patches.
  This is the cleanest base: real XNU, Linux build, fully open userland, MIT/BSD-compatible host.

## 11:50 — decision
Base = LakoMoor's XNU/wasm port (same XNU major as xnulinux: 12377.121.6). Reasons: it is the only one that
(a) is real XNU, (b) builds on this Linux box, (c) has a redistributable userland. xnulinux cannot be literally
reused (EL1 kernel module); tsiry needs a Mac + closed userland.
"Remarkable" target on top: **run x86-64 Mach-O programs on that XNU, using Gabriel's x86 front end for kwemu
(Yhozen/unkernel x64-memory-operands = x86-exp + #113 + #114)**, i.e. a Rosetta-like path inside the tab,
with arm64 and x86-64 Darwin processes side by side under one XNU. Fallbacks: (1) side-by-side Linux + Darwin
tab; (2) boot snapshot/teleport; (3) plain browser boot.

## 11:42–11:50 — reproduced LakoMoor from source on this box
- Needed: zig 0.16.0 (downloaded to tools-host/), LLVM 23 from apt.llvm.org (wasi-sdk's clang is wasm-only so
  it can't build the Mach-O userland), gawk (mawk keeps `\(` in makesyscalls' output → init_sysent.c fails),
  bzip2, `CC="gcc -D__LITTLE_ENDIAN__=1"` for migcom on x86_64 (upstream only tried aarch64/clang),
  ncurses mirror swapped to ftp.gnu.org (invisible-mirror served an HTML page; same sha256 from GNU).
- Timings: kwemu `zig build` 66 s, migcom 2 s, kernel (945 sources, 8 jobs) **42 s**, userland 2 min.
  xnu.wasm 10.56 MB, rootfs.cpio 4.38 MB.
- Headless boot (`demo/headless.mjs`): `Darwin Kernel Version 25.4.0 ... xnu-12377.121.6~1/RELEASE_WASM` at
  0.06 s, `load_init_program: attempting to load /sbin/launchd` at 0.19 s, zsh prompt at **0.24 s**
  (interpreter, no JIT; tiny initrd).

## 11:51 — XNU on Gabriel's kwemu
- Built kwemu from Yhozen/unkernel `x64-memory-operands` (x86-exp + #113 scalar SSE float + #114 memory-operand
  ALU) with `zig build -Dkwemu-jit=true` (35 s; libkwemu.a 1.73 MB vs 0.68 MB arm64-only).
- XNU's osfmk/wasm only needed the new kw_emu.h (ABI 4 → 6 is additive for arm64). Rebuilt, boots the same,
  zsh + neofetch OK. Commit `b4667a3`.

## 11:55–12:05 — x86-64 Mach-O on XNU (the Rosetta-in-a-tab part)
Design (osfmk/wasm/trap.c, status.c, context.c, thread.h; bsd/kern/mach_loader.c, kern_sysctl.c,
bsd/dev/wasm/kern_machdep.c):
- Loader accepts CPU_TYPE_X86_64 MH_EXECUTE; ml_grade_binary grades it 1 (below arm64 slices).
- LC_UNIXTHREAD flavor 4 (x86_THREAD_STATE64) collides with ARM_DEBUG_STATE on this kernel → renamed to a
  private 0x7804 for x86_64 images before thread_userstack/thread_entrypoint/thread_setstatus see it.
- thread_setstatus(0x7804) marks the thread x86 and fills `struct kw_x64_regs` (Linux start_thread's
  values: cs 0x33, ss 0x2b, rflags 0x202, mxcsr 0x1f80, fcw 0x37f, xcr0 7 when AVX).
- wasm_user_loop: an x86 thread runs `kw_x64_run()` on the same kw_cpu/page tables. rip/rsp mirror the
  arm64 saved pc/sp, so exec, fork, exceptions in MI code keep working.
- Syscalls: rax=class<<24|nr; class 2 → x16=nr, class 1 → x16=-nr, args rdi rsi rdx r10 r8 r9 (+7th/8th
  from the user stack, needed for mach_msg2_trap) → the *same* arm64 unix_syscall/mach_syscall. The result
  (x0,x1,carry) is copied back to rax/rdx/CF the next time the loop runs the thread — wherever the syscall
  returned from (continuations, fork child). ERESTART: arm64 backs up 4 bytes, x86 `syscall` is 2.
  MDEP 3 (thread_fast_set_cthread_self64) sets gs/fs base.
- fork copies the x86 regs; exec (thread_state_initialize) resets to arm64 unless the new image is x86.
- First x86 guest: `x86guest/x86hello.c`, freestanding (no libc, no SDK): clang-23 --target=x86_64-apple-macos11
  + ld64.lld, then `macho-static-x64.py` (LC_MAIN → LC_UNIXTHREAD x86_THREAD_STATE64). 16.6 KB.
- **Result (12:04, headless, captured):** from zsh, `/usr/bin/x86hello /bin/uname -a` prints cpuid
  `GenuineIntel` / `unkernel x86-64-v3 CPU`, Darwin sysctls, `sysctl.proc_cputype: 0x1000007 (CPU_TYPE_X86_64)`,
  `mach_task_self`/`pid_for_task`, a Mach message round trip through a new port (mach_msg2, kr=0),
  `host_info(HOST_BASIC_INFO)` as a MIG call to the host port (kr=0, max_cpus=1, 256 MiB, host cpu_type
  arm64), SSE4.2 crc32c = 0xe3069283 (correct), then fork + execve of the arm64 `/bin/uname -a` from x86 code
  and wait4 → status 0.
- Dead end on the way: legacy `mach_msg_trap` (31) → EXC_GUARD INVALID_OPTIONS (xnu-12377 only allows
  mach_msg2_trap for new binaries); also mach_msg2 receives into the *send* buffer (one buffer, as mach_msg).

## 12:08 — musl ported to x86_64-darwin; a real libc program runs as x86-64 Mach-O
- New arch layer `xu/tools/musl/arch/darwin-x86_64` (syscall_arch.h: `syscall` with rax=0x2000000|n, CF→-errno, rdx second result;
  Mach traps class 1; crt_arch.h `_start`; pthread_arch.h `%fs:0`; x86_64 bits for float/fenv/setjmp) and
  `src/*/darwin-x86_64` asm (setjmp/longjmp/sigsetjmp/fenv converted from musl's x86_64 ELF asm, `__set_thread_area`
  = machine-dependent call 3, `___bzero`). The arm64 darwin C files are shared unchanged.
- `ulibc.py` takes `XNU_ARCH=x86_64` → `build/userland-x86_64/sysroot` (1258 sources, 0 failures, ~6 s). `xnu-cc-x86_64`
  symlink; `macho-static.py` writes x86_THREAD_STATE64 for x86 binaries. compiler-rt builtins via zig `x86_64-macos.11.0`.
- `hello-musl` (70 KB): uname, getenv, 1 MiB malloc, printf of double and **80-bit long double** (x87 through kwemu),
  setjmp/longjmp, file write+read in /tmp, strerror, fork+waitpid — all correct first try (log: logs-hello-musl.txt).
- Not yet: `__thread` (Mach-O TLV needs `__tlv_bootstrap`; the arm64 port lacks it too). `time: 0` — check whether
  arm64 `date` also says 1970 (headless runner has no RTC?).

## 12:18 — busybox as x86-64; signals for x86 threads; a latent musl-port bug found
- busybox 1.36.1 (LakoMoor's config, SHA-NI asm off) built with `xnu-cc-x86_64`: 636 KB x86-64 Mach-O, ~10 s build.
  `ls -la`, `sha256sum` (correct digest of "hello\n"), `seq|awk` pipelines all run under kwemu's x86 front end.
- Kernel: `sendsig`/`sigreturn` for x86 threads (commit "wasm: signals for x86_64 threads"). Instead of a second frame
  format, the x86 state is packed into the arm64 frame's slots (x0-x15 = GPRs, x16 = rflags, v0-31 = ymm0-15 low/high,
  fpsr = mxcsr) and the trampoline call is moved to rdi..r9 with a fake return slot. Pending syscall results are applied
  first so EINTR lands correctly.
- `sigtest`: handler + FP preserved, pause()→EINTR via alarm, siglongjmp out of SIGINT handler with mask restored,
  SIGCHLD with SA_SIGINFO (si_pid right), default SIGTERM kill — all pass.
- Dead end → bug: step 4 crashed (SIGSEGV, `cmpl $4,(%r12)` with r12=0). Traced with a new `wasm_trace_x86sig` boot-arg:
  registers survived the signal exactly; the culprit was `__sigsetjmp_tail` storing a whole 128-byte `sigset_t` into
  `__ss`, overwriting the callee-saved register `sigsetjmp.s` parks at `__ss+8`. The same bug exists in the arm64 port
  (x19). Fixed in `src/signal/darwin/sigsetjmp_tail.c` (only the first word).

## 12:23 — CoreMark arm64 vs x86-64 on the same XNU (valid ≥10 s runs); clock + uname touches
- CoreMark (eembc/coremark, Apache-2.0, cloned read-only) built twice from the same source with clang 23 -O2:
  `coremark-arm64` (xnu-cc) and `coremark-x86_64` (xnu-cc-x86_64). Both print "Correct operation validated".
  - arm64 (kwemu arm64 front end): **941.7 iter/s** (10000 iter, 10.62 s)
  - x86-64 (kwemu x86 front end, Gabriel's x64-memory-operands branch): **168.7 iter/s** (2500 iter, 14.82 s)
  - ratio 5.6×; identical CRCs (seedcrc 0xe9f5, crclist 0xe714, crcmatrix 0x1fd7, crcstate 0x8e3a). Log: logs-coremark-valid.txt
  - Node 24 in headless runner, no host JIT callbacks (core.mjs stubs kw_host_jit_caps).
- `hw.machine` returns `x86_64` to x86_64 processes (kern_mib.c, as Rosetta does) — `busybox-x86_64 uname -m` → x86_64,
  arm64 `uname -m` → wasm.
- `date` said 1970: clock_initialize_calendar() runs before any platform expert; PEGetUTCTimeOfDay now reads WASI realtime
  on wasm (IOPlatformExpert.cpp). Rebuilding (interrupted once at 12:21, rerun 12:23).

## 12:27 — universal binaries and `arch -x86_64`
- `date` now correct (PEGetUTCTimeOfDay → WASI realtime; verified `Wed Dec  2 15:24:20 UTC 2026` = host).
- `x86guest/universal/`: `uhello` and `arch` are **fat Mach-Os** (llvm-lipo of an arm64 and an x86_64 slice, same source).
  XNU's own fat loader picks arm64 by default (ml_grade_binary); `arch -x86_64 uhello` runs the x86 slice through
  posix_spawn(2)'s psa_binprefs with POSIX_SPAWN_SETEXEC, exactly how macOS's arch(1) works.
  - `arch; arch -x86_64 arch; arch -x86_64 arch -arm64 arch` → `arm64 / x86_64 / arm64` (the middle one is an x86 process
    calling posix_spawn to become arm64 again).
  - Dead end: first attempt returned silently — `binary_match()` compares subtypes; x86_64_ALL is 3, so psa_subcpuprefs
    must be CPU_SUBTYPE_ANY (-1), as libc's posix_spawnattr_setbinpref_np does.
  - Gotcha: overlaying /bin/arch over busybox's applet *symlink* wrote through it and replaced busybox. rootfs.py now
    unlinks symlinks before overlay.
  - Known oddity: a SETEXEC spawn rejected for the CPU pref returns 0 instead of EBADARCH here; arch reports
    "Bad CPU type in executable" in that case.

## 12:29 — the browser page boots XNU in headless Chromium 156
- `demo/web/` (index.html, app.js, worker.mjs, core.mjs from LakoMoor, xterm 5.5 vendored) + `demo/serve.mjs` (static
  server, 127.0.0.1:8642, serves demo/kernel/*.wasm|cpio). Side panel: boot timeline measured in the worker, sizes,
  one-click demos; `?tour` / `?cmd=` auto-run for recording.
- `demo/tools/record.mjs` (puppeteer-core → /opt/ungoogled-chromium): first smoke run: fetched 1.10 s, banner 1.29 s,
  load_init_program 2.03 s, **zsh prompt 2.15 s** after worker start; x86hello ran in the tab (proof/smoke-*.png).
- `tour` script (x86guest/root/usr/bin/tour) strings everything together; headless run 11.5 s. Mixed pipeline hash
  `x86 seq | arm64 grep | x86 sha256sum` = host's `7942fc39…` for 1..100000 (now 1..20000 for speed).

## 12:37 — kwemu's JIT tier switched on under XNU (host side in core.mjs)
- LakoMoor's core.mjs stubs the JIT imports (caps 0). Yhozen's libkwemu.a already has the tier (jitcore.zig, a64/jit,
  x64/jit). Two obstacles: the kernel did not export its function table (now `--export-table` in kbuild.py), and
  binaryen `--fpcast-emu` rewrote every call_indirect to (20 × i64) → i64 while JIT'd blocks are (4 × i64) → i64.
  Fix: a 60-byte hand-assembled adapter module per block (imports f, exports g with the fpcast type) installed in the slot.
  Caps = available | SIMD, no env.table (the table's entries are fpcast thunks, so ops calling helpers stay interpreted).
- First result (short runs, not valid CoreMark): arm64 **1984 it/s** (was ~940, 2.1×), x86-64 212 it/s (was ~169, 1.26×);
  93 compiles, 469 KiB of wasm, 61 ms compiling, 0 failures. Valid ≥10 s runs in progress → logs-coremark-jit.txt.
- 12:38 valid CoreMark with JIT (logs-coremark-jit.txt): arm64 **2103.3 it/s** (25000 it, 11.89 s), x86-64
  **214.9 it/s** (2600 it, 12.10 s), both "Correct operation validated". x86/arm64 = 9.8×, in line with Gabriel's own
  Linux measurement in yhozen .agents/x64.md (CoreMark 3000 it: front end 12× the arm64 build). Tour: 11.5 s → 3.6 s.

## 12:43 — recorded proof in the browser; small scripts for the reel
- proof/tour.mp4 + tour-*.png (JIT on, tour ≈4 s in Chromium), proof/reel.mp4 (typed demo sequence).
- Long command lines echo garbled in the tab: the console tty rejects TIOCSWINSZ (`stty cols` → EINVAL), zsh assumes
  80 columns. Workaround: short commands; `race` (CoreMark both ISAs) and `mixpipe` scripts.
- Upstream bug noticed, not mine: arm64 busybox `awk` dies (corpse) on LakoMoor's own v0.1.1 release bundle and on my
  build; the x86-64 busybox awk works. Timing-dependent (did not reproduce under wasm_trace_user). Left alone; noted.

## 2026-12-02 12:48 (Santiago) — Linux and Darwin in one tab, plus a wormhole
- npm unkernel 0.3.0 (pithings/unkernel, upstream Linux 7.3.4 on wasm, MIT AND GPL-2.0-only) unpacked in linux-side/package (gitignored, not redistributed). createKernel() with no distro boots its busybox base shell. Node: power-down at 6.2 s with a 4 s wait built in.
- serve.mjs now maps /unkernel/* to that dist and sends COOP/COEP, so the page is crossOriginIsolated (true, checked).
- demo/web/duo.html + duo.js: two xterms. Left is Linux (unkernel SDK); right is XNU (my worker.mjs, JIT on). In headless Chromium 156 the Linux shell is up at 0.79–0.94 s and the zsh prompt at 0.72–0.80 s, in the same tab.
- Same command on both: sha256 of 'echo hello from both kernels' is 031f55db… on both, and seq 1 20000|grep 7|sha256sum is 12e7ce86… on both (matches the host).
- Wormhole: Linux 'cat /proc/version|gzip|base64' is carried by the page into Darwin, decoded by busybox-x86_64 (x86-64 Mach-O) and prints the Linux version string. Back the other way, Darwin '{uname -srm; arch -x86_64 uhello}|gzip|base64' is decoded by Linux busybox and prints "Darwin 25.4.0 wasm / pid 13: running the x86_64 slice". Markers come from arithmetic ($((6*7))) so the echoed command line doesn't match.
- Proof: demo/proof/duo-01..06.png, duo.mp4 (84 frames), duo-{linux,darwin}-terminal.txt. Recorder: demo/tools/record-duo.mjs [--video].
- Note: busybox uname -a on Darwin says "GNU/Linux" as its OS field (a busybox compile-time string), and Darwin long lines garble (no TIOCSWINSZ, zsh assumes 80 cols).

## 2026-12-02 12:50 (Santiago) — README.md written; fresh proof/headless-boot.log (prompt 0.33 s, sigtest 5/5, date 15:49 UTC)

## 2026-12-02 12:53 (Santiago) — next: universal zsh/bash/busybox + sticky arch (Rosetta-like affinity)
- xu/scripts/build-userland.py takes XNU_ARCH=x86_64 (OUT build/guest-ports-x86_64, x86 sysroot, xnu-cc-x86_64,
  x86 builtins via zig, busybox SHA HWACCEL off, no rootfs step). This scripts the two steps that were manual before.
  x86 build running (logs-userland-x86.txt). The arm64 build is rerunning in parallel so its sysroot picks up the sigsetjmp_tail fix (logs-userland-arm64.txt).
- XNU: open-source fatfile_getbestarch() ignores its 'affinity' argument (Rosetta's part is closed). Implemented under
  __wasm__: exec sets P_AFFINITY when the image is x86-64 and clears it otherwise. With the flag set, fatfile_getbestarch prefers
  the x86-64 slice. Fork already inherits P_AFFINITY. Effect: after 'arch -x86_64 zsh', universal children run x86-64 until
  'arch -arm64', as on an Apple-silicon Mac. Kernel rebuilt OK (945/945).
- x86guest/universal/build.sh lipos zsh, bash and busybox into root/bin when both builds exist.

## 2026-12-02 12:58 (Santiago) — universal shells work; arm64 awk crash root-caused
- Measured (headless, JIT on): 'arch -x86_64 zsh' starts in 0.09–0.28 s. Inside it: uname -m → x86_64, arch → x86_64 (the
  universal busybox/arch pick their x86 slice through P_AFFINITY). 'arch -arm64 uname -m' → wasm (arm64's hw.machine).
  After 'exit', uname -m → wasm again. 'arch -x86_64 bash -c ...' → bash 5.2.37 as x86_64.
  Also checked inside x86 zsh: job control (sleep 1 &; jobs; wait), trap USR1 / kill $$, command substitution and arithmetic,
  sigtest 5/5, race (CoreMark arm64 2087.7 it/s and x86 243.3 it/s, short runs).
- Tour step 7 shows this. The page has an 'arch -x86_64 zsh' button. Commits: xnu-src 0385638, xu 5b8a630, main 57d74de.
- arm64 awk "corpse" is now deterministic: NULL+4 store at pc 0x100000bf4 in awk_main (wasm_trace_user=1, fault addr 0x4).
  Disassembly: clang loads ptr_to_globals (declared '*const') *before* the SET_PTR_TO_GLOBALS store, then writes
  through the stale NULL. It is a busybox+clang bug in LakoMoor's build. busybox's own escape hatch is -DBB_GLOBAL_CONST=''. Added to
  build-userland.py for both arches; rebuilding.

## 2026-12-02 13:05 (Santiago) — awk fixed; real controlling terminal (^C, ^Z, job control, resize)
- With -DBB_GLOBAL_CONST= on both arches, arm64 'seq 1 3000 | awk ...' passes 6/6 (it was 0/8 before). x86 awk also OK.
- The console had no controlling terminal for the shell. winch.c printed tcgetpgrp -1 and /dev/tty ENOTTY.
  Cause: LakoMoor's init did TIOCSCTTY itself. XNU's TIOCSCTTY never steals a tty from another session (tty.c:1492),
  so the shell's setsid+TIOCSCTTY got EPERM. Without a ctty there is no ^C, no real job control and no SIGWINCH.
  Fix: init holds no ctty (launchd doesn't either).
- km.c: the host sends ESC ] kw;ROWS;COLS BEL in the console input. cons_cinput takes it out of the stream and sets the
  winsize, and tty_pgsignal_locked sends SIGWINCH. TIOCSWINSZ is allowed on wasm. app.js and duo.js send the size after the prompt and on every xterm resize.
- Measured in Chromium (tools/probe-tty.mjs):
  - 'stty size' → 43 129. ^C on sleep 30 → prompt, $?=130. ^Z → "zsh: suspended", jobs, kill %1 → terminated.
  - Live viewport resize while 'winch 4' runs → 3 SIGWINCH, size 129x43.
  - Headless: COLUMNS follows (132 40). Jobs get their own pgrp (pid 5 pgrp 5, tcgetpgrp 5).
- Small oddity: 'winch' started right after a ^Z/kill sequence saw 80x24 first, and later 129x43. zsh may restore an old winsize. Not chased.

## 2026-12-02 13:13 (Santiago) — tty finished, proof re-recorded
- The "80x24 oddity" was the cause, not zsh: kmopen() reset the winsize to 80x24 on every open of the console (/dev/tty too).
  Now km.c keeps the last host size (wasm_host_rows/cols) across opens (xnu-src 6dc6280). probe-tty: winch starts at 129x43.
- demo/tools/make-proof.sh re-records everything: headless-boot.log, tour, the reel (now includes arch -x86_64 zsh → bash → exit),
  duo, and tty-probe.txt. Run at 13:07–13:09: the reel is 124 frames / 32.2 s, and the tour terminal shows step 7 (sticky arch) correct.
  With the host size set, long lines no longer garble in the page.
- Next: real pthreads in musl-darwin (bsdthread_register/create/terminate), arm64 first, then x86 threads in thread_set_wq_state64.

## 2026-12-02 13:21 (Santiago) — pthreads on XNU/wasm, arm64 and x86-64
- musl-darwin had no threads (pthread_create returned EAGAIN, for both ISAs). It now uses libpthread's kernel half:
  - bsdthread_register registers ___darwin_thread_start;
  - bsdthread_create(start, args, stack, TP, PTHREAD_START_CUSTOM) creates the thread;
  - ___darwin_thread_exit (asm, no stack use) releases the thread-list lock and ulock_wakes it, which Linux does through CLONE_CHILD_CLEARTID, then calls bsdthread_terminate.
  - musl's generic pthread_create/exit is kept almost unchanged.
- Bugs found on the way:
  - (1) libpthread kern_support.c: on wasm the 64-bit state was under '#ifdef __arm64__' → panic "Shouldn't have a
    64-bit thread on a 32-bit kernel...". Fixed.
  - (2) Condvars hung: musl requeues waiters with FUTEX_REQUEUE and ulock has no requeue, so they stayed asleep forever
    (1755 useless wakes in 7 s, traced with wasm_trace_user). __darwin_futex now emulates requeue as wake-all.
- XNU: thread_set_wq_state64 maps the arm64 call state to x86 SysV registers when the creating thread is x86-64.
  So threads created by an x86 process run x86 code.
- Measured: 'threads' (4 workers × 20000 mutex increments, condvar barrier, pthread keys, join, plus a detached thread):
  arm64 "wasm: 4 threads, mutex counter 80000 (expect 80000), checksum 99999006, detached thread ran: yes" in 0.05 s.
  x86-64: same line with "x86_64", 0.35 s. thr2 spin test: preemption between threads works (all 3 counters advance).
- Commits: musl c44d89a, xnu-src c7a259e, libpthread (local commit in xu/tools/libpthread).

## 2026-12-02 13:28 -03 — sqlite3 + lua ported, arm64 udot finding
- New x86guest/ports/build.sh: SQLite 3.50.4 amalgamation + Lua 5.4.7 built from source for arm64 and x86_64, lipo'd universal into /usr/bin; plus static aarch64-linux-musl ELFs for the Linux pane (ports/out).
- sqlite link hit duplicate ___malloc_allzerop: ulibc.py only weakened aliases in top-level .c; now scans included .c too.
- arm64 sqlite died "illegal hardware instruction" at a udot: clang's default apple-m1 CPU emits DotProd, which kwemu doesn't implement. xnu-cc arm64 now uses -mcpu=apple-m1+nodotprod+nordm+nofp16fml+nofp16 (objdump: 0 dot). Measured: arm64 `sqlite3 < demo.sql` 0.45 s, correct output.

## 2026-12-02 13:30 -03 — one source, three binaries, one tab
- duo page now fetches the static aarch64-linux ELFs and mounts them into the Linux VM from page memory (unkernel MemoryFs + vm.mount('/opt/ports', readOnly)). serve.mjs serves /ports/*.
- Buttons "sqlite ×3" / "lua ×3": Linux arm64 ELF, Darwin arm64 Mach-O, Darwin x86-64 Mach-O (arch -x86_64), same output on all three:
  - sqlite demo.sql: `20000|866651338|2477,...,19816` / 3.50.4 — Linux 0.97 s, XNU arm64 0.94 s, XNU x86-64 2.34 s.
  - lua demo.lua: fib(24)=46368, 3000th prime=27449 — Linux 0.62 s, XNU arm64 0.60 s, XNU x86-64 2.47 s.
- Gap noticed: XNU `time` puts everything in "system" (user 0.00s) — wasm thread time isn't split user/sys.

## 2026-12-02 13:33 -03 — tour 7b, index button, proof re-recorded
- tour.zsh step 7b (SQLite + Lua, both slices), index.html "SQLite + Lua" button, reel adds threads/sqlite/lua.
- make-proof.sh: 2m06s; reel 168 frames / 43.4 s; duo-07 shows sqlite+lua on Linux ELF and Darwin arm64/x86-64. tty-probe still green (^C 130, ^Z, 3 SIGWINCH, 129x43).
- tour timings in Chromium: lua arm64 0.30 s, x86-64 1.91 s. rootfs-x86.cpio now 12.93 MiB.

## 2026-12-02 13:33 -03 — README: feature 8 (SQLite/Lua x3), sizes, licenses
- objdump scan: zsh, bash, busybox (arm64) contain 0 DotProd/RDM/FHM/FCMA instructions; no rebuild needed.

## 2026-12-02 13:36 -03 — "sqlite db ⇄": one database file through two kernels and three ISAs
- duo page button + window.__duo.dbhole(): the Linux aarch64 ELF sqlite3 creates /tmp/w.db (row 1) and gzip+base64 carries it across the page. On Darwin the x86-64 Mach-O adds row 2 and the arm64 Mach-O adds row 3, then it goes back to Linux, which prints all 3 rows with `-box`.
- Proof: duo-09.png, duo.mp4 (174 frames), duo-linux-terminal.txt. Payload 287 B → Darwin, 352 B → Linux.
- Linux pane now gets the xterm size (vm.resize) so long lines don't wrap at 80 cols (stty size 55 96).

## 2026-12-02 13:41 -03 — __thread works (Mach-O TLV without dyld), arm64 + x86-64
- musl __init_tls (#ifdef __MACH__): walks _mh_execute_header for S_THREAD_LOCAL_REGULAR/ZEROFILL sections → musl's static TLS module (image, len, size, max align), so __copy_tls gives every pthread its own copy. __darwin_tlv_off = dtv[1] - tp.
- __tlv_bootstrap thunks (arm64: only x0 changes, x1 spilled; x86-64: only rax). The compiler keeps live values in x8–x10 / rcx, rdx across TLV calls, so this matters.
- Finding: ld64.lld writes the descriptor's thunk field *relative to the TLV template* (0xffff…c724 = __tlv_bootstrap - __thread_data) because it expects dyld to bind _tlv_bootstrap. First run segfaulted on that. Fix: S_THREAD_LOCAL_VARIABLES descriptors are patched at startup, as dyld does.
- New universal `tlv` test: 4 threads, data + bss + 64-aligned TLVs. Both ISAs print PASS (main counter 1001, per-thread 2000..5000). In the tour and on the index button.

## 2026-12-02 13:46 -03 — QuickJS: JavaScript in Darwin in wasm in JavaScript
- ports/build.sh builds QuickJS 2026-06-04 (bellard.org, MIT, sha256 b376e839…ad2a). A host qjsc compiles repl.js; then universal Mach-O (arm64 + x86-64) + static aarch64-linux ELF. Needed: -include malloc.h (malloc_usable_size; __APPLE__ is undefined in xnu-cc) and dlstub.c (no dyld → dlopen returns NULL with a clear dlerror).
- demo.js (closures, BigInt, regex, Array.at, reduce): identical output from Node on the host, Linux ELF, Darwin arm64 and Darwin x86-64. Chromium duo page: Linux 0.42 s, XNU arm64 0.52 s, XNU x86-64 1.38 s. Headless: arm64 0.40 s, x86-64 1.52 s.
- duo "js ×3" button, tour 7b, index button. Note: the first demo.js (fib 22, 3000 primes) took 6.7 s arm64 / 29 s x86-64 under emulation, so it was lightened.

## 2026-12-02 13:54 -03 — MicroPython 1.29.0 on XNU (both ISAs) + two musl-darwin pthread bugs fixed
- MicroPython unix port (MIT, sha256 d925a7c6…eca0) built with xnu-cc. It needed setjmp NLR/GC regs (its x86-64 asm adds Apple's '_' only under __APPLE__), -Wl,-dead_strip instead of -Map/--gc-sections, and no ffi/ssl/btree.
- Missing libm entry points: clang emits __sincos_stret / __exp10 for Darwin targets. Added to musl (src/math/darwin_stret.c). Checked that they call sincos/exp10 and don't recurse.
- First run segfaulted in pthread_mutex_unlock (NULL store). LakoMoor's darwin trylock never links owner mutexes onto the robust list, but generic unlock unlinks them. Added a darwin pthread_mutex_unlock.c. Also, my thread ids started at 0x40000000, which is musl's owner-died bit in the mutex word, so recursive mutexes on secondary threads would EPERM. They now start at 0x100000.
- zig cc -E drops its musl include path for stdin and multi-file input (falls back to /usr/include). x86guest/ports/zigcc-linux-arm64 is a wrapper for the Linux ELF build.
- demo.py (_thread ×4 + lock, json, re, hashlib.sha256, bigint): the same output on Linux ELF (0.19 s), Darwin arm64 (0.17 s), Darwin x86-64 (0.42 s) in Chromium. The sha256 prefix 031f55db7f8d matches sha256sum in the duo sha256 test.
- Float note: cmath.exp(1j*pi) imag prints 1.224646799147353e-16 on arm64 and 1.2246467991473532e-16 on x86-64. This is a 1-ulp difference, likely FMA contraction on arm64; not investigated further.

## 2026-12-02 14:03 -03 — resumed after the ~14:00 interruption; reel regression found
- make-proof at 13:55: tour and duo OK, but the reel hung in Chromium after `arch -x86_64 zsh` (56 s for one command, then timeouts). Headless once showed "zsh: bus error  arch -x86_64 zsh" right after uhello; 5 reruns were clean, so it's intermittent. demo/proof restored to the last committed (good) set. Investigating.

## 2026-12-02 14:10 -03 — the showcase: **pisetta** = pisco's lifter as an ahead-of-time Rosetta for XNU
- Idea: tie Gabriel's stack together. pisco's lifter (local clone of /workspace/ps5web/pisco @2a1ed82 in pisco-src/, read-only, lifter built with cargo) turns a static x86-64 Linux ELF into C. xnu-cc compiles that C into an **arm64 Mach-O**, which kwemu's arm64 front end (+ JIT) runs under real XNU, in wasm, in the tab.
- pisetta/rt/wasm_simd128.h: the 70 wasm SIMD intrinsics pisco's cpu.h/avx.h use, in portable C (lane loops + __builtin_shufflevector), so lifted code compiles for a native target.
- pisetta/rt/xnu.c (GPL-2.0-or-later, adapted from pisco rt/linux-x64 start.c + jump.c): maps the ELF's segments at their own addresses (Mach-O linked with -pagezero_size 0x10000, so the low 4 GiB are free), builds the Linux initial stack + auxv, re-enters lifted code at return addresses (pisco's linux_run), longjmp, CPUID, and **Linux x86-64 syscalls → Darwin** through musl-darwin (read/write/open/openat/stat family with struct conversion, mmap flag translation, ioctl TIOCGWINSZ, arch_prctl→fs_base, uname, clock_gettime, errno mapping, …).
- First run on XNU: `hi-lifted a b` → "hello from a lifted x86-64 ELF, argc=3". 50 functions / 3474 instructions lifted, 0 unlifted. XNU logs a non-fatal EXC_GUARD (VIRT_MEMORY) for the MAP_FIXED mapping; to fix.

## 2026-12-02 14:13 -03 — pisetta runs CoreMark and Lua; measured against kwemu's x86 front end
- Lesson: build the ELFs for baseline x86-64 (-mcpu=x86_64). With x86_64_v2, SSE4.1 (blendvps in musl's fmt_fp, roundsd in Lua's floor) is emitted, and pisco's lifter doesn't lift it yet ("instruction … is not lifted yet").
- EXC_GUARD fixed: map with a hint first, and use MAP_FIXED only if XNU gives another address.
- On XNU, headless, JIT on, same CoreMark source and seed:
  - coremark-x86_64 (x86-64 Mach-O, kwemu x86 front end): 218.7 it/s
  - **coremark-lifted** (x86-64 Linux ELF → pisco → arm64 Mach-O): **903.6 it/s**, seedcrc 0xe9f5
  - coremark-arm64 (native arm64 Mach-O): 1929.3 it/s
  - Lua demo.lua: lua-lifted 1.12 s; x86-64 Mach-O 1.67 s; arm64 0.27 s. All print the same line.
- pisetta/programs.sh builds hi/coremark/lua ELFs from source and lifts them into x86guest/root/usr/bin/*-lifted.

## 2026-12-02 14:20 -03 — five lifted Linux programs on XNU: hi, CoreMark, Lua, SQLite, QuickJS
- sqlite3-lifted: identical demo.sql output (1.11 s; native arm64 0.38 s).
- qjs-lifted first failed with "indirect call or jump to 0x10531b0, which is no lifted function": QuickJS dispatches through computed gotos (&&label tables), which a static lifter can't follow. Built from a copy of quickjs.c switched to its Emscripten switch-dispatch path (work/quickjs-switch.c). Now demo.js prints the same line and -e works.
- Size: the embedded ELF is now only the PT_LOAD byte range, and the Mach-O is linked with -S. sqlite3-lifted went from 12.4 MB to 5.8 MB; the five binaries total 11.9 MB; rootfs-x86.cpio is 29.4 MB (was 16.7).
- lift.log, unlifted instructions (all rarely used x87 long-double/idiv paths): sqlite3 3, qjs 6, lua 3, coremark 0.

## 2026-12-02 14:22 -03 — /usr/bin/lifted: the pisetta showcase inside the guest
- x86guest/lifted.zsh (installed by rebuild.sh as /usr/bin/lifted):
  - hi-lifted, which reports what the program believes: uname "Linux 6.0.0-pisetta x86_64 / #1 lifted by pisco, on Darwin 25.4.0" and the cpuid brand;
  - SQLite/Lua/QuickJS lifted;
  - CoreMark three ways, with bars.
- Measured headless: emulated x86 260.6, pisco-lifted 1081.1, native arm64 2010.1 it/s, all seedcrc 0xe9f5. Lifted is 4.1× the emulated x86 and 54% of native.
- rt_cpuid no longer reports SSE4.1/4.2 (the lifter lacks blendv/round), so runtime-dispatching code takes SSE2 paths.

## 2026-12-02 14:24 -03 — validated (>=10 s) CoreMark three ways, one XNU boot (demo/proof/coremark-3way.log)
- native arm64 2397.0 it/s; x86-64 Mach-O on kwemu x86 283.7; Linux x86-64 ELF lifted by pisco 1346.0. All "Correct operation validated", seedcrc 0xe9f5.
- Lifted = 4.7× the emulated x86 and 56% of native.
- Tour step 9 shows pisetta; the page has a "pisetta: lifted Linux ELFs" button (runs /usr/bin/lifted).

## 2026-12-02 14:26 -03 — README and proof for pisetta
- README: a showcase block at the top (three-way CoreMark), features 9 (QuickJS/MicroPython/TLV) and 10 (pisetta), rebuild step, sizes, timings, an honest list for pisetta, and licenses (pisco GPL-2.0-or-later, so the *-lifted binaries are GPL; QuickJS and MicroPython MIT). Removed the stale "__thread unsupported" item.
- Checked the README examples: qjs-lifted -e 'console.log(2n**64n)' gives 18446744073709551616n. (2**64n is a real JS TypeError, also on native qjs.)
- Seen once: kernel line "vm_page_claim_identity: page … busy" on a sqlite3-lifted start. It is a retry diagnostic in vm_resident.c (it panics only after 1000 tries); not reproduced in 5 more runs. Listed in the honest list.
- proof: lifted.mp4 (64 frames, 9.8 s), lifted-01/02.png and lifted-terminal.txt, recorded in Chromium: boot at 0.88 s, then lifted. Bars: emulated 268, lifted 1013, native 2010 (3.8×; machine under load).
- make-proof.sh: the reel now includes the tlv, qjs, micropython and lifted steps, plus a separate lifted recording.

## 2026-12-02 14:29 -03 — one lifted C, two kernels: pisetta on unkernel Linux too
- rt/xnu.c is plain POSIX, so the same lifted.c plus runtime also builds with zig cc -target aarch64-linux-musl. That gives a static aarch64 Linux ELF with its own image at 1 GiB (--image-base=0x40000000), clear of the guest's 16 MiB. Command: PISETTA_TARGET=linux-arm64 ./build.sh.
- pisetta/linux-test.mjs boots the npm unkernel Linux 7.3 in Node, mounts the lifted ELFs with MemoryFs, and runs them. Results:
  - hi: "version: #1 lifted by pisco, on Linux 7.3.4+"
  - sqlite3 demo.sql: identical (0.97 s)
  - lua demo.lua: identical (0.78 s)
  - qjs demo.js: identical (0.98 s)
  - CoreMark 2000 iterations: 1284.5 it/s, seedcrc 0xe9f5
- So one x86-64 Linux ELF → pisco → one C file gives an arm64 Mach-O on XNU and an arm64 ELF on unkernel Linux, both in wasm, plus the original runs natively on the x86-64 box.
- build.sh: the work dir is now per ELF (work/<name>), and an up-to-date lifted.c isn't lifted again.

## 2026-12-02 14:34 -03 — duo page: pisetta ×2 (the same lifted program on Linux and XNU, one tab)
- serve.mjs serves /lifted/<p> (pisetta/out-<p>.linux-arm64). duo.js mounts them into the Linux VM as /opt/ports/bin/<p>-lifted. New buttons: "pisetta hi ×2", "lifted sqlite·lua·js ×2", "lifted CoreMark ×2".
- Loader fidelity fix: segments are now mapped page by page as Linux does, so bytes between segments are file bytes, not zeros.
  - Found because hi.c now prints a crc32 of its own x86-64 code (__executable_start..etext).
  - That crc32 is 7767d190 natively on the box, on unkernel Linux and on XNU: the same x86-64 code under three kernels.
- Chromium (a /tmp test run): hi-lifted on both panes prints "on Linux 7.3.4+" / "on Darwin 25.4.0" with the same crc32. sqlite/lua/qjs give the same output. CoreMark lifted on Linux: 1184 it/s, seedcrc 0xe9f5.
- The guest now has a clear (/usr/bin/clear, a zsh one-liner); removed that item from the honest list.
- programs.sh builds both targets from one lifted.c, and doesn't lift unchanged ELFs again (cmp).

## 2026-12-02 14:40 -03 — TELEPORT: a running lifted Lua, snapshotted on XNU, resumed on unkernel Linux
- pisco already makes the instruction after every syscall a resume point (117 of 117 in Lua, beside the return addresses), and each lifted function can be entered at one. So a lifted process is just Cpu + guest memory, at any syscall.
- rt/xnu.c, new:
  - **Deterministic memory.** A guest arena 1 MiB past the image holds the stack and every anonymous mmap, at the same addresses on both kernels (hint first, then MAP_FIXED). Regions are tracked through munmap.
  - **PISETTA_SNAP=path.** A line "!teleport" read from stdin (read or readv) snapshots the guest with that read *pending*. The snapshot holds the registers, the writable image pages, the stack from RSP-256 up and the mmaps, keeping non-zero pages only. Then the process exits.
  - **PISETTA_RESTORE=path.** Loads the image, remaps the regions, restores the registers, does the pending read on the new kernel, and enters the lifted code at the resume point.
- Measured:
  - On the box: Lua state (x=42, a 1000-entry table, a closure) survived 2 hops between processes. Snapshot 652 KB raw, 21 KB gzip.
  - **XNU to unkernel Linux:** a lifted Lua running on XNU headless built state; "!teleport" gave a 627,700-byte snapshot ("taken on Darwin 25.4.0, pid 4"). Carried out as base64 through the console (md5 f71f9395… on both ends), then resumed on unkernel Linux in Node:
    "pisetta: lua.elf teleported: snapshot taken on Darwin 25.4.0, pid 5, resumed on Linux 7.3.4+, pid 66 at pc 0x10478a7 (608 KiB of guest state)"
    `print(x, #t, t[1000], where[1])` → `42 1000 1000000 XNU`; then `XNU -> Linux`.
- Caveat seen: one transfer through `gzip -9c file | base64` in the XNU guest arrived corrupted (gzip CRC error). The same data through files (gzip > f; base64 f) was intact. Investigating a pipe issue next.

## 2026-12-02 14:42 -03 — teleport ⇄ on the duo page: XNU → Linux → XNU, in one tab, in Chromium
- duo.js: a writable MemoryFs at /opt/hole gives a live file channel between the page and Linux, in both directions; files the page writes after the mount show up in the guest, and the other way round (checked in Node first).
- The "teleport a running Lua ⇄" button (window.__duo.teleport, record-duo ':teleport'):
  1. lua-lifted on XNU builds who={"XNU"}, x, a 1000-entry table and a closure where().
  2. "!teleport" snapshots it; gzip + md5 + base64 go out through the terminal.
  3. The page writes t.gz into /opt/hole; Linux checks the md5 and resumes it ("resumed on Linux 7.3.4+"), then appends "Linux".
  4. "!teleport" on Linux; back.gz goes out through /opt/hole; the page pastes it into XNU (stty -echo; cat; bursts of 8 lines); XNU resumes it.
- Measured in Chromium 156 (test run): full round trip in 8.3 s. Snapshots were 19,512 B gzip (XNU → Linux) and 20,576 B (Linux → XNU). The final line on XNU: `home again: 42 1000 1000000 XNU -> Linux -> XNU`.

## 2026-12-02 14:43 -03 — proof: teleport.mp4
- demo/proof/teleport.mp4 (47 frames), teleport-01..06.png, teleport-{linux,darwin}-terminal.txt, teleport-record.log: the round trip in Chromium 156, 9.2 s from click to "home again: 42 1000 1000000 XNU -> Linux -> XNU".
- The XNU pane is muted while the page carries base64 out or types it in; it prints a "[page] N bytes …" line instead, so the story reads top to bottom.
- record-duo.mjs: --tag (file prefix); ':teleport' takes a screenshot every 1.8 s while it runs. make-proof.sh records it too.

## 2026-12-02 14:52 -03 — regression found and fixed: lifted CoreMark had dropped from ~1300 to ~750 it/s with the teleport runtime
- A/B in one XNU boot, same lifted C, three runtimes:
  - before the loader change: 1114 / 1239 it/s
  - page-granular loader: 1176 / 1292
  - teleport arena: 749 / 813
- Arena bases from 0x400000 to 0x100000000 were all slow (615–886). PISETTA_ARENA=0 (the kernel picks) was fast: 1283–1492, with the first mmap at 0x85f000.
  - Conclusion: under XNU/wasm, pages at addresses the kernel chose are fast. Pages we place (hint or MAP_FIXED) take a slower path; the 1:1 pmap can't always claim them, presumably.
- Fix:
  - Under Darwin the kernel picks the guest's stack and mmaps (all recorded as regions). Under Linux, the deterministic arena after the image stays.
  - After a restore the arena follows the current kernel.
  - Restore maps the snapshot's regions first thing in main (before stdio or malloc can take them), with a hint only. A taken address is an error, never clobbered.
- Measured after the fix: coremark-lifted on XNU 1090 / 1291 / 1395 it/s. The teleport round trip in Chromium still ends in "home again: 42 1000 1000000 XNU -> Linux -> XNU".

## 2026-12-02 14:53 -03 — resumed after the ~14:53 interruption
- A make-proof.sh started at 14:53 is still recording (reel stage). Leaving it to finish.
- Open items:
  - a Node headless teleport runner (no browser);
  - the gzip|base64 corruption seen once on XNU;
  - the intermittent bus error after `arch -x86_64 zsh` in the reel;
  - re-recording the proof; README/page/proof centered on pisetta + teleport.

## 2026-12-02 14:56 -03 — Node teleport runner; new direction from Gabriel
- demo/tools/teleport-node.mjs boots XNU (core.mjs) and unkernel Linux in one Node process, with no browser, and runs the lifted-Lua teleport. md5 is checked on each side. Measured: XNU → Linux → XNU in 5.3 s, ending in "now on XNU: 42 1000 1000000 XNU -> Linux -> XNU".
- The --hops 10 stress run failed at hop 3: "pisetta: snapshot: write failed" on XNU, in a process that had itself been restored from a Linux snapshot. Added errno to the message; to be continued.
- 14:55, Gabriel: make it cleaner and more striking, like unkernel.dev's UI, and get a Mac GUI app running visibly.
  New priorities:
  1. A page in unkernel.dev's style: one hero view and a few one-click demos (boot, pisetta, teleport).
  2. A windowed Mac-style app on XNU, built from source with no Apple frameworks, drawn in the page.
  3. A clean proof video.

## 2026-12-02 15:09 — Mac GUI path, step 1: XNU has a display (/dev/fb0, kwfb)
- Design, xnulinux-style (its display/HID kexts feed a host framebuffer): a BSD char device in XNU's wasm machine layer, `xu/xnu-src/bsd/dev/wasm/kwfb.c` (+ `bsd/sys/kwfb.h`), created by bsd_init right after devfs mounts. A wired 1024×640 XRGB8888 framebuffer in kernel memory; kernel VA == wasm linear address, so the host reads pixels directly out of `machine.memory`. XNU won't mmap char devices and user VAs aren't linear offsets, so programs draw in their own memory and `ioctl(KWFB_PRESENT, rect)` copyin()s the rows; the header's `seq` moves. Input: the host writes events into a 256-entry ring in the header; `KWFB_POLL` dequeues them. Info: `KWFB_INFO`.
- The kernel announces the buffer with a console OSC (`\e]kwfb;ADDR;W;H\a`). Gotcha: XNU's printf hides kernel-pointer-looking numbers ("<ptr>", even a 32-bit half), so the line is formatted with snprintf and printed as %s.
- musl's sysroot has Linux ioctl encoding; XNU's is BSD. `macapp/kwfb.h` spells out BSD-encoded numbers.
- Host: `demo/web/worker.mjs` finds the OSC, polls seq every 16 ms, converts XRGB→RGBA, posts 'frame'; 'fbinput' messages write events into the ring. `demo/tools/fb-node.mjs` is the headless runner: boots, runs a program, writes PNGs straight from XNU memory, plays an input-event script.
- Test: `macapp/fbtest.c` (arm64 Mach-O via xnu-cc, 73 KB). Measured, Node: `fbtest: 300 full frames in 0.69 s (436.2 fps)`; mouse/key events injected by the host arrive (`fbtest: event type 1 code 0 at 900,500 buttons 1`). Frame PNG checked by eye: gradient, moving square, cursor dot.
- Once (1 of 4 boots) a `vm_page_claim_identity: page … stuck (wired 1)` panic at 1.96 s during boot; not reproduced in 3 later boots. Watching.
- Kernel commit: xnu-src e267e77. Next: LVGL (MIT, v9.3, cloned into ports-src/lvgl-9.3) Mac-style desktop app.

## 2026-12-02 15:19 — Mac GUI path, step 2: the desktop app runs on XNU
- `macapp/desktop/desktop.c` (~600 lines, MIT) + LVGL v9.3 (MIT, ports-src/lvgl-9.3) → one static **arm64 Mach-O**, 1.0 MB, built with xnu-cc (musl darwin port). No Apple framework or binary anywhere. LVGL in DIRECT mode on a full-frame buffer; flush = KWFB_PRESENT of the dirty rect; pointer from KWFB_POLL; an arrow cursor drawn in the framebuffer.
- Desktop: procedurally generated dusk-wave wallpaper; translucent menu bar (focused app name, menus, live clock from the XNU clock with TZ=<-03>3); Dock with gradient icons, bounce, running dots; windows with traffic lights (close/minimize/zoom), drag by title bar, click-to-front, shadows.
- Apps, all on real XNU data: **About This Mac** (sysctl kern.ostype/osrelease/version, hw.machine = "wasm", hw.memsize, hw.ncpu); **Activity Monitor** (sysctl {CTL_KERN, KERN_PROC, KERN_PROC_ALL}, struct extern_proc mirrored from bsd/sys/proc.h; e_ppid offset in eproc; free memory from vm.page_free_count + chart) — measured: kernel_task 0, launchd 1 (ppid 0), zsh 2 (ppid 1), desktop 3 (ppid 2), zsh 4 (ppid 3); **Calculator** (typed 12*3.5= → 42); **Finder** (opendir/stat on XNU's kwramfs root); **Terminal** — a real /bin/zsh the desktop forks on a pty (openpty, setsid, TIOCSCTTY), keys from the page go to the pty, output rendered with JetBrains Mono; **Sketch** (draw on an lv_canvas).
- Fonts: Inter + JetBrains Mono (both OFL 1.1, from the box's font dir) converted with lv_font_conv (MIT) into macapp/fonts/*.c; Montserrat (LVGL, OFL) fallback for symbols.
- Headless proof tool: `macapp/try.sh SCENE OUT` (build, pack rootfs, run `demo/tools/fb-node.mjs` with `macapp/scene.py` events). Measured (Node, JIT on): first desktop frame 884 ms after launch; the tour scene: 1108 frames presented in ~29 s.
- Fixed on the way: LV_CONF_PATH quoting through sh -c (use LV_CONF_INCLUDE_SIMPLE); zsh PROMPT_SP blanks put the cursor at the far right (trim).
- Known: busybox `uname -a` prints "GNU/Linux" as its OS field (busybox's own string); zsh printed "bad format for autoloadable feature: executable_path" once. Scene timing drifts when the guest is busy (the Node event loop shares the thread).

## 2026-12-02 15:24 — Page, step 3: new hero page (unkernel.dev's look)
- `demo/web/index.html` + `mac.css` + `mac.js`: one hero view — XNU's display (the /dev/fb0 canvas) in a rounded glass frame; while it boots, the kernel's log streams over it (Geist Mono), then the desktop fades in. Top bar + status plate (dot, "Darwin up in … · desktop in …", JIT blocks), and links Console / Teleport / Proof. A glass pill of demos: Desktop, Console, pisetta, Teleport. The console is a glass card (xterm) over the page.
- Look adapted from unkernel's page (yhozen-unkernel/web/src/style.css, MIT, © 2026 Pooya Parsa): tokens, glass material, top bar, Dock pill, the default + Aurora wallpaper gradients. License at demo/web/vendor/unkernel-web-LICENSE-MIT. Fonts: Geist / Geist Mono (OFL, demo/web/fonts + Geist-OFL.txt).
- Input: pointer events scaled to 1024×640, moves coalesced per animation frame; keys → kwfb key codes (ctrl-letters, arrows). The page hides the browser cursor over the display (the framebuffer draws its own).
- Old page kept as `console.html` (record.mjs, probe-tty.mjs repointed). serve.mjs: /proof/ route, .ttf.
- `demo/tools/record-mac.mjs`: Chromium (puppeteer-core), real CDP mouse/keyboard tour, screenshots, console dump, optional mp4. Measured, headless Chromium 1440×900: **Darwin up in 0.82 s · desktop in 2.02 s** (page marks: banner 0.38, launchd 0.72, prompt 0.82, first frame 1.88 s in the worker); 426 frames during a 36 s tour; calculator 12*3.5 = 42 and zsh output in the Terminal window, checked in the screenshots.
- Fixed: boot-log escapes split across chunks (strip the accumulated tail).

## 2026-12-02 15:37 — Mac GUI path, step 4: a window server; apps are their own Mach-O processes (arm64 and Intel)
- The desktop is now also the window server. Apps live in `/Applications/NAME.app/Contents/{MacOS/NAME,Info.plist}`; the desktop launches one with socketpair + fork + exec (its end on fd 3, WS_FD), and the app draws with LVGL into its own memory and sends damage rectangles (`macapp/ws.h`, `macapp/appkit.c`); the desktop composites each into a window (an lv_image) and forwards pointer/keys. Close (red) sends WS_QUIT; app exit → window goes.
- `Calculator.app`: universal (arm64 + x86_64), runs arm64. `Life.app`: universal, Info.plist `LSArchitecturePriority` = x86_64 first, so the desktop runs it through `/bin/arch -x86_64` (posix_spawn binpref) — an Intel app on kwemu's x86-64 front end.
- Activity Monitor: new Kind column from XNU's own `sysctl.proc_cputype` (name2oid + pid). Measured (headless): kernel_task Kernel; launchd/zsh/desktop/Calculator Apple; **Life Intel** (pid 5, parent desktop 3).
- Perf bug found by measuring: Life ran 7.7 gen/s on *both* arches → not CPU. Stats (DESKTOP_STATS / AK_STATS) showed the app spent 97% in flush/send: the unix socket's default buffer is tiny, writes hit EAGAIN, and the retry waited in poll(POLLOUT, 100 ms) while the desktop slept in usleep. Fix: 1 MB SO_SNDBUF/SO_RCVBUF, desktop waits in poll() on the app fds, retry wait 5 ms. Now: **life (x86_64): 100 generations in 6.12 s (16.3/s)** = its timer cap (60 ms), app 70% idle; tick now 40 ms.
- sleeptest on XNU/wasm: usleep/poll overshoot ~1–2 ms (1 → 1.95 ms, 10 → 12.0 ms, 30 → 32.2 ms).

## 2026-12-02 16:28 -03 — box replaced around 15:59; work since 15:50 redone; toolchain reinstalled
- The box was replaced at about 15:59 (uptime 23 min at 16:22) and came back from a snapshot taken around 15:50. Lost:
  - every commit after 5c7aa86: Doom.app, the Dock icons, the window animations, the wallpaper dither, the 1:1 display, and their journal entries;
  - the system packages: LLVM 23, gawk, bison, flex; ungoogled-chromium was replaced by Google Chrome 156 at /opt/google/chrome;
  - wiped folders: `xu/build/` (sysroots, userland, kernel objects), `pisco-src/target`, `demo/tools/node_modules`, and 14 tracked files in xnu-src (`san/coverage/*`, `bsd/man/man5/core.5`, restored from git).
  - Surviving: demo/kernel/{xnu-x86.wasm, rootfs-x86.cpio}, x86guest/root (the lifted programs), ports-src (doomgeneric, the Freedoom zip).
- Redone from my notes: the same code as before (Doom port, icons, animations, wallpaper, page keys and CSS). Reinstalled LLVM 23 from apt.llvm.org over https (`llvm.sh` needs lsb_release, and plain http got a 500), plus gawk, bison, flex and make. Ran `npm ci` for the tools. The puppeteer tools now take $CHROME or whichever Chrome exists.
- Rebuilding xu/build (`build-userland.py` for arm64, then XNU_ARCH=x86_64) in the background.
- New: `backup.sh` writes git bundles of this repo and xnu-src into the bot's persistent store after each commit, so another restore can't lose commits.
- Found earlier (before the restore): `gzip -9c F > /tmp/a.gz` failed with `write error: No space left on device`. kwramfs returns ENOSPC when `kalloc_data` fails while doubling a file's buffer. Six pipe runs gave identical gzip digests (pipes looked fine in that run). Testing with `tests/fs.sh` once the build is back.

## 2026-12-02 16:38 -03 — xu/build rebuilt
- build-userland.py arm64 and x86_64 finished; rebuild.sh (kernel 946 sources, 0 failed) finished rc=0. demo/kernel/xnu-x86.wasm is 11,381,323 B (same as before); rootfs-x86.cpio is 51,433,220 B (with Doom.app, 17.2 MB WAD).
- fb-node used to wait for a display frame before checking --until, so console-only runs always lasted until --max. Fixed.
- `arch -x86_64 zsh -fc 'uhello'` ×30 in a row: no bus error (0.7 s total).

## 2026-12-02 17:08 -03 — kwramfs fixed (chunked, 4 MB budget); installer prototyped, then dropped on request
- **The "pipe corruption" was the kwramfs file cap, not pipes.** Files stopped at 524,288 B because a single large `kalloc_data` failed while the file buffer doubled. kwramfs now stores written files in 64 KiB `kalloc_data` chunks, with a 4 MB written-data budget that fails cleanly with ENOSPC (xnu-src 29a0adb).
  - Other limits I tried first: a 6 MB budget still let a shell segfault at the edge; 16 KiB zone chunks exhausted the zone map (panic); shrinking the compressor claim to make room panicked at boot.
  - Measured with the 4 MB budget: `tests/fs.sh` ×3 all print `fs test 42` (appends stop at 4,194,304 B with ENOSPC), and `tests/pipe.sh` prints `pipe test 42` with gzfile `01305cb8…` at 634,442 B. One `EXC_CORPSE_NOTIFY … pid 2` line appears after the final marker, during runner teardown.
- An "install a .dmg / drag an app" feature was prototyped and then cancelled by Gabriel at 17:07 ("doesn't make sense if apps won't load"). All of it is reverted and the sources and page are as before; nothing of it was committed:
  - the kwfb host→guest mailbox;
  - the desktop's XPKG unpacker and live Dock entries;
  - a JS UDIF + HFS+ reader, plus a from-scratch HFS+/UDIF writer whose images 7-Zip verified;
  - the sample Notes and Mandelbrot apps.
- Back to polish, apps, bugs and the hero video.

## 2026-12-02 17:21 -03 — hero video, boot-log polish, a claim_identity stall fixed (probably)
- **Boot log polish:**
  - It now fits under its header; the status line used to overlap the first log line.
  - From the first `localhost# ` prompt on, it shows the exact command the page sends instead of zsh's line-editor redraw (PROMPT_SP `#` padding, the doubled `TTZ` echo).
  - The kwramfs boot line printed `(<ptr> KiB)`. Kernel VA = PA here, so doprnt hides small numbers as pointers; it now prints `(49.0 MB)`.
- **Hero runs:** two of five failed.
  - One: the desktop crashed right after launching Calculator (`EXC_CORPSE_NOTIFY … pid 3`).
  - The other stalled while Doom started, on `vm_page_claim_identity: page … busy (q_state 10, wired 0, busy 0)`. That is an active, unbusy page, so the only way the loop can fail is the object try-lock.
  - Fix (xnu-src c473d0d): if the page's object lock is held by this thread (`Lock.lck_rw_owner == ctid`), relocate under it instead of spinning on a try-lock that can't succeed.
  - The next 6 runs were all clean (707–766 frames each), but the new path did not log in them, so it's a likely cause, not a proven one. The desktop crash wasn't seen again in 7 runs.
- **proof/hero.mp4:**
  - 30.0 s, 5.16 MB, 1440×900, 30 fps; 733 page frames.
  - Darwin prompt at 0.41 s, desktop first frame at 1.78 s.
  - The story: boot log → desktop → Calculator → Doom (walk, turn, fire) → Life (Intel) → Activity Monitor.
  - Also hero-01..06 PNGs and hero-console.txt.
- README: Doom, icons, animations, hero proof and numbers, kwramfs, claim_identity notes, licences (doomgeneric GPL-2.0, Freedoom BSD-3, icons MIT).

## 2026-12-02 17:38 -03: menus, Spotlight, Mission Control, Dock magnification, crash reporter
- **Menus open:** Apple, app menu, File, Edit, View, Window, Help. They drop down on lv_layer_top with a 120 ms fade and slide, blue hover rows, checkmarks, shortcut hints and separators. Working items include About <app> (an Info window with bundle, PID, arch and parent), Quit/Close Window (⌘Q/⌘W), Minimize (⌘M), Zoom, Bring All to Front, Hide Others, New Finder Window (⌘N), Sketch "Clear", and a Window list with a check on the front window.
- **About This Mac build date:** it now parses kern.version and shows local time ("Wed 2 Dec 2026, 17:28 (-03)"). rebuild.sh pins XNU_BUILD_DATE to xnu-src's last commit when that tree is clean.
- **Spotlight (⌃Space or ⌘Space):** a 560 px floating panel with fade and scale in, a blinking caret, and ranked results (prefix > word > substring, max 6) with app icons. Up/Down, Enter and Esc work. It launches apps, windows and commands (Mission Control, Bring All to Front, Hide Others).
- **Mission Control (F3 or ⌃↑):** it dims the desktop and animates every window into a grid (340 ms in, 260 ms out) with titles. Click one to bring it front.
- **Dock magnification:** a 16 ms easing timer scales the hovered icon to 1.45, neighbours to 1.2 and 1.06, pivoting at the bottom centre. Two LVGL gotchas:
  - HOVER_OVER(new) arrives before HOVER_LEAVE(old), so the code tracks the hovered index.
  - LVGL skips drawing a parent outside its coords plus ext-draw-size, so the dock now reports 34 px.
- **Crash reporter (macapp/crash.h):** the desktop and every AppKit-lite app print `NAME: crashed: signal N at pc/lr/sp fault esr bt …` (arm64) or rip/rsp/rbp (x86) from a sigaltstack handler, then re-raise. Verified with /usr/bin/crashtest.
- **Instrumentation (xnu-src):** claim_identity logs why it retries (other-thread lock with owner ctid, relocate kr, no object) and any claim slower than 1 ms.
- Headless proof: /tmp/menu and /tmp/spot PNGs (to be copied into demo/proof with the new hero).

## 2026-12-02 17:48 -03: notifications, Notification Center, crash banners
- **Banners:** top-right cards slide in with an overshoot (380 ms), stack up to 3, auto-dismiss after 5 s, and dismiss on click.
  - Sent on boot ("Welcome to Darwin") and when an Intel app starts ("Life is an Intel app … kwemu's JIT").
  - When an app dies by a signal, the desktop reaps it on a 200 ms timer: "Life quit unexpectedly: Signal 11 (SIGSEGV), pid 5". Verified 6/8 runs with `kill -SEGV` from zsh, alongside Life's own crash line (`Life: crashed: signal 11 at rip …`).
  - Bug found on the way: reaping lived in the Terminal poll, which returns early when Terminal isn't open.
- **Notification Center:** click the clock. The panel slides from the right with:
  - a month calendar (today in red);
  - a live "XNU 12377 · WebAssembly" widget (uptime, process count from KERN_PROC_ALL, free memory from vm.page_free_count, visible windows);
  - the notification history with relative times.
  Esc or a click outside closes it.
- **Found while testing:** the desktop once died at startup with SIGILL at the first instruction of lv_draw_sw_blend (`sub sp, sp, #0xb0`, esr 0x2000000). That is valid code, so the fetch saw the wrong bytes. crash.h now dumps the instruction words at pc on SIGILL.
- Another boot panicked in claim_identity: `owner ctid 0`, i.e. the object is locked *shared*. Hypothesis: vm_fault holds the object shared, then pmap/zalloc needs an identity page of that same object, and the exclusive try-lock can never succeed. The kernel now records the last shared locker per object and prints "last shared locker is me" on retries; 12-run stress test running.

## 2026-12-02 18:07 -03: new hero.mp4, Mission Control fix, claim diagnostics
- **demo/proof/hero.mp4 re-recorded** (38.4 s, 4.93 MB, 1440×900, 30 fps, 1153 video frames; 772 page frames). Darwin prompt 0.46 s, desktop 1.95 s.
  - Story: boot log → welcome banner → Spotlight "calc" → Calculator → Dock magnification sweep → Doom → Life (Intel) with its banner → app menu → About Life (Architecture Intel) → Spotlight "act" → Activity Monitor → Mission Control (7 windows) → Notification Center.
  - Verified by extracting video frames at 4/12/26/36 s. hero-01..12 PNGs and hero-console.txt replace the old six.
- **Doom was blank in Mission Control.** doomgeneric writes XRGB with X = 0, and a transformed window renders through an ARGB layer, so it became transparent. The desktop now forces X = 0xff when copying damage. The same fix applies to open and close animations.
- **Stress (36 headless runs, boot plus 6 windows, three of them apps):**
  - 35 finished; one froze the whole system right after a claim retry printed.
  - 6 claim retries: every time the object lock was free again on the next try ("shared x0, last shared locker is me: no").
  - So the shared-lock self-deadlock hypothesis is **not** confirmed. The panic now prints why, kr, excl/shared state and whether this thread was the last shared locker, and retries leave pause/resume/relocate breadcrumbs (xnu-src).
- README: features, numbers, proof and the honest list updated (SIGILL fetch, shared-lock panic, freeze, Life stack SIGSEGV).

## 2026-12-02 18:08 -03: backup in parts
- backup.sh failed: the store refuses a file of about 100 MB, and the repo bundle had grown to 105 MB with the new hero. It now writes 90 MB parts (\`cat xnu-unkernel.bundle.part-* > x.bundle\`), checks their sha256 against the bundle, and only then drops the old single file. Verified with \`git bundle verify\`.

## 2026-12-02 18:15 -03: shadow cache, stress 3
- Stress 3 (24 runs with the retry breadcrumbs): 24/24 finished. 5 retries, each "got the object lock, relocating" then "relocate kr 0" on try 1 (<= 1 ms). The freeze stays at 1 in 60 runs.
- LVGL shadow cache on (LV_DRAW_SW_SHADOW_CACHE_SIZE 80; every window has the same 34+11 px shadow). Headless 2 s drag of Finder at 30 Hz input: 94-98 frames before, 96-114 after (3 runs), so the gain is small.

## 2026-12-02 18:57 -03: the crash hunt, with 4 boots in parallel as the reproducer
- Running 4 headless boots at once (each boot plus 6 windows, Calculator, Life x86-64, Doom) reproduces in minutes what took dozens of serial runs. Baseline, 40 runs: 34 clean, 2 stuck-claim panics, 2 `pmap_recycle_page: page … still mapped`, 2 freezes.
- **Proven: claim_identity self-deadlock.** A stuck claim printed `shared x1, last shared locker is me: YES, my rwlocks 5`: the claiming thread itself holds the page's object shared.
- **Also stuck: a UPL-wired page** (q_state 14 = VM_PAGE_IS_IOPL_WIRED, relocate kr 5 forever).
- **Fix 1 (vm_kern.c, vm_resident.c):**
  - New check `vm_page_identity_claimable()`. A page is unclaimable if it is wired or IOPL-wired, busy, has no object, its object is held shared by this thread, or its object is locked by anyone else.
  - kmem keeps such a new range as a hole and searches again. Holes are limited to ≤ 64 KB, because one 780 KB hole exhausted a kmem range at boot (`kmem_alloc … failed with 3`, 4/24 boots).
- **The freeze** is always `claim … try N: pausing` with no "resumed", in a normal context (preemption level 0, interrupts on). Replacing mutex_pause with a yield froze the same way, so it is not a lost timer. More likely a kernel thread spins on something the claimer holds; wasm kernel code is never preempted. Not fixed yet.
- **The SIGILL is real wrong bytes in a text page:**
  - It appeared 3 times under load. The kernel and the user crash dump agree on the bytes: `fdff1d00 ff1c0010 …` (pixel-like), `0006c890 00000001 …`, `0000000c`.
  - So it is not a decode or JIT problem: the desktop's resident text page holds other data.
- **Fix 2:** every page the kernel claims or populates is checked for leftover user mappings. Any found is logged ("freed while mapped") and disconnected.
- **Fix 3:** on SIGILL, the kernel invalidates the resident copy of the page (vm_map_msync INVALIDATE) and retries, logging what the fresh page holds. That tells resident-page corruption apart from bad source bytes.
- **Diagnostics:** user faults that fail are logged and retried once (Life's stack SIGSEGV); the recycle panic names the surviving mapping.

## 2026-12-02 19:49 -03: stress 6 and 7 measured, and the freeze caught in the act

- **Stress 6** (fixes 1–3, 64 KB hole cap; 4 parallel boots, 40 runs): **35/40 clean** against the 34/40 baseline. Failures: 2 IOPL stuck panics, 1 desktop SEGV, 2 freezes. No SIGILL, no recycle panic.
- **Stress 7** (holes of any size, released if kmem_find_space then fails; never for KMA_PERMANENT ranges): **35/40 clean**. Failures: 3 freezes and 2 IOPL stuck panics. Holes were used in 2 runs (256 KB and 4× 284 KB), with no NO_SPACE panic.
- **The freeze is not a lost wakeup.** `/tmp/fhunt.sh` watches 4 parallel boots and catches a run whose log sits on "pausing" for 3 s. The frozen node's main thread burns a whole core (200 ticks per 2 s).
- CDP `Debugger.pause` never took effect. So the node runs with `--perf-basic-prof`, and gdb walks the rbp chain of the busy thread; `/tmp/symb.py` maps each PC through `/tmp/perf-PID.map` to a wasm function.
- **All 3 frozen runs show the same stack:** `readv → vn_read → VNOP_READ → kwr_vnop_read → uiomove → copyout → vm_fault → vm_fault_internal → vm_fault_enter_prepare`.
  - A user thread's read() faults on its own buffer, and vm_fault goes round RetryFault forever without blocking. The kernel is never preempted, so the whole machine spins.
  - The claimer's "pausing (why 1)" is a bystander: it waits for the object lock that the spinning faulter holds.
- **Retry tracer:** every `goto RetryFault` (19 of them) records its line, and the label logs at 2000 and 100000 retries.
  - Seen in 3 of 40 runs: `vm_fault: 2000 retries for va 0x100496000 (map user, prot 3)`, and 100000 within 20 ms.
  - The line number was masked by doprnt, so it is now XOR-labelled.
- **IOPL claims:** the boot stuck panic (q14) comes from `kmem populate` (caller label). The populate call sites (zone_expand, zone bits/xtra, kmem_alloc, kmem_realloc…) are now labelled to find which one.

## 2026-12-02 20:03 -03: the freeze's root cause found and fixed (stress 37/40, 0 freezes)

- **Which retry spins:** with doprnt masking even XOR-labelled values, the tracer now spells the line out in digits. With the fixes switched off by boot-args (`KW_BOOTARGS="wasm_noenter=0 wasm_retryyield=0"`, new in fb-node), run 22 of 40 logged:
  `vm_fault: 100000 retries for va 0x100d37000 (map user, prot 3), last from vm_fault.c:005741`
  - Line 5741 is the fast path's `if (need_retry) { pmap_enter_options(..., PMAP_OPTIONS_NOENTER, ...); goto RetryFault; }`.
- **Root cause:** vm_fault enters with PMAP_OPTIONS_NOWAIT while it holds object locks.
  - When the pv_entry zone (or a page-table allocation) can't be satisfied without blocking, pmap returns KERN_RESOURCE_SHORTAGE. vm_fault drops its locks and calls pmap_enter(NOENTER) so the pmap can allocate (blocking) what it lacked.
  - The wasm pmap ignored NOENTER: prot 0 → pmap_remove, nothing allocated. So the retry failed the same way, forever, without blocking.
  - The kernel is never preempted, so nothing else could run to refill the zone. The claimer "pausing (why 1)" was waiting on that faulter's object lock.
- **Fix (osfmk/wasm/pmap.c):** NOENTER now blocks to fill an 8-entry pv reserve and builds the page tables for va. The NOWAIT path falls back on the reserve before returning a shortage.
- **Bounded fallback (vm_fault.c):** after 1000 retries of one fault, every 64th retry calls mutex_pause(0) at the RetryFault label (no locks held there, preemption level 0). Any other non-blocking retry now yields instead of freezing the machine.
- Both fixes can be switched off (`wasm_noenter=0`, `wasm_retryyield=0`) for A/B runs.
- **Stress 8** (4 parallel, 40 runs, fixes on): **37/40 clean, 0 freezes, 0 retry storms** (stress 7: 35/40 with 3 freezes; baseline 34/40).
  - Left: 2 IOPL stuck panics (caller label: **kmem_alloc**, i.e. a page that passed the claimability check got IOPL-wired before its turn) and 1 Life SIGSEGV at va 0x370 (x86-64 guest, kr 1 on retry too: a null-plus-offset read, not a kernel fault).

## 2026-12-02 20:19 -03: IOPL boot panic found and fixed: stress 40/40

- Holes for permanent ranges, attempt 1 (stress 9: 39/40). The framebuffer's 2.5 MB permanent range took a hole that could not be given back, then hit NO_SPACE, so /dev/fb0 was never made ("no kwfb line"). Holes for permanent ranges were then capped at 64 KB.
- **Stress 10 (38/40)** named the IOPL caller: both stuck panics are `kmem_alloc (permanent, large, unchecked)`, the **framebuffer** (bsd/dev/wasm/kwfb.c, at 0.3 s of boot).
  - Attempt 2: holes are never permanent (`entry->vme_permanent = false` on the hole) and can always be released. Stress 11 (37/40): one boot used up the range with 4 framebuffer-sized holes and got stuck after releasing them; 2 SIGILLs.
- **Fix:** the framebuffer (header plus 1024×640×4) now lives in page-aligned kernel BSS. The kernel image is always mapped and never claimed. Only ioctls copy in and out (`d_mmap` is eno_mmap), so no vm_page is needed. The 642-page identity claim at boot is gone.
- **Stress 12** (4 parallel, 40 runs): **40/40 clean, all 40 reached the desktop**: no freeze, no panic, no SIGILL, no SEGV. 3 runs took small kmem holes.
- Stress so far: baseline 34/40 → fixes 1–3: 35/40 → NOENTER fix: 37/40 → + framebuffer in BSS: **40/40**.
- Next: the SIGILL (rare: 2/40 in stress 11). The invalidate-and-retry leaves the same bad bytes, so either the page is not dropped or the cached file data is wrong. Values are now spelled out in hex and the ppn is compared before and after.

## 2026-12-02 20:30 -03: SIGILL decoded: a stale user PTE to a reused page; stress 79/80 and 80/80

- **Stress 13** (80 runs, diagnostics-only build): **79/80 clean**, 1 SIGILL. With the values spelled out:
  `desktop pc 0x10005e048 decoded 622f3d48, memory now 622f3d48, ppn 005330`; after the invalidate: `622f3d48, ppn 005330 (same page: not dropped)`.
  - 0x622f3d48 is ASCII **"H=/b"** (as in PATH=/bin), an environment string: the kind exec copies onto a new process's stack.
  - So the desktop's pmap still maps its text VA to a physical page that was freed and reused as someone's stack: a **stale user PTE**, not a decode, JIT or file-cache problem.
  - msync INVALIDATE cannot drop it, because the text object no longer owns that page.
- **New recovery (trap.c):** on such a SIGILL, log whether the pv list records this (pmap, va) mapping (`wasm_pmap_pv_has`, new), along with the page's q_state, wire count, object kind and offset. Then pmap_remove the PTE and retry, so the text refaults from the file.
- **Stress 14** (80 runs, that build): **80/80 clean** (no SIGILL to exercise the recovery yet).
- Since the framebuffer moved to BSS: **199/200 clean** over 3 batches.

## 2026-12-02 20:43 -03: SIGILL is overwritten file text; zone_expand deadlock fixed; stress 120/120

- **Stress 15** (120 runs, **6 parallel**): **117/120 clean**: 1 SIGILL, 2 app SEGVs (Calculator writes to NULL; Doom reads 0x120000004b).
  - This SIGILL's page **is** the right one: `object file, offset 0007d000` for pc 0x10007d014, and the pv list has the mapping. But it reads 6163696c / 6372612f ("lica", "/arc").
  - On disk, desktop offset 0x7d014 holds real code (fd7b01a9, an stp x29,x30 prologue).
  - So the file page was read in correctly and **overwritten later**, again with path/env-like strings. The pv list showed a 2nd mapping.
- New diagnostics: at SIGILL, every pv entry of the page (pmap, va, valid/WRITABLE); and a tripwire that logs any writable user mapping of a file-backed page (0 in normal boots, 0 in 240 stress boots since).
- **Stress 16** (120/6): **119/120**. 1 new failure: `stuck (q_state 8, why 1, shared x1, my rwlocks 1, caller zone_expand (object))`.
  - zone_expand claims its chunk's pages **while holding kernel_object exclusive**. A thread holding the page's object shared and waiting on kernel_object (or the zone) can then never let go.
- **Fix (kern/zalloc.c):** before taking the kernel object lock, wait (mutex_pause, up to 200 rounds, preemption level 0, no zone lock) until every page of the new chunk is claimable.
- **Stress 17** (120/6): **120/120 clean**. The pre-wait triggered 38 times in 17 runs, with no slowdown (median 316 vs 321).
- **Totals since the framebuffer moved to BSS: 535/540 boots clean** (40/40, 79/80, 80/80, 117/120, 119/120, 120/120).
  - Left: 2 SIGILLs and 2 app SEGVs (one overwritten-page family, rare) and 1 zone_expand claim deadlock (fixed in stress 17).

## 2026-12-02 21:02 -03: the overwritten-text family's root cause: exec wrote argv/env into free pages

- **Stress 18** (240 runs, 6 parallel, before this fix): **236/240 clean, 4 SIGILLs**. New variant: the desktop's text page (`object file, offset 0002c000`, only the desktop maps it) reads **zeros**. The pmap_remove + refault recovery mapped the same corrupt resident page again.
- **The pattern across all readings:** the bad bytes were "PATH=/b…", "…lica…", "/arc…", zeros, and a pointer read back as 0x…feedfacf (the Mach-O magic, in the desktop SEGV). These are exec argv/env strings and an executable header.
- **Root cause:** `execargs_purgeable_allocate` reserves exec's 1 MB argument buffer as *pageable, purgeable* VA in `bsd_pageable_map`.
  - On hardware, the first copyinstr into it faults pages in. On wasm, kernel stores never fault, and kernel VA == PA.
  - So every exec wrote its strings and the binary's header straight into **whatever physical page lay at that address**.
  - **Measured** with `KW_BOOTARGS=wasm_execwire=0`: every page under the buffer is `q3` = **on the free queue**. Free pages go to anyone next, e.g. the file cache for the desktop's text.
- **Fix 1** (vm_map_wire of the buffer) worked against SIGILL (**stress 19: 240 boots, 0 SIGILL, 0 SEGV**). But it put 2 boots into `stuck (q_state 1 = wired …, caller kmem_alloc (checked))`: vm_map_wire faults in *arbitrary* pages and aliases them, and each of those wired pages later blocks a kmem range needing exactly that physical page.
- **Fix 2 (kept):** on wasm the exec-args buffer is **wired kmem** in bsd_pageable_map (KMA_KOBJECT|KMA_DATA): its pages are the identity pages themselves (check boot: `q1 kernel` for all three probed pages). Volatilize/reference are no-ops; the buffer stays in the cache.
- Also: wasm kmem treats `KMA_PAGEABLE` as wired (kmem_alloc_pageable, OSMalloc pageable, zone-info buffers had the same never-faulted problem).
- The SIGILL recovery now drops a clean corrupt file page so the retry re-reads it from the file.
- A/B switches now: `wasm_noenter`, `wasm_retryyield`, `wasm_execwire`.
- xnu-src 7e121a3; stress 20 (240 runs, 6 parallel) running.

## 2026-12-02 21:36 -03: stress 20–23 on the final fixes; what is left

Stress 20 was not lost to the interruption: it finished. 21–23 followed. All 240 boots, 6 in parallel:
- **Stress 20** (exec-args buffer as wired kmem, KMA_PAGEABLE wired): **238/240**. 0 SIGILL, 0 SEGV. 2 boot hangs: `waitq(0x1366b0) lock timeout`, right after the new zone_expand pre-wait paused **during bootstrap** (0.19 s).
- **Stress 21** (pre-wait only after STARTUP_SUB_LOCKDOWN): **239/240**. 1 boot hang, the same waitq timeout, this time a claim that paused with **interrupts off** (why 3, 0.35 s).
- **Stress 22** (claims never block with interrupts off or during bootstrap): **238/240**.
  - Run 141: a stuck claim at 0.22 s, `no object, busy, NOT_ON_Q, caller zone_expand (object)`. That is a page held by this very thread: a spare in the page list of an outer populate that the zone expansion runs inside.
  - Run 167: a SIGILL that the new recovery **survived**: "dropped the resident copy of that file page; refetching from the file". The page then read 940000c0 (real code); the run finished normally (333 frames).
- **Stress 23** (a nested claim swaps a spare out of an outer populate's list, xnu-src 98d063c): **238/240, and all 240 boots finished**. 0 hangs, 0 claim panics.
  - Run 26: SIGILL, recovered, run finished. Run 187: Life (x86-64) SIGSEGV at va 0x370, the same address as in stress 8: a repeatable null+0x370 read in Life, shown by the desktop as "Life quit unexpectedly".
- **What is left of the overwrite family:** after the exec fix, about 1 in 240. Both recent cases write `0006c890 00000001` at **page offset 0xb90** of a file page.
  - A link map (wasm-ld --Map into /tmp, same inputs) puts 0x6c890 inside merged .rodata: a pointer to a string constant (it lands in an IOKit PM log format string, likely tail-merged). So something stores {string pointer, 1} into a page it no longer owns: a stale kernel structure or stack frame. Not identified.
  - The desktop now recovers from it.
- **Totals since the framebuffer moved to BSS: 1982 of 2000 boots clean** over 12 batches; the last 960 boots (stresses 20–23): 953 clean.

## 2026-12-02 21:39 -03: final browser take, README, wrap-up

- **Chromium 156 on the final kernel** (record-hero.mjs, into /tmp first): Darwin up in 0.51 s, desktop in 1.96 s, 979 page frames (earlier takes: 544–921), video 38.2 s / 5.13 MB, ffmpeg exit 0.
  - The console shows `wasm_noenter on` and `execargs: … wired kmem`, with no panic, no SIGILL and no crash note.
  - Visually it is the same story as hero.mp4 (38.4 s), so **hero.mp4 is kept**. This take is saved as proof in demo/proof/final-kernel/.
- **README:** new "Stability" section (batch table, the root causes, A/B boot-args), a measurement row, the honest list rewritten (old freeze / claim / SIGILL bullets replaced by what is actually left), and proof/stability + proof/final-kernel listed.
- Correction: stress 9 is 38/40 by the end-of-day classifier, not 39/40 (the boot that never reached the desktop counts).

## 2026-12-02 21:48 -03: stress 24 on the final kernel

- **Stress 24** (240 boots, 6 parallel, xnu-src 98d063c): **238/240 clean, all 240 finished**. Both flagged runs are SIGILLs that the recovery handled (refetched pages read 0b180108 and d10083ff, real code). No panic, no hang, no app crash. Median 295 frames.
- The remaining writer has the same signature in all 4 cases since the exec fix: `0006c890` at page offset 0xb90 of a desktop text page.
- **Final kernel (stresses 23 + 24): 480/480 boots finished, 476 clean** (3 recovered SIGILLs, 1 Life SIGSEGV at va 0x370).
- **Since the framebuffer moved to BSS: 2220 of 2240 boots clean.** Before today: 34 of 40.
- Note: xu/xnu-src carries 16 imported upstream commits from earlier today (LakoMoor / xnu-unkernel@localhost, committed 11:38, before this work). All of this session's commits are authored and committed as Gabriel Perez. Nothing was pushed anywhere.

## 2026-12-02 22:01 -03: extra time until 23:30: Life SEGV, kernel-pageable audit, the 0006c890 writer

**Life (x86-64) SIGSEGV at NULL+0x370**: same rip and backtrace both times (qd2, qn8). Symbolized against macapp/build-lvgl-x86_64/Life.x86_64:
`lv_event_send+0x2c <- lv_display_send_event+0x52 <- lv_inv_area+0x161 <- lv_obj_invalidate_area <- draw <- lv_timer_handler <- ak_main <- main`.
- lv_display_send_event does `mov %rdi,%rbx; call lv_memset; ...; add $0x360,%rbx; call lv_event_send`. lv_event_send reads 0x10(%rdi) = 0x370, so **rbx was 0 right after the lv_memset call**.
- The caller (lv_inv_area) had just stored through the same pointer (`mov %eax,0x288(%rbx)`) without faulting, so the disp pointer was non-NULL going in. lv_memset is `jmp memset`, and memset never touches rbx.
- So the app didn't compute a NULL. **A callee-saved register got lost across a call**: either the kwemu x86 front end (JIT handback after a fault inside the region) or the kernel's saved x86 state. It's not an app bug. Both crashes happened at 9.35–9.42 s, late in the run.
- Added to macapp/crash.h: on x86 the crash line now also prints all 16 GPRs and the faulting frame's words, which separates "one register lost" from "whole state wiped".

**Audit: kernel copies into pageable kernel memory** (same trap as exec):
- KMA_PAGEABLE is already stripped in kmem_alloc on wasm, so kmem_alloc_pageable and kalloc-large are wired.
- Every remaining vm_map_copyout or vm_map_enter into a kernel pmap is now logged. Measured over a full desktop session: **0 vm_map_copyout into kernel maps**, and 13 vm_map_enter calls, all at boot (0.17–0.27 s):
  - 10 zone submap ranges (tag 12; populated through identity claims);
  - the 258-page exec-args VA (released by the exec fix);
  - one 4-page IOSkywalk mapping at 0x53c2000 that no kernel alias ever backs (0 kalias enters in the run).
- The paths exist (IOUserClient matching/properties OOL, kernel-buffer copyout into kernel_map). That last one would memmove into an unclaimed identity page. But the demo doesn't hit them, so no change is needed.

**0006c890 overwrite**: the 4 hits landed on physical pages 0x4d54, 0x4d64 (twice) and 0x4d84, all at offset 0xb90, so a narrow, repeatable physical range. In a normal run those pages are zone pages (kwatch: zone_expand populates 0x4d52–0x4d90). Next: run stress 25 (480 boots) with kwatch, logging populate/depopulate in 0x4d40000–0x4da0000, to see which kernel owner gives those pages back before the overwrite.

## 2026-12-02 22:24 -03: stress 25 (diagnostic build), the Life crash caught with registers, kernel stacks

- **Stress 25** (480 boots, 6 parallel; kernel = 98d063c plus print-only diagnostics): **479/480 clean, 480/480 finished**, 0 SIGILLs. The one failure is the Life crash, now with all 16 GPRs:
  `rip 0x100063c39 (lv_display_get_vertical_resolution+0x19) fault 0xfa800380, rdi fa800000, rbx 1000a0fa8 (= &lv_global)`.
  - In refr_area, rdi is `lv_global->disp_refr` (`mov 0x20(%rbx),%rdi`), loaded from memory 4 times in the same function. The first 3 loads returned a working display pointer: `0x5c(%rdi)` and get_horizontal_resolution both worked. The 4th returned 0xfa800000, and no store to lv_global happens between them.
  - So **the word in Life's own bss changed under it, or the load returned a wrong value**. The app doesn't compute this pointer; the memory (or translation) under it went wrong.
  - Together with crash 1 (a callee-saved rbx was 0 right after memset), this rules out an app bug. It's either the x86 front end or the kernel's handling of Life's pages.
- **Tried and ruled out:**
  - **PNG captures:** 60 boots with a PNG every 300 ms gave 0 Life crashes. (All 3 crashes came 0.35–0.45 s after the 7.5 s shot, so I tested that.)
  - **Life's age:** 30 boots of 16 s gave 0 crashes. (All 3 crashes were at Life age 7.9–8.1 s, so I tested that.)
- **The 0006c890 pages are kernel stack top pages.**
  - kwatch shows kernel stacks (tag 8, 4 pages + 3 guards) laid out at 0x4d41, 0x4d49, …, 0x4d61, …, 0x4d81. The top page of each stack is 0x4dX4.
  - All 4 overwritten pages (0x4d54, 0x4d64 twice, 0x4d84) are exactly such top pages, and offset 0xb90 is 0x460 bytes below the stack top (kstackptr = stack end - 16).
  - So the writer is **a thread running on a kernel stack whose top page is not (or no longer) that stack's page**: in the failing boots the page was a desktop file page.
- **stack_collect never frees a stack** (60 boots, 0 frees), so it isn't a stack freed and reused. Stress 26 now logs identity claims in that range too.

## 2026-12-02 22:40 -03: stress 26, stack headroom probe, diagnostics off the default kernel

- **Stress 26** (360 boots, 6 parallel; diagnostic build with identity-claim logging in 0x4d40000–0x4da0000): **360/360 clean**, 0 SIGILLs, 0 Life crashes.
  - Claims in that range: 975+222 via the free queue (kmem_alloc), 181 free queue + 40 relocated (zone_expand), 31 relocated (kmem_alloc), 28 zalloc early reloc, 4 cpu free cache.
  - The page numbers in these lines printed as `<ptr>` (doprnt hid the %x), so they can't be matched to the 0x4dX4 stack top pages. That logging was a slip; it should have spelled the numbers.
- **Stack overflow into a guard page: ruled out.** Without an MMU, an overflowing kernel stack writes into the unbacked guard page, i.e. whatever page has that physical address, so I checked headroom. Probe in vm_page_claim_identity, kmem populate, zone_expand and vm_fault, 48 boots: the deepest point left **12159 of 16384 bytes**. Stacks use about 4 KB, nowhere near the base. The lead stays: a thread running with its top frame in a page the kernel does not own.
- **Diagnostics off the default kernel.** All of this evening's print-only diagnostics (ca5ecff, 76c1040, 7cf74ec) live on xnu-src branch **diag-kwatch**. Revert commit 4c19c4c on x86-macho brings the tree back to exactly 98d063c (`git diff 98d063c HEAD` is empty).
  - Rebuilt the demo kernel: 11399975 bytes, the same size as the final kernel.
  - macapp is rebuilt with the crash.h register dump. That's a userland change; it only prints on a crash.
- **Stress 27** (240 boots, final kernel): running.

## 2026-12-02 23:03 -03: stresses 27 and 28 on the final kernel, recount, wrap-up

- **Stress 27** (240, final kernel): 240/240 clean.
- **Stress 28** (360, final kernel): 358/360, all finished. Run 118 was a recovered SIGILL on **ppn 0x4d74**, another stack top page (0x4d71+3), with the value **0006cbd0**. The value moved with tonight's rebuild (new build date string), so it really is a pointer into the kernel's .rodata. Run 21 was a Life crash at the same site as batch 25, with `rdi 0x507d400`: a kernel-shaped value read from Life's lv_global.
- **Correction:** pstress's summary line doesn't show recovered SIGILLs, and classify.sh misses the new Life crash line. Recounted with rg over all logs:
  - stress 25: 478/480 (1 SIGILL + 1 Life), not 479;
  - stress 26: 359/360 (1 SIGILL), not 360.
  - stress-summary.txt and the README carry the corrected numbers.
- **Final kernel** (23, 24, 27, 28): **1074/1080 clean, 1080/1080 finished**.
  **Since BSS:** 3655/3680.
  **Overwrites since the exec fix:** 7 in about 2,400 boots, all on stack top pages 0x4dX4, all recovered.
- **Nothing was fixed in this stretch.** No change measurably helped, so the default kernel is the 98d063c tree. Diagnostics are on branch diag-kwatch. crash.h now prints x86 GPRs, a userland diagnostic that only prints on a crash.
