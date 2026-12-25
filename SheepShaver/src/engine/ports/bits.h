/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Ptolemy-Ports: numbers with decimals, taken apart into whole ones: for fma-bits.c and g4.c. */
#pragma once
#include <stdint.h>
#define SIGN64 (UINT64_C(1) << 63)
#define INF64 (UINT64_C(0x7FF) << 52)
#define DIGITS ((UINT64_C(1) << 52) - 1)
typedef unsigned __int128 u128;
#define INSIDE static inline __attribute__((always_inline, target("general-regs-only")))

/* A result before its rounding: its first digit in bit 127, a mark in bit 0 for what is lost, the exponent as a double
 * writes it. All digits 0: nothing is left. */
typedef struct {
    u128 r;
    int ex;
    uint64_t sign;
} Exact;
INSIDE Exact first_digit(u128 r, int ex, uint64_t sign) {
    int n = (uint64_t)(r >> 64) ? __builtin_clzll((uint64_t)(r >> 64)) : 64 + __builtin_clzll((uint64_t)r | 1);
    return (Exact){r << n, ex + 127 - n + 1023, sign};
}
/* 53 digits, the first one not 0, and the exponent of the last one. Not for 0. */
INSIDE uint64_t digits(uint64_t x, int *e) {
    uint64_t m = x & DIGITS;
    *e = (int)(x >> 52 & 0x7FF) - 1075;
    if (x & INF64)
        return m | UINT64_C(1) << 52;
    int n = __builtin_clzll(m) - 11;
    *e += 1 - n;
    return m << n;
}
/* a * c + b: finite numbers, a and c not 0. Both terms with their first digit at 124 or 125; the smaller one moves right. */
INSIDE Exact multiply_add(uint64_t a, uint64_t c, uint64_t b) {
    uint64_t sign = (a ^ c) & SIGN64, sign_b = b & SIGN64;
    int ea, ec, eb;
    u128 p = (u128)digits(a, &ea) * digits(c, &ec) << 20, q, *low = &q;
    int ep = ea + ec - 20;
    if (!(b & ~SIGN64))
        return first_digit(p, ep, sign);
    q = (u128)digits(b, &eb) << 73;
    int n = ep - (eb - 73), ex = ep;
    if (n < 0)
        low = &p, ex = eb - 73, n = -n;
    if (n)
        *low = n > 127 ? 1 : *low >> n | !!(*low << (128 - n));
    if (sign == sign_b)
        return first_digit(p + q, ex, sign);
    return p >= q ? first_digit(p - q, ex, sign) : first_digit(q - p, ex, sign_b);
}
