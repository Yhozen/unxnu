/* SPDX-License-Identifier: BSD-2-Clause */
/* Copyright (c) 2026 Gabriel Perez */
/* Darwin x86-64 system calls without a libc: syscall with rax = class<<24 | number,
 * arguments in rdi rsi rdx r10 r8 r9, error = CF set and the errno in rax. */
#pragma once
typedef unsigned long u64; typedef long i64; typedef unsigned int u32; typedef int i32;
typedef unsigned char u8; typedef unsigned short u16;
#define SYS_UNIX(n) (0x2000000L | (n))
#define SYS_MACH(n) (0x1000000L | (n))
static inline i64 dsys6(i64 n, i64 a, i64 b, i64 c, i64 d, i64 e, i64 f, int *err) {
	i64 ret; u8 cf;
	register i64 r10 __asm__("r10") = d, r8 __asm__("r8") = e, r9 __asm__("r9") = f;
	__asm__ volatile("syscall; setc %1" : "=a"(ret), "=r"(cf), "+r"(r10), "+r"(r8), "+r"(r9)
	    : "0"(n), "D"(a), "S"(b), "d"(c) : "rcx", "r11", "memory");
	if (err) *err = cf ? (int)ret : 0;
	return cf ? -ret : ret;
}
static inline i64 dsys2(i64 n, i64 a, i64 b, i64 *rdx_out) {
	i64 ret, rdx; u8 cf;
	__asm__ volatile("syscall; setc %2" : "=a"(ret), "=d"(rdx), "=r"(cf) : "0"(n), "D"(a), "S"(b) : "rcx", "r11", "r8", "r9", "r10", "memory");
	if (rdx_out) *rdx_out = rdx;
	return cf ? -ret : ret;
}
#define sys0(n) dsys6(n,0,0,0,0,0,0,0)
#define sys1(n,a) dsys6(n,(i64)(a),0,0,0,0,0,0)
#define sys3(n,a,b,c) dsys6(n,(i64)(a),(i64)(b),(i64)(c),0,0,0,0)
#define sys4(n,a,b,c,d) dsys6(n,(i64)(a),(i64)(b),(i64)(c),(i64)(d),0,0,0)
#define sys6(n,a,b,c,d,e,f) dsys6(n,(i64)(a),(i64)(b),(i64)(c),(i64)(d),(i64)(e),(i64)(f),0)

static inline u64 slen(const char *s) { u64 n = 0; while (s[n]) n++; return n; }
static inline void puts_(const char *s) { sys3(SYS_UNIX(4), 1, s, slen(s)); }
static inline void putu(u64 v) { char b[24]; int i = 23; b[i] = 0; do { b[--i] = '0' + v % 10; v /= 10; } while (v); puts_(b + i); }
static inline void putx(u64 v) { char b[20]; int i = 19; b[i] = 0; do { b[--i] = "0123456789abcdef"[v & 15]; v >>= 4; } while (v); b[--i]='x'; b[--i]='0'; puts_(b + i); }
void *memset(void *d, int c, u64 n) { u8 *p = d; while (n--) *p++ = (u8)c; return d; }
void *memcpy(void *d, const void *s, u64 n) { u8 *p = d; const u8 *q = s; while (n--) *p++ = *q++; return d; }
