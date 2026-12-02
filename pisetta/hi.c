// SPDX-License-Identifier: BSD-2-Clause
// Copyright 2026 Gabriel Perez
// A static x86-64 Linux program (musl): what it believes it runs on, as pisetta lifts it to arm64 on XNU.
#include <cpuid.h>
#include <stdio.h>
#include <string.h>
#include <sys/utsname.h>
#include <unistd.h>
int main(int argc, char **argv) {
  struct utsname u; uname(&u);
  unsigned r[12]; for (unsigned i = 0; i < 3; i++) __cpuid(0x80000002 + i, r[4*i], r[4*i+1], r[4*i+2], r[4*i+3]);
  char brand[49]; memcpy(brand, r, 48); brand[48] = 0;
  double v[4] = {1.5, 2.25, 3.125, 4.0625}, s = 0; for (int i = 0; i < 4; i++) s += v[i] * v[i];   // SSE2
  printf("hello from a lifted x86-64 Linux ELF, argc=%d, pid %d\n", argc, (int)getpid());
  printf("  uname: %s %s %s\n  version: %s\n  cpuid brand: %s\n  sse2 dot: %.6f\n", u.sysname, u.release, u.machine, u.version, brand, s);
  return 0;
}
