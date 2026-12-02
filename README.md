# XNU in a tab: Darwin on unkernel, arm64 and x86-64, next to Linux

Apple's open-source XNU kernel (xnu-12377.121.6, the same tag as xnulinux) is compiled to one wasm64
module and runs on **kwemu**, the user-mode CPU emulator from unkernel. It uses Gabriel's
`Yhozen/unkernel` branch `x64-memory-operands`, which provides the arm64 front end, the **x86-64 front
end** and the **JIT tier**. It boots `launchd` → zsh in about 0.3 s headless and about 0.7 s in Chromium.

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
4. **Linux and Darwin side by side in one tab, with a wormhole.**
   - The left pane is upstream unkernel Linux 7.3 (npm package). The right pane is XNU.
   - Type once and the command runs on both kernels.
   - The *wormhole* carries gzip+base64 text out of one kernel's pipe, across the page, and into the
     other kernel's pipe. Linux's `/proc/version` is decoded on Darwin by an x86-64 Mach-O busybox.
     Darwin's `uname` and x86 `uhello` output is decoded on Linux.

Everything in the guest is built from source: XNU (APSL), musl, busybox, zsh, bash, CoreMark and the
demo programs. No macOS installer, IPSW, dyld shared cache, kernelcache or Apple binary was downloaded or used.

## Run it

```sh
cd /workspace/xnu-unkernel/demo
node serve.mjs 8642 &                  # 127.0.0.1:8642, sends COOP/COEP (crossOriginIsolated)
#   http://127.0.0.1:8642/             XNU page: terminal, boot timeline, JIT stats, buttons
#   http://127.0.0.1:8642/?tour        runs the guided tour   (?jit=0 interpreter only, ?cmd=... autorun)
#   http://127.0.0.1:8642/duo.html     Linux | Darwin side by side, "wormhole ⇄" button

# headless (Node 22+, JSPI):
node --experimental-wasm-jspi headless.mjs -k kernel/xnu-x86.wasm -i kernel/rootfs-x86.cpio \
     -c 'uname -srm' -c 'arch -x86_64 uhello' -c sigtest -c race      # --nojit, --timeout s

# recorded proof (headless Chromium 156 via puppeteer-core):
cd tools && node record.mjs --tour --video --tag tour
node record-duo.mjs --video
```

Guest commands to try: `tour`, `x86hello`, `uhello`, `arch -x86_64 uhello`, `arch; arch -x86_64 arch`,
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
- `./rebuild.sh` (or `SKIP_KERNEL=1 ./rebuild.sh`) runs, in order:
  1. the kernel (with Yhozen kwemu, `--export-table`);
  2. the x86guest programs;
  3. CoreMark;
  4. `rootfs.py --extra x86guest/root`.

  It writes `demo/kernel/xnu-x86.wasm` and `demo/kernel/rootfs-x86.cpio`.
- For the Linux pane, unpack `npm pack unkernel@0.3.0-261130-3ef745b` into `linux-side/` (it is not committed).

Commits are local only, authored Gabriel Perez <gabriel@garox.org>. Nothing is pushed.

## Measurements (box: Linux x86_64; all numbers are from logs in this tree)

| What | Number |
|---|---|
| xnu-x86.wasm | 11.38 MB (3.41 MB gzip -9) |
| rootfs-x86.cpio (192 files) | 5.64 MB (2.73 MB gzip) |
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
| tour | 11.5 s interpreter, 3.6 s JIT headless, about 4 s in Chromium |

The CoreMark numbers are not official scores (EEMBC acceptable-use agreement). They come from runs of 10 s or more under emulation.

The last kernel line before userland is `load_init_program: attempting to load /sbin/launchd`. After it,
launchd starts zsh and the prompt `localhost# ` appears. The tour, sigtest, arch hops and CoreMark all run past that prompt.

## Proof (demo/proof/)
- `headless-boot.log`: full boot plus uname, arch hops, sigtest (5/5 pass) and date, with timestamps.
- `tour-01/02.png`, `tour.mp4`, `tour-terminal.txt`: guided tour in Chromium, JIT on.
- `reel-01..10.png`, `reel.mp4` (36 s), `reel-terminal.txt`: export, uname, x86hello, uhello, arch,
  mixpipe, sigtest, race, neofetch.
- `duo-01..06.png`, `duo.mp4`, `duo-{linux,darwin}-terminal.txt`: Linux and Darwin in one tab.
  - The same sha256 on both (`seq 1 20000|grep 7|sha256sum` → `12e7ce86…`, matching the host).
  - The wormhole in both directions.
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
- There are no x86 threads: `bsdthread_create` would create arm64 threads. `__thread`/TLV is also unsupported.
- The x86 signal mcontext is arm64-shaped: GPRs are packed into the x0–x15 slots. x87 state is not saved across signals.
- Syscalls that return EJUSTRETURN leave `rax` equal to `rdi`.
- If posix_spawn rejects a CPU preference, it returns 0 instead of EBADARCH. `arch` works around this.
- The console tty has no `TIOCSWINSZ`, so zsh assumes 80 columns and long lines wrap and garble.
  `clear` does not exist in the guest.
- Darwin's busybox `uname -a` prints "GNU/Linux" as the OS field, because it is a busybox compile-time string.
- arm64 busybox `awk` sometimes crashes (corpse). This also happens on LakoMoor's v0.1.1 release; it is
  upstream and timing-dependent. x86-64 awk works.
- The arm64 sysroot has not been rebuilt with the `sigsetjmp_tail` fix, so arm64 busybox and zsh still carry the latent bug.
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
| CoreMark | Apache-2.0 plus the EEMBC acceptable-use agreement |
| xterm.js | MIT (vendored with LICENSE) |
| puppeteer-core | Apache-2.0 |
