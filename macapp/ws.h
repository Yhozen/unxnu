/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Gabriel Perez
 * The window protocol between the desktop (the window server) and an app it launched: a socketpair, the app's end on
 * fd 3 (WS_FD). Messages: a header, then len bytes. The app draws its window's content in its own memory and sends
 * the rectangles that changed; the desktop composites them into the window and sends the app its input. */
#ifndef WS_H
#define WS_H
#include <stdint.h>
enum { WS_HELLO = 1, WS_DAMAGE = 2, WS_EVENT = 3, WS_QUIT = 4 };
struct ws_hdr { uint32_t type, len; };
struct ws_hello { uint32_t w, h, flags; char title[64]; };   /* flags: WS_DARK */
#define WS_DARK 1
struct ws_damage { uint32_t x, y, w, h; };                    /* then w*h XRGB8888 pixels, row by row */
#endif
