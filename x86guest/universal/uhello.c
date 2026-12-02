// SPDX-License-Identifier: BSD-2-Clause
// Copyright 2026 Gabriel Perez
// One source, two slices: a universal Mach-O that says which slice the kernel picked.
#include <stdio.h>
#include <unistd.h>
#include <sys/utsname.h>
int main(void)
{
	struct utsname u; uname(&u);
#if defined(__x86_64__)
	const char *slice = "x86_64 slice (kwemu x86 front end)";
#else
	const char *slice = "arm64 slice (kwemu arm64 front end)";
#endif
	unsigned long long h = 1469598103934665603ull;
	for (int i = 0; i < 100000; i++) h = (h ^ (i & 0xff)) * 1099511628211ull;
	printf("pid %d: running the %s; uname -m says %s; fnv1a=%016llx\n", getpid(), slice, u.machine, h);
	return 0;
}
