/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Gabriel Perez
 * crash.h: on SIGSEGV/SIGBUS/SIGILL/SIGFPE/SIGABRT print where (pc, lr, fault address, a frame-pointer backtrace) to
 * stderr, then die the usual way. Symbolize offline: llvm-symbolizer --obj=BINARY 0xPC 0xLR ... */
#ifndef MAC_CRASH_H
#define MAC_CRASH_H
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static const char *crash_name = "?";
static void crash_handler(int sig, siginfo_t *si, void *ctx)
{
	ucontext_t *uc = ctx;
	char b[2048]; int n = 0;
	struct __darwin_mcontext64 *m = uc->uc_mcontext;
#if defined(__aarch64__)
	unsigned long fp = m->__ss.fp;
	n += snprintf(b + n, sizeof b - n, "%s: crashed: signal %d at pc 0x%lx lr 0x%lx sp 0x%lx fault 0x%lx (esr 0x%x) bt", crash_name, sig,
	    m->__ss.pc, m->__ss.lr, m->__ss.sp, (unsigned long)si->si_addr, m->__es.esr);
	if (sig == SIGILL) {   /* what the CPU saw at pc: a valid instruction here means the fetch, not the code, was wrong */
		const uint32_t *ip = (const uint32_t *)m->__ss.pc;
		n += snprintf(b + n, sizeof b - n, " insn %08x %08x %08x %08x", ip[0], ip[1], ip[2], ip[3]);
	}
#else   /* x86-64 on XNU/wasm: rip in __ss.pc, rsp in __ss.sp, the GPRs in x[] in x86 order (osfmk/wasm/trap.c) */
	unsigned long fp = m->__ss.x[5];
	n += snprintf(b + n, sizeof b - n, "%s: crashed: signal %d at rip 0x%lx rsp 0x%lx rbp 0x%lx fault 0x%lx bt", crash_name, sig,
	    m->__ss.pc, m->__ss.sp, fp, (unsigned long)si->si_addr);
	{   /* all 16 GPRs (x86 order: rax rcx rdx rbx rsp rbp rsi rdi r8..r15) and the top of the faulting frame, to tell a
	     * wrong register (front end / saved state) from a wrong value the app computed */
		n += snprintf(b + n, sizeof b - n, " gpr");
		for (int i = 0; i < 16; i++) n += snprintf(b + n, sizeof b - n, " %lx", (unsigned long)m->__ss.x[i]);
		unsigned long sp = m->__ss.sp;
		if (sp && !(sp & 7) && fp > sp && fp - sp <= 0x200) {
			n += snprintf(b + n, sizeof b - n, " frame");
			for (unsigned long a = sp; a < fp + 0x60 && n < (int)sizeof b - 220; a += 8) n += snprintf(b + n, sizeof b - n, " %lx", *(unsigned long *)a);
		}
	}
#endif
	for (int i = 0; i < 16 && fp && !(fp & 7) && n < (int)sizeof b - 24; i++) {
		unsigned long *f = (unsigned long *)fp;
		n += snprintf(b + n, sizeof b - n, " 0x%lx", f[1]);
		if (f[0] <= fp) break;
		fp = f[0];
	}
	b[n++] = '\n';
	write(2, b, (size_t)n);
	signal(sig, SIG_DFL);
	raise(sig);
}
static void crash_install(const char *name)
{
	crash_name = name;
	static char alt[65536];
	stack_t ss = { .ss_sp = alt, .ss_size = sizeof alt, .ss_flags = 0 };
	sigaltstack(&ss, NULL);
	struct sigaction sa; memset(&sa, 0, sizeof sa);
	sa.sa_sigaction = crash_handler; sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
	int sigs[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGTRAP };
	for (unsigned i = 0; i < sizeof sigs / sizeof *sigs; i++) sigaction(sigs[i], &sa, NULL);
}
#endif
