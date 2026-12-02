// SPDX-License-Identifier: BSD-2-Clause
// Copyright 2026 Gabriel Perez
// __thread on XNU/wasm without dyld: musl's static TLS holds the Mach-O TLV template.
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
static __thread int counter = 1000;                  // __thread_data
static __thread char name[32] = "main";              // __thread_data
static __thread long zeroed[64];                     // __thread_bss
static __thread _Alignas(64) unsigned char aligned[8]; // 64-byte aligned TLV
static int bad;
static void *work(void *arg) {
	int id = (int)(intptr_t)arg;
	if (counter != 1000 || strcmp(name, "main") || zeroed[63] || ((uintptr_t)aligned & 63)) bad++;
	snprintf(name, sizeof name, "worker-%d", id);
	for (int i = 0; i < 1000 * (id + 1); i++) { counter++; zeroed[i & 63]++; }
	return (void *)(intptr_t)(counter * 100 + (int)strlen(name));
}
int main(void) {
	pthread_t t[4]; long sum = 0;
	for (int i = 0; i < 4; i++) pthread_create(&t[i], 0, work, (void *)(intptr_t)i);
	for (int i = 0; i < 4; i++) { void *r; pthread_join(t[i], &r); sum += (intptr_t)r; printf("  thread %d: counter %ld, strlen(name) %ld\n", i, (intptr_t)r / 100, (intptr_t)r % 100); }
	counter += 1;
#if defined(__x86_64__)
	const char *isa = "x86_64";
#else
	const char *isa = "arm64";
#endif
	printf("%s __thread: main counter %d (expect 1001), name \"%s\", zeroed[0] %ld, 64-aligned %s, %s\n", isa, counter, name, zeroed[0],
		((uintptr_t)aligned & 63) ? "NO" : "yes", (!bad && sum == 200000 + 300000 + 400000 + 500000 + 4 * 8) ? "PASS" : "FAIL");
	return bad;
}
