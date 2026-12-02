// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright 2026 Gabriel Perez
// doomgeneric (GPL-2.0) platform layer for the XNU desktop: Doom.app is its own process; it draws 640x400 frames and
// sends them to the desktop (the window server) over the ws socketpair on fd 3, and gets keys and mouse back.
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "doomgeneric.h"
#include "doomkeys.h"
#include "kwfb.h"
#include "ws.h"

static int fd = -1;
static uint8_t *sendbuf;
static double frames, t_send, t_last;
static int stats;

static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static void write_all(const void *p, size_t n)
{
	const uint8_t *b = p;
	while (n) {
		ssize_t k = write(fd, b, n);
		if (k > 0) { b += k; n -= (size_t)k; continue; }
		if (k < 0 && errno == EAGAIN) { struct pollfd q = { fd, POLLOUT, 0 }; poll(&q, 1, 5); continue; }
		exit(0);   /* the desktop is gone */
	}
}

void DG_Init(void)
{
	const char *s = getenv("WS_FD");
	if (!s) { fprintf(stderr, "Doom: a desktop app; launch it from the desktop (Dock or Finder)\n"); exit(1); }
	fd = atoi(s); stats = getenv("AK_STATS") != NULL;
	fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
	sendbuf = malloc(sizeof(struct ws_hdr) + sizeof(struct ws_damage) + DOOMGENERIC_RESX * DOOMGENERIC_RESY * 4);
	struct ws_hdr hd = { WS_HELLO, sizeof(struct ws_hello) };
	struct ws_hello he = { DOOMGENERIC_RESX, DOOMGENERIC_RESY, WS_DARK, "Doom (Freedoom)" };
	write_all(&hd, sizeof hd); write_all(&he, sizeof he);
	t_last = now_ms();
}

void DG_DrawFrame(void)
{
	double a = now_ms();
	struct ws_hdr hd = { WS_DAMAGE, sizeof(struct ws_damage) + DOOMGENERIC_RESX * DOOMGENERIC_RESY * 4 };
	struct ws_damage dm = { 0, 0, DOOMGENERIC_RESX, DOOMGENERIC_RESY };
	memcpy(sendbuf, &hd, sizeof hd); memcpy(sendbuf + sizeof hd, &dm, sizeof dm);
	memcpy(sendbuf + sizeof hd + sizeof dm, DG_ScreenBuffer, DOOMGENERIC_RESX * DOOMGENERIC_RESY * 4);
	write_all(sendbuf, sizeof hd + hd.len);
	t_send += now_ms() - a; frames++;
	if (stats && now_ms() - t_last > 3000) {
		fprintf(stderr, "doom: %.1f fps, send %.1f ms/frame\n", frames * 1000 / (now_ms() - t_last), t_send / frames);
		frames = t_send = 0; t_last = now_ms();
	}
}

void DG_SleepMs(uint32_t ms) { usleep(ms * 1000); }
uint32_t DG_GetTicksMs(void) { return (uint32_t)now_ms(); }

/* keys from the desktop: kwfb codes → Doom keys */
static unsigned char doomkey(unsigned c)
{
	switch (c) {
	case 13: return KEY_ENTER;
	case 27: return KEY_ESCAPE;
	case 8: return KEY_BACKSPACE;
	case 9: return KEY_TAB;
	case KWFB_K_LEFT: return KEY_LEFTARROW;
	case KWFB_K_RIGHT: return KEY_RIGHTARROW;
	case KWFB_K_UP: return KEY_UPARROW;
	case KWFB_K_DOWN: return KEY_DOWNARROW;
	case KWFB_K_CTRL: return KEY_FIRE;
	case KWFB_K_SHIFT: return KEY_RSHIFT;
	case KWFB_K_ALT: return KEY_LALT;
	case ' ': return KEY_USE;
	}
	if (c >= 'A' && c <= 'Z') c += 32;
	return c < 128 ? (unsigned char)c : 0;
}
static struct { int pressed; unsigned char key; } kq[256];
static unsigned kh, kt;
static int mbtn;
static uint8_t inbuf[16384]; static size_t inn;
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
		if (hd.type == WS_QUIT) exit(0);
		if (hd.type == WS_EVENT && hd.len >= sizeof(struct kwfb_event)) {
			struct kwfb_event e; memcpy(&e, inbuf + off + sizeof hd, sizeof e);
			int pressed = -1; unsigned char key = 0;
			if (e.type == KWFB_EV_KEY_DOWN || e.type == KWFB_EV_KEY_UP) { pressed = e.type == KWFB_EV_KEY_DOWN; key = doomkey(e.code); }
			else if (e.type == KWFB_EV_MOUSE && (int)(e.buttons & 1) != mbtn) { mbtn = e.buttons & 1; pressed = mbtn; key = KEY_FIRE; }
			if (key && pressed >= 0 && kh - kt < 256) { kq[kh % 256].pressed = pressed; kq[kh % 256].key = key; kh++; }
		}
		off += sizeof hd + hd.len;
	}
	memmove(inbuf, inbuf + off, inn - off); inn -= off;
}
int DG_GetKey(int *pressed, unsigned char *key)
{
	if (kt == kh) pump();
	if (kt == kh) return 0;
	*pressed = kq[kt % 256].pressed; *key = kq[kt % 256].key; kt++;
	return 1;
}
void DG_SetWindowTitle(const char *title) { (void)title; }

int main(int argc, char **argv)
{
	static char *args[] = { "Doom", "-iwad", "/Applications/Doom.app/Contents/Resources/freedoom1.wad", NULL };
	if (argc < 2) { argc = 3; argv = args; }
	doomgeneric_Create(argc, argv);
	for (;;) doomgeneric_Tick();
}
