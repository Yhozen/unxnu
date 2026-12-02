// SPDX-License-Identifier: BSD-2-Clause
// Copyright 2026 Gabriel Perez
// The WebAssembly SIMD intrinsics pisco's rt/cpu.h and rt/avx.h use, in portable C (clang vector extensions and
// lane loops), so code lifted by pisco compiles for a native target (here arm64 Mach-O on XNU), not only for wasm.
#pragma once
#include <stdint.h>
typedef int32_t v128_t __attribute__((vector_size(16), aligned(16)));
typedef union { v128_t v; int8_t i8[16]; uint8_t u8[16]; int16_t i16[8]; uint16_t u16[8]; int32_t i32[4]; uint32_t u32[4];
                int64_t i64[2]; uint64_t u64[2]; } wsu_;
#define WS_IN(n, x) wsu_ n; n.v = (x)
#define WS_LANES(T, N, OP) { WS_IN(a_, a); WS_IN(b_, b); wsu_ r_; for (int i = 0; i < N; i++) r_.T[i] = OP; return r_.v; }
#define WS2(name, T, N, OP) static inline v128_t name(v128_t a, v128_t b) WS_LANES(T, N, OP)
#define WS1(name, T, N, OP) static inline v128_t name(v128_t a) { WS_IN(a_, a); wsu_ r_; for (int i = 0; i < N; i++) r_.T[i] = OP; return r_.v; }
#define WSAT(lo, hi, x) ((x) < (lo) ? (lo) : (x) > (hi) ? (hi) : (x))
static inline v128_t wasm_v128_and(v128_t a, v128_t b) { return a & b; }
static inline v128_t wasm_v128_or(v128_t a, v128_t b) { return a | b; }
static inline v128_t wasm_v128_bitselect(v128_t a, v128_t b, v128_t m) { return (a & m) | (b & ~m); }
static inline v128_t wasm_i8x16_splat(int8_t x) { wsu_ r; for (int i = 0; i < 16; i++) r.i8[i] = x; return r.v; }
static inline v128_t wasm_i64x2_make(int64_t a, int64_t b) { wsu_ r; r.i64[0] = a; r.i64[1] = b; return r.v; }
static inline uint32_t wasm_u32x4_extract_lane_(v128_t a, int n) { WS_IN(a_, a); return a_.u32[n]; }
#define wasm_u32x4_extract_lane(a, n) wasm_u32x4_extract_lane_((a), (n))
// arithmetic, saturating, min/max, averages
WS2(wasm_i8x16_add_sat, i8, 16, WSAT(-128, 127, a_.i8[i] + b_.i8[i])) WS2(wasm_i8x16_sub_sat, i8, 16, WSAT(-128, 127, a_.i8[i] - b_.i8[i]))
WS2(wasm_u8x16_add_sat, u8, 16, WSAT(0, 255, a_.u8[i] + b_.u8[i])) WS2(wasm_u8x16_sub_sat, u8, 16, WSAT(0, 255, a_.u8[i] - b_.u8[i]))
WS2(wasm_i16x8_add_sat, i16, 8, WSAT(-32768, 32767, a_.i16[i] + b_.i16[i])) WS2(wasm_i16x8_sub_sat, i16, 8, WSAT(-32768, 32767, a_.i16[i] - b_.i16[i]))
WS2(wasm_u16x8_add_sat, u16, 8, WSAT(0, 65535, a_.u16[i] + b_.u16[i])) WS2(wasm_u16x8_sub_sat, u16, 8, WSAT(0, 65535, a_.u16[i] - b_.u16[i]))
WS2(wasm_i16x8_mul, i16, 8, (int16_t)(a_.i16[i] * b_.i16[i])) WS2(wasm_i32x4_mul, i32, 4, (int32_t)((uint32_t)a_.i32[i] * (uint32_t)b_.i32[i]))
WS2(wasm_i8x16_min, i8, 16, a_.i8[i] < b_.i8[i] ? a_.i8[i] : b_.i8[i]) WS2(wasm_i8x16_max, i8, 16, a_.i8[i] > b_.i8[i] ? a_.i8[i] : b_.i8[i])
WS2(wasm_u8x16_min, u8, 16, a_.u8[i] < b_.u8[i] ? a_.u8[i] : b_.u8[i]) WS2(wasm_u8x16_max, u8, 16, a_.u8[i] > b_.u8[i] ? a_.u8[i] : b_.u8[i])
WS2(wasm_i16x8_min, i16, 8, a_.i16[i] < b_.i16[i] ? a_.i16[i] : b_.i16[i]) WS2(wasm_i16x8_max, i16, 8, a_.i16[i] > b_.i16[i] ? a_.i16[i] : b_.i16[i])
WS2(wasm_u16x8_min, u16, 8, a_.u16[i] < b_.u16[i] ? a_.u16[i] : b_.u16[i]) WS2(wasm_u16x8_max, u16, 8, a_.u16[i] > b_.u16[i] ? a_.u16[i] : b_.u16[i])
WS2(wasm_i32x4_min, i32, 4, a_.i32[i] < b_.i32[i] ? a_.i32[i] : b_.i32[i]) WS2(wasm_i32x4_max, i32, 4, a_.i32[i] > b_.i32[i] ? a_.i32[i] : b_.i32[i])
WS2(wasm_u32x4_min, u32, 4, a_.u32[i] < b_.u32[i] ? a_.u32[i] : b_.u32[i]) WS2(wasm_u32x4_max, u32, 4, a_.u32[i] > b_.u32[i] ? a_.u32[i] : b_.u32[i])
WS2(wasm_u8x16_avgr, u8, 16, (a_.u8[i] + b_.u8[i] + 1) >> 1) WS2(wasm_u16x8_avgr, u16, 8, (a_.u16[i] + b_.u16[i] + 1) >> 1)
WS1(wasm_i8x16_abs, i8, 16, (int8_t)(a_.i8[i] < 0 ? -a_.i8[i] : a_.i8[i])) WS1(wasm_i16x8_abs, i16, 8, (int16_t)(a_.i16[i] < 0 ? -a_.i16[i] : a_.i16[i]))
WS1(wasm_i32x4_abs, i32, 4, (int32_t)(a_.i32[i] < 0 ? -(uint32_t)a_.i32[i] : (uint32_t)a_.i32[i]))
// comparisons: all ones or zero per lane
WS2(wasm_i8x16_eq, i8, 16, a_.i8[i] == b_.i8[i] ? -1 : 0) WS2(wasm_i8x16_gt, i8, 16, a_.i8[i] > b_.i8[i] ? -1 : 0)
WS2(wasm_i16x8_eq, i16, 8, a_.i16[i] == b_.i16[i] ? -1 : 0) WS2(wasm_i16x8_gt, i16, 8, a_.i16[i] > b_.i16[i] ? -1 : 0)
WS2(wasm_i32x4_eq, i32, 4, a_.i32[i] == b_.i32[i] ? -1 : 0) WS2(wasm_i32x4_gt, i32, 4, a_.i32[i] > b_.i32[i] ? -1 : 0)
WS2(wasm_i64x2_eq, i64, 2, a_.i64[i] == b_.i64[i] ? -1 : 0) WS2(wasm_i64x2_gt, i64, 2, a_.i64[i] > b_.i64[i] ? -1 : 0)
// shifts by a scalar (wasm takes the count modulo the lane width)
static inline v128_t wasm_i8x16_shr(v128_t a, uint32_t n) { WS_IN(a_, a); wsu_ r; for (int i = 0; i < 16; i++) r.i8[i] = (int8_t)(a_.i8[i] >> (n & 7)); return r.v; }
static inline v128_t wasm_i32x4_shr(v128_t a, uint32_t n) { WS_IN(a_, a); wsu_ r; for (int i = 0; i < 4; i++) r.i32[i] = a_.i32[i] >> (n & 31); return r.v; }
static inline v128_t wasm_u32x4_shr(v128_t a, uint32_t n) { WS_IN(a_, a); wsu_ r; for (int i = 0; i < 4; i++) r.u32[i] = a_.u32[i] >> (n & 31); return r.v; }
// narrowing (a's lanes first, then b's), saturating
#define WSNARROW(name, TO, FROM, N, LO, HI) static inline v128_t name(v128_t a, v128_t b) { WS_IN(a_, a); WS_IN(b_, b); wsu_ r; \
  for (int i = 0; i < N; i++) { r.TO[i] = WSAT(LO, HI, a_.FROM[i]); r.TO[i + N] = WSAT(LO, HI, b_.FROM[i]); } return r.v; }
WSNARROW(wasm_i8x16_narrow_i16x8, i8, i16, 8, -128, 127) WSNARROW(wasm_u8x16_narrow_i16x8, u8, i16, 8, 0, 255)
WSNARROW(wasm_i16x8_narrow_i32x4, i16, i32, 4, -32768, 32767) WSNARROW(wasm_u16x8_narrow_i32x4, u16, i32, 4, 0, 65535)
// widening
#define WSEXT(name, TO, FROM, N, OFF) static inline v128_t name(v128_t a) { WS_IN(a_, a); wsu_ r; for (int i = 0; i < N; i++) r.TO[i] = a_.FROM[i + OFF]; return r.v; }
WSEXT(wasm_i16x8_extend_low_i8x16, i16, i8, 8, 0) WSEXT(wasm_i16x8_extend_high_i8x16, i16, i8, 8, 8)
WSEXT(wasm_u16x8_extend_low_u8x16, u16, u8, 8, 0) WSEXT(wasm_u16x8_extend_high_u8x16, u16, u8, 8, 8)
WSEXT(wasm_i32x4_extend_low_i16x8, i32, i16, 4, 0) WSEXT(wasm_u32x4_extend_low_u16x8, u32, u16, 4, 0)
WSEXT(wasm_i64x2_extend_low_i32x4, i64, i32, 2, 0) WSEXT(wasm_u64x2_extend_low_u32x4, u64, u32, 2, 0)
#define WSEXTMUL(name, TO, FROM, N, OFF) static inline v128_t name(v128_t a, v128_t b) { WS_IN(a_, a); WS_IN(b_, b); wsu_ r; \
  for (int i = 0; i < N; i++) r.TO[i] = (__typeof__(r.TO[0]))a_.FROM[i + OFF] * b_.FROM[i + OFF]; return r.v; }
WSEXTMUL(wasm_i32x4_extmul_low_i16x8, i32, i16, 4, 0) WSEXTMUL(wasm_i32x4_extmul_high_i16x8, i32, i16, 4, 4)
WSEXTMUL(wasm_u32x4_extmul_low_u16x8, u32, u16, 4, 0) WSEXTMUL(wasm_u32x4_extmul_high_u16x8, u32, u16, 4, 4)
WSEXTMUL(wasm_u64x2_extmul_low_u32x4, u64, u32, 2, 0)
static inline v128_t wasm_u16x8_extadd_pairwise_u8x16(v128_t a) { WS_IN(a_, a); wsu_ r; for (int i = 0; i < 8; i++) r.u16[i] = a_.u8[2 * i] + a_.u8[2 * i + 1]; return r.v; }
static inline v128_t wasm_u32x4_extadd_pairwise_u16x8(v128_t a) { WS_IN(a_, a); wsu_ r; for (int i = 0; i < 4; i++) r.u32[i] = a_.u16[2 * i] + a_.u16[2 * i + 1]; return r.v; }
static inline v128_t wasm_i32x4_dot_i16x8(v128_t a, v128_t b) { WS_IN(a_, a); WS_IN(b_, b); wsu_ r;
  for (int i = 0; i < 4; i++) r.i32[i] = (int32_t)((uint32_t)(a_.i16[2 * i] * b_.i16[2 * i]) + (uint32_t)(a_.i16[2 * i + 1] * b_.i16[2 * i + 1])); return r.v; }
// lane masks and swizzle
static inline uint32_t wasm_i8x16_bitmask(v128_t a) { WS_IN(a_, a); uint32_t m = 0; for (int i = 0; i < 16; i++) m |= (uint32_t)(a_.u8[i] >> 7) << i; return m; }
static inline uint32_t wasm_i32x4_bitmask(v128_t a) { WS_IN(a_, a); uint32_t m = 0; for (int i = 0; i < 4; i++) m |= (a_.u32[i] >> 31) << i; return m; }
static inline uint32_t wasm_i64x2_bitmask(v128_t a) { WS_IN(a_, a); uint32_t m = 0; for (int i = 0; i < 2; i++) m |= (uint32_t)(a_.u64[i] >> 63) << i; return m; }
static inline v128_t wasm_i8x16_swizzle(v128_t a, v128_t s) { WS_IN(a_, a); WS_IN(s_, s); wsu_ r; for (int i = 0; i < 16; i++) r.u8[i] = s_.u8[i] < 16 ? a_.u8[s_.u8[i]] : 0; return r.v; }
// constant shuffles (lane indices 0..N-1 from a, N..2N-1 from b)
#define wasm_i32x4_shuffle(a, b, c0, c1, c2, c3) ((v128_t)__builtin_shufflevector((v128_t)(a), (v128_t)(b), c0, c1, c2, c3))
typedef int16_t ws_i16x8_ __attribute__((vector_size(16)));
#define wasm_i16x8_shuffle(a, b, c0, c1, c2, c3, c4, c5, c6, c7) \
  ((v128_t)__builtin_shufflevector((ws_i16x8_)(a), (ws_i16x8_)(b), c0, c1, c2, c3, c4, c5, c6, c7))
