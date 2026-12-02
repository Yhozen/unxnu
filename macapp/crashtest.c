/* SPDX-License-Identifier: MIT
 * crashtest: checks crash.h's report (a NULL+0x40 store two frames down). */
#include "crash.h"
__attribute__((noinline)) static void inner(volatile int *p) { p[16] = 1; }
__attribute__((noinline)) static void outer(volatile int *p) { inner(p); __asm__ volatile(""); }
int main(int argc, char **argv) { (void)argv; crash_install("crashtest"); outer(argc > 5 ? (int *)&argc : (int *)0); return 0; }
