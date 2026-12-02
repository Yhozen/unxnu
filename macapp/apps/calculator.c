/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Gabriel Perez
 * Calculator.app: its own process (a universal arm64 + x86_64 Mach-O), a window on the desktop through appkit. */
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "appkit.h"
#include "fonts.h"

static lv_obj_t *disp, *archl;
static double acc, cur;
static char op, buf[32] = "0";
static int typing;
static void show(double v)
{
	if (isnan(v)) snprintf(buf, sizeof buf, "Error");
	else if (fabs(v) < 1e15 && v == (long long)v) snprintf(buf, sizeof buf, "%lld", (long long)v);
	else snprintf(buf, sizeof buf, "%.10g", v);
}
static double apply(double a, char o, double b)
{
	switch (o) { case '+': return a + b; case '-': return a - b; case 'x': return a * b; case '/': return b ? a / b : NAN; }
	return b;
}
static void press(const char *k)
{
	if (isdigit((unsigned char)k[0]) || k[0] == '.') {
		if (!typing) { strcpy(buf, "0"); typing = 1; }
		if (k[0] == '.' && strchr(buf, '.')) return;
		if (strcmp(buf, "0") == 0 && k[0] != '.') buf[0] = 0;
		if (strlen(buf) < 12) strcat(buf, k);
		cur = atof(buf);
	} else if (!strcmp(k, "AC")) { acc = cur = 0; op = 0; typing = 0; strcpy(buf, "0"); }
	else if (!strcmp(k, "+/-")) { cur = -cur; show(cur); }
	else if (!strcmp(k, "%")) { cur /= 100; show(cur); }
	else if (!strcmp(k, "=")) { if (op) { cur = apply(acc, op, cur); op = 0; show(cur); } typing = 0; }
	else { if (op && typing) { cur = apply(acc, op, cur); show(cur); } acc = cur; op = k[0]; typing = 0; }
	lv_label_set_text(disp, buf);
}
static void on_click(lv_event_t *e) { press(lv_event_get_user_data(e)); }
static void on_key(unsigned c)
{
	char k[2] = { (char)c, 0 };
	if (isdigit(c) || c == '.' || c == '+' || c == '-' || c == '/' || c == '%') press(k);
	else if (c == '*' || c == 'x') press("x");
	else if (c == '=' || c == 13) press("=");
	else if (c == 27 || c == 'c') press("AC");
}

int main(void)
{
	int W = 232, H = 354;
	lv_obj_t *s = ak_start("Calculator", W, H, 1);
	lv_obj_set_style_bg_color(s, lv_color_hex(0x1e1e20), 0);
	archl = lv_label_create(s);
	lv_label_set_text_fmt(archl, "%s", ak_arch());
	lv_obj_set_style_text_font(archl, &inter_12, 0); lv_obj_set_style_text_color(archl, lv_color_hex(0x8e8e93), 0);
	lv_obj_set_pos(archl, 14, 8);
	disp = lv_label_create(s);
	lv_label_set_text(disp, "0");
	lv_obj_set_style_text_font(disp, &inter_48, 0); lv_obj_set_style_text_color(disp, lv_color_hex(0xffffff), 0);
	lv_obj_set_width(disp, W - 28); lv_obj_set_style_text_align(disp, LV_TEXT_ALIGN_RIGHT, 0);
	lv_obj_set_pos(disp, 14, 14);
	static const char *keys[] = { "AC", "+/-", "%", "/", "7", "8", "9", "x", "4", "5", "6", "-", "1", "2", "3", "+", "0", ".", "=" };
	int bw = 48, gap = 8, x0 = 12, y0 = 82;
	for (int i = 0, r = 0, c = 0; i < 19; i++) {
		int wide = !strcmp(keys[i], "0");
		uint32_t col = i < 3 ? 0xa5a5a5 : (c == 3 || !strcmp(keys[i], "=")) ? 0xff9f0a : 0x3a3a3c;
		lv_obj_t *k = lv_obj_create(s);
		lv_obj_remove_style_all(k);
		lv_obj_set_pos(k, x0 + c * (bw + gap), y0 + r * (bw + gap)); lv_obj_set_size(k, wide ? bw * 2 + gap : bw, bw);
		lv_obj_set_style_radius(k, LV_RADIUS_CIRCLE, 0);
		lv_obj_set_style_bg_opa(k, LV_OPA_COVER, 0);
		lv_obj_set_style_bg_color(k, lv_color_hex(col), 0);
		lv_obj_set_style_bg_color(k, lv_color_lighten(lv_color_hex(col), 60), LV_STATE_PRESSED);
		lv_obj_add_flag(k, LV_OBJ_FLAG_CLICKABLE);
		lv_obj_t *l = lv_label_create(k);
		lv_label_set_text(l, keys[i]);
		lv_obj_set_style_text_font(l, i < 3 ? &inter_16 : &inter_20, 0);
		lv_obj_set_style_text_color(l, lv_color_hex(i < 3 ? 0x000000 : 0xffffff), 0);
		if (wide) lv_obj_align(l, LV_ALIGN_LEFT_MID, 19, 0); else lv_obj_center(l);
		lv_obj_add_event_cb(k, on_click, LV_EVENT_CLICKED, (void *)keys[i]);
		c += wide ? 2 : 1;
		if (c >= 4) { c = 0; r++; }
	}
	ak_on_key(on_key);
	ak_main();
}
