/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Gabriel Perez
 * sleeptest: how long usleep/poll/nanosleep really take on XNU/wasm. */
#include <poll.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
int main(void)
{
	int ms[] = { 1, 5, 10, 16, 30 };
	for (int i = 0; i < 5; i++) {
		double t = now(); for (int k = 0; k < 10; k++) usleep(ms[i] * 1000); double u = (now() - t) / 10;
		t = now(); for (int k = 0; k < 10; k++) poll(NULL, 0, ms[i]); double p = (now() - t) / 10;
		printf("sleeptest: %2d ms asked: usleep %.2f ms, poll %.2f ms\n", ms[i], u, p);
	}
	return 0;
}
