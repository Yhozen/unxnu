// SPDX-License-Identifier: BSD-2-Clause
// Copyright 2026 Gabriel Perez
// Signals for an x86-64 Mach-O on XNU: handlers, SA_SIGINFO, siglongjmp, EINTR, SIGCHLD, xmm preserved.
#include <stdio.h>
#include <signal.h>
#include <setjmp.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>
#include <sys/wait.h>

static volatile sig_atomic_t got_usr1, got_alrm, got_chld, info_pid;
static sigjmp_buf jb;

static void on_usr1(int s) { got_usr1 = s; volatile double x = 0; for (int i = 0; i < 100; i++) x += i * 1.5; (void)x; }
static void on_alrm(int s) { got_alrm++; }
static void on_chld(int s, siginfo_t *si, void *uc) { got_chld = s; info_pid = si->si_pid; }
static void on_int(int s) { siglongjmp(jb, s); }

int main(void)
{
	struct sigaction sa = { 0 };
	sa.sa_handler = on_usr1; sigaction(SIGUSR1, &sa, 0);
	sa.sa_handler = on_alrm; sigaction(SIGALRM, &sa, 0);
	sa.sa_handler = on_int; sigaction(SIGINT, &sa, 0);
	sa.sa_sigaction = on_chld; sa.sa_flags = SA_SIGINFO; sigaction(SIGCHLD, &sa, 0);

	volatile double keep = 3.25;
	kill(getpid(), SIGUSR1);
	printf("1. SIGUSR1 handler ran: %s (sig %d), double across handler: %g\n", got_usr1 == SIGUSR1 ? "yes" : "NO", got_usr1, keep);

	alarm(1);
	int r = pause();
	printf("2. pause() interrupted by SIGALRM: r=%d errno=%s, handler count %d\n", r, strerror(errno), got_alrm);

	int s = sigsetjmp(jb, 1);
	if (s == 0) { raise(SIGINT); printf("NOT REACHED\n"); }
	printf("3. siglongjmp out of SIGINT handler: returned %d\n", s);
	sigset_t cur; sigprocmask(SIG_BLOCK, 0, &cur);
	printf("   SIGINT unblocked again after siglongjmp: %s\n", sigismember(&cur, SIGINT) ? "NO" : "yes");

	pid_t c = fork();
	if (c == 0) _exit(9);
	int st; while (waitpid(c, &st, 0) < 0 && errno == EINTR);
	printf("4. SIGCHLD with SA_SIGINFO: sig=%d si_pid=%d (child %d) exit=%d\n", got_chld, info_pid, c, WEXITSTATUS(st));
	sa.sa_handler = SIG_DFL; sa.sa_flags = 0; sigaction(SIGTERM, &sa, 0);
	c = fork();
	if (c == 0) { for (;;) pause(); }
	kill(c, SIGTERM); while (waitpid(c, &st, 0) < 0 && errno == EINTR);
	printf("5. default action: child killed by signal %d (%s)\n", WTERMSIG(st), strsignal(WTERMSIG(st)));
	return 0;
}
