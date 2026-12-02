/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Gabriel Perez
 * appkit: see appkit.h and ws.h. */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "crash.h"
#include "appkit.h"
#include "kwfb.h"
#include "ws.h"

static int fd = -1, W, H;
static uint32_t *px;
static uint8_t *sendbuf;
static void (*keyfn)(unsigned);

const char *ak_arch(void)
{
#if defined(__x86_64__)
	return "x86_64";
#else
	return "arm64";
#endif
}

static double st_flush;
static uint32_t tick_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint32_t)(t.tv_sec * 1000 + t.tv_nsec / 1000000); }

static void write_all(const void *p, size_t n)
{
	const uint8_t *b = p;
	while (n) {
		ssize_t k = write(fd, b, n);
		if (k > 0) { b += k; n -= (size_t)k; continue; }
		if (k < 0 && errno == EAGAIN) { struct pollfd q = { fd, POLLOUT, 0 }; poll(&q, 1, 5); continue; }
		if (k < 0 && errno == EINTR) continue;
		exit(0);   /* the desktop went away */
	}
}

static void flush_cb(lv_display_t *d, const lv_area_t *a, uint8_t *map)
{
	(void)map;
	uint32_t w = a->x2 - a->x1 + 1, h = a->y2 - a->y1 + 1;
	struct ws_hdr hd = { WS_DAMAGE, sizeof(struct ws_damage) + w * h * 4 };
	struct ws_damage dm = { a->x1, a->y1, w, h };
	uint8_t *o = sendbuf;
	memcpy(o, &hd, sizeof hd); o += sizeof hd; memcpy(o, &dm, sizeof dm); o += sizeof dm;
	for (uint32_t y = 0; y < h; y++, o += w * 4) memcpy(o, px + (a->y1 + y) * W + a->x1, w * 4);
	double t = tick_ms();
	write_all(sendbuf, (size_t)(o - sendbuf));
	st_flush += tick_ms() - t;
	lv_display_flush_ready(d);
}

static struct kwfb_event q[512];
static unsigned qh, qt;
static int32_t mx, my; static int mdown;
static void ptr_read(lv_indev_t *in, lv_indev_data_t *d)
{
	(void)in;
	if (qt != qh) { struct kwfb_event e = q[qt++ % 512]; mx = e.x; my = e.y; mdown = e.buttons & 1; }
	d->point.x = mx; d->point.y = my;
	d->state = mdown ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
	d->continue_reading = qt != qh;
}

static uint8_t inbuf[64 * 1024]; static size_t inn;
static void pump(void)
{
	for (;;) {
		ssize_t k = read(fd, inbuf + inn, sizeof inbuf - inn);
		if (k == 0) exit(0);
		if (k < 0) break;
		inn += (size_t)k;
	}
	size_t off = 0;
	while (inn - off >= sizeof(struct ws_hdr)) {
		struct ws_hdr hd; memcpy(&hd, inbuf + off, sizeof hd);
		if (inn - off < sizeof hd + hd.len) break;
		const uint8_t *body = inbuf + off + sizeof hd;
		if (hd.type == WS_QUIT) exit(0);
		if (hd.type == WS_EVENT && hd.len >= sizeof(struct kwfb_event)) {
			struct kwfb_event e; memcpy(&e, body, sizeof e);
			if (e.type == KWFB_EV_MOUSE && qh - qt < 512) q[qh++ % 512] = e;
			else if (e.type == KWFB_EV_KEY_DOWN && keyfn) keyfn(e.code);
		}
		off += sizeof hd + hd.len;
	}
	memmove(inbuf, inbuf + off, inn - off); inn -= off;
}

lv_obj_t *ak_start(const char *title, int w, int h, unsigned flags)
{
	const char *s = getenv("WS_FD");
	if (!s) { fprintf(stderr, "%s: a desktop app; launch it from the desktop (Dock or Finder)\n", title); exit(1); }
	fd = atoi(s); W = w; H = h; crash_install(title);
	fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
	px = calloc((size_t)w * h, 4);
	sendbuf = malloc(sizeof(struct ws_hdr) + sizeof(struct ws_damage) + (size_t)w * h * 4);
	struct ws_hdr hd = { WS_HELLO, sizeof(struct ws_hello) };
	struct ws_hello he = { (uint32_t)w, (uint32_t)h, flags, { 0 } };
	snprintf(he.title, sizeof he.title, "%s", title);
	write_all(&hd, sizeof hd); write_all(&he, sizeof he);
	lv_init();
	lv_tick_set_cb(tick_ms);
	lv_display_t *d = lv_display_create(w, h);
	lv_display_set_color_format(d, LV_COLOR_FORMAT_XRGB8888);
	lv_display_set_buffers(d, px, NULL, (uint32_t)w * h * 4, LV_DISPLAY_RENDER_MODE_DIRECT);
	lv_display_set_flush_cb(d, flush_cb);
	lv_indev_t *in = lv_indev_create();
	lv_indev_set_type(in, LV_INDEV_TYPE_POINTER);
	lv_indev_set_read_cb(in, ptr_read);
	lv_obj_t *scr = lv_screen_active();
	lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
	return scr;
}

void ak_on_key(void (*fn)(unsigned)) { keyfn = fn; }

void ak_main(void)
{
	int stats = getenv("AK_STATS") != NULL;
	double t0 = tick_ms(), lv = 0, sl = 0; int n = 0;
	for (;;) {
		pump();
		double a = tick_ms();
		uint32_t next = lv_timer_handler();
		double b = tick_ms();
		if (next > 10) next = 10;
		if (qt == qh) { struct pollfd p = { fd, POLLIN, 0 }; poll(&p, 1, (int)next); }
		if (stats) {
			lv += b - a; sl += tick_ms() - b; n++;
			if (tick_ms() - t0 > 3000) {
				fprintf(stderr, "%s: %d loops in %.0f ms: lvgl %.0f ms (of it flush/send %.0f ms), wait %.0f ms\n", ak_arch(), n, tick_ms() - t0, lv, st_flush, sl);
				t0 = tick_ms(); lv = sl = st_flush = 0; n = 0;
			}
		}
	}
}
