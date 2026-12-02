// SPDX-License-Identifier: BSD-2-Clause
// Copyright 2026 Gabriel Perez
// A plain C program: musl (x86_64-darwin port) on XNU, run by kwemu's x86 front end.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#include <math.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <errno.h>

static jmp_buf jb;
static int tls_counter = 41;

int main(int argc, char **argv)
{
	struct utsname u;
	uname(&u);
	printf("hello from an x86_64 Mach-O built against musl, on %s %s (%s)\n", u.sysname, u.release, u.machine);
	printf("argv[0]=%s argc=%d HOME=%s\n", argv[0], argc, getenv("HOME") ? getenv("HOME") : "(unset)");
	char *p = malloc(1 << 20);
	memset(p, 'x', 1 << 20);
	printf("malloc 1 MiB at %p ok, strlen-ish check %d\n", p, p[12345] == 'x');
	free(p);
	printf("float: pi=%.10f sqrt(2)=%.12g exp(1)=%.15g sin(1)=%.6f\n", M_PI, sqrt(2.0), exp(1.0), sin(1.0));
	volatile long double ld = 1.0L / 3.0L;
	printf("long double 1/3 = %.20Lf\n", ld);
	tls_counter++;
	printf("static var = %d\n", tls_counter);
	if (!setjmp(jb)) { longjmp(jb, 7); } else printf("setjmp/longjmp ok\n");
	struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts);
	printf("time: %lld\n", (long long)ts.tv_sec);
	int fd = open("/tmp/x86test.txt", O_CREAT | O_WRONLY | O_TRUNC, 0644);
	if (fd < 0) printf("open failed errno=%d (%s)\n", errno, strerror(errno));
	else { dprintf(fd, "written by x86\n"); close(fd); }
	FILE *f = fopen("/tmp/x86test.txt", "r"); char line[64] = "";
	if (f) { fgets(line, sizeof line, f); fclose(f); }
	printf("file roundtrip: %s", line);
	if (open("/nonexistent", O_RDONLY) < 0) printf("errno path ok: %s\n", strerror(errno));
	pid_t c = fork();
	if (c == 0) { printf("child pid %d\n", getpid()); fflush(stdout); _exit(3); }
	int st; waitpid(c, &st, 0);
	printf("parent: child %d exited %d\n", c, WEXITSTATUS(st));
	return 0;
}
