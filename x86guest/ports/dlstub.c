// SPDX-License-Identifier: BSD-2-Clause
// No dyld on XNU/wasm, so no dlopen: QuickJS's native-module loader fails cleanly.
#include <stddef.h>
void *dlopen(const char *f, int m) { (void)f; (void)m; return NULL; }
void *dlsym(void *h, const char *s) { (void)h; (void)s; return NULL; }
int dlclose(void *h) { (void)h; return 0; }
char *dlerror(void) { return "dlopen: no dynamic loader on XNU/wasm (static binaries only)"; }
