/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Gabriel Perez
 * Life.app: Conway's Game of Life, an Intel app (an x86_64-only Mach-O): XNU runs it on kwemu's x86-64 front end,
 * next to the arm64 desktop, and it draws its window through appkit like any other app. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "appkit.h"
#include "fonts.h"

enum { GW = 64, GH = 40, CELL = 7 };
static unsigned char g[GH][GW], n2[GH][GW], age[GH][GW];
static lv_obj_t *canvas, *info, *runb;
static uint32_t *cbuf;
static int running = 1, gen;
static unsigned rnd = 12345;
static unsigned rand32(void) { rnd = rnd * 1103515245u + 12345u; return rnd >> 8; }
static void randomize(void) { for (int y = 0; y < GH; y++) for (int x = 0; x < GW; x++) { g[y][x] = rand32() % 4 == 0; age[y][x] = 0; } gen = 0; }
static void glider_gun(void)
{
	static const char *gun[] = {
		"........................O...........", "......................O.O...........", "............OO......OO............OO",
		"...........O...O....OO............OO", "OO........O.....O...OO..............", "OO........O...O.OO....O.O...........",
		"..........O.....O.......O...........", "...........O...O....................", "............OO......................" };
	memset(g, 0, sizeof g); memset(age, 0, sizeof age); gen = 0;
	for (int y = 0; y < 9; y++) for (int x = 0; gun[y][x]; x++) g[y + 4][x + 4] = gun[y][x] == 'O';
}
static void step(void)
{
	for (int y = 0; y < GH; y++) for (int x = 0; x < GW; x++) {
		int n = 0;
		for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) if (dx || dy) n += g[(y + dy + GH) % GH][(x + dx + GW) % GW];
		n2[y][x] = n == 3 || (n == 2 && g[y][x]);
	}
	for (int y = 0; y < GH; y++) for (int x = 0; x < GW; x++) { age[y][x] = n2[y][x] ? (g[y][x] ? (age[y][x] < 255 ? age[y][x] + 1 : 255) : 0) : 0; g[y][x] = n2[y][x]; }
	gen++;
}
static uint32_t shade(int a)
{
	static const uint32_t pal[] = { 0xfff9b46b, 0xfff3876f, 0xffdc6097, 0xffa94bb5, 0xff6a3fb0 };
	return pal[a < 2 ? 0 : a < 5 ? 1 : a < 10 ? 2 : a < 20 ? 3 : 4];
}
static uint32_t shown[GH][GW];
static void draw(void)
{
	/* only the cells whose colour changed are drawn, and only their bounding box goes to LVGL (and so to the
	   desktop): this app runs on kwemu's x86-64 front end, several times slower than arm64 */
	int cw = GW * CELL, alive = 0, x0 = GW, y0 = GH, x1 = -1, y1 = -1;
	for (int y = 0; y < GH; y++) for (int x = 0; x < GW; x++) {
		uint32_t c = g[y][x] ? shade(age[y][x]) : 0xff141418;
		alive += g[y][x];
		if (shown[y][x] == c) continue;
		shown[y][x] = c;
		if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y;
		for (int py = 0; py < CELL - 1; py++) for (int pxl = 0; pxl < CELL - 1; pxl++) cbuf[(y * CELL + py) * cw + x * CELL + pxl] = c;
	}
	if (x1 >= 0) {
		lv_area_t a; lv_obj_get_coords(canvas, &a);
		lv_area_t r = { a.x1 + x0 * CELL, a.y1 + y0 * CELL, a.x1 + (x1 + 1) * CELL - 1, a.y1 + (y1 + 1) * CELL - 1 };
		lv_obj_invalidate_area(canvas, &r);
	}
	static struct timespec t0; static int g0;
	if (gen == 1 || gen % 100 == 0) {
		struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
		if (gen > 1 && getenv("AK_STATS")) { double dt = (t.tv_sec - t0.tv_sec) + (t.tv_nsec - t0.tv_nsec) / 1e9; printf("life (%s): %d generations in %.2f s (%.1f/s)\n", ak_arch(), gen - g0, dt, (gen - g0) / dt); fflush(stdout); }
		t0 = t; g0 = gen;
	}
	lv_label_set_text_fmt(info, "generation %d  ·  %d alive  ·  %s", gen, alive, ak_arch());
}
static void tick(lv_timer_t *t) { (void)t; if (running) { step(); draw(); } }
static void on_run(lv_event_t *e) { (void)e; running = !running; lv_label_set_text(lv_obj_get_child(runb, 0), running ? "Pause" : "Run"); }
static void on_rand(lv_event_t *e) { (void)e; randomize(); draw(); }
static void on_gun(lv_event_t *e) { (void)e; glider_gun(); draw(); }
static void on_paint(lv_event_t *e)
{
	(void)e;
	lv_point_t p; lv_indev_get_point(lv_indev_active(), &p);
	lv_area_t a; lv_obj_get_coords(canvas, &a);
	int x = (p.x - a.x1) / CELL, y = (p.y - a.y1) / CELL;
	if (x >= 0 && x < GW && y >= 0 && y < GH) { g[y][x] = 1; age[y][x] = 0; draw(); }
}
static lv_obj_t *button(lv_obj_t *s, const char *t, int x, lv_event_cb_t cb)
{
	lv_obj_t *b = lv_obj_create(s);
	lv_obj_remove_style_all(b);
	lv_obj_set_pos(b, x, 8); lv_obj_set_size(b, 84, 26);
	lv_obj_set_style_radius(b, 7, 0); lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
	lv_obj_set_style_bg_color(b, lv_color_hex(0x3a3a3e), 0); lv_obj_set_style_bg_color(b, lv_color_hex(0x5a5a60), LV_STATE_PRESSED);
	lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_t *l = lv_label_create(b); lv_label_set_text(l, t);
	lv_obj_set_style_text_font(l, &inter_12, 0); lv_obj_set_style_text_color(l, lv_color_hex(0xf2f2f7), 0); lv_obj_center(l);
	lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
	return b;
}
int main(void)
{
	int cw = GW * CELL, ch = GH * CELL, W = cw + 16, H = ch + 66;
	lv_obj_t *s = ak_start("Life", W, H, 1);
	lv_obj_set_style_bg_color(s, lv_color_hex(0x1e1e20), 0);
	runb = button(s, "Pause", 8, on_run); button(s, "Random", 100, on_rand); button(s, "Glider gun", 192, on_gun);
	info = lv_label_create(s);
	lv_obj_set_style_text_font(info, &inter_12, 0); lv_obj_set_style_text_color(info, lv_color_hex(0x8e8e93), 0);
	lv_obj_set_pos(info, 8, H - 20);
	cbuf = malloc((size_t)cw * ch * 4);
	for (int i = 0; i < cw * ch; i++) cbuf[i] = 0xff0c0c0f;
	canvas = lv_canvas_create(s);
	lv_canvas_set_buffer(canvas, cbuf, cw, ch, LV_COLOR_FORMAT_XRGB8888);
	lv_obj_set_pos(canvas, 8, 42);
	lv_obj_add_flag(canvas, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_add_event_cb(canvas, on_paint, LV_EVENT_PRESSING, NULL);
	lv_obj_add_event_cb(canvas, on_paint, LV_EVENT_PRESSED, NULL);
	rnd = (unsigned)time(NULL);
	randomize();
	draw();
	lv_timer_create(tick, 40, NULL);
	ak_main();
}
