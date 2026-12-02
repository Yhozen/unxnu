// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright 2026 Gabriel Perez. Adapted from pisco's rt/linux-x64/start.c and jump.c (GPL-2.0-or-later).
//
// pisetta: a statically linked x86-64 Linux program, lifted ahead of time by pisco's lifter to C and compiled with
// it into an arm64 Mach-O, runs on XNU (Darwin). This is that program's system: its segments are mapped at their
// addresses (the Mach-O is linked with a small __PAGEZERO, so the low 4 GiB are free), its first stack is the
// Linux one (argc, argv, envp, auxv), and each `syscall` it makes becomes the Darwin call that does the same,
// through musl-darwin. Guest addresses are host addresses, as pisco's cpu.h assumes.
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <sched.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/uio.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>
#include "cpu.h"
#include "modules.h"

extern const unsigned fn_count; extern const u64 fn_addrs[]; extern void (*const fn_ptrs[])(Cpu *);
extern const unsigned rt_resume_count; extern const u64 rt_resume_at[]; extern const unsigned rt_resume_fn[];
extern const ModuleDef rt_modules[]; extern const unsigned rt_module_count;
extern const unsigned char pisetta_elf[], pisetta_elf_end[];   // the program's file (elf.s: .incbin)
static int trace;

static void die(const char *fmt, ...) __attribute__((noreturn, format(printf, 1, 2)));
#include <stdarg.h>
static void die(const char *fmt, ...) {
  va_list ap; va_start(ap, fmt); fputs("pisetta: ", stderr); vfprintf(stderr, fmt, ap); fputc('\n', stderr); va_end(ap); _exit(127);
}
void rt_trap(u64 a) { die("guest trap (int3 / ud2 / divide error) at 0x%llx", a); }
void rt_unimpl(u64 a) { die("instruction at 0x%llx is not lifted yet", a); }
volatile u32 rt_last_pc;
void rt_pc(Cpu *c, u32 pc) { (void)c; rt_last_pc = pc; }

// ---- lifted functions by address ----
static int fn_index(u64 t) {
  unsigned lo = 0, hi = fn_count;
  while (lo < hi) { unsigned m = (lo + hi) / 2; if (fn_addrs[m] < t) lo = m + 1; else hi = m; }
  return lo < fn_count && fn_addrs[lo] == t ? (int)lo : -1;
}
void rt_dispatch(Cpu *c, u64 t) {
  int i = fn_index(t);
  if (i < 0) die("indirect call or jump to 0x%llx, which is no lifted function (return address 0x%llx)", t, M64(R[RSP]));
  fn_ptrs[i](c);
}
void rt_call(Cpu *c, u64 t) { rt_dispatch(c, t); }   // a static Linux program imports nothing

// ---- the guest, entered again at each return address (as pisco's linux_run) ----
static jmp_buf root; static volatile u64 root_pc;
static void enter(Cpu *c, u64 pc) {
  int i = fn_index(pc);
  if (i >= 0) { fn_ptrs[i](c); return; }
  unsigned lo = 0, hi = rt_resume_count;
  while (lo < hi) { unsigned m = (lo + hi) / 2; if (rt_resume_at[m] < pc) lo = m + 1; else hi = m; }
  if (lo < rt_resume_count && rt_resume_at[lo] == pc) { c->resume = pc; fn_ptrs[rt_resume_fn[lo]](c); return; }
  die("the guest goes on at 0x%llx, which is no function and no return address", pc);
}
static void run(Cpu *c, u64 pc) {
  root_pc = pc;
  setjmp(root);
  for (;;) { c->landing = 0; enter(c, root_pc); root_pc = M64(R[RSP] - 8); }
}
void rt_longjmp(Cpu *c) {   // musl's jmp_buf for x86-64: rbx rbp r12-r15 sp pc
  u64 b = R[RDI], sp = M64(b + 48), pc = M64(b + 56);
  R[RAX] = (u32)R[RSI] ? (u32)R[RSI] : 1;
  R[RBX] = M64(b); R[RBP] = M64(b + 8); R[12] = M64(b + 16); R[13] = M64(b + 24); R[14] = M64(b + 32); R[15] = M64(b + 40); R[RSP] = sp;
  root_pc = pc; longjmp(root, 1);
}

// ---- the virtual CPU ----
void rt_cpuid(Cpu *c) {
  u32 leaf = (u32)R[RAX], a = 0, b = 0, d = 0, cx = 0;
  switch (leaf) {
  case 0: a = 0xD; b = 0x756E6547; d = 0x49656E69; cx = 0x6C65746E; break;
  case 1: a = 0x000906EA; cx = 1u | 1u << 9 | 1u << 13 | 1u << 23;   // SSE3 SSSE3 CX16 POPCNT (no SSE4.x: the lifter lacks blendv/round)
    d = 1u | 1u << 4 | 1u << 8 | 1u << 15 | 1u << 24 | 1u << 25 | 1u << 26; break;           // FPU TSC CX8 CMOV FXSR SSE SSE2
  case 0x80000000: a = 0x80000004; break;
  case 0x80000001: cx = 1; d = 1u << 11 | 1u << 20 | 1u << 29; break;
  case 0x80000002: case 0x80000003: case 0x80000004: {
    static const char brand[48] = "pisetta: x86-64 lifted to arm64 by pisco";
    const u32 *w = (const u32 *)(brand + 16 * (leaf - 0x80000002)); a = w[0]; b = w[1]; cx = w[2]; d = w[3]; break; }
  }
  R[RAX] = a; R[RBX] = b; R[RCX] = cx; R[RDX] = d;
}
u64 rt_rdtsc(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return ((u64)t.tv_sec * 1000000000ull + (u64)t.tv_nsec) * 3; }

// ---- Linux x86-64 system calls on Darwin ----
static s64 lerr(int e) {   // this libc's errno -> Linux's number
  switch (e) {
  case EPERM: return -1; case ENOENT: return -2; case ESRCH: return -3; case EINTR: return -4; case EIO: return -5;
  case ENXIO: return -6; case E2BIG: return -7; case ENOEXEC: return -8; case EBADF: return -9; case ECHILD: return -10;
  case EAGAIN: return -11; case ENOMEM: return -12; case EACCES: return -13; case EFAULT: return -14; case EBUSY: return -16;
  case EEXIST: return -17; case EXDEV: return -18; case ENODEV: return -19; case ENOTDIR: return -20; case EISDIR: return -21;
  case EINVAL: return -22; case ENFILE: return -23; case EMFILE: return -24; case ENOTTY: return -25; case EFBIG: return -27;
  case ENOSPC: return -28; case ESPIPE: return -29; case EROFS: return -30; case EMLINK: return -31; case EPIPE: return -32;
  case EDOM: return -33; case ERANGE: return -34; case ENAMETOOLONG: return -36; case ENOSYS: return -38; case ENOTEMPTY: return -39;
  case ELOOP: return -40; default: return -5;
  }
}
#define CHK(x) ({ long r_ = (long)(x); r_ < 0 ? lerr(errno) : (s64)r_; })
static int lopen_flags(u64 f) {
  int o = (int)(f & 3);
  if (f & 0100) o |= O_CREAT; if (f & 0200) o |= O_EXCL; if (f & 0400) o |= O_NOCTTY; if (f & 01000) o |= O_TRUNC;
  if (f & 02000) o |= O_APPEND; if (f & 04000) o |= O_NONBLOCK; if (f & 0200000) o |= O_DIRECTORY; if (f & 02000000) o |= O_CLOEXEC;
  if (f & 0400000) o |= O_NOFOLLOW;
  return o;
}
static int ldirfd(s64 d) { return d == -100 ? AT_FDCWD : (int)d; }
static void lstat_out(u64 a, const struct stat *s) {   // struct stat, x86-64 Linux layout
  memset((void *)GP(a), 0, 144);
  M64(a) = (u64)s->st_dev; M64(a + 8) = (u64)s->st_ino; M64(a + 16) = (u64)s->st_nlink; M32(a + 24) = (u32)s->st_mode;
  M32(a + 28) = s->st_uid; M32(a + 32) = s->st_gid; M64(a + 40) = (u64)s->st_rdev; M64(a + 48) = (u64)s->st_size;
  M64(a + 56) = (u64)s->st_blksize; M64(a + 64) = (u64)s->st_blocks;
  M64(a + 72) = (u64)s->st_atim.tv_sec; M64(a + 80) = (u64)s->st_atim.tv_nsec; M64(a + 88) = (u64)s->st_mtim.tv_sec;
  M64(a + 96) = (u64)s->st_mtim.tv_nsec; M64(a + 104) = (u64)s->st_ctim.tv_sec; M64(a + 112) = (u64)s->st_ctim.tv_nsec;
}
static s64 do_stat(int r, u64 a, struct stat *s) { if (r < 0) return lerr(errno); lstat_out(a, s); return 0; }
static void put_field(u64 a, const char *s) { strncpy((char *)GP(a), s, 64); M8(a + 64) = 0; }
static u64 brk_cur;
static void fill_random(void *p, size_t n) {   // /dev/random (XNU's Fortuna), else the clock
  int fd = open("/dev/random", O_RDONLY); ssize_t k = fd >= 0 ? read(fd, p, n) : -1; if (fd >= 0) close(fd);
  if (k == (ssize_t)n) return;
  u64 x = rt_rdtsc() | 1; for (size_t i = 0; i < n; i++) { x ^= x << 13; x ^= x >> 7; x ^= x << 17; ((u8 *)p)[i] = (u8)x; }
}

// ---- the guest's memory: the image at its link address; the stack and anonymous mmaps tracked as regions ----
// Under XNU/wasm the kernel picks their addresses: its pmap maps user pages 1:1 where it can, and pages it chose
// itself are the fast ones (measured: CoreMark lifted 1290-1490 it/s on kernel-chosen pages, 620-890 on pages at
// addresses we chose, low or high). Under Linux they come from an arena right after the image. Either way the
// regions are recorded, and a restore maps them at the same addresses.
typedef struct { u64 a, n; } Region;
static Region reg[512]; static unsigned nreg; static u64 arena_lo, arena_cur, stack_lo, stack_hi;
static int map_at(u64 a, u64 n, int prot, int force) {   // a hint first (XNU guards MAP_FIXED over holes), then MAP_FIXED if forced
  void *p = mmap((void *)GP(a), n, prot, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (p == (void *)GP(a)) return 0;
  if (p != MAP_FAILED) munmap(p, n);
  if (!force) { errno = EADDRINUSE; return -1; }
  p = mmap((void *)GP(a), n, prot, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
  return p == (void *)GP(a) ? 0 : -1;
}
static void reg_cut(u64 a, u64 n) {   // forget [a, a+n) (munmap, or a fixed map over it)
  for (unsigned i = 0; i < nreg; i++) {
    Region r = reg[i]; u64 e = a + n, re = r.a + r.n;
    if (e <= r.a || a >= re) continue;
    reg[i--] = reg[--nreg];
    if (r.a < a) reg[nreg++] = (Region){ r.a, a - r.a };
    if (re > e && nreg < 512) reg[nreg++] = (Region){ e, re - e };
  }
}
static void reg_add(u64 a, u64 n) { reg_cut(a, n); if (nreg < 512) reg[nreg++] = (Region){ a, n }; }
static s64 guest_mmap_anon(u64 n, int prot) {
  n = (n + 0xFFF) & ~0xFFFull;
  for (unsigned i = 0; i < nreg; i++) if (reg[i].a < arena_cur + n && arena_cur < reg[i].a + reg[i].n) arena_cur = reg[i].a + reg[i].n;
  u64 a = arena_cur;
  if (!arena_lo) { void *p = mmap(0, n, prot, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); if (p == MAP_FAILED) return lerr(errno); reg_add((u64)(uptr)p, n); return (s64)(uptr)p; }   // the kernel picks
  if (map_at(a, n, prot, 0) < 0) return lerr(errno);
  arena_cur += n; reg_add(a, n); return (s64)a;
}

// ---- teleport: a snapshot of the whole guest at a read from stdin, resumed by another process (another kernel) ----
// The state is the guest's alone: its registers, its writable image pages, its stack and its mmaps. The lifted code
// is the same C on both sides (pisco makes the instruction after each syscall a resume point), so the snapshot
// does not care whether it was taken under XNU or Linux, or where it goes on.
static const char *snap_path; static int snap_unsafe;
static void wr(FILE *f, const void *p, size_t n) { if (fwrite(p, 1, n, f) != n) die("snapshot: write of %zu bytes from %p failed (%s)", n, p, strerror(errno)); }
static void wr64(FILE *f, u64 v) { wr(f, &v, 8); }
static void wr_chunk(FILE *f, u64 a, u64 n) { wr64(f, a); wr64(f, n); wr(f, (const void *)GP(a), n); }
static int zero_page(u64 a) { const u64 *w = (const u64 *)GP(a); for (int i = 0; i < 512; i++) if (w[i]) return 0; return 1; }
static unsigned wr_sparse(FILE *f, u64 a, u64 n) {   // the non-zero pages of [a, a+n), in runs (restore maps zeroes)
  unsigned k = 0;
  for (u64 p = a, e = a + n; p < e;) {
    while (p < e && zero_page(p)) p += 4096;
    u64 q = p; while (q < e && !zero_page(q)) q += 4096;
    if (q > p) { wr_chunk(f, p, q - p); k++; }
    p = q;
  }
  return k;
}
static void where(char *buf, size_t n) { struct utsname u; uname(&u); snprintf(buf, n, "%s %s, pid %d", u.sysname, u.release, (int)getpid()); }
static void snapshot(Cpu *c, u64 next) {
  if (snap_unsafe) die("snapshot: the program has file mappings, which do not teleport");
  FILE *f = fopen(snap_path, "wb"); if (!f) die("snapshot: cannot write %s (%s)", snap_path, strerror(errno));
  char from[128] = {0}; where(from, sizeof from);
  char nm[32] = {0}; strncpy(nm, rt_modules[0].name, 31);
  wr(f, "PSNAP1\0\0", 8); wr(f, nm, 32); wr(f, from, sizeof from);
  wr64(f, next); wr64(f, brk_cur); wr64(f, arena_lo); wr64(f, arena_cur); wr64(f, stack_lo); wr64(f, stack_hi);
  wr(f, c->r, sizeof c->r); wr(f, c->x, sizeof c->x); wr64(f, c->fs_base); wr64(f, c->gs_base);
  wr(f, &c->mxcsr, 4); wr(f, &c->fcw, 2); wr(f, &c->fsw, 2); wr(f, &c->ftop, 4);
  for (int i = 0; i < 8; i++) { double d = (double)c->st[i]; wr(f, &d, 8); }
  wr(f, c->mm, sizeof c->mm);
  wr64(f, nreg); for (unsigned i = 0; i < nreg; i++) { wr64(f, reg[i].a); wr64(f, reg[i].n); }
  // the image's writable segments (whole pages, as loaded), from the program's own program headers
  const u8 *e = pisetta_elf; u64 po = *(const u64 *)(e + 32); unsigned pe = *(const u16 *)(e + 54), pn = *(const u16 *)(e + 56), chunks = 0;
  long at = ftell(f); wr64(f, 0);
  for (unsigned i = 0; i < pn; i++) { const u8 *ph = e + po + i * pe;
    if (*(const u32 *)ph != 1 || !(*(const u32 *)(ph + 4) & 2)) continue;
    u64 va = *(const u64 *)(ph + 16), ms = *(const u64 *)(ph + 40), a = va & ~0xFFFull;
    wr_chunk(f, a, ((va + ms + 0xFFF) & ~0xFFFull) - a); chunks++; }
  for (unsigned i = 0; i < nreg; i++) {   // the stack from just below its pointer (the red zone) up; the mmaps whole
    u64 a = reg[i].a, n = reg[i].n;
    if (a == stack_lo) { u64 lo = (R[RSP] - 256) & ~0xFFFull; if (lo > a && lo < a + n) { n -= lo - a; a = lo; } }
    chunks += wr_sparse(f, a, n); }
  long end = ftell(f); fseek(f, at, SEEK_SET); wr64(f, chunks); fseek(f, end, SEEK_SET);
  fclose(f);
  fprintf(stderr, "\npisetta: teleport snapshot of %s: %ld bytes in %s (pc 0x%llx, %u regions), taken on %s\n", rt_modules[0].name, end, snap_path, next, nreg, from);
  _exit(0);
}
static size_t rd(FILE *f, void *p, size_t n) { if (fread(p, 1, n, f) != n) die("restore: the snapshot is cut short"); return n; }
static u64 rd64(FILE *f) { u64 v; rd(f, &v, 8); return v; }

void rt_syscall(Cpu *c, u64 next) {
  u64 n = R[RAX], a = R[RDI], b = R[RSI], d = R[RDX], e = R[10], g = R[8], h = R[9];
  s64 r;
  struct stat st;
  switch (n) {
  case 0: case 19:
    if (snap_path && a == 0) {   // stdin, with teleport armed: a line "!teleport" snapshots the guest, the read pending
      static char t[65536]; u64 want = d;
      if (n == 19) { want = 0; for (u64 i = 0; i < d; i++) want += M64(b + 16 * i + 8); }
      if (want > sizeof t) want = sizeof t;
      ssize_t k = read(0, t, want);
      if (k < 0) { r = lerr(errno); break; }
      if (k >= 9 && !memcmp(t, "!teleport", 9)) snapshot(c, next);
      if (n == 0) memcpy((void *)GP(b), t, (size_t)k);
      else for (u64 i = 0, off = 0; i < d && off < (u64)k; i++) { u64 l = M64(b + 16 * i + 8); if (l > (u64)k - off) l = (u64)k - off; memcpy((void *)GP(M64(b + 16 * i)), t + off, l); off += l; }
      r = k; break;
    }
    r = n == 0 ? CHK(read((int)a, (void *)GP(b), d)) : CHK(readv((int)a, (const struct iovec *)GP(b), (int)d)); break;
  case 1: r = CHK(write((int)a, (const void *)GP(b), d)); break;
  case 2: r = CHK(open((const char *)GP(a), lopen_flags(b), (int)d)); break;
  case 3: r = CHK(close((int)a)); break;
  case 4: r = do_stat(stat((const char *)GP(a), &st), b, &st); break;
  case 5: r = do_stat(fstat((int)a, &st), b, &st); break;
  case 6: r = do_stat(lstat((const char *)GP(a), &st), b, &st); break;
  case 8: r = CHK(lseek((int)a, (off_t)b, (int)d)); break;
  case 9: {   // mmap: Linux's MAP_ANONYMOUS is 0x20, MAP_FIXED 0x10; anonymous maps come from the arena
    if ((e & 0x20) && !(e & 0x10) && !(e & 1)) { r = guest_mmap_anon(b, (int)(d & 7)); break; }
    if ((e & 0x20) && (e & 0x10)) { u64 n2 = (b + 0xFFF) & ~0xFFFull; r = map_at(a, n2, (int)(d & 7), 1) < 0 ? lerr(errno) : (s64)a; if (r >= 0) reg_add(a, n2); break; }
    int fl = (e & 1 ? MAP_SHARED : 0) | (e & 2 ? MAP_PRIVATE : 0) | (e & 0x10 ? MAP_FIXED : 0) | (e & 0x20 ? MAP_ANONYMOUS : 0);
    void *p = mmap((void *)GP(a), b, (int)(d & 7), fl, (e & 0x20) ? -1 : (int)g, (off_t)h);
    if (p != MAP_FAILED) snap_unsafe = 1;
    r = p == MAP_FAILED ? lerr(errno) : (s64)(uptr)p; break; }
  case 10: r = CHK(mprotect((void *)GP(a), b, (int)(d & 7))); break;
  case 11: r = CHK(munmap((void *)GP(a), b)); if (r == 0) reg_cut(a, (b + 0xFFF) & ~0xFFFull); break;
  case 12: r = (s64)brk_cur; break;   // no brk: musl's malloc takes mmap instead
  case 13: case 14: r = 0; break;     // rt_sigaction, rt_sigprocmask: signals are not delivered to lifted code yet
  case 16:
    if (b == 0x5413) r = CHK(ioctl((int)a, TIOCGWINSZ, (void *)GP(d)));   // TIOCGWINSZ (isatty, terminal size)
    else if (b == 0x5401) r = isatty((int)a) ? 0 : -25;                   // TCGETS: only "is it a terminal"
    else r = -25;
    break;
  case 17: r = CHK(pread((int)a, (void *)GP(b), d, (off_t)e)); break;
  case 18: r = CHK(pwrite((int)a, (const void *)GP(b), d, (off_t)e)); break;
  case 20: r = CHK(writev((int)a, (const struct iovec *)GP(b), (int)d)); break;
  case 21: r = CHK(access((const char *)GP(a), (int)b)); break;
  case 24: sched_yield(); r = 0; break;
  case 28: r = 0; break;                                                   // madvise
  case 32: r = CHK(dup((int)a)); break;
  case 33: r = CHK(dup2((int)a, (int)b)); break;
  case 35: { struct timespec t = { (time_t)M64(a), (long)M64(a + 8) }; r = CHK(nanosleep(&t, 0)); break; }
  case 39: r = getpid(); break;
  case 60: case 231: fflush(0); _exit((int)a);
  case 63: {   // uname: the system the program sees is Linux (its ABI); release says where it really runs
    struct utsname u; uname(&u); char rel[65], ver[65];
    snprintf(rel, sizeof rel, "6.0.0-pisetta"); snprintf(ver, sizeof ver, "#1 lifted by pisco, on %s %s", u.sysname, u.release);
    put_field(a, "Linux"); put_field(a + 65, u.nodename); put_field(a + 130, rel); put_field(a + 195, ver); put_field(a + 260, "x86_64");
    put_field(a + 325, "(none)"); r = 0; break; }
  case 72: r = (d == 0 || d == 1 || d == 2 || d == 3 || d == 4) ? CHK(fcntl((int)a, (int)b == 1 ? F_GETFD : (int)b == 2 ? F_SETFD : (int)b == 3 ? F_GETFL : (int)b == 4 ? F_SETFL : F_DUPFD, (int)d)) : -22; break;
  case 79: r = getcwd((char *)GP(a), b) ? (s64)strlen((char *)GP(a)) + 1 : lerr(errno); break;
  case 80: r = CHK(chdir((const char *)GP(a))); break;
  case 87: r = CHK(unlink((const char *)GP(a))); break;
  case 89: r = CHK(readlink((const char *)GP(a), (char *)GP(b), d)); break;
  case 96: { struct timeval t; gettimeofday(&t, 0); M64(a) = (u64)t.tv_sec; M64(a + 8) = (u64)t.tv_usec; r = 0; break; }
  case 102: case 104: case 107: case 108: r = 0; break;   // getuid getgid geteuid getegid: root, as the XNU guest runs
  case 158: if (a == 0x1002) { c->fs_base = b; r = 0; } else if (a == 0x1003) { M64(b) = c->fs_base; r = 0; } else r = -22; break;   // arch_prctl
  case 186: r = getpid(); break;     // gettid
  case 200: case 234: r = 0; break;   // tkill, tgkill: no signals yet
  case 201: r = time(0); if (a) M64(a) = (u64)r; break;
  case 202: r = -38; break;           // futex: one thread
  case 218: r = getpid(); break;      // set_tid_address
  case 228: case 230: {               // clock_gettime, clock_nanosleep
    if (n == 230) { struct timespec t = { (time_t)M64(d), (long)M64(d + 8) }; r = CHK(nanosleep(&t, 0)); break; }
    struct timespec t; clock_gettime(a == 0 ? CLOCK_REALTIME : CLOCK_MONOTONIC, &t); M64(b) = (u64)t.tv_sec; M64(b + 8) = (u64)t.tv_nsec; r = 0; break; }
  case 257: r = CHK(openat(ldirfd((s64)a), (const char *)GP(b), lopen_flags(d), (int)e)); break;
  case 262: r = do_stat(fstatat(ldirfd((s64)a), (const char *)GP(b), &st, (e & 0x100) ? AT_SYMLINK_NOFOLLOW : 0), d, &st); break;
  case 273: r = 0; break;             // set_robust_list
  case 302: r = -38; break;           // prlimit64
  case 318: fill_random((void *)GP(a), b); r = (s64)b; break;   // getrandom
  case 334: r = -38; break;           // rseq
  default: r = -38; if (trace) fprintf(stderr, "pisetta: Linux syscall %llu not translated (ENOSYS)\n", n);
  }
  if (trace > 1) fprintf(stderr, "pisetta: syscall %llu (%llx, %llx, %llx) = %lld\n", n, a, b, d, (long long)r);
  R[RAX] = (u64)r;
}

// ---- the start of the process ----
enum { AT_NULL = 0, AT_PHDR = 3, AT_PHENT = 4, AT_PHNUM = 5, AT_PAGESZ = 6, AT_BASE = 7, AT_FLAGS = 8, AT_ENTRY = 9,
       AT_UID = 11, AT_EUID = 12, AT_GID = 13, AT_EGID = 14, AT_PLATFORM = 15, AT_HWCAP = 16, AT_CLKTCK = 17, AT_SECURE = 23,
       AT_RANDOM = 25, AT_EXECFN = 31 };
extern char **environ;
static Cpu cpu;
// A restore maps the snapshot's regions before anything else in this process can allocate: under XNU they were
// placed by the kernel after the first process's start-up allocations, which this process (the same binary) repeats.
enum { SNAP_NREG_AT = 8 + 32 + 128 + 6 * 8 + 16 * 8 + 16 * 16 + 8 + 8 + 4 + 2 + 2 + 4 + 8 * 8 + 8 * 8 };
static void restore_regions(const char *path) {
  int fd = open(path, O_RDONLY); if (fd < 0) die("restore: cannot open %s (%s)", path, strerror(errno));
  u64 n = 0; if (pread(fd, &n, 8, SNAP_NREG_AT) != 8 || n > 512) die("restore: %s is no pisetta snapshot", path);
  if (pread(fd, reg, 16 * n, SNAP_NREG_AT + 8) != (ssize_t)(16 * n)) die("restore: the snapshot is cut short");
  close(fd); nreg = (unsigned)n;
  for (unsigned i = 0; i < nreg; i++)
    if (map_at(reg[i].a, reg[i].n, PROT_READ | PROT_WRITE, 0) < 0) die("restore: 0x%llx+0x%llx is taken in this process", reg[i].a, reg[i].n);
}
int main(int argc, char **argv) {
  if (getenv("PISETTA_RESTORE")) restore_regions(getenv("PISETTA_RESTORE"));
  const char *t = getenv("PISETTA_TRACE"); trace = t ? atoi(t) : 0;
  const ModuleDef *m = &rt_modules[0];
  if (rt_module_count != 1) die("a Linux program is one statically linked ELF");
  u64 lo = m->base & ~0xFFFull, hi = (m->base + m->size + 0xFFFF) & ~0xFFFFull;
  // a hint first (XNU gives the address when it is free); MAP_FIXED only if not, as XNU guards fixed maps over holes
  void *p = mmap((void *)GP(lo), hi - lo, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (p != (void *)GP(lo)) { if (p != MAP_FAILED) munmap(p, hi - lo);
    p = mmap((void *)GP(lo), hi - lo, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0); }
  if (p != (void *)GP(lo)) die("cannot map the program at 0x%llx-0x%llx (%s)", lo, hi, strerror(errno));
  u64 flen = (u64)(pisetta_elf_end - pisetta_elf);
  for (unsigned i = 0; i < m->section_count; i++) {
    const ModuleSection *s = &m->sections[i];
    if (s->off + s->len > flen) die("segment %u lies outside the embedded file", i);
    // as Linux maps it: whole file pages, from the segment's first page to the page its file part ends in; then
    // zeroes from the end of the file part on when the segment has a bss (padzero)
    u64 head = s->va & 0xFFF, pstart = s->va - head, pend = (s->va + s->len + 0xFFF) & ~0xFFFull;
    u64 from = s->off - head, n = pend - pstart; if (from + n > flen) n = flen - from;
    memcpy((void *)GP(pstart), pisetta_elf + from, n);
    if (s->vsize > s->len) memset((void *)GP(s->va + s->len), 0, pend - (s->va + s->len));
  }
  if (M32(m->base) != 0x464C457F) die("the ELF header is not in the first segment");
  brk_cur = hi;
  { struct utsname u; uname(&u); arena_lo = arena_cur = strcmp(u.sysname, "Darwin") ? ((hi + 0xFFFFF) & ~0xFFFFFull) + 0x100000 : 0; }
  if (getenv("PISETTA_ARENA")) arena_lo = arena_cur = strtoull(getenv("PISETTA_ARENA"), 0, 16);   // 0: the kernel picks
  snap_path = getenv("PISETTA_SNAP");
  const char *restore = getenv("PISETTA_RESTORE");
  if (restore) {
    FILE *f = fopen(restore, "rb"); if (!f) die("restore: cannot open %s (%s)", restore, strerror(errno));
    char magic[8], name[33] = {0}, from[129] = {0}, now[128];
    rd(f, magic, 8); if (memcmp(magic, "PSNAP1", 6)) die("restore: %s is no pisetta snapshot", restore);
    rd(f, name, 32); rd(f, from, 128);
    if (strcmp(name, m->name)) die("restore: the snapshot is of %s, this is %s", name, m->name);
    Cpu *c = &cpu; u64 next = rd64(f); brk_cur = rd64(f); (void)rd64(f); (void)rd64(f); stack_lo = rd64(f); stack_hi = rd64(f);   // the arena: this kernel's

    rd(f, c->r, sizeof c->r); rd(f, c->x, sizeof c->x); c->fs_base = rd64(f); c->gs_base = rd64(f);
    rd(f, &c->mxcsr, 4); rd(f, &c->fcw, 2); rd(f, &c->fsw, 2); rd(f, &c->ftop, 4);
    for (int i = 0; i < 8; i++) { double d; rd(f, &d, 8); c->st[i] = d; }
    rd(f, c->mm, sizeof c->mm);
    if (rd64(f) != nreg) die("restore: the snapshot changed under me");
    fseek(f, 16 * nreg, SEEK_CUR);   // the regions: mapped first thing (restore_regions)
    u64 chunks = rd64(f), bytes = 0;
    for (u64 i = 0; i < chunks; i++) { u64 a = rd64(f), n = rd64(f); rd(f, (void *)GP(a), n); bytes += n; }
    fclose(f);
    where(now, sizeof now);
    fprintf(stderr, "pisetta: %s teleported: snapshot taken on %s, resumed on %s at pc 0x%llx (%llu KiB of guest state)\n", name, from, now, next, bytes >> 10);
    rt_syscall(c, next);   // the read the snapshot was taken in, done here
    run(c, next);
  }
  // the first stack: strings at the top, then argc, argv, 0, envp, 0, auxv
  Cpu *c = &cpu;
  u64 size = m->stack_reserve ? m->stack_reserve : 8 << 20;
  s64 stk = guest_mmap_anon(size, PROT_READ | PROT_WRITE);
  if (stk < 0) die("no memory for the stack");
  stack_lo = (u64)stk; stack_hi = stack_lo + size;
  u64 sp = stack_hi;
  #define STR(s) (sp -= strlen(s) + 1, memcpy((void *)GP(sp), (s), strlen(s) + 1), sp)
  int envc = 0; while (environ[envc]) envc++;
  u64 *args = calloc((size_t)argc + (size_t)envc + 1, 8), *envs = args + argc;
  for (int i = 0; i < argc; i++) args[i] = STR(argv[i]);
  for (int i = 0; i < envc; i++) envs[i] = STR(environ[i]);
  u64 platform = STR("x86_64"), execfn = STR(argv[0]);
  sp -= 16; u64 random = sp; fill_random((void *)GP(random), 16);
  u64 aux[][2] = { { AT_PHDR, m->base + M64(m->base + 32) }, { AT_PHENT, M16(m->base + 54) }, { AT_PHNUM, M16(m->base + 56) },
    { AT_PAGESZ, 4096 }, { AT_BASE, 0 }, { AT_FLAGS, 0 }, { AT_ENTRY, m->entry }, { AT_UID, 0 }, { AT_EUID, 0 }, { AT_GID, 0 },
    { AT_EGID, 0 }, { AT_PLATFORM, platform }, { AT_HWCAP, 0x178BFBFF }, { AT_CLKTCK, 100 }, { AT_SECURE, 0 },
    { AT_RANDOM, random }, { AT_EXECFN, execfn }, { AT_NULL, 0 } };
  unsigned words = 1 + (unsigned)argc + 1 + (unsigned)envc + 1 + 2 * (sizeof aux / sizeof aux[0]);
  sp = (sp - 8ull * words) & ~15ull;
  u64 at = sp;
  #define WORD(v) (M64(at) = (v), at += 8)
  WORD((u64)argc); for (int i = 0; i < argc; i++) WORD(args[i]); WORD(0);
  for (int i = 0; i < envc; i++) WORD(envs[i]); WORD(0);
  for (unsigned i = 0; i < sizeof aux / sizeof aux[0]; i++) { WORD(aux[i][0]); WORD(aux[i][1]); }
  free(args);
  R[RSP] = sp; c->mxcsr = 0x1F80; c->fcw = 0x037F;
  if (trace) fprintf(stderr, "pisetta: %s mapped at 0x%llx-0x%llx, entry 0x%llx, %u lifted functions\n", m->name, lo, hi, m->entry, fn_count);
  run(c, m->entry);
}
