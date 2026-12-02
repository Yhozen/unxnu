/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Gabriel Perez
 * User-side view of XNU/wasm's /dev/fb0 (kernel side: xu/xnu-src/bsd/sys/kwfb.h, same layout).
 * The musl sysroot has Linux's _IO macros; XNU's ioctls are BSD-encoded, so the numbers are spelled out here. */
#ifndef KWFB_USER_H
#define KWFB_USER_H
#include <stdint.h>
#define KWFB_BSD_IOC(inout, g, n, t) ((unsigned)(inout) | ((unsigned)(sizeof(t) & 0x1fff) << 16) | ((g) << 8) | (n))
enum { KWFB_EV_MOUSE = 1, KWFB_EV_KEY_DOWN = 2, KWFB_EV_KEY_UP = 3, KWFB_EV_WHEEL = 4 };
struct kwfb_event { uint16_t type, code; int32_t x, y; uint32_t buttons; };
struct kwfb_info { uint32_t width, height, stride, seq; };
struct kwfb_present { uint64_t buf; uint32_t stride, x, y, w, h, pad; };
#define KWFB_POLL_MAX 32
struct kwfb_poll { uint32_t n, pad; struct kwfb_event ev[KWFB_POLL_MAX]; };
#define KWFB_INFO    KWFB_BSD_IOC(0x40000000u, 'K', 1, struct kwfb_info)
#define KWFB_PRESENT KWFB_BSD_IOC(0x80000000u, 'K', 2, struct kwfb_present)
#define KWFB_POLL    KWFB_BSD_IOC(0xC0000000u, 'K', 3, struct kwfb_poll)
#define KWFB_K_LEFT 0xE001
#define KWFB_K_RIGHT 0xE002
#define KWFB_K_UP 0xE003
#define KWFB_K_CTRL 0xE010   /* modifiers, sent alone as key down/up (for games) */
#define KWFB_K_SHIFT 0xE011
#define KWFB_K_ALT 0xE012
#define KWFB_K_CMD 0xE100           /* + a lowercase letter: a ⌘ shortcut, handled by the desktop itself */
#define KWFB_K_SPOTLIGHT 0xE120     /* ⌃Space / ⌘Space */
#define KWFB_K_MISSION 0xE180       /* F3 / ⌃↑ */
#define KWFB_K_DOWN 0xE004
#endif
