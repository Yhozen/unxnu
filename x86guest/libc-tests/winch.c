// SPDX-License-Identifier: BSD-2-Clause
// Copyright 2026 Gabriel Perez
// SIGWINCH and the console winsize: prints the size, then every change the host makes.
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <stdlib.h>
#include <fcntl.h>
#include <errno.h>
static volatile sig_atomic_t got;
static void on(int s) { (void)s; got++; }
int main(int argc, char **argv) {
	struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_handler = on; sigaction(SIGWINCH, &sa, 0);
	int fd = open("/dev/tty", O_RDWR);
	printf("pid %d pgrp %d sid %d tcgetpgrp %d /dev/tty %s\n", getpid(), getpgrp(), getsid(0), tcgetpgrp(0), fd >= 0 ? "ok" : strerror(errno));
	struct winsize w; ioctl(0, TIOCGWINSZ, &w); printf("size %dx%d\n", w.ws_col, w.ws_row);
	kill(getpid(), SIGWINCH); printf("self SIGWINCH -> handler ran %d time(s)\n", (int)got);
	int n = argc > 1 ? atoi(argv[1]) : 0;
	for (int i = 0; i < n * 10 && got < 3; i++) usleep(100000);
	ioctl(0, TIOCGWINSZ, &w); printf("after: %d SIGWINCH, size %dx%d\n", (int)got, w.ws_col, w.ws_row);
	return 0;
}
