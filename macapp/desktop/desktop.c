/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Gabriel Perez
 *
 * desktop: a Mac-style desktop for XNU/wasm, an arm64 Mach-O drawn with LVGL (MIT) on /dev/fb0 (kwfb).
 * Everything it shows is read from the XNU it runs on: the clock (gettimeofday), About (sysctl kern.* / hw.*),
 * Activity Monitor (sysctl KERN_PROC_ALL, vm.page_free_count), Finder (the real file system), Terminal (zsh on a
 * pty, forked by this process). No Apple framework or binary: musl (darwin port), LVGL, and this file.
 *
 * It is also the window server: apps are their own processes, launched from /Applications/NAME.app (Calculator is a
 * universal arm64 + x86_64 Mach-O, Life an x86_64-only one), drawing through a socketpair (ws.h, appkit.c).
 *
 *   desktop [--open about,activity,finder,terminal,sketch,calculator,life]
 */
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "lvgl.h"
#include "kwfb.h"
#include "crash.h"
#include "ws.h"

int sysctl(int *name, unsigned namelen, void *old, size_t *oldlen, void *new_, size_t newlen);
int sysctlbyname(const char *name, void *old, size_t *oldlen, void *new_, size_t newlen);
int openpty(int *amaster, int *aslave, char *name, const void *termp, const void *winp);

/* ---------------------------------------------------------------- display and input (kwfb) */
static int fbfd;
static unsigned W, H;
static uint32_t *fbbuf;

static uint32_t tick_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint32_t)(t.tv_sec * 1000 + t.tv_nsec / 1000000); }

static void flush_cb(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
	(void)px;
	struct kwfb_present p = { (uint64_t)(uintptr_t)(fbbuf + a->y1 * W + a->x1), W * 4, (uint32_t)a->x1, (uint32_t)a->y1,
		(uint32_t)(a->x2 - a->x1 + 1), (uint32_t)(a->y2 - a->y1 + 1), 0 };
	ioctl(fbfd, KWFB_PRESENT, &p);
	lv_display_flush_ready(d);
}

static struct kwfb_event mq[1024];
static unsigned mq_h, mq_t;
static int32_t ptr_x = 512, ptr_y = 320;
static int ptr_down;
static void on_key(unsigned code);
static void on_keyup(unsigned code);
static void focus_at(int x, int y);

static void pump_input(void)
{
	struct kwfb_poll p;
	for (;;) {
		if (ioctl(fbfd, KWFB_POLL, &p) < 0 || p.n == 0) return;
		for (unsigned i = 0; i < p.n; i++) {
			struct kwfb_event *e = &p.ev[i];
			if (e->type == KWFB_EV_MOUSE && mq_h - mq_t < 1024) mq[mq_h++ % 1024] = *e;
			else if (e->type == KWFB_EV_KEY_DOWN) on_key(e->code);
			else if (e->type == KWFB_EV_KEY_UP) on_keyup(e->code);
		}
		if (p.n < KWFB_POLL_MAX) return;
	}
}

static void ptr_read(lv_indev_t *in, lv_indev_data_t *d)
{
	(void)in;
	if (mq_t != mq_h) {
		struct kwfb_event e = mq[mq_t++ % 1024];
		int down = e.buttons & 1;
		ptr_x = e.x < 0 ? 0 : e.x >= (int)W ? (int)W - 1 : e.x;
		ptr_y = e.y < 0 ? 0 : e.y >= (int)H ? (int)H - 1 : e.y;
		if (down && !ptr_down) focus_at(ptr_x, ptr_y);
		ptr_down = down;
	}
	d->point.x = ptr_x; d->point.y = ptr_y;
	d->state = ptr_down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
	d->continue_reading = mq_t != mq_h;
}

/* ---------------------------------------------------------------- helpers */
#define C(hex) lv_color_hex(hex)
/* Inter (OFL) and JetBrains Mono (OFL), converted with lv_font_conv (macapp/fonts); LVGL's symbols fall back to Montserrat */
LV_FONT_DECLARE(inter_12) LV_FONT_DECLARE(inter_14) LV_FONT_DECLARE(inter_16) LV_FONT_DECLARE(inter_20)
LV_FONT_DECLARE(inter_28) LV_FONT_DECLARE(inter_48) LV_FONT_DECLARE(jbmono_13)
static const lv_font_t *F12 = &inter_12, *F14 = &inter_14, *F16 = &inter_16, *F20 = &inter_20, *F28 = &inter_28, *F48 = &inter_48;

static lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color, lv_opa_t opa, int radius)
{
	lv_obj_t *o = lv_obj_create(parent);
	lv_obj_remove_style_all(o);
	lv_obj_set_pos(o, x, y); lv_obj_set_size(o, w, h);
	lv_obj_set_style_bg_color(o, C(color), 0); lv_obj_set_style_bg_opa(o, opa, 0);
	lv_obj_set_style_radius(o, radius, 0);
	lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
	return o;
}

static lv_obj_t *text(lv_obj_t *parent, const char *s, const lv_font_t *f, uint32_t color)
{
	lv_obj_t *l = lv_label_create(parent);
	lv_label_set_text(l, s);
	lv_obj_set_style_text_font(l, f, 0); lv_obj_set_style_text_color(l, C(color), 0);
	return l;
}

static void str_sysctl(const char *name, char *buf, size_t n)
{
	size_t len = n - 1;
	if (sysctlbyname(name, buf, &len, NULL, 0) < 0) len = 0;
	buf[len < n ? len : n - 1] = 0;
}

static long long num_sysctl(const char *name)
{
	unsigned char b[8] = { 0 };
	size_t len = sizeof(b);
	if (sysctlbyname(name, b, &len, NULL, 0) < 0) return -1;
	if (len == 4) { int32_t v; memcpy(&v, b, 4); return v; }
	long long v; memcpy(&v, b, 8); return v;
}

/* ---------------------------------------------------------------- wallpaper: a dusk of soft waves, computed */
static uint32_t lerp3(uint32_t a, uint32_t b, float t)
{
	if (t < 0) t = 0; if (t > 1) t = 1;
	int r = ((a >> 16) & 255) + (int)((((int)(b >> 16) & 255) - ((int)(a >> 16) & 255)) * t);
	int g = ((a >> 8) & 255) + (int)((((int)(b >> 8) & 255) - ((int)(a >> 8) & 255)) * t);
	int bl = (a & 255) + (int)((((int)b & 255) - ((int)a & 255)) * t);
	return (uint32_t)(0xff000000u | (r << 16) | (g << 8) | bl);
}

static lv_image_dsc_t wall_dsc;
static void make_wallpaper(void)
{
	uint32_t *px = malloc(W * H * 4);
	static const uint32_t layer[] = { 0x3b2c85, 0x6a3fb0, 0xa94bb5, 0xdc6097, 0xf3876f, 0xf9b46b };
	enum { NL = 6 };
	float *edge = malloc(sizeof(float) * W * NL);
	for (unsigned x = 0; x < W; x++)
		for (int k = 0; k < NL; k++) {
			float fx = (float)x / W;
			edge[x * NL + k] = H * (0.30f + 0.11f * k) + H * (0.055f + 0.01f * k) * sinf(fx * (2.3f + 0.7f * k) * 3.14159f + k * 1.7f)
				+ H * 0.025f * sinf(fx * 11.0f + k * 0.9f);
		}
	for (unsigned y = 0; y < H; y++)
		for (unsigned x = 0; x < W; x++) {
			float fy = (float)y / H;
			uint32_t c = lerp3(0x0d1440, 0x2a2370, fy * 1.8f);
			for (int k = 0; k < NL; k++) {
				float e = edge[x * NL + k], d = (float)y - e;
				if (d > -18) {
					float t = d < 18 ? (d + 18) / 36 : 1;                 /* a soft edge */
					uint32_t lc = lerp3(layer[k], lerp3(layer[k], 0x000000, 0.35f), (y - e) / (H * 0.25f));
					c = lerp3(c, lc, t * t * (3 - 2 * t));
					if (d > -2 && d < 10) c = lerp3(c, 0xffffff, 0.10f * (1 - (d + 2) / 12) * (0.6f + 0.4f * k / NL));   /* rim light */
				}
			}
			float gx = ((float)x - W * 0.72f) / W, gy = ((float)y - H * 0.22f) / H;  /* a glow */
			float glow = expf(-(gx * gx + gy * gy) * 9.0f) * 0.35f;
			c = lerp3(c, 0xffd9c2, glow);
			/* ordered dither (4x4 Bayer, +0/1 level): no banding in the long gradients */
			static const int8_t bayer[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
			int dv = bayer[(y & 3) * 4 + (x & 3)] > 7 ? 1 : 0;
			uint32_t r = ((c >> 16) & 255) + dv, g = ((c >> 8) & 255) + dv, bl = (c & 255) + dv;
			px[y * W + x] = (r > 255 ? 255 : r) << 16 | (g > 255 ? 255 : g) << 8 | (bl > 255 ? 255 : bl);
		}
	free(edge);
	wall_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
	wall_dsc.header.cf = LV_COLOR_FORMAT_XRGB8888;
	wall_dsc.header.w = W; wall_dsc.header.h = H; wall_dsc.header.stride = W * 4;
	wall_dsc.data_size = W * H * 4; wall_dsc.data = (const uint8_t *)px;
}

/* ---------------------------------------------------------------- windows */
typedef struct win {
	const char *name;
	lv_obj_t *obj, *title, *body, *dot;
	int x, y, w, h, zoomed, dark;
	void (*on_open)(struct win *);
	void (*on_key)(struct win *, unsigned);
	void (*on_keyup)(struct win *, unsigned);   /* apps only: key releases and modifier keys (games) */
	void (*on_close)(struct win *);
	void *ud;
	int anim;   /* the running open/close/minimize animation, if any */
} win_t;
static lv_obj_t *layer, *menu_app, *clock_l, *menus_l[5], *menu_logo;
static win_t *focused;
enum { WIN_MAX = 32 };
static win_t *wins[WIN_MAX];
static int nwins;

static void set_focus(win_t *w)
{
	focused = w;
	if (w) lv_obj_move_foreground(w->obj);
	lv_label_set_text(menu_app, w ? w->name : "Desktop");
	lv_obj_update_layout(menu_app);
	for (int i = 0, x = 38 + lv_obj_get_width(menu_app) + 22; i < 5 && menus_l[i]; i++) {
		lv_obj_set_x(menus_l[i], x);
		lv_obj_update_layout(menus_l[i]);
		x += lv_obj_get_width(menus_l[i]) + 20;
	}
	for (int i = 0; i < nwins; i++)
		lv_obj_set_style_shadow_opa(wins[i]->obj, wins[i] == w ? LV_OPA_50 : LV_OPA_30, 0);
}

static void focus_at(int x, int y)
{
	for (int i = (int)lv_obj_get_child_count(layer) - 1; i >= 0; i--) {
		lv_obj_t *o = lv_obj_get_child(layer, i);
		if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) continue;
		lv_area_t a; lv_obj_get_coords(o, &a);
		if (x >= a.x1 && x <= a.x2 && y >= a.y1 && y <= a.y2) {
			for (int k = 0; k < nwins; k++) if (wins[k]->obj == o && focused != wins[k]) set_focus(wins[k]);
			return;
		}
	}
}

static void reap(void);
static int nc_on; static void nc_toggle(void);
static void anim_y(void *o, int32_t v) { lv_obj_set_y(o, v); }
/* window animations: open (grow + fade in from 90%), close (shrink + fade out), minimize (shrink into the Dock).
 * Each frame sets transform/opa styles on the window; LVGL renders it through a layer only while they are set. */
enum { AN_OPEN = 1, AN_CLOSE, AN_MIN };
static void win_anim_step(void *var, int32_t v)   /* v: 0..1024 */
{
	win_t *w = var; lv_obj_t *o = w->obj;
	int32_t t = w->anim == AN_OPEN ? v : 1024 - v;   /* 1024 = fully shown */
	int32_t ww = lv_obj_get_width(o), hh = lv_obj_get_height(o);
	lv_obj_set_style_transform_pivot_x(o, ww / 2, 0); lv_obj_set_style_transform_pivot_y(o, hh / 2, 0);
	if (w->anim == AN_MIN) {
		int32_t dx = (w->dot ? lv_obj_get_x(lv_obj_get_parent(w->dot)) + lv_obj_get_x(w->dot) : (int32_t)W / 2) - (lv_obj_get_x(o) + ww / 2);
		int32_t dy = (int32_t)H - 40 - (lv_obj_get_y(o) + hh / 2);
		lv_obj_set_style_transform_scale(o, 26 + 230 * t / 1024, 0);
		lv_obj_set_style_translate_x(o, dx * (1024 - t) / 1024, 0); lv_obj_set_style_translate_y(o, dy * (1024 - t) / 1024, 0);
		lv_obj_set_style_opa(o, (lv_opa_t)(60 + 195 * t / 1024), 0);
	} else {
		lv_obj_set_style_transform_scale(o, 230 + 26 * t / 1024, 0);
		lv_obj_set_style_opa(o, (lv_opa_t)(255 * t / 1024), 0);
	}
}
static void win_anim_clear(lv_obj_t *o)
{
	lv_obj_set_style_transform_scale(o, 256, 0); lv_obj_set_style_opa(o, LV_OPA_COVER, 0);
	lv_obj_set_style_translate_x(o, 0, 0); lv_obj_set_style_translate_y(o, 0, 0);
}
static void win_anim_done(lv_anim_t *a)
{
	win_t *w = a->var; int kind = w->anim; w->anim = 0;
	void (*done)(win_t *) = (void (*)(win_t *))lv_anim_get_user_data(a);
	if (kind != AN_OPEN) lv_obj_add_flag(w->obj, LV_OBJ_FLAG_HIDDEN);
	win_anim_clear(w->obj);
	if (done) done(w);
}
static void win_anim(win_t *w, int kind, uint32_t ms, void (*done)(win_t *))
{
	if (w->anim) lv_anim_delete(w, win_anim_step);
	w->anim = kind;
	lv_anim_t a; lv_anim_init(&a);
	lv_anim_set_var(&a, w); lv_anim_set_exec_cb(&a, win_anim_step);
	lv_anim_set_values(&a, 0, 1024); lv_anim_set_duration(&a, ms);
	lv_anim_set_path_cb(&a, kind == AN_OPEN ? lv_anim_path_ease_out : lv_anim_path_ease_in);
	lv_anim_set_user_data(&a, (void *)done); lv_anim_set_completed_cb(&a, win_anim_done);
	win_anim_step(w, 0);
	lv_anim_start(&a);
}

static void win_open(win_t *w)
{
	int was_hidden = lv_obj_has_flag(w->obj, LV_OBJ_FLAG_HIDDEN) || w->anim == AN_CLOSE || w->anim == AN_MIN;
	lv_obj_remove_flag(w->obj, LV_OBJ_FLAG_HIDDEN);
	if (w->dot) lv_obj_remove_flag(w->dot, LV_OBJ_FLAG_HIDDEN);
	set_focus(w);
	if (was_hidden) {
		int reopen = w->anim == AN_CLOSE || w->anim == AN_MIN;
		win_anim(w, AN_OPEN, 200, NULL);
		if (!reopen && w->on_open) w->on_open(w);
	}
}

static void win_close(win_t *w)
{
	if (w->on_close) { w->on_close(w); return; }
	if (w->dot) lv_obj_add_flag(w->dot, LV_OBJ_FLAG_HIDDEN);
	set_focus(NULL); win_anim(w, AN_CLOSE, 160, NULL);
}
static void win_min(win_t *w) { set_focus(NULL); win_anim(w, AN_MIN, 300, NULL); }
static void close_cb(lv_event_t *e) { win_close(lv_event_get_user_data(e)); }
static void min_cb(lv_event_t *e) { win_min(lv_event_get_user_data(e)); }
static void win_zoom(win_t *w);
static void zoom_cb(lv_event_t *e) { win_zoom(lv_event_get_user_data(e)); }
static void win_zoom(win_t *w)
{
	if (w->dark == 2) return;   /* fixed-size */
	w->zoomed = !w->zoomed;
	if (w->zoomed) { lv_obj_set_pos(w->obj, 8, 34); lv_obj_set_size(w->obj, W - 16, H - 34 - 84); }
	else { lv_obj_set_pos(w->obj, w->x, w->y); lv_obj_set_size(w->obj, w->w, w->h); }
	lv_obj_set_size(w->body, lv_obj_get_style_width(w->obj, 0), lv_obj_get_style_height(w->obj, 0) - 30);
	lv_obj_set_width(w->title, lv_obj_get_style_width(w->obj, 0));
}

static void drag_cb(lv_event_t *e)
{
	win_t *w = lv_event_get_user_data(e);
	lv_point_t v; lv_indev_get_vect(lv_indev_active(), &v);
	if (w->zoomed) return;
	int x = lv_obj_get_x(w->obj) + v.x, y = lv_obj_get_y(w->obj) + v.y;
	if (y < 26) y = 26;
	if (y > (int)H - 60) y = H - 60;
	lv_obj_set_pos(w->obj, x, y);
	w->x = x; w->y = y;
}

static win_t *window(const char *name, int x, int y, int w, int h, int dark)
{
	win_t *wn = calloc(1, sizeof(*wn));
	wn->name = name; wn->x = x; wn->y = y; wn->w = w; wn->h = h; wn->dark = dark;
	lv_obj_t *o = box(layer, x, y, w, h, dark ? 0x1e1e20 : 0xf6f5f8, LV_OPA_COVER, 11);
	lv_obj_set_style_border_width(o, 1, 0);
	lv_obj_set_style_border_color(o, dark ? C(0x48484c) : C(0xc8c6cc), 0);
	lv_obj_set_style_shadow_width(o, 34, 0); lv_obj_set_style_shadow_offset_y(o, 10, 0);
	lv_obj_set_style_shadow_color(o, C(0x000000), 0); lv_obj_set_style_shadow_opa(o, LV_OPA_30, 0);
	wn->obj = o;
	lv_obj_t *t = box(o, 0, 0, w, 30, dark ? 0x2a2a2d : 0xe9e7ec, LV_OPA_COVER, 11);
	lv_obj_set_style_border_side(t, LV_BORDER_SIDE_BOTTOM, 0);
	lv_obj_set_style_border_width(t, 1, 0); lv_obj_set_style_border_color(t, dark ? C(0x3a3a3e) : C(0xd3d1d7), 0);
	lv_obj_add_event_cb(t, drag_cb, LV_EVENT_PRESSING, wn);
	wn->title = t;
	static const uint32_t light[] = { 0xff5f57, 0xfebc2e, 0x28c840 };
	lv_event_cb_t cbs[] = { close_cb, min_cb, zoom_cb };
	for (int i = 0; i < 3; i++) {
		lv_obj_t *b = box(t, 12 + i * 20, 9, 12, 12, light[i], LV_OPA_COVER, LV_RADIUS_CIRCLE);
		lv_obj_set_style_border_width(b, 1, 0); lv_obj_set_style_border_color(b, C(0x000000), 0); lv_obj_set_style_border_opa(b, 30, 0);
		lv_obj_set_ext_click_area(b, 4);
		lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
		lv_obj_add_event_cb(b, cbs[i], LV_EVENT_CLICKED, wn);
	}
	lv_obj_t *tl = text(t, name, F14, dark ? 0xc9c9ce : 0x3c3b40);
	lv_obj_align(tl, LV_ALIGN_CENTER, 0, 0);
	wn->body = box(o, 0, 30, w, h - 30, 0, LV_OPA_TRANSP, 0);
	lv_obj_remove_flag(wn->body, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
	wins[nwins++] = wn;
	return wn;
}

/* ---------------------------------------------------------------- About */
static void about_build(win_t *w)
{
	lv_obj_t *b = w->body;
	lv_obj_t *badge = box(b, 26, 34, 104, 104, 0x5b3fd0, LV_OPA_COVER, LV_RADIUS_CIRCLE);
	lv_obj_set_style_bg_grad_color(badge, C(0xf08a6c), 0); lv_obj_set_style_bg_grad_dir(badge, LV_GRAD_DIR_VER, 0);
	lv_obj_set_style_shadow_width(badge, 18, 0); lv_obj_set_style_shadow_opa(badge, LV_OPA_30, 0); lv_obj_set_style_shadow_offset_y(badge, 5, 0);
	lv_obj_t *bl = text(badge, "XNU", F28, 0xffffff); lv_obj_center(bl);
	char ostype[32], rel[32], ver[256], mach[32], host[64];
	str_sysctl("kern.ostype", ostype, sizeof ostype); str_sysctl("kern.osrelease", rel, sizeof rel);
	str_sysctl("kern.version", ver, sizeof ver); str_sysctl("hw.machine", mach, sizeof mach);
	str_sysctl("kern.hostname", host, sizeof host);
	const char *x = strstr(ver, "xnu-"); char xnu[48] = "xnu";
	if (x) { size_t n = strcspn(x, "~/ "); snprintf(xnu, sizeof xnu, "%.*s", (int)n, x); }
	lv_obj_t *t = text(b, ostype, F28, 0x1d1d1f); lv_obj_set_pos(t, 158, 22);
	char line[160];
	snprintf(line, sizeof line, "Version %s  (%s)", rel, xnu);
	t = text(b, line, F12, 0x6e6e73); lv_obj_set_pos(t, 160, 58);
	long long mem = num_sysctl("hw.memsize"), ncpu = num_sysctl("hw.ncpu");
	struct { long sec; int usec; } boot = { 0 };
	size_t bl_ = sizeof boot; sysctlbyname("kern.boottime", &boot, &bl_, NULL, 0);
	const char *k[] = { "Processor", "Kernel arch", "Memory", "Kernel built", "Host name", "Runs in" };
	char v[6][96];
	snprintf(v[0], 96, "kwemu arm64, %lld CPU%s (JIT to wasm)", ncpu, ncpu == 1 ? "" : "s");
	snprintf(v[1], 96, "%s (hw.machine)", mach);
	snprintf(v[2], 96, "%lld MB", mem >> 20);
	snprintf(v[4], 96, "%s", host[0] ? host : "localhost");
	const char *colon = strchr(ver, ':'); const char *semi = colon ? strchr(colon, ';') : NULL;
	snprintf(v[3], 96, "%.*s", colon && semi ? (int)(semi - colon - 2) : 0, colon ? colon + 2 : "");
	{   /* kern.version says "Wed Dec 02 20:16:06 UTC 2026": show it in local time */
		struct tm tm; memset(&tm, 0, sizeof tm);
		if (colon && strptime(colon + 2, "%a %b %d %H:%M:%S UTC %Y", &tm)) {
			time_t t = timegm(&tm); struct tm lt; localtime_r(&t, &lt);
			strftime(v[3], 96, "%a %e %b %Y, %H:%M (%Z)", &lt);
		}
	}
	snprintf(v[5], 96, "a web page (XNU compiled to WebAssembly)");
	for (int i = 0; i < 6; i++) {
		lv_obj_t *kl = text(b, k[i], F12, 0x1d1d1f); lv_obj_set_pos(kl, 160, 90 + i * 21);
		lv_obj_t *vl = text(b, v[i], F12, 0x6e6e73); lv_obj_set_pos(vl, 250, 90 + i * 21);
		lv_obj_set_size(vl, w->w - 262, 16); lv_label_set_long_mode(vl, LV_LABEL_LONG_DOT);
	}
	(void)boot;
}

/* ---------------------------------------------------------------- Activity Monitor: KERN_PROC_ALL */
struct xtimeval { long tv_sec; int tv_usec; };
struct extern_proc {   /* bsd/sys/proc.h, LP64 */
	union { struct { void *f, *b; } st; struct xtimeval start; } p_un;
	void *p_vmspace, *p_sigacts; int p_flag; char p_stat; int p_pid, p_oppid, p_dupfd; void *user_stack, *exit_thread;
	int p_debugger, sigwait; unsigned p_estcpu; int p_cpticks; uint32_t p_pctcpu; void *p_wchan; char *p_wmesg;
	unsigned p_swtime, p_slptime; struct xtimeval it[2], p_rtime; uint64_t p_uticks, p_sticks, p_iticks; int p_traceflag;
	void *p_tracep; int p_siglist; void *p_textvp; int p_holdcnt; uint32_t p_sigmask, p_sigignore, p_sigcatch;
	unsigned char p_priority, p_usrpri; char p_nice; char p_comm[17]; void *p_pgrp, *p_addr; unsigned short p_xstat, p_acflag; void *p_ru;
};
#define KINFO_PROC_SIZE 648
static int cputype_mib[12]; static size_t cputype_miblen;
static const char *proc_kind(int pid)        /* sysctl.proc_cputype: XNU's own record of the image it exec'd */
{
	if (!cputype_miblen) {
		int q[2] = { 0, 3 }; size_t n = sizeof cputype_mib;
		if (sysctl(q, 2, cputype_mib, &n, (void *)"sysctl.proc_cputype", strlen("sysctl.proc_cputype")) < 0) return "?";
		cputype_miblen = n / sizeof(int);
	}
	int mib[13]; memcpy(mib, cputype_mib, cputype_miblen * sizeof(int)); mib[cputype_miblen] = pid;
	int ct = 0; size_t len = sizeof ct;
	if (sysctl(mib, (unsigned)cputype_miblen + 1, &ct, &len, NULL, 0) < 0) return pid == 0 ? "Kernel" : "?";
	return pid == 0 ? "Kernel" : (ct & 0xff) == 7 ? "Intel" : (ct & 0xff) == 12 ? "Apple" : "?";
}
#define EPROC_PPID 264     /* struct eproc: e_paddr, e_sess, e_pcred(104), e_ucred(80), e_vm(64), then e_ppid */
static lv_obj_t *am_table, *am_chart, *am_head;
static lv_chart_series_t *am_ser;
static void am_refresh(lv_timer_t *t)
{
	(void)t;
	win_t *w = lv_timer_get_user_data(t);
	if (lv_obj_has_flag(w->obj, LV_OBJ_FLAG_HIDDEN)) return;
	int mib[3] = { 1, 14, 0 };
	size_t len = 0;
	if (sysctl(mib, 3, NULL, &len, NULL, 0) < 0) return;
	len += 16 * KINFO_PROC_SIZE;
	char *buf = malloc(len);
	if (sysctl(mib, 3, buf, &len, NULL, 0) < 0) { free(buf); return; }
	int n = (int)(len / KINFO_PROC_SIZE);
	lv_table_set_row_count(am_table, n + 1);
	static const char *st = "?IRSTZ";
	for (int i = 0; i < n; i++) {
		struct extern_proc *p = (struct extern_proc *)(buf + (size_t)(n - 1 - i) * KINFO_PROC_SIZE);
		int ppid; memcpy(&ppid, buf + (size_t)(n - 1 - i) * KINFO_PROC_SIZE + sizeof(struct extern_proc) + EPROC_PPID, 4);
		char comm[18]; memcpy(comm, p->p_comm, 17); comm[17] = 0;
		lv_table_set_cell_value_fmt(am_table, i + 1, 0, "%d", p->p_pid);
		lv_table_set_cell_value(am_table, i + 1, 1, comm[0] ? comm : "kernel_task");
		lv_table_set_cell_value(am_table, i + 1, 2, proc_kind(p->p_pid));
		lv_table_set_cell_value_fmt(am_table, i + 1, 3, "%c", st[(unsigned)p->p_stat < 6 ? p->p_stat : 0]);
		lv_table_set_cell_value_fmt(am_table, i + 1, 4, "%d", ppid);
		lv_table_set_cell_value_fmt(am_table, i + 1, 5, "%d", p->p_priority);
	}
	free(buf);
	long long freep = num_sysctl("vm.page_free_count"), psz = num_sysctl("hw.pagesize"), mem = num_sysctl("hw.memsize");
	long long freemb = freep * psz >> 20;
	lv_label_set_text_fmt(am_head, "%d processes    %lld MB free of %lld MB    page size %lld", n, freemb, mem >> 20, psz);
	lv_chart_set_range(am_chart, LV_CHART_AXIS_PRIMARY_Y, 0, (int32_t)(mem >> 20));
	lv_chart_set_next_value(am_chart, am_ser, (int32_t)((mem >> 20) - freemb));
}

static void am_build(win_t *w)
{
	lv_obj_t *b = w->body;
	am_head = text(b, "", F12, 0x3c3b40); lv_obj_set_pos(am_head, 14, 8);
	am_table = lv_table_create(b);
	lv_obj_set_pos(am_table, 0, 30); lv_obj_set_size(am_table, w->w, w->h - 30 - 30 - 90);
	lv_table_set_column_count(am_table, 6);
	static const char *hd[] = { "PID", "Process", "Kind", "State", "Parent", "Priority" };
	static const int cw[] = { 60, 150, 80, 66, 72, 88 };
	for (int i = 0; i < 6; i++) { lv_table_set_cell_value(am_table, 0, i, hd[i]); lv_table_set_column_width(am_table, i, cw[i] * w->w / 520); }
	lv_obj_set_style_text_font(am_table, F12, LV_PART_ITEMS);
	lv_obj_set_style_pad_ver(am_table, 4, LV_PART_ITEMS);
	lv_obj_set_style_pad_hor(am_table, 12, LV_PART_ITEMS);
	lv_obj_set_style_border_width(am_table, 0, 0); lv_obj_set_style_radius(am_table, 0, 0);
	lv_obj_set_style_border_width(am_table, 0, LV_PART_ITEMS);
	lv_obj_set_style_bg_color(am_table, C(0xffffff), 0);
	am_chart = lv_chart_create(b);
	lv_obj_set_pos(am_chart, 14, w->h - 30 - 84); lv_obj_set_size(am_chart, w->w - 28, 74);
	lv_chart_set_type(am_chart, LV_CHART_TYPE_LINE);
	lv_chart_set_point_count(am_chart, 60);
	lv_chart_set_div_line_count(am_chart, 3, 0);
	lv_obj_set_style_size(am_chart, 0, 0, LV_PART_INDICATOR);
	lv_obj_set_style_line_width(am_chart, 2, LV_PART_ITEMS);
	lv_obj_set_style_bg_color(am_chart, C(0x1e1e20), 0); lv_obj_set_style_border_width(am_chart, 0, 0);
	lv_obj_set_style_line_color(am_chart, C(0x3a3a3e), LV_PART_MAIN);
	am_ser = lv_chart_add_series(am_chart, C(0x34c759), LV_CHART_AXIS_PRIMARY_Y);
	lv_obj_t *cl = text(am_chart, "MEMORY USED", F12, 0x8e8e93); lv_obj_align(cl, LV_ALIGN_TOP_LEFT, 0, -4);
	lv_timer_t *t = lv_timer_create(am_refresh, 1000, w);
	am_refresh(t);
}

/* ---------------------------------------------------------------- Finder: the file system XNU mounted */
static lv_obj_t *fi_list, *fi_path;
static char fi_cwd[256] = "/";
static void fi_load(const char *dir);
static void app_launch_bundle(const char *bundle);
static void fi_click(lv_event_t *e)
{
	const char *name = lv_event_get_user_data(e);
	char p[256];
	if (!strcmp(name, "..")) { strcpy(p, fi_cwd); char *s = strrchr(p, '/'); if (s && s != p) *s = 0; else strcpy(p, "/"); }
	else snprintf(p, sizeof p, "%s%s%s", fi_cwd, strcmp(fi_cwd, "/") ? "/" : "", name);
	struct stat st;
	size_t pl = strlen(p);
	if (pl > 4 && !strcmp(p + pl - 4, ".app")) app_launch_bundle(p);
	else if (stat(p, &st) == 0 && S_ISDIR(st.st_mode)) fi_load(p);
}
static void fi_side(lv_event_t *e) { fi_load(lv_event_get_user_data(e)); }
static int fi_cmp(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }
static void fi_load(const char *dir)
{
	DIR *d = opendir(dir);
	if (!d) return;
	snprintf(fi_cwd, sizeof fi_cwd, "%s", dir);
	lv_label_set_text(fi_path, fi_cwd);
	lv_obj_clean(fi_list);
	static char *names[512]; int n = 0;
	for (int i = 0; i < n; i++) free(names[i]);
	struct dirent *de;
	while ((de = readdir(d)) && n < 512) if (de->d_name[0] != '.') names[n++] = strdup(de->d_name);
	closedir(d);
	qsort(names, n, sizeof *names, fi_cmp);
	if (strcmp(dir, "/")) { lv_obj_t *bt = lv_list_add_button(fi_list, LV_SYMBOL_UP, ".."); lv_obj_add_event_cb(bt, fi_click, LV_EVENT_CLICKED, ".."); }
	for (int i = 0; i < n; i++) {
		char p[512]; struct stat st;
		snprintf(p, sizeof p, "%s%s%s", dir, strcmp(dir, "/") ? "/" : "", names[i]);
		int isdir = stat(p, &st) == 0 && S_ISDIR(st.st_mode);
		char label[160];
		if (isdir) snprintf(label, sizeof label, "%s", names[i]);
		else if (st.st_size >= 1 << 20) snprintf(label, sizeof label, "%s   %.1f MB", names[i], st.st_size / 1048576.0);
		else snprintf(label, sizeof label, "%s   %lld KB", names[i], (long long)(st.st_size + 1023) / 1024);
		size_t nl = strlen(names[i]);
		int isapp = nl > 4 && !strcmp(names[i] + nl - 4, ".app");
		lv_obj_t *bt = lv_list_add_button(fi_list, isapp ? LV_SYMBOL_PLAY : isdir ? LV_SYMBOL_DIRECTORY : LV_SYMBOL_FILE, label);
		lv_obj_set_style_text_font(bt, F12, 0);
		lv_obj_set_style_pad_ver(bt, 5, 0);
		lv_obj_t *ic = lv_obj_get_child(bt, 0);
		if (ic) lv_obj_set_style_text_color(ic, isdir ? C(0x3a8ef6) : C(0x8e8e93), 0);
		lv_obj_add_event_cb(bt, fi_click, LV_EVENT_CLICKED, names[i]);
	}
}
static void fi_build(win_t *w)
{
	lv_obj_t *b = w->body;
	lv_obj_t *side = box(b, 0, 0, 130, w->h - 30, 0xe8e6ec, LV_OPA_COVER, 0);
	lv_obj_t *t = text(side, "Favorites", F12, 0x8e8e93); lv_obj_set_pos(t, 14, 10);
	static const char *fav[] = { "/Applications", "/", "/bin", "/usr/bin", "/etc", "/tmp", "/dev" };
	for (int i = 0; i < 7; i++) {
		lv_obj_t *r = box(side, 6, 32 + i * 26, 118, 24, 0xd5d3da, LV_OPA_TRANSP, 6);
		lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
		lv_obj_set_style_bg_opa(r, LV_OPA_COVER, LV_STATE_PRESSED);
		char s[48]; snprintf(s, sizeof s, LV_SYMBOL_DIRECTORY "  %s", fav[i]);
		lv_obj_t *l = text(r, s, F12, 0x3c3b40); lv_obj_align(l, LV_ALIGN_LEFT_MID, 8, 0);
		lv_obj_add_event_cb(r, fi_side, LV_EVENT_CLICKED, (void *)fav[i]);
	}
	fi_path = text(b, "/", F14, 0x1d1d1f); lv_obj_set_pos(fi_path, 146, 8);
	fi_list = lv_list_create(b);
	lv_obj_set_pos(fi_list, 130, 32); lv_obj_set_size(fi_list, w->w - 130, w->h - 30 - 32);
	lv_obj_set_style_radius(fi_list, 0, 0); lv_obj_set_style_border_width(fi_list, 0, 0);
	lv_obj_set_style_pad_all(fi_list, 2, 0);
	fi_load("/");
}

/* ---------------------------------------------------------------- Terminal: zsh on a pty */
enum { TCOLS = 72, TROWS = 16, TLINES = 200 };
static char term_scr[TLINES][TCOLS + 1];
static int term_row, term_col, term_fd = -1;
static lv_obj_t *term_label;
static char term_esc[32]; static int term_esc_n;
static void term_put(unsigned char c)
{
	if (term_esc_n) {                                   /* drop escape sequences */
		if (term_esc_n < 31) term_esc[term_esc_n++] = c;
		if ((term_esc[1] == '[' && term_esc_n > 2 && c >= 0x40 && c <= 0x7e) || (term_esc[1] == ']' && c == 7) ||
		    (term_esc[1] != '[' && term_esc[1] != ']' && term_esc_n >= 2) || term_esc_n >= 31) term_esc_n = 0;
		return;
	}
	if (c == 27) { term_esc[0] = c; term_esc_n = 1; return; }
	if (c == '\r') { term_col = 0; return; }
	if (c == '\b') { if (term_col) term_col--; return; }
	if (c == '\n' || term_col >= TCOLS) {
		term_row++; if (c == '\n') term_col = 0; else term_col = 0;
		if (term_row >= TLINES) { memmove(term_scr[0], term_scr[1], sizeof term_scr[0] * (TLINES - 1)); term_row = TLINES - 1; }
		memset(term_scr[term_row], 0, TCOLS + 1);
		if (c == '\n') return;
	}
	if (c == '\t') { do term_scr[term_row][term_col++] = ' '; while (term_col % 8 && term_col < TCOLS); return; }
	if (c < 32 || c > 126) return;
	for (int i = (int)strlen(term_scr[term_row]); i < term_col; i++) term_scr[term_row][i] = ' ';
	term_scr[term_row][term_col++] = (char)c;
}
static void term_render(void)
{
	static char out[(TCOLS + 2) * TROWS + 8];
	int first = term_row - TROWS + 1; if (first < 0) first = 0;
	char *o = out;
	for (int r = first; r <= term_row; r++) {
		size_t n = strlen(term_scr[r]);
		while (r == term_row && n > (size_t)term_col && term_scr[r][n - 1] == ' ') n--;   /* zsh's PROMPT_SP blanks */
		memcpy(o, term_scr[r], n); o += n;
		if (r == term_row) { for (int i = (int)n; i < term_col; i++) *o++ = ' '; *o++ = '_'; }
		else *o++ = '\n';
	}
	*o = 0;
	lv_label_set_text(term_label, out);
}
static void term_poll(lv_timer_t *t)
{
	(void)t;
	if (term_fd < 0) return;
	char buf[4096]; ssize_t n; int any = 0;
	static FILE *log; static int log_init;
	if (!log_init++ && getenv("DESKTOP_PTYLOG")) log = fopen(getenv("DESKTOP_PTYLOG"), "w");
	while ((n = read(term_fd, buf, sizeof buf)) > 0) {
		for (ssize_t i = 0; i < n; i++) term_put((unsigned char)buf[i]);
		if (log) { fwrite(buf, 1, n, log); fflush(log); }
		any = 1;
	}
	if (any) term_render();
}
static void term_start(win_t *w)
{
	(void)w;
	if (term_fd >= 0) return;
	int m, s;
	struct { unsigned short row, col, x, y; } ws = { TROWS, TCOLS, 0, 0 };
	if (openpty(&m, &s, NULL, NULL, &ws) < 0) { term_put('!'); term_render(); return; }
	pid_t pid = fork();
	if (pid == 0) {
		setsid(); ioctl(s, TIOCSCTTY, 0);
		dup2(s, 0); dup2(s, 1); dup2(s, 2); if (s > 2) close(s); close(m);
		setenv("TERM", "dumb", 1); setenv("PS1", "%n@xnu %1~ %# ", 1); setenv("HOME", "/", 1);
		execl("/bin/zsh", "zsh", "-f", "-i", (char *)NULL);
		_exit(127);
	}
	close(s);
	fcntl(m, F_SETFL, fcntl(m, F_GETFL) | O_NONBLOCK);
	term_fd = m;
}
static void term_key(win_t *w, unsigned c)
{
	(void)w;
	if (term_fd < 0) return;
	const char *seq = NULL; char ch[4];
	switch (c) {
	case 13: seq = "\r"; break; case 8: seq = "\x7f"; break;
	case KWFB_K_UP: seq = "\x1b[A"; break; case KWFB_K_DOWN: seq = "\x1b[B"; break;
	case KWFB_K_RIGHT: seq = "\x1b[C"; break; case KWFB_K_LEFT: seq = "\x1b[D"; break;
	default: if (c < 128) { ch[0] = (char)c; ch[1] = 0; seq = ch; }
	}
	if (seq) write(term_fd, seq, strlen(seq));
}
static void term_build(win_t *w)
{
	term_label = text(w->body, "", &jbmono_13, 0xe6e6e6);
	lv_obj_set_pos(term_label, 10, 8);
	lv_obj_set_style_text_line_space(term_label, 0, 0);
	w->on_open = term_start; w->on_key = term_key;
	lv_timer_create(term_poll, 30, w);
	term_render();
}

/* ---------------------------------------------------------------- Sketch */
static lv_obj_t *sk_canvas; static uint32_t *sk_buf; static int sk_w, sk_h, sk_lx = -1, sk_ly; static uint32_t sk_color = 0xff3a8ef6;
static void sk_dot(int x, int y)
{
	for (int dy = -3; dy <= 3; dy++) for (int dx = -3; dx <= 3; dx++)
		if (dx * dx + dy * dy <= 10 && x + dx >= 0 && x + dx < sk_w && y + dy >= 0 && y + dy < sk_h) sk_buf[(y + dy) * sk_w + x + dx] = sk_color;
}
static void sk_draw(lv_event_t *e)
{
	lv_point_t p; lv_indev_get_point(lv_indev_active(), &p);
	lv_area_t a; lv_obj_get_coords(sk_canvas, &a);
	int x = p.x - a.x1, y = p.y - a.y1;
	if (lv_event_get_code(e) == LV_EVENT_PRESSED || sk_lx < 0) { sk_lx = x; sk_ly = y; }
	int steps = abs(x - sk_lx) > abs(y - sk_ly) ? abs(x - sk_lx) : abs(y - sk_ly);
	for (int i = 0; i <= steps; i++) sk_dot(sk_lx + (x - sk_lx) * i / (steps ? steps : 1), sk_ly + (y - sk_ly) * i / (steps ? steps : 1));
	sk_lx = x; sk_ly = y;
	lv_obj_invalidate(sk_canvas);
}
static void sk_up(lv_event_t *e) { (void)e; sk_lx = -1; }
static void sk_pick(lv_event_t *e) { sk_color = (uint32_t)(uintptr_t)lv_event_get_user_data(e); }
static void sk_build(win_t *w)
{
	sk_w = w->w - 2; sk_h = w->h - 30 - 40;
	sk_buf = malloc(sk_w * sk_h * 4);
	for (int i = 0; i < sk_w * sk_h; i++) sk_buf[i] = 0xffffffff;
	sk_canvas = lv_canvas_create(w->body);
	lv_canvas_set_buffer(sk_canvas, sk_buf, sk_w, sk_h, LV_COLOR_FORMAT_ARGB8888);
	lv_obj_set_pos(sk_canvas, 1, 40);
	lv_obj_add_flag(sk_canvas, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_add_event_cb(sk_canvas, sk_draw, LV_EVENT_PRESSED, NULL);
	lv_obj_add_event_cb(sk_canvas, sk_draw, LV_EVENT_PRESSING, NULL);
	lv_obj_add_event_cb(sk_canvas, sk_up, LV_EVENT_RELEASED, NULL);
	static const uint32_t pal[] = { 0xff1d1d1f, 0xff3a8ef6, 0xffff3b30, 0xffff9f0a, 0xff34c759, 0xffaf52de };
	for (int i = 0; i < 6; i++) {
		lv_obj_t *c = box(w->body, 12 + i * 30, 9, 22, 22, pal[i] & 0xffffff, LV_OPA_COVER, LV_RADIUS_CIRCLE);
		lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
		lv_obj_set_style_border_width(c, 2, LV_STATE_PRESSED); lv_obj_set_style_border_color(c, C(0xffffff), 0);
		lv_obj_add_event_cb(c, sk_pick, LV_EVENT_CLICKED, (void *)(uintptr_t)pal[i]);
	}
}


/* ---------------------------------------------------------------- the window server: apps in their own processes */
typedef struct client {
	int fd, pid, w, h, dead;
	win_t *win;
	lv_obj_t *img;
	lv_image_dsc_t dsc;
	uint32_t *px;
	uint8_t *buf; size_t n, cap;
	struct app_entry *app;
	struct client *next;
} client_t;
typedef struct app_entry { const char *name, *bundle; client_t *c; lv_obj_t *dot; } app_entry_t;
extern const uint32_t icon_finder[], icon_terminal[], icon_activity[], icon_calculator[], icon_life[], icon_doom[], icon_sketch[], icon_about[];
static void remember_launch(int pid, const char *name, const uint32_t *icon);
static void notify(const uint32_t *icon, const char *title, const char *body);
static app_entry_t apps[] = { { "Calculator", "/Applications/Calculator.app", 0, 0 }, { "Life", "/Applications/Life.app", 0, 0 }, { "Doom", "/Applications/Doom.app", 0, 0 } };
static client_t *clients;
static int cascade;

static void ws_send(client_t *c, uint32_t type, const void *p, uint32_t len)
{
	struct ws_hdr h = { type, len };
	if (write(c->fd, &h, sizeof h) < 0) return;
	if (len) write(c->fd, p, len);
}
static void client_ev(lv_event_t *e)
{
	client_t *c = lv_event_get_user_data(e);
	lv_point_t p; lv_indev_get_point(lv_indev_active(), &p);
	lv_area_t a; lv_obj_get_coords(c->img, &a);
	lv_event_code_t code = lv_event_get_code(e);
	struct kwfb_event ev = { KWFB_EV_MOUSE, 0, p.x - a.x1, p.y - a.y1, (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) ? 0u : 1u };
	ws_send(c, WS_EVENT, &ev, sizeof ev);
}
static void client_key(win_t *w, unsigned code)
{
	client_t *c = w->ud;
	struct kwfb_event ev = { KWFB_EV_KEY_DOWN, (uint16_t)code, 0, 0, 0 };
	ws_send(c, WS_EVENT, &ev, sizeof ev);
}
static void client_keyup(win_t *w, unsigned code)
{
	client_t *c = w->ud;
	struct kwfb_event ev = { KWFB_EV_KEY_UP, (uint16_t)code, 0, 0, 0 };
	ws_send(c, WS_EVENT, &ev, sizeof ev);
}
static void client_close(win_t *w) { client_t *c = w->ud; ws_send(c, WS_QUIT, NULL, 0); }

static void client_window(client_t *c, const struct ws_hello *he)
{
	c->w = (int)he->w; c->h = (int)he->h;
	c->px = calloc((size_t)c->w * c->h, 4);
	c->dsc.header.magic = LV_IMAGE_HEADER_MAGIC; c->dsc.header.cf = LV_COLOR_FORMAT_XRGB8888;
	c->dsc.header.w = c->w; c->dsc.header.h = c->h; c->dsc.header.stride = c->w * 4;
	c->dsc.data_size = (uint32_t)c->w * c->h * 4; c->dsc.data = (const uint8_t *)c->px;
	char *title = strndup(he->title, sizeof he->title);
	int x = 90 + (cascade % 5) * 36, y = 60 + (cascade % 5) * 28; cascade++;
	if (c->app && !strcmp(c->app->name, "Life")) { x = 420; y = 70; }
	if (c->w >= 600) { x = (W - c->w - 2) / 2; y = 34; }
	win_t *w = window(title, x, y, c->w + 2, c->h + 31, (he->flags & WS_DARK) ? 1 : 0);
	w->dark = 2;   /* fixed size */
	w->ud = c; w->on_key = client_key; w->on_keyup = client_keyup; w->on_close = client_close;
	w->dot = c->app ? c->app->dot : NULL;
	c->img = lv_image_create(w->body);
	lv_image_set_src(c->img, &c->dsc);
	lv_obj_set_pos(c->img, 0, 0);
	lv_obj_add_flag(c->img, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_add_event_cb(c->img, client_ev, LV_EVENT_PRESSED, c);
	lv_obj_add_event_cb(c->img, client_ev, LV_EVENT_PRESSING, c);
	lv_obj_add_event_cb(c->img, client_ev, LV_EVENT_RELEASED, c);
	lv_obj_add_event_cb(c->img, client_ev, LV_EVENT_PRESS_LOST, c);
	c->win = w;
	win_open(w);
}

static void client_win_free(win_t *w) { lv_obj_delete(w->obj); free(w->ud); free(w); }
static void client_closing(win_t *w) { (void)w; }
static void client_gone(client_t *c)
{
	if (c->win) {
		win_t *w = c->win;
		if (focused == w) set_focus(NULL);
		if (w->dot) lv_obj_add_flag(w->dot, LV_OBJ_FLAG_HIDDEN);
		for (int i = 0; i < nwins; i++) if (wins[i] == w) { wins[i] = wins[--nwins]; break; }
		/* fade the window out; its pixels (the image source) live until the animation is done */
		w->ud = c->px; c->px = NULL; w->on_key = NULL; w->on_keyup = NULL; w->on_close = client_closing;
		win_anim(w, AN_CLOSE, 180, client_win_free);
	}
	if (c->app) c->app->c = NULL;
	close(c->fd); free(c->px); free(c->buf);
	c->dead = 1;
}

static void client_pump(client_t *c)
{
	for (int rounds = 0; rounds < 64; rounds++) {
		if (c->cap - c->n < 65536) { c->cap = c->cap * 2 + 65536; c->buf = realloc(c->buf, c->cap); }
		ssize_t k = read(c->fd, c->buf + c->n, c->cap - c->n);
		if (k == 0) { client_gone(c); return; }
		if (k < 0) break;
		c->n += (size_t)k;
	}
	size_t off = 0;
	while (c->n - off >= sizeof(struct ws_hdr)) {
		struct ws_hdr h; memcpy(&h, c->buf + off, sizeof h);
		if (c->n - off - sizeof h < h.len) { if (c->cap < h.len + 2 * sizeof h) { c->cap = h.len + 65536; c->buf = realloc(c->buf, c->cap); } break; }
		const uint8_t *b = c->buf + off + sizeof h;
		if (h.type == WS_HELLO && !c->win && h.len >= sizeof(struct ws_hello)) client_window(c, (const struct ws_hello *)b);
		else if (h.type == WS_DAMAGE && c->win && h.len >= sizeof(struct ws_damage)) {
			struct ws_damage d; memcpy(&d, b, sizeof d);
			if (d.x + d.w <= (uint32_t)c->w && d.y + d.h <= (uint32_t)c->h && h.len >= sizeof d + d.w * d.h * 4) {
				/* XRGB with X = 0 (doomgeneric) would be transparent when the window renders through an ARGB layer
				 * (open/close animations, Mission Control): make X opaque */
				for (uint32_t y = 0; y < d.h; y++) {
					uint32_t *dst = c->px + (d.y + y) * c->w + d.x; const uint8_t *src = b + sizeof d + (size_t)y * d.w * 4;
					memcpy(dst, src, d.w * 4);
					for (uint32_t x = 0; x < d.w; x++) dst[x] |= 0xff000000u;
				}
				lv_area_t a; lv_obj_get_coords(c->img, &a);
				lv_area_t r = { a.x1 + (int)d.x, a.y1 + (int)d.y, a.x1 + (int)(d.x + d.w) - 1, a.y1 + (int)(d.y + d.h) - 1 };
				lv_image_cache_drop(&c->dsc);
				lv_obj_invalidate_area(c->img, &r);
			}
		}
		off += sizeof h + h.len;
	}
	memmove(c->buf, c->buf + off, c->n - off); c->n -= off;
}

static void clients_pump(void)
{
	for (client_t **pp = &clients; *pp;) {
		client_t *c = *pp;
		if (!c->dead) client_pump(c);
		if (c->dead) { *pp = c->next; free(c); } else pp = &c->next;
	}
}

/* sleep until input from an app or the next LVGL timer, whichever comes first */
static void wait_clients(int ms)
{
	struct pollfd p[16]; int n = 0;
	for (client_t *c = clients; c && n < 16; c = c->next) if (!c->dead) { p[n].fd = c->fd; p[n].events = POLLIN; p[n].revents = 0; n++; }
	poll(p, n, ms);
}
static void app_launch(app_entry_t *app, const char *bundle)
{
	if (app && app->c) { if (app->c->win) win_open(app->c->win); return; }
	const char *b = strrchr(bundle, '/'); b = b ? b + 1 : bundle;
	char name[64]; snprintf(name, sizeof name, "%.*s", (int)(strlen(b) - 4), b);
	char exe[512]; snprintf(exe, sizeof exe, "%s/Contents/MacOS/%s", bundle, name);
	int sv[2];
	if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) < 0) { perror("desktop: socketpair"); return; }
	int big = 1 << 20;   /* a window's worth of pixels in flight; the default (8 KB) stalls every damage */
	setsockopt(sv[0], SOL_SOCKET, SO_RCVBUF, &big, sizeof big); setsockopt(sv[0], SOL_SOCKET, SO_SNDBUF, &big, sizeof big);
	setsockopt(sv[1], SOL_SOCKET, SO_RCVBUF, &big, sizeof big); setsockopt(sv[1], SOL_SOCKET, SO_SNDBUF, &big, sizeof big);
	pid_t pid = fork();
	if (pid == 0) {
		dup2(sv[1], 3);
		for (int fd = 4; fd < 64; fd++) close(fd);
		setenv("WS_FD", "3", 1);
		/* Info.plist's LSArchitecturePriority: x86_64 first → run the universal binary's x86_64 slice (arch(1)) */
		char plist[600], buf[2048] = ""; snprintf(plist, sizeof plist, "%s/Contents/Info.plist", bundle);
		FILE *f = fopen(plist, "r"); if (f) { buf[fread(buf, 1, sizeof buf - 1, f)] = 0; fclose(f); }
		const char *pri = strstr(buf, "LSArchitecturePriority"), *want = getenv("DESKTOP_ARCH");
		int x86 = want ? !strcmp(want, "x86_64") : pri && strstr(pri, "<string>") && !strncmp(strstr(pri, "<string>") + 8, "x86_64", 6);
		if (x86) execl("/bin/arch", "arch", "-x86_64", exe, (char *)NULL);
		execl(exe, name, (char *)NULL);
		_exit(127);
	}
	close(sv[1]);
	fcntl(sv[0], F_SETFL, fcntl(sv[0], F_GETFL) | O_NONBLOCK);
	client_t *c = calloc(1, sizeof *c);
	c->fd = sv[0]; c->pid = pid; c->app = app; c->next = clients; clients = c;
	if (app) app->c = c;
	printf("desktop: launched %s (pid %d)\n", exe, pid); fflush(stdout);
	const uint32_t *ic = !strcmp(name, "Calculator") ? icon_calculator : !strcmp(name, "Life") ? icon_life : !strcmp(name, "Doom") ? icon_doom : NULL;
	remember_launch(pid, name, ic);
	if (!strcmp(name, "Life")) notify(icon_life, "Life is an Intel app", "Its x86-64 code runs through kwemu's JIT, next to arm64 apps, on one XNU.");
}
static void app_launch_bundle(const char *bundle)
{
	for (unsigned i = 0; i < sizeof apps / sizeof *apps; i++) if (!strcmp(apps[i].bundle, bundle)) { app_launch(&apps[i], bundle); return; }
	app_launch(NULL, bundle);
}
static void dock_app_cb(lv_event_t *e);
static void bounce(lv_obj_t *icon);

/* ---------------------------------------------------------------- notifications: banners top-right, kept for Notification Center */
#define NB_MAX 3
typedef struct { lv_obj_t *o; double until; } banner_t;
static banner_t banners[NB_MAX];
typedef struct { char title[64], body[160], when[16]; const uint32_t *icon; time_t t; } note_t;
static note_t notes[8]; static int nnotes;
static lv_image_dsc_t nb_dsc[NB_MAX + 8];
static void nc_refresh(void);
static void anim_tx(void *o, int32_t v) { lv_obj_set_style_translate_x(o, v, 0); }
static void anim_y_obj(void *o, int32_t v) { lv_obj_set_y(o, v); }
static void nb_del(lv_anim_t *a) { lv_obj_delete(a->var); }
static void nb_restack(void)
{
	int y = 34;
	for (int i = 0; i < NB_MAX; i++) if (banners[i].o) {
		lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, banners[i].o); lv_anim_set_exec_cb(&a, anim_y_obj);
		lv_anim_set_values(&a, lv_obj_get_y(banners[i].o), y); lv_anim_set_duration(&a, 220); lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
		lv_anim_start(&a); y += 82;
	}
}
static void nb_dismiss(int i)
{
	lv_obj_t *o = banners[i].o; if (!o) return;
	banners[i].o = NULL;
	lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, o); lv_anim_set_exec_cb(&a, anim_tx);
	lv_anim_set_values(&a, 0, 380); lv_anim_set_duration(&a, 260); lv_anim_set_path_cb(&a, lv_anim_path_ease_in);
	lv_anim_set_deleted_cb(&a, nb_del); lv_anim_start(&a);
	for (int k = i; k < NB_MAX - 1; k++) banners[k] = banners[k + 1];
	banners[NB_MAX - 1].o = NULL;
	nb_restack();
}
static void nb_tick(lv_timer_t *t)
{
	(void)t;
	for (int i = NB_MAX - 1; i >= 0; i--) if (banners[i].o && tick_ms() > banners[i].until) nb_dismiss(i);
}
static void nb_click(lv_event_t *e)
{
	lv_obj_t *o = lv_event_get_current_target(e);
	for (int i = 0; i < NB_MAX; i++) if (banners[i].o == o) nb_dismiss(i);
}
static lv_obj_t *note_card(lv_obj_t *parent, int x, int y, int w, const note_t *n, lv_image_dsc_t *d)
{
	lv_obj_t *b = box(parent, x, y, w, 72, 0xf6f5f8, LV_OPA_COVER, 16);
	lv_obj_set_style_border_width(b, 1, 0); lv_obj_set_style_border_color(b, C(0xffffff), 0); lv_obj_set_style_border_opa(b, 160, 0);
	lv_obj_set_style_shadow_width(b, 30, 0); lv_obj_set_style_shadow_offset_y(b, 8, 0); lv_obj_set_style_shadow_opa(b, LV_OPA_30, 0);
	if (n->icon) {
		d->header.magic = LV_IMAGE_HEADER_MAGIC; d->header.cf = LV_COLOR_FORMAT_ARGB8888;
		d->header.w = 48; d->header.h = 48; d->header.stride = 48 * 4; d->data_size = 48 * 48 * 4; d->data = (const uint8_t *)n->icon;
		lv_obj_t *ic = lv_image_create(b); lv_image_set_src(ic, d);
		lv_image_set_scale(ic, 256 * 40 / 48); lv_obj_set_pos(ic, 10, 12);
	}
	lv_obj_t *t = text(b, n->title, F14, 0x1d1d1f); lv_obj_set_pos(t, 60, 13);
	lv_obj_set_style_text_letter_space(t, 0, 0);
	lv_obj_t *wh = text(b, n->when, F12, 0x8e8e93); lv_obj_align(wh, LV_ALIGN_TOP_RIGHT, -12, 14);
	lv_obj_t *bd = text(b, n->body, F12, 0x48484d); lv_obj_set_pos(bd, 60, 33);
	lv_obj_set_width(bd, w - 74); lv_label_set_long_mode(bd, LV_LABEL_LONG_DOT); lv_obj_set_height(bd, 32);
	return b;
}
static void notify(const uint32_t *icon, const char *title, const char *body)
{
	if (nnotes == 8) { memmove(notes, notes + 1, 7 * sizeof *notes); nnotes = 7; }
	note_t *n = &notes[nnotes++];
	snprintf(n->title, sizeof n->title, "%s", title); snprintf(n->body, sizeof n->body, "%s", body); n->icon = icon;
	snprintf(n->when, sizeof n->when, "now"); n->t = time(NULL);
	if (banners[NB_MAX - 1].o) nb_dismiss(NB_MAX - 1);
	for (int k = NB_MAX - 1; k > 0; k--) banners[k] = banners[k - 1];
	static int slot; slot = (slot + 1) % NB_MAX;
	lv_obj_t *b = note_card(lv_layer_top(), W - 356, 34, 340, n, &nb_dsc[slot]);
	lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE); lv_obj_add_event_cb(b, nb_click, LV_EVENT_CLICKED, NULL);
	banners[0].o = b; banners[0].until = tick_ms() + 5000;
	lv_obj_set_style_translate_x(b, 380, 0);
	lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, b); lv_anim_set_exec_cb(&a, anim_tx);
	lv_anim_set_values(&a, 380, 0); lv_anim_set_duration(&a, 380); lv_anim_set_path_cb(&a, lv_anim_path_overshoot);
	lv_anim_start(&a);
	nb_restack();
	static lv_timer_t *tm; if (!tm) tm = lv_timer_create(nb_tick, 250, NULL);
	nc_refresh();
	printf("desktop: notification: %s: %s\n", title, body); fflush(stdout);
}

/* Notification Center: click the clock. Calendar + live system widgets, then the notification history. */
static lv_obj_t *nc_panel, *nc_catch, *nc_sys, *nc_sysk, *nc_list;
static void nc_sys_update(void)
{
	if (!nc_sys) return;
	struct { long sec; int usec; } boot = { 0 }; size_t bl = sizeof boot; sysctlbyname("kern.boottime", &boot, &bl, NULL, 0);
	long up = boot.sec ? (long)time(NULL) - boot.sec : 0; if (up < 0) up = 0;
	int mib[3] = { 1, 14, 0 }; size_t len = 0; int np = 0;
	if (sysctl(mib, 3, NULL, &len, NULL, 0) == 0) np = (int)(len / KINFO_PROC_SIZE);
	long long freep = num_sysctl("vm.page_free_count"), mem = num_sysctl("hw.memsize"), pg = num_sysctl("hw.pagesize");
	int vis = 0; for (int i = 0; i < nwins; i++) if (!lv_obj_has_flag(wins[i]->obj, LV_OBJ_FLAG_HIDDEN)) vis++;
	char b[200];
	snprintf(b, sizeof b, "%ld:%02ld\n%d\n%lld of %lld MB\n%d", up / 60, up % 60, np, (freep * (pg ? pg : 16384)) >> 20, mem >> 20, vis);
	lv_label_set_text(nc_sys, b);
}
static void nc_tick(lv_timer_t *t) { (void)t; if (nc_on) nc_sys_update(); }
static void nc_refresh(void)
{
	if (!nc_list) return;
	lv_obj_clean(nc_list);
	if (!nnotes) { lv_obj_t *t = text(nc_list, "No notifications", F12, 0xf2f2f7); lv_obj_set_pos(t, 110, 8); return; }
	int y = 0;
	for (int i = nnotes - 1; i >= 0 && y < 5 * 80; i--, y += 80) {
		long ago = (long)(time(NULL) - notes[i].t);
		if (ago < 60) snprintf(notes[i].when, sizeof notes[i].when, "now"); else snprintf(notes[i].when, sizeof notes[i].when, "%ldm ago", ago / 60);
		note_card(nc_list, 0, y, 316, &notes[i], &nb_dsc[NB_MAX + i]);
	}
}
static void anim_opa(void *o, int32_t v) { lv_obj_set_style_opa(o, (lv_opa_t)v, 0); }
static void nc_hide_done(lv_anim_t *a) { lv_obj_add_flag(a->var, LV_OBJ_FLAG_HIDDEN); }
static void nc_toggle(void)
{
	nc_on = !nc_on;
	if (nc_on) for (int i = NB_MAX - 1; i >= 0; i--) nb_dismiss(i);
	if (nc_on) { lv_obj_remove_flag(nc_catch, LV_OBJ_FLAG_HIDDEN); lv_obj_remove_flag(nc_panel, LV_OBJ_FLAG_HIDDEN); nc_sys_update(); nc_refresh(); lv_obj_move_foreground(nc_panel); }
	else lv_obj_add_flag(nc_catch, LV_OBJ_FLAG_HIDDEN);
	lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, nc_panel); lv_anim_set_exec_cb(&a, anim_tx);
	lv_anim_set_values(&a, nc_on ? 360 : 0, nc_on ? 0 : 360); lv_anim_set_duration(&a, nc_on ? 320 : 240);
	lv_anim_set_path_cb(&a, nc_on ? lv_anim_path_ease_out : lv_anim_path_ease_in);
	if (!nc_on) lv_anim_set_completed_cb(&a, nc_hide_done);
	lv_anim_start(&a);
	printf("desktop: notification center %s\n", nc_on ? "open" : "closed"); fflush(stdout);
}
static void nc_click(lv_event_t *e) { (void)e; nc_toggle(); }
static lv_obj_t *widget(lv_obj_t *p, int y, int h, const char *title)
{
	lv_obj_t *b = box(p, 0, y, 316, h, 0xf6f5f8, LV_OPA_COVER, 18);
	lv_obj_set_style_shadow_width(b, 30, 0); lv_obj_set_style_shadow_offset_y(b, 8, 0); lv_obj_set_style_shadow_opa(b, LV_OPA_20, 0);
	lv_obj_set_style_border_width(b, 1, 0); lv_obj_set_style_border_color(b, C(0xffffff), 0); lv_obj_set_style_border_opa(b, 150, 0);
	lv_obj_t *t = text(b, title, F12, 0x8e8e93); lv_obj_set_pos(t, 16, 12);
	return b;
}
static void nc_setup(lv_obj_t *clock)
{
	nc_catch = box(lv_layer_top(), 0, 26, W, H - 26, 0, LV_OPA_TRANSP, 0);
	lv_obj_add_flag(nc_catch, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_HIDDEN); lv_obj_add_event_cb(nc_catch, nc_click, LV_EVENT_CLICKED, NULL);
	nc_panel = box(lv_layer_top(), W - 332, 34, 316, H - 40, 0, LV_OPA_TRANSP, 0);
	lv_obj_add_flag(nc_panel, LV_OBJ_FLAG_HIDDEN | LV_OBJ_FLAG_CLICKABLE);
	/* calendar */
	time_t now = time(NULL); struct tm tm; localtime_r(&now, &tm);
	char m[32]; strftime(m, sizeof m, "%B %Y", &tm);
	lv_obj_t *cal = widget(nc_panel, 0, 178, "");
	lv_obj_t *t = text(cal, m, F14, 0xff3b30); lv_obj_set_pos(t, 16, 12);
	static const char *dn[] = { "S", "M", "T", "W", "T", "F", "S" };
	for (int i = 0; i < 7; i++) { t = text(cal, dn[i], F12, 0x8e8e93); lv_obj_set_pos(t, 22 + i * 41, 38); }
	struct tm f = tm; f.tm_mday = 1; mktime(&f);
	int days = 31; { struct tm n = tm; n.tm_mon++; n.tm_mday = 0; mktime(&n); days = n.tm_mday; }
	for (int d = 1; d <= days; d++) {
		int cell = f.tm_wday + d - 1, cx = 14 + (cell % 7) * 41, cy = 58 + (cell / 7) * 20;
		char ds[4]; snprintf(ds, sizeof ds, "%d", d);
		if (d == tm.tm_mday) { lv_obj_t *c = box(cal, cx + 1, cy - 1, 22, 20, 0xff3b30, LV_OPA_COVER, 10); (void)c; }
		t = text(cal, ds, F12, d == tm.tm_mday ? 0xffffff : 0x1d1d1f); lv_obj_set_pos(t, cx + (d < 10 ? 8 : 4), cy + 1);
	}
	/* live system widget */
	lv_obj_t *sy = widget(nc_panel, 190, 112, "XNU 12377 · WebAssembly · live");
	nc_sysk = text(sy, "Uptime\nProcesses\nMemory free\nWindows", F14, 0x6e6e73); lv_obj_set_pos(nc_sysk, 16, 30); lv_obj_set_style_text_line_space(nc_sysk, 1, 0);
	nc_sys = text(sy, "", F14, 0x1d1d1f); lv_obj_set_pos(nc_sys, 150, 30); lv_obj_set_width(nc_sys, 150);
	lv_obj_set_style_text_align(nc_sys, LV_TEXT_ALIGN_RIGHT, 0); lv_obj_set_style_text_line_space(nc_sys, 1, 0);
	lv_timer_create(nc_tick, 1000, NULL);
	t = text(nc_panel, "Notifications", F14, 0xffffff); lv_obj_set_pos(t, 6, 314);
	lv_obj_set_style_text_opa(t, 230, 0);
	nc_list = box(nc_panel, 0, 336, 316, H - 40 - 336, 0, LV_OPA_TRANSP, 0);
	lv_obj_add_flag(nc_list, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
	lv_obj_add_flag(clock, LV_OBJ_FLAG_CLICKABLE); lv_obj_add_event_cb(clock, nc_click, LV_EVENT_CLICKED, NULL);
	lv_obj_set_ext_click_area(clock, 4);
}

static void reap_tick(lv_timer_t *t) { (void)t; reap(); }
static void welcome_cb(lv_timer_t *t)
{
	(void)t;
	notify(icon_about, "Welcome to Darwin", "XNU 12377, compiled to WebAssembly, booted in this tab. The apps are real arm64 and x86-64 Mach-O.");
}
static void reap_tick(lv_timer_t *t);
/* remember launched apps by pid so a crash can be reported when the child is reaped */
static struct { int pid; char name[32]; const uint32_t *icon; } launched[16];
static void remember_launch(int pid, const char *name, const uint32_t *icon)
{
	static int k; launched[k].pid = pid; snprintf(launched[k].name, sizeof launched[k].name, "%s", name); launched[k].icon = icon; k = (k + 1) % 16;
}
static void reap(void)
{
	int st; pid_t pid;
	while ((pid = waitpid(-1, &st, WNOHANG)) > 0)
		for (int i = 0; i < 16; i++) if (launched[i].pid == pid) {
			launched[i].pid = 0;
			if (WIFSIGNALED(st)) {
				char t[64], b[160]; int sig = WTERMSIG(st);
				snprintf(t, sizeof t, "%s quit unexpectedly", launched[i].name);
				snprintf(b, sizeof b, "Signal %d (%s), pid %d. The backtrace is in the console.", sig, sig == SIGSEGV ? "SIGSEGV" : sig == SIGBUS ? "SIGBUS" : sig == SIGILL ? "SIGILL" : sig == SIGABRT ? "SIGABRT" : "signal", pid);
				notify(launched[i].icon, t, b);
			}
		}
}

/* ---------------------------------------------------------------- menu bar, dock, cursor */
static void clock_tick(lv_timer_t *t)
{
	(void)t;
	time_t now = time(NULL); struct tm tm; localtime_r(&now, &tm);
	char s[64]; strftime(s, sizeof s, "%a %e %b  %H:%M:%S", &tm);
	lv_label_set_text(clock_l, s);
}

static void dock_cb(lv_event_t *e)
{
	win_t *w = lv_event_get_user_data(e);
	bounce(lv_event_get_current_target(e));
	win_open(w);
}

static void bounce(lv_obj_t *icon)
{
	lv_anim_t a; lv_anim_init(&a);
	lv_anim_set_var(&a, icon); lv_anim_set_exec_cb(&a, anim_y);
	lv_anim_set_values(&a, 8, -6); lv_anim_set_duration(&a, 150); lv_anim_set_playback_duration(&a, 220);
	lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
	lv_anim_start(&a);
}
static void dock_app_cb(lv_event_t *e)
{
	app_entry_t *app = lv_event_get_user_data(e);
	bounce(lv_event_get_current_target(e));
	app_launch(app, app->bundle);
}
extern const uint32_t icon_finder[], icon_terminal[], icon_activity[], icon_calculator[], icon_life[], icon_doom[], icon_sketch[], icon_about[];
static lv_image_dsc_t icon_dsc[8];
/* Dock magnification: the icon under the pointer grows to 1.45x, its neighbours less, eased every 16 ms */
static lv_obj_t *dock_ic[8]; static float dock_cur[8], dock_tgt[8]; static int dock_nic; static lv_timer_t *dock_tm;
static void dock_mag_tick(lv_timer_t *t)
{
	int busy = 0;
	for (int i = 0; i < dock_nic; i++) {
		float d = dock_tgt[i] - dock_cur[i];
		if (d > 0.002f || d < -0.002f) { dock_cur[i] += d * 0.35f; busy = 1; } else dock_cur[i] = dock_tgt[i];
		lv_obj_set_style_transform_pivot_x(dock_ic[i], 24, 0); lv_obj_set_style_transform_pivot_y(dock_ic[i], 48, 0);
		lv_obj_set_style_transform_scale(dock_ic[i], (int32_t)(256 * dock_cur[i]), 0);
		lv_obj_set_style_translate_y(dock_ic[i], (int32_t)(-(dock_cur[i] - 1) * 14), 0);
	}
	if (!busy) lv_timer_pause(t);
}
static int dock_hi = -1;
static void dock_ext_cb(lv_event_t *e) { lv_event_set_ext_draw_size(e, 34); }
static void dock_hover(lv_event_t *e)
{
	/* LVGL sends HOVER_OVER to the new icon before HOVER_LEAVE to the old one: track the hovered index */
	lv_obj_t *ic = lv_event_get_current_target(e);
	int me = -1;
	for (int i = 0; i < dock_nic; i++) if (dock_ic[i] == ic) me = i;
	if (lv_event_get_code(e) == LV_EVENT_HOVER_OVER) dock_hi = me; else if (dock_hi == me) dock_hi = -1;
	for (int i = 0; i < dock_nic; i++) {
		int d = dock_hi < 0 ? 9 : abs(i - dock_hi);
		dock_tgt[i] = d == 0 ? 1.45f : d == 1 ? 1.2f : d == 2 ? 1.06f : 1.0f;
	}
	if (dock_tm) lv_timer_resume(dock_tm);
}
static lv_obj_t *dock_icon(lv_obj_t *dock, int i, const uint32_t *px, win_t *w)
{
	lv_image_dsc_t *d = &icon_dsc[i];
	d->header.magic = LV_IMAGE_HEADER_MAGIC; d->header.cf = LV_COLOR_FORMAT_ARGB8888;
	d->header.w = 48; d->header.h = 48; d->header.stride = 48 * 4; d->data_size = 48 * 48 * 4; d->data = (const uint8_t *)px;
	lv_obj_t *ic = lv_image_create(dock);
	lv_image_set_src(ic, d); lv_obj_set_pos(ic, 10 + i * 58, 8);
	if (i < 8) { dock_ic[i] = ic; dock_cur[i] = dock_tgt[i] = 1.0f; if (i >= dock_nic) dock_nic = i + 1; }
	lv_obj_add_event_cb(ic, dock_hover, LV_EVENT_HOVER_OVER, NULL);
	lv_obj_add_event_cb(ic, dock_hover, LV_EVENT_HOVER_LEAVE, NULL);
	lv_obj_add_flag(ic, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_set_style_image_recolor(ic, C(0x000000), LV_STATE_PRESSED); lv_obj_set_style_image_recolor_opa(ic, 70, LV_STATE_PRESSED);
	lv_obj_t *dot = box(dock, 10 + i * 58 + 22, 60, 4, 4, 0xffffff, LV_OPA_80, 2);
	lv_obj_add_flag(dot, LV_OBJ_FLAG_HIDDEN);
	if (w) { lv_obj_add_event_cb(ic, dock_cb, LV_EVENT_CLICKED, w); w->dot = dot; }
	return dot;
}

static lv_image_dsc_t cursor_dsc;
static void make_cursor(lv_indev_t *in)
{
	static const char *art[] = { "B", "BB", "BWB", "BWWB", "BWWWB", "BWWWWB", "BWWWWWB", "BWWWWWWB", "BWWWWWWWB", "BWWWWWWWWB",
		"BWWWWWWWWWB", "BWWWWWWBBBBB", "BWWWBWWB", "BWWBBWWB", "BWB  BWWB", "BB   BWWB", "B     BWWB", "      BWWB", "       BB" };
	enum { CW = 13, CH = 19 };
	static uint32_t px[CW * CH];
	for (int y = 0; y < CH; y++) for (int x = 0; x < CW; x++) {
		char c = x < (int)strlen(art[y]) ? art[y][x] : ' ';
		px[y * CW + x] = c == 'B' ? 0xff000000 : c == 'W' ? 0xffffffff : 0;
	}
	cursor_dsc.header.magic = LV_IMAGE_HEADER_MAGIC; cursor_dsc.header.cf = LV_COLOR_FORMAT_ARGB8888;
	cursor_dsc.header.w = CW; cursor_dsc.header.h = CH; cursor_dsc.header.stride = CW * 4;
	cursor_dsc.data_size = sizeof px; cursor_dsc.data = (const uint8_t *)px;
	lv_obj_t *img = lv_image_create(lv_layer_sys());
	lv_image_set_src(img, &cursor_dsc);
	lv_indev_set_cursor(in, img);
}

static void on_keyup(unsigned code)
{
	if (focused && focused->on_keyup && !lv_obj_has_flag(focused->obj, LV_OBJ_FLAG_HIDDEN)) focused->on_keyup(focused, code);
}
static int shortcut(unsigned code);
static int spot_key(unsigned c);
static int mc_on;
static void mc_toggle(void *a);
static void on_key(unsigned code)
{
	if (shortcut(code)) return;
	if (spot_key(code)) return;
	if (mc_on == 1 && code == 27) { mc_toggle(NULL); return; }
	if (nc_on && code == 27) { nc_toggle(); return; }
	if (code >= 0xE010 && !(focused && focused->on_keyup)) return;   /* bare modifiers: only apps want them */
	if (focused && focused->on_key && !lv_obj_has_flag(focused->obj, LV_OBJ_FLAG_HIDDEN)) focused->on_key(focused, code);
}

/* ---------------------------------------------------------------- menus */
/* Click a title in the menu bar: a panel drops down (fade + slide), rows highlight under the pointer, a click runs
 * the item. Items depend on the focused window: the app menu and Quit act on it (a client app gets WS_QUIT). */
static win_t *w_about, *w_am, *w_fi, *w_term, *w_sk, *w_info;
typedef struct { const char *label; const char *key; void (*fn)(void *); void *arg; int off, check; } mitem_t;
enum { MI_MAX = 24 };
static mitem_t mi[MI_MAX]; static int nmi;
static char mi_text[MI_MAX][80];
static lv_obj_t *menu_catch, *menu_panel, *menu_hl, *menu_bar;
static int menu_cur = -1;
static void menu_close(void);
static void add_item(const char *label, const char *key, void (*fn)(void *), void *arg, int off)
{
	if (nmi >= MI_MAX) return;
	snprintf(mi_text[nmi], sizeof mi_text[nmi], "%s", label ? label : "");
	mi[nmi] = (mitem_t){ label ? mi_text[nmi] : NULL, key, fn, arg, off || !fn, 0 }; nmi++;
}
static void add_sep(void) { add_item(NULL, NULL, NULL, NULL, 1); }
static void act_open(void *a) { win_open(a); }
static void act_close(void *a) { (void)a; if (focused) win_close(focused); }
static void act_min(void *a) { (void)a; if (focused) win_min(focused); }
static void act_zoom(void *a) { (void)a; if (focused) win_zoom(focused); }
static void act_front(void *a)
{
	(void)a; win_t *f = focused;
	for (int i = 0; i < nwins; i++) if (!lv_obj_has_flag(wins[i]->obj, LV_OBJ_FLAG_HIDDEN)) lv_obj_move_foreground(wins[i]->obj);
	if (f) set_focus(f);
}
static void act_hide_others(void *a)
{
	(void)a;
	for (int i = 0; i < nwins; i++) if (wins[i] != focused && !lv_obj_has_flag(wins[i]->obj, LV_OBJ_FLAG_HIDDEN) && !wins[i]->anim) win_anim(wins[i], AN_MIN, 300, NULL);
}
static void info_open(win_t *app);
static void act_info(void *a) { info_open(a); }
static void act_sk_clear(void *a) { (void)a; for (int i = 0; i < sk_w * sk_h; i++) sk_buf[i] = 0xffffffff; lv_obj_invalidate(sk_canvas); }
static void act_finder_apps(void *a) { (void)a; fi_load("/Applications"); win_open(w_fi); }
static client_t *client_of(win_t *w) { for (client_t *c = clients; c; c = c->next) if (c->win == w && !c->dead) return c; return NULL; }
static void menu_row_cb(lv_event_t *e)
{
	mitem_t *m = &mi[(intptr_t)lv_event_get_user_data(e)];
	void (*fn)(void *) = m->fn; void *arg = m->arg;
	menu_close();
	if (fn) fn(arg);
}
static void menu_items(int idx)
{
	nmi = 0;
	win_t *f = focused;
	char b[80];
	switch (idx) {
	case 0:   /* the logo */
		add_item("About This Mac", NULL, act_open, w_about, 0);
		add_sep();
		add_item("Activity Monitor", NULL, act_open, w_am, 0);
		add_item("Finder", NULL, act_open, w_fi, 0);
		add_item("Terminal", NULL, act_open, w_term, 0);
		add_sep();
		add_item("Force Quit…", NULL, act_open, w_am, 0);
		break;
	case 1:   /* the app's own menu */
		snprintf(b, sizeof b, "About %s", f ? f->name : "Desktop");
		add_item(b, NULL, f && client_of(f) ? act_info : act_open, f && client_of(f) ? (void *)f : (void *)w_about, 0);
		add_sep();
		snprintf(b, sizeof b, "Hide %s", f ? f->name : "Desktop"); add_item(b, "⌘H", f ? act_min : NULL, NULL, !f);
		add_item("Hide Others", "⌥⌘H", act_hide_others, NULL, !f);
		add_sep();
		snprintf(b, sizeof b, "Quit %s", f ? f->name : "Desktop"); add_item(b, "⌘Q", f ? act_close : NULL, NULL, !f);
		break;
	case 2:   /* File */
		add_item("New Finder Window", "⌘N", act_open, w_fi, 0);
		add_item("Open Applications", "⇧⌘A", act_finder_apps, NULL, 0);
		add_sep();
		add_item("Close Window", "⌘W", act_close, NULL, !f);
		break;
	case 3:   /* Edit */
		add_item("Undo", "⌘Z", NULL, NULL, 1); add_item("Redo", "⇧⌘Z", NULL, NULL, 1); add_sep();
		add_item("Cut", "⌘X", NULL, NULL, 1); add_item("Copy", "⌘C", NULL, NULL, 1); add_item("Paste", "⌘V", NULL, NULL, 1);
		add_sep();
		add_item("Clear Sketch", NULL, act_sk_clear, NULL, f != w_sk);
		break;
	case 4:   /* View */
		add_item("Enter Full Screen", "⌃⌘F", act_zoom, NULL, !f || f->dark == 2);
		add_item("Activity Monitor", NULL, act_open, w_am, 0);
		break;
	case 5:   /* Window */
		add_item("Minimize", "⌘M", act_min, NULL, !f);
		add_item("Zoom", NULL, act_zoom, NULL, !f || f->dark == 2);
		add_item("Bring All to Front", NULL, act_front, NULL, 0);
		add_sep();
		for (int i = 0; i < nwins && nmi < MI_MAX - 1; i++) {
			win_t *w = wins[i];
			if (lv_obj_has_flag(w->obj, LV_OBJ_FLAG_HIDDEN) && w->anim != AN_MIN) continue;
			add_item(w->name, NULL, act_open, w, 0); mi[nmi - 1].check = w == f;
		}
		break;
	case 6:   /* Help */
		add_item("About This Mac", NULL, act_open, w_about, 0);
		add_item("What runs here: Activity Monitor", NULL, act_open, w_am, 0);
		break;
	}
}
static lv_obj_t *menu_title(int idx) { return idx == 0 ? menu_logo : idx == 1 ? menu_app : menus_l[idx - 2]; }
static void menu_fade(void *o, int32_t v) { lv_obj_set_style_opa(o, (lv_opa_t)v, 0); lv_obj_set_style_translate_y(o, (255 - v) * -6 / 255, 0); }
static void menu_show(int idx)
{
	menu_close();
	menu_items(idx); menu_cur = idx;
	lv_obj_t *t = menu_title(idx); lv_area_t ta; lv_obj_get_coords(t, &ta);
	lv_obj_set_pos(menu_hl, ta.x1 - 8, 3); lv_obj_set_size(menu_hl, ta.x2 - ta.x1 + 17, 20); lv_obj_remove_flag(menu_hl, LV_OBJ_FLAG_HIDDEN);
	int pw = idx == 5 || idx == 6 ? 250 : 224, ph = 10;
	for (int i = 0; i < nmi; i++) ph += mi[i].label ? 22 : 9;
	int px = ta.x1 - 8; if (px + pw > (int)W - 6) px = W - 6 - pw;
	lv_obj_remove_flag(menu_catch, LV_OBJ_FLAG_HIDDEN); lv_obj_move_foreground(menu_catch);
	lv_obj_t *p = box(lv_layer_top(), px, 26, pw, ph, 0xf4f3f6, 242, 8);
	lv_obj_set_style_border_width(p, 1, 0); lv_obj_set_style_border_color(p, C(0x000000), 0); lv_obj_set_style_border_opa(p, 40, 0);
	lv_obj_set_style_shadow_width(p, 26, 0); lv_obj_set_style_shadow_offset_y(p, 8, 0); lv_obj_set_style_shadow_opa(p, LV_OPA_30, 0);
	lv_obj_set_style_text_color(p, C(0x1d1d1f), 0);
	lv_obj_remove_flag(p, LV_OBJ_FLAG_SCROLLABLE);
	menu_panel = p;
	for (int i = 0, y = 5; i < nmi; i++) {
		if (!mi[i].label) { lv_obj_t *sep = box(p, 10, y + 4, pw - 20, 1, 0x000000, 30, 0); (void)sep; y += 9; continue; }
		lv_obj_t *r = box(p, 5, y, pw - 12, 22, 0x2f6fe4, LV_OPA_TRANSP, 5);
		lv_obj_set_style_text_color(r, C(mi[i].off ? 0xa3a3a8 : 0x1d1d1f), 0);
		if (!mi[i].off) {
			lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
			lv_obj_set_style_bg_opa(r, LV_OPA_COVER, LV_STATE_HOVERED); lv_obj_set_style_text_color(r, C(0xffffff), LV_STATE_HOVERED);
			lv_obj_set_style_bg_opa(r, LV_OPA_COVER, LV_STATE_PRESSED); lv_obj_set_style_text_color(r, C(0xffffff), LV_STATE_PRESSED);
			lv_obj_add_event_cb(r, menu_row_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
		}
		if (mi[i].check) { lv_obj_t *ck = lv_label_create(r); lv_label_set_text(ck, LV_SYMBOL_OK); lv_obj_set_style_text_font(ck, F12, 0); lv_obj_set_pos(ck, 6, 4); }
		lv_obj_t *l = lv_label_create(r); lv_label_set_text(l, mi[i].label); lv_obj_set_style_text_font(l, F14, 0); lv_obj_set_pos(l, 22, 2);
		if (mi[i].key) {
			lv_obj_t *k = lv_label_create(r); lv_label_set_text(k, mi[i].key); lv_obj_set_style_text_font(k, F14, 0);
			lv_obj_set_style_text_opa(k, 150, 0); lv_obj_align(k, LV_ALIGN_RIGHT_MID, -8, 0);
		}
		y += 22;
	}
	lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, p); lv_anim_set_exec_cb(&a, menu_fade);
	lv_anim_set_values(&a, 0, 255); lv_anim_set_duration(&a, 120); lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
	lv_anim_set_completed_cb(&a, NULL); lv_anim_start(&a);
}
static void menu_close(void)
{
	if (menu_panel) { lv_anim_delete(menu_panel, menu_fade); lv_obj_delete(menu_panel); menu_panel = NULL; }
	if (menu_catch) lv_obj_add_flag(menu_catch, LV_OBJ_FLAG_HIDDEN);
	if (menu_hl) lv_obj_add_flag(menu_hl, LV_OBJ_FLAG_HIDDEN);
	menu_cur = -1;
}
static int menu_at(int x, int y)
{
	if (y >= 26) return -1;
	for (int i = 0; i < 7; i++) {
		lv_obj_t *t = menu_title(i); if (!t) continue;
		lv_area_t a; lv_obj_get_coords(t, &a);
		if (x >= a.x1 - 9 && x <= a.x2 + 9) return i;
	}
	return -1;
}
static void menu_title_cb(lv_event_t *e)
{
	lv_point_t p; lv_indev_get_point(lv_indev_active(), &p);
	int i = menu_at(p.x, p.y);
	(void)e;
	if (i < 0) return;
	if (i == menu_cur) menu_close(); else menu_show(i);
}
/* while a menu is open: a click outside closes it; on the bar it switches menus; moving along the bar follows */
static void menu_catch_cb(lv_event_t *e)
{
	lv_point_t p; lv_indev_get_point(lv_indev_active(), &p);
	int i = menu_at(p.x, p.y);
	if (lv_event_get_code(e) == LV_EVENT_HOVER_OVER || lv_event_get_code(e) == LV_EVENT_PRESSING) { if (i >= 0 && i != menu_cur) menu_show(i); return; }
	if (i >= 0 && i != menu_cur) menu_show(i); else menu_close();
}
static void menu_setup(lv_obj_t *mb)
{
	menu_bar = mb;
	menu_hl = box(mb, 0, 3, 10, 20, 0xffffff, 60, 5); lv_obj_add_flag(menu_hl, LV_OBJ_FLAG_HIDDEN);
	lv_obj_move_background(menu_hl);
	lv_obj_add_flag(mb, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_add_event_cb(mb, menu_title_cb, LV_EVENT_PRESSED, NULL);
	menu_catch = box(lv_layer_top(), 0, 0, W, H, 0, LV_OPA_TRANSP, 0);
	lv_obj_add_flag(menu_catch, LV_OBJ_FLAG_CLICKABLE); lv_obj_add_flag(menu_catch, LV_OBJ_FLAG_HIDDEN);
	lv_obj_add_event_cb(menu_catch, menu_catch_cb, LV_EVENT_PRESSED, NULL);
}
/* About <App>: what XNU knows about that app's process */
static void info_open(win_t *app)
{
	if (!w_info) return;
	if (app == w_info) return;
	lv_obj_clean(w_info->body);
	lv_obj_t *b = w_info->body;
	int pid = 0; const char *bundle = NULL;
	client_t *c = client_of(app);
	if (c) { pid = c->pid; bundle = c->app ? c->app->bundle : NULL; }
	static char title[80]; snprintf(title, sizeof title, "About %s", app->name); w_info->name = title;
	lv_label_set_text(lv_obj_get_child(w_info->title, -1), title);
	lv_obj_t *t = text(b, app->name, F20, 0x1d1d1f); lv_obj_set_pos(t, 20, 14);
	char v[5][120];
	snprintf(v[0], 120, "%s", c ? "an app process (window server client)" : "built into the desktop process");
	snprintf(v[1], 120, "%s", bundle ? bundle : "/usr/bin/desktop");
	if (!pid) pid = getpid();
	snprintf(v[2], 120, "%d", pid);
	snprintf(v[3], 120, "%s", proc_kind(pid));
	snprintf(v[4], 120, "%d", c ? getpid() : getppid());
	const char *k[] = { "Kind", "Bundle", "PID", "Architecture", "Parent PID" };
	for (int i = 0; i < 5; i++) {
		lv_obj_t *a = text(b, k[i], F12, 0x6e6e73); lv_obj_set_pos(a, 20, 52 + i * 20);
		lv_obj_t *d = text(b, v[i], F12, 0x1d1d1f); lv_obj_set_pos(d, 110, 52 + i * 20);
	}
	win_open(w_info);
}

/* ---------------------------------------------------------------- Spotlight (⌃Space, or the magnifier) */
typedef struct { const char *name, *kind; const uint32_t *icon; win_t **win; app_entry_t *app; void (*fn)(void *); } spot_t;
static void mc_toggle(void *a);
static spot_t spots[16]; static int nspots;
static lv_obj_t *sp_panel, *sp_field, *sp_text, *sp_caret, *sp_list, *sp_hint;
static char sp_q[48]; static int sp_sel, sp_res[8], sp_nres;
static lv_image_dsc_t sp_icon_dsc[16];
static int spot_open(void) { return sp_panel && !lv_obj_has_flag(sp_panel, LV_OBJ_FLAG_HIDDEN); }
static int spot_score(const char *name, const char *q)
{
	if (!*q) return 0;
	size_t n = strlen(q);
	if (!strncasecmp(name, q, n)) return 3;
	for (const char *p = name; *p; p++) if ((p == name || p[-1] == ' ') && !strncasecmp(p, q, n)) return 2;
	for (const char *p = name; *p; p++) if (!strncasecmp(p, q, n)) return 1;
	return 0;
}
static void spot_run(int i);
static void spot_row_cb(lv_event_t *e) { spot_run((int)(intptr_t)lv_event_get_user_data(e)); }
static void spot_render(void)
{
	lv_label_set_text(sp_text, sp_q[0] ? sp_q : "Spotlight Search");
	lv_obj_set_style_text_color(sp_text, C(sp_q[0] ? 0x1d1d1f : 0x9a9aa0), 0);
	lv_obj_update_layout(sp_text);
	lv_obj_set_x(sp_caret, sp_q[0] ? lv_obj_get_x(sp_text) + lv_obj_get_width(sp_text) + 1 : lv_obj_get_x(sp_text));
	sp_nres = 0;
	for (int lvl = 3; lvl >= 1; lvl--) for (int i = 0; i < nspots && sp_nres < 6; i++) if (spot_score(spots[i].name, sp_q) == lvl) sp_res[sp_nres++] = i;
	if (sp_sel >= sp_nres) sp_sel = sp_nres ? sp_nres - 1 : 0;
	lv_obj_clean(sp_list);
	for (int r = 0; r < sp_nres; r++) {
		spot_t *t = &spots[sp_res[r]];
		lv_obj_t *row = box(sp_list, 6, r * 42, 548, 40, 0x2f6fe4, r == sp_sel ? LV_OPA_COVER : LV_OPA_TRANSP, 8);
		lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
		lv_obj_set_style_bg_opa(row, 90, LV_STATE_HOVERED);
		lv_obj_add_event_cb(row, spot_row_cb, LV_EVENT_CLICKED, (void *)(intptr_t)sp_res[r]);
		if (t->icon) {
			lv_image_dsc_t *d = &sp_icon_dsc[sp_res[r]];
			d->header.magic = LV_IMAGE_HEADER_MAGIC; d->header.cf = LV_COLOR_FORMAT_ARGB8888;
			d->header.w = 48; d->header.h = 48; d->header.stride = 48 * 4; d->data_size = 48 * 48 * 4; d->data = (const uint8_t *)t->icon;
			lv_obj_t *ic = lv_image_create(row); lv_image_set_src(ic, d);
			lv_image_set_scale(ic, 256 * 32 / 48); lv_obj_set_pos(ic, -2, -4);
		}
		lv_obj_t *l = text(row, t->name, F16, r == sp_sel ? 0xffffff : 0x1d1d1f); lv_obj_set_pos(l, 48, 10);
		lv_obj_t *k = text(row, t->kind, F12, r == sp_sel ? 0xdce6fb : 0x8e8e93); lv_obj_align(k, LV_ALIGN_RIGHT_MID, -14, 0);
	}
	int h = 56 + (sp_nres ? sp_nres * 42 + 12 : 0);
	lv_obj_set_height(sp_panel, h);
	lv_obj_set_y(sp_list, 58);
	if (sp_nres) lv_obj_remove_flag(sp_list, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(sp_list, LV_OBJ_FLAG_HIDDEN);
}
static void spot_fade(void *o, int32_t v)
{
	lv_obj_set_style_opa(o, (lv_opa_t)v, 0);
	lv_obj_set_style_transform_pivot_x(o, 280, 0); lv_obj_set_style_transform_pivot_y(o, 28, 0);
	lv_obj_set_style_transform_scale(o, 236 + 20 * v / 255, 0);
}
static void spot_fade_done(lv_anim_t *a) { lv_obj_set_style_transform_scale(a->var, 256, 0); lv_obj_set_style_opa(a->var, LV_OPA_COVER, 0); }
static void blink(lv_timer_t *t) { (void)t; if (spot_open()) { if (lv_obj_has_flag(sp_caret, LV_OBJ_FLAG_HIDDEN)) lv_obj_remove_flag(sp_caret, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(sp_caret, LV_OBJ_FLAG_HIDDEN); } }
static void spot_close(void) { if (sp_panel) lv_obj_add_flag(sp_panel, LV_OBJ_FLAG_HIDDEN); }
static void spot_show(void *a)
{
	(void)a;
	menu_close();
	if (spot_open()) { spot_close(); return; }
	sp_q[0] = 0; sp_sel = 0;
	lv_obj_remove_flag(sp_panel, LV_OBJ_FLAG_HIDDEN); lv_obj_move_foreground(sp_panel);
	spot_render();
	lv_anim_t an; lv_anim_init(&an); lv_anim_set_var(&an, sp_panel); lv_anim_set_exec_cb(&an, spot_fade);
	lv_anim_set_values(&an, 0, 255); lv_anim_set_duration(&an, 150); lv_anim_set_path_cb(&an, lv_anim_path_ease_out);
	lv_anim_set_completed_cb(&an, spot_fade_done); lv_anim_start(&an);
}
static void spot_run(int i)
{
	spot_t *t = &spots[i];
	spot_close();
	printf("desktop: spotlight → %s\n", t->name); fflush(stdout);
	if (t->app) app_launch(t->app, t->app->bundle);
	else if (t->win && *t->win) win_open(*t->win);
	else if (t->fn) t->fn(NULL);
}
static int spot_key(unsigned c)   /* 1 = taken */
{
	if (!spot_open()) return 0;
	size_t n = strlen(sp_q);
	if (c == 27) spot_close();
	else if (c == 13) { if (sp_nres) spot_run(sp_res[sp_sel]); }
	else if (c == 8 || c == 127) { if (n) sp_q[n - 1] = 0; sp_sel = 0; spot_render(); }
	else if (c == 0xE004) { if (sp_sel + 1 < sp_nres) sp_sel++; spot_render(); }
	else if (c == 0xE003) { if (sp_sel) sp_sel--; spot_render(); }
	else if (c >= 32 && c < 127 && n < sizeof sp_q - 1) { sp_q[n] = (char)c; sp_q[n + 1] = 0; sp_sel = 0; spot_render(); }
	return 1;
}
static void spot_add(const char *name, const char *kind, const uint32_t *icon, win_t **w, app_entry_t *app, void (*fn)(void *))
{
	if (nspots < 16) spots[nspots++] = (spot_t){ name, kind, icon, w, app, fn };
}
static void spot_mag(lv_obj_t *parent, int x, int y, uint32_t col)   /* a magnifier glyph: ring + handle */
{
	lv_obj_t *ring = box(parent, x, y, 13, 13, 0, LV_OPA_TRANSP, LV_RADIUS_CIRCLE);
	lv_obj_set_style_border_width(ring, 2, 0); lv_obj_set_style_border_color(ring, C(col), 0);
	lv_obj_t *h = box(parent, x + 10, y + 12, 7, 2, col, LV_OPA_COVER, 1);
	lv_obj_set_style_transform_rotation(h, 450, 0); lv_obj_set_style_transform_pivot_x(h, 0, 0); lv_obj_set_style_transform_pivot_y(h, 1, 0);
	lv_obj_remove_flag(ring, LV_OBJ_FLAG_CLICKABLE); lv_obj_remove_flag(h, LV_OBJ_FLAG_CLICKABLE);
}
static void spot_bar_cb(lv_event_t *e) { (void)e; spot_show(NULL); }
static void spot_setup(lv_obj_t *mb)
{
	extern const uint32_t icon_finder[], icon_terminal[], icon_activity[], icon_calculator[], icon_life[], icon_doom[], icon_sketch[], icon_about[];
	spot_add("Calculator", "Application · arm64", icon_calculator, NULL, &apps[0], NULL);
	spot_add("Life", "Application · Intel", icon_life, NULL, &apps[1], NULL);
	spot_add("Doom", "Application · arm64", icon_doom, NULL, &apps[2], NULL);
	spot_add("Finder", "Application", icon_finder, &w_fi, NULL, NULL);
	spot_add("Terminal", "Application", icon_terminal, &w_term, NULL, NULL);
	spot_add("Activity Monitor", "Application", icon_activity, &w_am, NULL, NULL);
	spot_add("Sketch", "Application", icon_sketch, &w_sk, NULL, NULL);
	spot_add("About This Mac", "System", icon_about, &w_about, NULL, NULL);
	spot_add("Mission Control", "Command · F3", NULL, NULL, NULL, mc_toggle);
	spot_add("Bring All to Front", "Command", NULL, NULL, NULL, act_front);
	spot_add("Hide Others", "Command", NULL, NULL, NULL, act_hide_others);
	sp_panel = box(lv_layer_top(), (W - 560) / 2, 118, 560, 56, 0xf4f3f7, 238, 14);
	lv_obj_set_style_border_width(sp_panel, 1, 0); lv_obj_set_style_border_color(sp_panel, C(0x000000), 0); lv_obj_set_style_border_opa(sp_panel, 35, 0);
	lv_obj_set_style_shadow_width(sp_panel, 60, 0); lv_obj_set_style_shadow_offset_y(sp_panel, 18, 0); lv_obj_set_style_shadow_opa(sp_panel, LV_OPA_40, 0);
	lv_obj_remove_flag(sp_panel, LV_OBJ_FLAG_SCROLLABLE);
	spot_mag(sp_panel, 20, 19, 0x6e6e73);
	sp_text = text(sp_panel, "", F20, 0x1d1d1f); lv_obj_set_pos(sp_text, 50, 15);
	sp_caret = box(sp_panel, 50, 16, 2, 25, 0x2f6fe4, LV_OPA_COVER, 1);
	sp_list = box(sp_panel, 0, 58, 560, 300, 0, LV_OPA_TRANSP, 0);
	lv_obj_remove_flag(sp_list, LV_OBJ_FLAG_SCROLLABLE); lv_obj_remove_flag(sp_list, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_t *sep = box(sp_panel, 0, 55, 560, 1, 0x000000, 25, 0); (void)sep;
	sp_hint = NULL;
	lv_obj_add_flag(sp_panel, LV_OBJ_FLAG_HIDDEN);
	lv_timer_create(blink, 530, NULL);
	/* the magnifier in the menu bar */
	lv_obj_t *mag = box(mb, W - 222, 3, 22, 20, 0xffffff, LV_OPA_TRANSP, 5);
	lv_obj_add_flag(mag, LV_OBJ_FLAG_CLICKABLE); lv_obj_set_style_bg_opa(mag, 50, LV_STATE_PRESSED);
	lv_obj_add_event_cb(mag, spot_bar_cb, LV_EVENT_CLICKED, NULL);
	spot_mag(mag, 4, 2, 0xf2f2f7);
}

/* ---------------------------------------------------------------- Mission Control (F3, ⌃↑) */
/* every visible window shrinks into a grid over a dimmed desktop (scale + translate, 320 ms); click one to bring
 * it back, or anywhere else to leave. */
static lv_obj_t *mc_dim, *mc_catch, *mc_label[WIN_MAX];
static win_t *mc_w[WIN_MAX]; static int mc_n;
static int32_t mc_tx[WIN_MAX], mc_ty[WIN_MAX], mc_sc[WIN_MAX];
static lv_area_t mc_cell[WIN_MAX];
static void mc_step(void *var, int32_t v)   /* v: 0 (normal) .. 1024 (in the grid) */
{
	(void)var;
	for (int i = 0; i < mc_n; i++) {
		lv_obj_t *o = mc_w[i]->obj;
		lv_obj_set_style_transform_pivot_x(o, 0, 0); lv_obj_set_style_transform_pivot_y(o, 0, 0);
		lv_obj_set_style_transform_scale(o, 256 + (mc_sc[i] - 256) * v / 1024, 0);
		lv_obj_set_style_translate_x(o, mc_tx[i] * v / 1024, 0); lv_obj_set_style_translate_y(o, mc_ty[i] * v / 1024, 0);
	}
	lv_obj_set_style_bg_opa(mc_dim, (lv_opa_t)(110 * v / 1024), 0);
}
static win_t *mc_pick;
static void mc_out_done(lv_anim_t *a)
{
	(void)a;
	for (int i = 0; i < mc_n; i++) win_anim_clear(mc_w[i]->obj);
	lv_obj_add_flag(mc_dim, LV_OBJ_FLAG_HIDDEN);
	if (mc_pick) set_focus(mc_pick);
	mc_n = 0; mc_on = 0;
}
static void mc_in_done(lv_anim_t *a)
{
	(void)a;
	for (int i = 0; i < mc_n; i++) {
		if (!mc_label[i]) { mc_label[i] = text(lv_layer_top(), "", F12, 0xffffff); }
		lv_label_set_text(mc_label[i], mc_w[i]->name);
		lv_obj_update_layout(mc_label[i]);
		lv_obj_set_pos(mc_label[i], (mc_cell[i].x1 + mc_cell[i].x2) / 2 - lv_obj_get_width(mc_label[i]) / 2, mc_cell[i].y2 + 6);
		lv_obj_remove_flag(mc_label[i], LV_OBJ_FLAG_HIDDEN);
	}
}
static void mc_anim(int in)
{
	lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, mc_dim); lv_anim_set_exec_cb(&a, mc_step);
	lv_anim_set_values(&a, in ? 0 : 1024, in ? 1024 : 0); lv_anim_set_duration(&a, in ? 340 : 260);
	lv_anim_set_path_cb(&a, in ? lv_anim_path_ease_out : lv_anim_path_ease_in_out);
	lv_anim_set_completed_cb(&a, in ? mc_in_done : mc_out_done); lv_anim_start(&a);
}
static void mc_leave(win_t *pick)
{
	if (!mc_on || mc_on == 2) return;
	mc_on = 2; mc_pick = pick;
	for (int i = 0; i < WIN_MAX; i++) if (mc_label[i]) lv_obj_add_flag(mc_label[i], LV_OBJ_FLAG_HIDDEN);
	lv_obj_add_flag(mc_catch, LV_OBJ_FLAG_HIDDEN);
	if (pick) {   /* the picked window lands on top */
		for (int i = 0; i < mc_n; i++) if (mc_w[i] == pick) lv_obj_move_foreground(pick->obj);
	}
	mc_anim(0);
}
static void mc_catch_cb(lv_event_t *e)
{
	(void)e;
	lv_point_t p; lv_indev_get_point(lv_indev_active(), &p);
	for (int i = 0; i < mc_n; i++)
		if (p.x >= mc_cell[i].x1 && p.x <= mc_cell[i].x2 && p.y >= mc_cell[i].y1 && p.y <= mc_cell[i].y2 + 20) { mc_leave(mc_w[i]); return; }
	mc_leave(NULL);
}
static void mc_toggle(void *a)
{
	(void)a;
	if (mc_on == 1) { mc_leave(focused); return; }
	if (mc_on) return;
	menu_close(); spot_close();
	mc_n = 0;
	for (int i = 0; i < (int)lv_obj_get_child_count(layer) && mc_n < WIN_MAX; i++) {
		lv_obj_t *o = lv_obj_get_child(layer, i);
		for (int k = 0; k < nwins; k++) if (wins[k]->obj == o && !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN) && !wins[k]->anim) mc_w[mc_n++] = wins[k];
	}
	if (!mc_n) return;
	int cols = mc_n <= 1 ? 1 : mc_n <= 4 ? 2 : mc_n <= 9 ? 3 : 4, rows = (mc_n + cols - 1) / cols;
	int ax = 40, ay = 50, aw = W - 80, ah = H - 50 - 110;
	int cw = aw / cols, ch = ah / rows;
	for (int i = 0; i < mc_n; i++) {
		lv_obj_t *o = mc_w[i]->obj;
		int ow = lv_obj_get_width(o), oh = lv_obj_get_height(o), ox = lv_obj_get_x(o), oy = lv_obj_get_y(o);
		int r = i / cols, c = i % cols, inrow = r == rows - 1 ? mc_n - r * cols : cols;
		int rowx = ax + (aw - inrow * cw) / 2;
		float sc = fminf(fminf((cw - 28) / (float)ow, (ch - 34) / (float)oh), 0.85f);
		int tw = (int)(ow * sc), th = (int)(oh * sc);
		int tx = rowx + c * cw + (cw - tw) / 2, ty = ay + r * ch + (ch - 20 - th) / 2;
		mc_sc[i] = (int32_t)(256 * sc); mc_tx[i] = tx - ox; mc_ty[i] = ty - oy;
		mc_cell[i] = (lv_area_t){ tx, ty, tx + tw, ty + th };
	}
	mc_on = 1; mc_pick = NULL;
	lv_obj_remove_flag(mc_dim, LV_OBJ_FLAG_HIDDEN);
	lv_obj_remove_flag(mc_catch, LV_OBJ_FLAG_HIDDEN); lv_obj_move_foreground(mc_catch);
	printf("desktop: mission control, %d windows\n", mc_n); fflush(stdout);
	mc_anim(1);
}
static void mc_setup(lv_obj_t *scr)
{
	mc_dim = box(scr, 0, 0, W, H, 0x05040c, LV_OPA_TRANSP, 0);
	lv_obj_remove_flag(mc_dim, LV_OBJ_FLAG_CLICKABLE); lv_obj_add_flag(mc_dim, LV_OBJ_FLAG_HIDDEN);
	lv_obj_move_to_index(mc_dim, 1);   /* above the wallpaper, below the windows */
	mc_catch = box(lv_layer_top(), 0, 0, W, H, 0, LV_OPA_TRANSP, 0);
	lv_obj_add_flag(mc_catch, LV_OBJ_FLAG_CLICKABLE); lv_obj_add_flag(mc_catch, LV_OBJ_FLAG_HIDDEN);
	lv_obj_add_event_cb(mc_catch, mc_catch_cb, LV_EVENT_CLICKED, NULL);
}
/* ⌘ shortcuts and the two global keys */
static int shortcut(unsigned code)
{
	if (code == KWFB_K_SPOTLIGHT) { spot_show(NULL); return 1; }
	if (code == KWFB_K_MISSION) { mc_toggle(NULL); return 1; }
	if (code < KWFB_K_CMD || code >= KWFB_K_CMD + 128) return 0;
	switch (code - KWFB_K_CMD) {
	case 'q': case 'w': act_close(NULL); break;
	case 'm': case 'h': act_min(NULL); break;
	case 'n': win_open(w_fi); break;
	case ' ': spot_show(NULL); break;
	}
	return 1;
}

int main(int argc, char **argv)
{
	signal(SIGPIPE, SIG_IGN); crash_install("desktop");
	fbfd = open("/dev/fb0", O_RDWR);
	if (fbfd < 0) { perror("desktop: /dev/fb0"); return 1; }
	struct kwfb_info info;
	if (ioctl(fbfd, KWFB_INFO, &info) < 0) { perror("desktop: KWFB_INFO"); return 1; }
	W = info.width; H = info.height;
	fbbuf = calloc(W * H, 4);
	double t0 = tick_ms();
	lv_init();
	lv_tick_set_cb(tick_ms);
	lv_display_t *d = lv_display_create(W, H);
	lv_display_set_color_format(d, LV_COLOR_FORMAT_XRGB8888);
	lv_display_set_buffers(d, fbbuf, NULL, W * H * 4, LV_DISPLAY_RENDER_MODE_DIRECT);
	lv_display_set_flush_cb(d, flush_cb);
	lv_display_set_theme(d, lv_theme_default_init(d, lv_palette_main(LV_PALETTE_BLUE), lv_palette_main(LV_PALETTE_GREY), false, F14));
	lv_indev_t *in = lv_indev_create();
	lv_indev_set_type(in, LV_INDEV_TYPE_POINTER);
	lv_indev_set_read_cb(in, ptr_read);
	make_cursor(in);

	lv_obj_t *scr = lv_screen_active();
	lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
	make_wallpaper();
	lv_obj_t *wall = lv_image_create(scr); lv_image_set_src(wall, &wall_dsc); lv_obj_set_pos(wall, 0, 0);
	layer = box(scr, 0, 0, W, H, 0, LV_OPA_TRANSP, 0);
	lv_obj_remove_flag(layer, LV_OBJ_FLAG_CLICKABLE);

	/* menu bar */
	lv_obj_t *mb = box(scr, 0, 0, W, 26, 0x101018, LV_OPA_40, 0);
	lv_obj_t *logo = box(mb, 14, 7, 12, 12, 0xffffff, LV_OPA_COVER, LV_RADIUS_CIRCLE);
	lv_obj_set_style_bg_grad_color(logo, C(0xf9b46b), 0); lv_obj_set_style_bg_grad_dir(logo, LV_GRAD_DIR_VER, 0);
	menu_logo = logo;
	menu_app = text(mb, "Desktop", F14, 0xffffff); lv_obj_set_pos(menu_app, 38, 4);
	lv_obj_set_style_text_font(menu_app, &inter_14, 0);
	const char *menus[] = { "File", "Edit", "View", "Window", "Help" };
	for (int i = 0; i < 5; i++) { menus_l[i] = text(mb, menus[i], F14, 0xf2f2f7); lv_obj_set_pos(menus_l[i], 150 + i * 60, 4); }
	set_focus(NULL);
	char rel[32]; str_sysctl("kern.osrelease", rel, sizeof rel);
	char right[64]; snprintf(right, sizeof right, "XNU on wasm  " LV_SYMBOL_BATTERY_FULL);
	lv_obj_t *rl = text(mb, right, F14, 0xf2f2f7); lv_obj_align(rl, LV_ALIGN_RIGHT_MID, -232, 0);
	clock_l = text(mb, "", F14, 0xffffff); lv_obj_align(clock_l, LV_ALIGN_RIGHT_MID, -14, 0);
	lv_obj_set_width(clock_l, 170); lv_obj_set_style_text_align(clock_l, LV_TEXT_ALIGN_RIGHT, 0);
	lv_timer_create(clock_tick, 1000, NULL); clock_tick(NULL);
	nc_setup(clock_l);
	lv_timer_create(reap_tick, 200, NULL);

	/* windows */
	win_t *about = window("About This Mac", 30, 292, 530, 260, 0); about_build(about);
	win_t *am = window("Activity Monitor", 470, 80, 520, 380, 0); am_build(am);
	win_t *fi = window("Finder", 120, 110, 560, 330, 0); fi_build(fi);
	win_t *term = window("Terminal", 230, 160, TCOLS * 8 + 20, TROWS * 17 + 30 + 18, 1); term_build(term);
	win_t *sk = window("Sketch", 330, 60, 420, 330, 0); sk_build(sk);
	w_about = about; w_am = am; w_fi = fi; w_term = term; w_sk = sk;
	w_info = window("Info", 380, 140, 400, 196, 0);
	lv_obj_remove_flag(w_info->body, LV_OBJ_FLAG_SCROLLABLE);
	menu_setup(mb);
	spot_setup(mb);
	mc_setup(scr);

	/* dock */
	int nd = 8, dw = 10 + nd * 58;
	lv_obj_t *dock = box(scr, (W - dw) / 2, H - 76, dw, 68, 0xffffff, 70, 20);
	lv_obj_set_style_border_width(dock, 1, 0); lv_obj_set_style_border_color(dock, C(0xffffff), 0); lv_obj_set_style_border_opa(dock, 90, 0);
	lv_obj_add_flag(dock, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
	lv_obj_add_event_cb(dock, dock_ext_cb, LV_EVENT_REFR_EXT_DRAW_SIZE, NULL); lv_obj_refresh_ext_draw_size(dock);
	dock_tm = lv_timer_create(dock_mag_tick, 16, NULL); lv_timer_pause(dock_tm);
	dock_icon(dock, 0, icon_finder, fi);
	dock_icon(dock, 1, icon_terminal, term);
	dock_icon(dock, 2, icon_activity, am);
	apps[0].dot = dock_icon(dock, 3, icon_calculator, NULL);
	lv_obj_add_event_cb(lv_obj_get_child(dock, -2), dock_app_cb, LV_EVENT_CLICKED, &apps[0]);
	apps[1].dot = dock_icon(dock, 4, icon_life, NULL);
	lv_obj_add_event_cb(lv_obj_get_child(dock, -2), dock_app_cb, LV_EVENT_CLICKED, &apps[1]);
	apps[2].dot = dock_icon(dock, 5, icon_doom, NULL);
	lv_obj_add_event_cb(lv_obj_get_child(dock, -2), dock_app_cb, LV_EVENT_CLICKED, &apps[2]);
	dock_icon(dock, 6, icon_sketch, sk);
	dock_icon(dock, 7, icon_about, about);

	for (int i = 1; i < argc; i++)
		if (!strcmp(argv[i], "--open") && i + 1 < argc) {
			char *list = strdup(argv[++i]);
			for (char *tok = strtok(list, ","); tok; tok = strtok(NULL, ",")) {
				if (!strcmp(tok, "calculator") || !strcmp(tok, "calc")) { app_launch(&apps[0], apps[0].bundle); continue; }
				if (!strcmp(tok, "life")) { app_launch(&apps[1], apps[1].bundle); continue; }
				if (!strcmp(tok, "doom")) { app_launch(&apps[2], apps[2].bundle); continue; }
				win_t *w = !strcmp(tok, "about") ? about : !strcmp(tok, "activity") ? am :
				    !strcmp(tok, "finder") ? fi : !strcmp(tok, "terminal") ? term : !strcmp(tok, "sketch") ? sk : NULL;
				if (w) win_open(w);
			}
		}
	lv_timer_handler();
	printf("desktop: %ux%u, first frame in %.0f ms\n", W, H, tick_ms() - t0);
	if (!getenv("DESKTOP_QUIET")) lv_timer_set_repeat_count(lv_timer_create(welcome_cb, 1400, NULL), 1);
	fflush(stdout);
	int stats = getenv("DESKTOP_STATS") != NULL;
	double st_t0 = tick_ms(), st_pump = 0, st_lv = 0, st_sleep = 0; int st_n = 0;
	for (;;) {
		double a = stats ? tick_ms() : 0;
		pump_input();
		clients_pump();
		double b = stats ? tick_ms() : 0;
		uint32_t next = lv_timer_handler();
		double c = stats ? tick_ms() : 0;
		if (next > 10) next = 10;
		if (mq_t == mq_h) wait_clients((int)next);
		if (stats) {
			st_pump += b - a; st_lv += c - b; st_sleep += tick_ms() - c; st_n++;
			if (tick_ms() - st_t0 > 3000) {
				printf("desktop: %d loops in %.0f ms: clients %.0f ms, lvgl %.0f ms, sleep %.0f ms\n", st_n, tick_ms() - st_t0, st_pump, st_lv, st_sleep);
				fflush(stdout); st_t0 = tick_ms(); st_pump = st_lv = st_sleep = 0; st_n = 0;
			}
		}
	}
}
