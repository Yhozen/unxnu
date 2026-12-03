# XNU in a tab: a Mac-style desktop on Apple's open-source kernel, in WebAssembly

Apple's open-source XNU kernel (xnu-12377.121.6, the same tag as xnulinux) is compiled to one wasm64
module and runs on **kwemu**, the user-mode CPU emulator from unkernel. It uses Gabriel's
`Yhozen/unkernel` branch `x64-memory-operands`, which provides the arm64 front end, the **x86-64 front
end** and the **JIT tier**. It boots `launchd` → zsh in about 0.3 s headless and about 0.65 s in Chromium.

**The headline: open the page and a Mac-style desktop is running on XNU about 2 s later, and every pixel of it comes
from Mach-O processes on that kernel.** (`demo/web/index.html`; the 38 s hero recording is `demo/proof/hero.mp4`: boot log →
desktop → Spotlight → Calculator → Dock magnification → **Doom** → an Intel app → About Life from a real menu →
Activity Monitor → Mission Control → Notification Center; the longer tour is `demo/proof/desktop.mp4`.)

1. XNU gets a display, in the way xnulinux gives XNU a Linux framebuffer: **`/dev/fb0`** (`kwfb`, a new BSD
   device in XNU's wasm machine layer). Its framebuffer is wired kernel memory, so the page reads the pixels straight
   out of the wasm module's memory and writes mouse and key events into a ring next to them.
2. **`desktop`** is one native **arm64 Mach-O** built from source with LVGL (MIT) and musl. It draws a menu bar with
   XNU's clock, a Dock and windows with traffic lights that you can drag, focus, zoom and close. It is also a small
   **window server**:
   - Apps are separate processes, launched from `/Applications/NAME.app/Contents/MacOS/NAME`. Each one draws its own
     window with LVGL and sends the changed rectangles over a socketpair; the desktop composites them and sends
     back the input.
   - **Calculator.app** is a universal binary (arm64 + x86-64) and runs arm64.
   - **Life.app** is universal too, but its Info.plist puts x86_64 first, so it runs as an **Intel app** on kwemu's
     x86-64 front end, through `arch -x86_64`, like a Rosetta app.
   - **Doom.app** is doomgeneric (GPL-2.0) built from source as an arm64 Mach-O, playing Freedoom (BSD-3) episode 1
     in a 640×400 window: keys and mouse go through the window server (Ctrl fires, Space opens, Shift runs).
   - The Dock has 8 drawn icons that **magnify** under the pointer (eased, 1.45× / 1.2× / 1.06×). Windows open, close
     and minimise with short scale/fade animations, and the wallpaper is dithered so its gradients don't band.
   - **Menus open** (Apple, app, File, Edit, View, Window, Help) with hover rows, checkmarks and shortcut hints. They
     have working items: About *app* (the app's bundle, PID, parent and architecture as XNU reports it), Close Window ⌘W,
     Quit ⌘Q, Minimize ⌘M, Zoom, Bring All to Front, Hide Others, New Finder Window ⌘N, and a Window list.
   - **Spotlight** (⌃Space or ⌘Space, or the magnifier): ranked results with icons for apps, windows and commands.
   - **Mission Control** (F3 or ⌃↑): every window, client processes included, animates into a labelled grid; click one to pick it.
   - **Notification banners** (welcome, "Life is an Intel app", "*app* quit unexpectedly: Signal 11 …" when the desktop
     reaps a crashed app). **Notification Center** (click the clock) has a calendar, a live XNU widget (uptime,
     processes, free memory, windows) and the history.
   - A **crash reporter** (`macapp/crash.h`) in the desktop and every app prints `NAME: crashed: signal N at pc … lr …
     fault … (esr …) bt …` (arm64) or `rip/rsp/rbp` (x86-64) to the console, and the instruction words on SIGILL.
3. Everything in the windows is read from the running kernel:
   - **About This Mac** comes from `sysctl` (`kern.ostype`, `kern.osrelease`, `kern.version`, `hw.machine` = `wasm`,
     `hw.memsize`). The kernel's build date is shown in local time; `rebuild.sh` pins it (XNU_BUILD_DATE) to xnu-src's
     last commit when that tree is clean.
   - **Activity Monitor** lists XNU's processes (`KERN_PROC_ALL`) with a **Kind** column (Apple or Intel) taken from
     XNU's own `sysctl.proc_cputype`, plus a memory chart.
   - **Finder** browses the real root file system, and clicking a `.app` launches it.
   - **Terminal** is a real `/bin/zsh` that the desktop forks on a pty.
   - **Sketch** is a drawing canvas.
4. The page is in unkernel.dev's style: its MIT CSS tokens, glass and Dock pill, adapted with attribution. The boot
   log streams over the display until the desktop's first frame. Demos are one click: Desktop, Console (XNU's serial
   console with zsh), pisetta, and Teleport.

No Apple framework, binary, dyld or kernelcache is involved. The desktop and apps are about 1,700 lines of C on top
of LVGL and the musl darwin port.

**Also in this tree: a running process teleports between Apple's kernel and Linux, in one browser tab.** On the duo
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

12. **A display for XNU: `/dev/fb0` (kwfb), xnulinux-style.**
   - `xu/xnu-src/bsd/dev/wasm/kwfb.c` and `bsd/sys/kwfb.h` (xnu-src commit e267e77) add a BSD character device that
     `bsd_init` creates right after devfs mounts. It holds a wired 1024×640 XRGB8888 framebuffer. On the wasm machine a
     kernel address is a linear-memory address, so the host reads pixels straight from `WebAssembly.Memory`.
   - XNU refuses to mmap character devices, and a user VA here is not a linear offset. So a program draws in its own
     memory and calls `ioctl(KWFB_PRESENT, rect)`, which copies the rows in, one copyin each, and bumps a sequence
     number. `KWFB_POLL` hands out input events that the host writes into a 256-entry ring in the same header, and
     `KWFB_INFO` reports the size.
   - The kernel announces the buffer with a console OSC (`ESC ] kwfb;ADDR;W;H BEL`). XNU's printf hides numbers that look
     like kernel pointers ("<ptr>"), so the line is formatted with snprintf first.
   - Host side: `demo/web/worker.mjs` polls the sequence number every 16 ms and posts RGBA frames to the page.
     `demo/tools/fb-node.mjs` is the headless equivalent: it writes PNGs straight from XNU's memory and replays input
     scripts. `macapp/fbtest` (an arm64 test pattern) presents **436 full frames/s**.
13. **The desktop (`macapp/desktop/desktop.c`, MIT), with LVGL v9.3 in DIRECT mode on a full-frame buffer.**
   - The wallpaper is computed at start: soft dusk waves.
   - Fonts are Inter and JetBrains Mono (OFL), converted with lv_font_conv.
   - The arrow cursor is drawn into the framebuffer itself, so the page hides the browser's cursor over the display.
14. **A window server with separate app processes (`macapp/ws.h`, `macapp/appkit.c`, `macapp/apps/`).**
   - The protocol is HELLO (size, title), DAMAGE (rect + pixels) and EVENT/QUIT the other way, over a socketpair on
     fd 3.
   - `Info.plist` `LSArchitecturePriority` picks the slice: x86_64 first runs the app through `/bin/arch -x86_64`,
     which uses posix_spawn binprefs.
   - Bug found by measuring: Life ran at 7.7 generations/s on *both* arches, so the CPU was not the limit. The stats
     showed 97% of the app's time in write(), because the unix socket's default buffer is small and the retry waited
     100 ms. With 1 MB buffers and the desktop waiting in poll() on the app sockets, it runs at 16.3/s, its timer's
     cap, and the app is 70% idle.

Everything in the guest is built from source: XNU (APSL), musl, busybox, zsh, bash, SQLite, Lua, CoreMark and the
demo programs, plus QuickJS, MicroPython and the pisetta programs. No macOS installer, IPSW, dyld shared cache, kernelcache or Apple binary was downloaded or used.

## Run it

```sh
cd /workspace/xnu-unkernel/demo
node serve.mjs 8642 &                  # 127.0.0.1:8642, sends COOP/COEP (crossOriginIsolated)
#   http://127.0.0.1:8642/             the desktop: boots XNU, starts `desktop --open about,life` (?open=..., ?auto=0, ?jit=0)
#                                      click and type into the display; Console (top bar) is XNU's serial console
#   http://127.0.0.1:8642/console.html the terminal page: boot timeline, JIT stats, buttons (?tour, ?cmd=lifted, ...)
#   http://127.0.0.1:8642/duo.html     Linux | Darwin side by side: TELEPORT ⇄, pisetta ×2, wormhole ⇄, sqlite db ⇄, ×3s

# headless (Node 22+, JSPI):
node --experimental-wasm-jspi headless.mjs -k kernel/xnu-x86.wasm -i kernel/rootfs-x86.cpio \
     -c 'uname -srm' -c 'arch -x86_64 uhello' -c sigtest -c lifted    # --nojit, --timeout s

# recorded proof (headless Chromium 156 via puppeteer-core):
cd tools && node record-hero.mjs --video        # the 38 s hero → proof/hero.mp4 + hero-NN-*.png + hero-console.txt
node record-mac.mjs --video                     # the desktop tour → proof/desktop.mp4 + desktop-NN-*.png (about 50 s)
node fb-node.mjs --run "desktop --open about,life" --every 2000 --max 10 --out /tmp/fb   # headless, PNGs from XNU memory
../../macapp/try.sh apps /tmp/apps 14              # rebuild macapp, repack rootfs, run a scripted scene headless
node record.mjs --tour --video --tag tour
node record-duo.mjs --video
./make-proof.sh                        # re-records everything in demo/proof (about 2 min)
```

Guest commands to try (console): `desktop --open about,activity,finder,terminal,sketch,calculator,life,doom`, `fbtest 300`,
`sleeptest`, `lifted` (pisetta), `hi-lifted`, `sqlite3-lifted < /usr/share/demo/demo.sql`,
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
  7. macapp (`macapp/build.sh`: LVGL from `ports-src/lvgl-9.3`, cloned from github.com/lvgl/lvgl `release/v9.3`, built
     once per arch; the desktop, Calculator.app and Life.app; about 13 s cold; `SKIP_MACAPP=1` skips);
  8. `rootfs.py --extra x86guest/root --extra macapp/root`.

  It writes `demo/kernel/xnu-x86.wasm` and `demo/kernel/rootfs-x86.cpio`.
- For the Linux pane, unpack `npm pack unkernel@0.3.0-261130-3ef745b` into `linux-side/` (it is not committed).

Commits are local only, authored Gabriel Perez <gabriel@garox.org>. Nothing is pushed.

## Measurements (box: Linux x86_64; all numbers are from logs in this tree)

| What | Number |
|---|---|
| xnu-x86.wasm (with kwfb) | 11.38 MB (3.41 MB gzip -9) |
| rootfs-x86.cpio (universal shells, 4 ports, 5 lifted programs, the desktop and 2 apps) | 33.31 MB (15.45 MB gzip -9) |
| desktop (arm64) / Calculator.app (universal) / Life.app (universal) | 0.81 / 1.70 / 1.20 MB |
| **page load → Darwin prompt → desktop's first frame (Chromium 156, 1440×900)** | **0.64–0.82 s → 1.79–2.02 s** (worker marks: banner 0.24–0.38, launchd 0.53–0.72) |
| desktop launch → first frame (headless) | 810–969 ms |
| fbtest, 1024×640 full frames through KWFB_PRESENT (headless) | 436 frames/s |
| Life.app (x86_64) through the window server | 16.3 generations/s (measured with a 60 ms timer, its cap then; was 7.7/s before the socket-buffer fix; the timer is now 40 ms) |
| **hero recording, Chromium 156 (record-hero.mjs)** | **now: Darwin prompt 0.44–0.66 s, desktop 1.95–2.23 s; 544–921 page frames in about 32 s; video 38.4 s, 4.93 MB, 1440×900 30 fps (3 takes). Before (30 s story): prompt 0.41–0.61 s, desktop 1.71–1.93 s, 5.16 MB** |
| Doom.app, arm64 (headless, AK_STATS) | 45–66 fps app side (7.3–9 ms to send each 1 MB frame), 1612 frames in 30 s; about 44 page frames/s while playing in Chromium |
| Doom.app / freedoom1.wad (episode 1, no sound lumps) | 0.58 MB / 17.47 MB |
| rootfs-x86.cpio now (with Doom.app) / xnu-x86.wasm | 51.43 MB (21.90 MB gzip -9) / 11.38 MB (3.41 MB gzip -9) |
| kwramfs written-file budget | 4 MB in 64 KiB chunks, then ENOSPC (`tests/fs.sh` ×3 + `tests/pipe.sh` pass; gzip of a 634,442 B file round-trips) |
| hero runs after the vm_page_claim_identity fix | 6 of 6 clean (before: 2 of 5 failed, one desktop crash, one claim stall during Doom's start) |
| **stress: boot + 6 windows incl. Calculator, Life (x86-64), Doom; 4–6 boots in parallel** | **final kernel: 1074 of 1080 clean, 1080 of 1080 finished (6 in parallel); before today: 34 of 40** (details under "Stability") |
| crash banner (`kill -SEGV` Life from zsh, headless) | 6 of 8 runs show the banner and Life's own backtrace line; 1 run had no crash line, 1 ran into a boot panic |
| desktop tour in Chromium (record-mac.mjs) | 1411 frames presented in 36 s; video 42.8 s, 2.65 MB |
| usleep / poll overshoot on XNU/wasm | +1–2 ms (1 → 1.95 ms, 10 → 12.0 ms, 30 → 32.2 ms) |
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

## Stability (stress, measured today)

`/tmp/pstress.sh N P` (the script is in demo/proof/stability/pstress.sh) boots N fresh machines, P at a time, each running
`desktop --open about,activity,finder,calculator,life,doom` for 9 s of input events, and greps the log for panics, freezes and app crashes.

| Batch | Kernel | Boots (parallel) | Clean | What failed |
|---|---|---|---|---|
| baseline | before today's fixes | 40 (4) | 34 | freezes, claim panics, SIGILL |
| 6 | stale-mapping checks, kmem holes (64 KB) | 40 (4) | 35 | 2 IOPL claim panics, 1 SEGV, 2 freezes |
| 7 | holes of any size | 40 (4) | 35 | 3 freezes, 2 IOPL claim panics |
| 8 | **pmap honours `PMAP_OPTIONS_NOENTER`** + bounded RetryFault yield | 40 (4) | 37 | 2 IOPL claim panics, 1 Life SEGV; **0 freezes** |
| 12 | + **framebuffer in kernel BSS** | 40 (4) | **40** | none |
| 13 / 14 | same (diagnostics) | 80 + 80 (4) | 79 / 80 | 1 SIGILL |
| 15 / 16 | same | 120 + 120 (6) | 117 / 119 | 1 SIGILL, 2 app SEGVs / 1 zone_expand claim deadlock |
| 17 | + zone_expand waits before taking the kernel object lock | 120 (6) | **120** | none |
| 18 | same | 240 (6) | 236 | 4 SIGILL (overwritten app text) |
| 19 | + exec-args buffer wired (vm_map_wire) | 240 (6) | 238 | **0 SIGILL, 0 SEGV**; 2 claim panics on aliased wired pages |
| 20 | exec-args buffer as wired kmem; `KMA_PAGEABLE` wired | 240 (6) | 238 | 0 SIGILL, 0 SEGV; 2 boot hangs (waitq timeout) |
| 21 | + no zone pre-wait during bootstrap | 240 (6) | 239 | 1 boot hang (a claim paused with interrupts off) |
| 22 | + claims never block with interrupts off / in bootstrap | 240 (6) | 238 | 1 nested claim stuck at boot; 1 SIGILL **recovered** (run finished) |
| **23 (final kernel)** | + a nested claim may take a spare from the outer populate | 240 (6) | **238; all 240 boots finished** | 1 SIGILL **recovered**; 1 Life (x86-64) SIGSEGV at va 0x370 (same address as in batch 8) |
| **24 (final kernel)** | same | 240 (6) | **238; all 240 boots finished** | 2 SIGILLs, both **recovered** |
| 25 (final kernel + print-only diagnostics) | kwatch logging, Life's crash handler prints all GPRs | 480 (6) | **478; all 480 finished** | 1 Life crash, caught with registers (see the honest list); 1 SIGILL **recovered** |
| 26 (final kernel + print-only diagnostics) | + identity-claim logging | 360 (6) | **359; all finished** | 1 SIGILL **recovered** |
| **27 (final kernel)** | diagnostics reverted (the tree equals 98d063c) | 240 (6) | **240** | none |
| **28 (final kernel)** | same | 360 (6) | **358; all 360 finished** | 1 SIGILL **recovered** (page 0x4d74, a stack top page); 1 Life crash (registers in `life-crash-registers-2.txt`) |
**Totals since the framebuffer moved to BSS: 3655 of 3680 boots clean** (17 batches). **Final kernel (batches 23, 24, 27
and 28): 1080 of 1080 boots reached the end of the 9 s session, and 1074 had no failure at all.** The 6 others are 4 recovered
SIGILLs and 2 Life crashes (the desktop stayed up). No panic and no hang. The print-only diagnostic batches 25 and 26 add
837 clean of 840.

Batches 9–11 (38, 38 and 37 of 40) were intermediate attempts at the IOPL panic, with holes for permanent ranges. They are in journey.md.

What the root causes were (all on the wasm side of XNU):
1. **Whole-machine freeze**: vm_fault enters pages with `PMAP_OPTIONS_NOWAIT`. When the pv zone was empty, it asked the pmap to preallocate with `PMAP_OPTIONS_NOENTER`, which the wasm pmap ignored. So `goto RetryFault` (vm_fault.c line 5741, found by a per-goto tracer) looped forever. The kernel is never preempted, so the whole machine spun.
   - Caught live: the frozen node burned one core (200 ticks per 2 s). gdb walked the rbp chain through `--perf-basic-prof` names: `readv → … → copyout → vm_fault → vm_fault_internal → vm_fault_enter_prepare`.
2. **Boot panic `stuck (q_state 14)`**: the 2.5 MB framebuffer had to claim 642 exact physical pages at 0.3 s of boot, and one of them was sometimes wired for I/O for seconds. It now lives in kernel BSS.
3. **zone_expand claim deadlock**: zone_expand claimed its chunk's pages while holding the kernel object lock exclusive. It now waits for them to be claimable first.
4. **Overwritten app text** (SIGILL with `PATH=/b…`, `…lica`, zeros; SEGV on a pointer reading `0x…feedfacf`): exec's 1 MB argument buffer is pageable VA. On wasm, kernel stores never fault and VA == PA, so argv, env and the Mach-O header were written into **free pages**. That's measured: with `wasm_execwire=0`, every page under the buffer is on the free queue (q3), and those pages could already be someone's text. It is now wired kmem.

5. **Boot hangs and stuck claims from the fixes themselves** (batches 19–22): vm_map_wire'd pages blocking later kmem ranges, pauses during bootstrap or with interrupts off (waitq lock timeout), and a nested claim waiting on a spare page its own outer populate held. All fixed, as the table shows.

A/B switches (boot-args, e.g. `KW_BOOTARGS="wasm_noenter=0" node fb-node.mjs …`): `wasm_noenter`, `wasm_retryyield`, `wasm_execwire`.

## Proof (demo/proof/)

- `final-kernel/`: the same 38 s hero story re-run at 21:39 -03 on the final kernel (xnu-src 98d063c): Darwin up in 0.51 s, desktop in 1.96 s, 979 page frames, video 38.2 s / 5.13 MB, 3 screenshots and the console (it shows the wired exec-args buffer). Visually it matches hero.mp4, so hero.mp4 was kept.
- `stability/`: today's stress work. `stress-summary.txt` (every batch, per-run failure tags), `pstress.sh` / `classify.sh` (the reproducer and the log classifier), `retry-storm-fixes-off.txt` (vm_fault.c:5741 spinning 100000 times with the NOENTER fix off), `execargs-ab.txt` (pages under exec's buffer: free-queue pages before, kernel pages after), `sigill-before-fix.txt`, `iopl-framebuffer-panic.txt`, `zone-expand-panic.txt`.
- **`hero.mp4` (38.4 s) and `hero-01..12-*.png`, `hero-console.txt`: the tight story in Chromium 156, real CDP mouse
  and keys, with captions:**
  - the boot log (ends `load_init_program: attempting to load /sbin/launchd`, then the command the page sends);
  - the desktop with the welcome banner;
  - Spotlight `calc` → Calculator `12*3.5=`;
  - a sweep along the magnifying Dock → Doom, walking and firing;
  - Life as an Intel app, with its banner;
  - the app menu → About Life (Architecture: Intel);
  - Spotlight `act` → Activity Monitor (Doom Apple, Life **Intel**);
  - Mission Control with all seven windows live, Doom included;
  - Notification Center.
- **`desktop.mp4` (42.8 s) and `desktop-01..12-*.png`: the new page in Chromium 156, from page load (boot log over the
  display) to the desktop. The tour:**
  - Life.app animating as an Intel app;
  - Calculator.app launched from the Dock, typed `12*3.5=` → 42;
  - Terminal running zsh (`uname -sr` → `Darwin 25.4.0`, `/Applications/*/Contents/MacOS`);
  - a window dragged;
  - Finder in /Applications;
  - Sketch;
  - Activity Monitor with kernel_task / launchd / zsh / desktop / Life (**Intel**) / Calculator (Apple) / zsh;
  - About This Mac;
  - the Console card.

  `desktop-console.txt` is XNU's console text from the same run.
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
- The desktop is Mac-*style*, not macOS.
  - There is no Cocoa/AppKit, WindowServer, Quartz, launchd-launched apps or dyld. Apps are static Mach-Os that link
    LVGL and talk to the desktop over a socketpair.
  - Menus open, but View and Help have few items, and there is no menu keyboard navigation. Spotlight searches a
    fixed list (apps, windows, commands), not files.
  - No resizing (zoom only), no clipboard, no wheel, no IME. Mission Control shows a static grid (no live thumbnail
    re-layout while open) and has no Spaces. Notification Center keeps the last 8 notifications, in memory only.
  - The page sends US-keyboard characters, arrows, Enter, Backspace, Esc, Tab and Ctrl-letters.
- The Terminal window is a minimal VT. It drops escape sequences, has no colours and no cursor addressing, and uses
  TERM=dumb, so full-screen programs (vi, top) do not render. zsh printed `bad format for autoloadable feature:
  executable_path` once. It was not reproduced since, and `env` shows no stray `executable_path=` (dyld's apple[]
  string), so it is unexplained.
- Display:
  - kwfb has a fixed 1024×640 size and one display.
  - Every present makes the host copy and convert the whole frame (about 3 ms in JS) even when the rect was small.
  - No vsync: the page polls every 16 ms.
  - Pixels are converted XRGB → RGBA in JS.
- App windows are copied twice: the app sends the rect through the socket, and the desktop copies it into the window
  image. There is no shared memory yet. The x86-64 front end is about 8× slower than arm64 (CoreMark), so a busy Intel
  app slows the whole single-CPU machine.
- The scripted tours (`scene.py`, `record-mac.mjs`) drive fixed screen positions, and their timing drifts when the
  guest is busy.
- Stability under load (see "Stability" above). The four failure families found today are fixed, and their stories are in journey.md. Still open:
  - **One rare page overwrite is left**: 7 times in about 2,400 boots since the exec fix, always the same shape: `{0x0006c890, 1}` (`0x0006cbd0` in the builds made tonight, so the value moves with the kernel image: it is a pointer into the kernel's `.rodata`) at page offset 0xb90, always desktop text, always recovered (the SIGILL path drops the corrupt clean file page and refetches it).
    - **New today: the physical pages are kernel stack top pages.** All 7 hits were pages 0x4d54 (twice), 0x4d64 (twice), 0x4d74 (twice) and 0x4d84. kmem logging shows kernel stacks (4 pages plus 3 guards) laid out at 0x4d41, 0x4d49, …, 0x4d61, …, 0x4d81, so 0x4dX4 is the top page of a stack. Offset 0xb90 is 0x460 bytes below the stack top (the stack end minus a 16-byte thread_kernel_state), i.e. a thread's first frames.
    - So some thread runs with its top frames in a page the kernel doesn't own at that moment (in the failing boots it was a desktop file page).
    - Ruled out:
      - stack_collect freeing stacks: it freed 0 in 60 boots;
      - overflowing into a guard page: the deepest probed point left 12159 of 16384 bytes, in 48 boots;
      - kernel aliases: none in a session.
    - Not identified. The diagnostics are on xnu-src branch `diag-kwatch`.
  - **Life (x86-64) crashes on a wrong pointer**, 4 times in about 3,700 boots. This is not a Life bug: the value changes under the app.
    - Batch 25 caught one with all registers (`demo/proof/stability/life-crash-registers.txt`). In `refr_area`, `lv_global->disp_refr` is loaded from memory 4 times. The first 3 loads give a working display pointer; the 4th gives `0xfa800000`, with no store in between.
    - Batch 28 caught the same site again with `0x507d400`: a value shaped like a kernel address (kernel VA == PA, below 256 MB). It's a lead that Life's bss page was read through a page the kernel was using at the time. With the stack-top writes above, the shared suspect is one physical page in use by both user space and the kernel.
    - The earlier two crashes are the same family: `rbx` (callee-saved) is 0 right after `memset`, which never touches it.
    - So either the x86 front end (kwemu JIT) or the kernel's handling of Life's pages returns a wrong value. I read the kwemu data-TLB flush and the JIT's inline TLB check and found nothing wrong.
    - Ruled out as triggers: PNG captures (60 boots with a capture every 300 ms gave 0 crashes) and Life's age (30 boots of 16 s gave 0 crashes).
    - Not fixed.
  - The kmem "holes" (ranges skipped because a page in them can't be claimed yet) waste kernel VA. If a large allocation runs out of space, they are given back and it waits for the claim instead.
  - The SIGILL recovery (drop the stale PTE and the clean file page, then refetch) is a safety net. Since the exec fix it only catches the rare overwrite above.
  - **Pageable kernel memory (the exec trap), audited.** kmem's `KMA_PAGEABLE` is wired on wasm. Every `vm_map_copyout` and `vm_map_enter` into a kernel pmap was logged over a full desktop session:
    - 0 copyouts into kernel maps;
    - 13 enters, all at boot: 10 zone submap ranges, populated through identity claims; the exec-args VA, released by the exec fix; and one 4-page IOSkywalk mapping that nothing touches (0 kernel aliases).
    - The risky paths still exist but the demo doesn't reach them: IOUserClient matching/properties OOL data, and `vm_map_copyout_kernel_buffer` into `kernel_map`, which would memmove into an unclaimed identity page.
  - Life (x86-64) once died with SIGSEGV at a fault address just under its stack top (`0x16fdffa50`, the stack ends at 0x16fe00000). Not reproduced; probably the same wrong-value family as above.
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
  - A transfer through `gzip | base64` out of XNU once arrived corrupted. That was the kwramfs file cap (files stopped
    at 512 KiB), not the pipe; fixed (see kwramfs below). The page still checks an md5 before resuming.
- kwramfs: written files live in 64 KiB kernel chunks with a 4 MB total budget, then ENOSPC. A higher budget (6 MB)
  let shells segfault at the edge, because the wasm kmem data range is only about 7.5 MB once the 51 MB initrd is mapped.
- Doom: no sound or music (the lumps are stripped, and there is no audio device), episode 1 only, and a 640×400 window copied
  whole every frame.
- `arch -x86_64 zsh` once hit a bus error early on; 30 runs in a row since were clean (not reproduced, not explained).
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
| kwfb (`bsd/dev/wasm/kwfb.c`, `bsd/sys/kwfb.h`, in xnu-src) | APSL-2.0 |
| macapp (desktop, appkit, apps, fbtest) and the new page (`demo/web/index.html`, `mac.js`, `mac.css`) | MIT |
| page styles adapted from unkernel's page (yhozen-unkernel/web, © 2026 Pooya Parsa) | MIT (`demo/web/vendor/unkernel-web-LICENSE-MIT`) |
| LVGL v9.3 (compiled into the desktop and apps) | MIT |
| Doom.app: doomgeneric (ozkl, commit e257a095) and `macapp/doom/doomgeneric_xnu.c` | GPL-2.0-or-later (licence shipped in the bundle) |
| Freedoom 0.13.0 `freedoom1.wad` (episode 1, stripped by `macapp/doom/strip-wad.py`) | BSD-3-Clause (licence shipped in the bundle) |
| Dock icons (`macapp/icons/make-icons.py`, drawn with PIL; Geist for the lettering) | MIT (Geist: OFL 1.1) |
| Inter, JetBrains Mono (converted into `macapp/fonts/*.c`), Geist / Geist Mono (`demo/web/fonts`, with `Geist-OFL.txt`) | SIL OFL 1.1 |
| LVGL's built-in Montserrat and FontAwesome symbol glyphs (fallback for symbols) | SIL OFL 1.1 (as shipped in LVGL) |
| lv_font_conv (build tool) | MIT |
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
