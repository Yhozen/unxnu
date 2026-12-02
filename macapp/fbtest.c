/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Gabriel Perez
 * fbtest: draws to XNU's /dev/fb0 (an arm64 Mach-O); a gradient, a moving square, and the input it gets. */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>
#include "kwfb.h"

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }

int main(int argc, char **argv)
{
	int frames = argc > 1 ? atoi(argv[1]) : 120;
	int fd = open("/dev/fb0", O_RDWR);
	if (fd < 0) { perror("/dev/fb0"); return 1; }
	struct kwfb_info info;
	if (ioctl(fd, KWFB_INFO, &info) < 0) { perror("KWFB_INFO"); return 1; }
	printf("fbtest: /dev/fb0 is %ux%u\n", info.width, info.height);
	unsigned W = info.width, H = info.height;
	uint32_t *px = malloc(W * H * 4);
	int mx = W / 2, my = H / 2;
	double t0 = now();
	for (int f = 0; f < frames; f++) {
		for (unsigned y = 0; y < H; y++)
			for (unsigned x = 0; x < W; x++)
				px[y * W + x] = ((x * 255 / W) << 16) | ((y * 255 / H) << 8) | (unsigned)(128 + f % 128);
		int sx = (f * 7) % (W - 80), sy = H / 3;
		for (int y = 0; y < 80; y++) for (int x = 0; x < 80; x++) px[(sy + y) * W + sx + x] = 0xffffff;
		for (int y = -6; y <= 6; y++) for (int x = -6; x <= 6; x++)
			if (mx + x >= 0 && mx + x < (int)W && my + y >= 0 && my + y < (int)H) px[(my + y) * W + mx + x] = 0xff2020;
		struct kwfb_present p = { (uint64_t)(uintptr_t)px, W * 4, 0, 0, W, H, 0 };
		if (ioctl(fd, KWFB_PRESENT, &p) < 0) { perror("KWFB_PRESENT"); return 1; }
		struct kwfb_poll q;
		if (ioctl(fd, KWFB_POLL, &q) == 0)
			for (unsigned i = 0; i < q.n; i++) {
				printf("fbtest: event type %u code %u at %d,%d buttons %u\n", q.ev[i].type, q.ev[i].code, q.ev[i].x, q.ev[i].y, q.ev[i].buttons);
				if (q.ev[i].type == KWFB_EV_MOUSE) { mx = q.ev[i].x; my = q.ev[i].y; }
			}
	}
	double dt = now() - t0;
	printf("fbtest: %d full frames in %.2f s (%.1f fps)\n", frames, dt, frames / dt);
	return 0;
}
