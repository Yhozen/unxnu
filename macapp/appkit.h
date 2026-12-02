/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Gabriel Perez
 * appkit: an app's side of the window protocol (ws.h), with LVGL: ak_start() returns the screen to build the window in;
 * ak_main() runs it. Run outside the desktop (no WS_FD), an app says so and exits. */
#ifndef APPKIT_H
#define APPKIT_H
#include "lvgl.h"
lv_obj_t *ak_start(const char *title, int w, int h, unsigned flags);
void ak_on_key(void (*fn)(unsigned code));
void ak_main(void) __attribute__((noreturn));
const char *ak_arch(void);
#endif
