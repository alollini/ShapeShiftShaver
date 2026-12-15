/*
 *  mathlib.cpp - Math library wrapper
 *  Code largely derived from GNU libc
 *
 *  Kheperix (C) 2003-2005 Gwenole Beauchesne
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

#include "sysdeps.h"
#include "mathlib/mathlib.hpp"

#include <stdio.h>
#include <stdlib.h>


/**
 *		Arch-dependent optimizations
 **/

#if defined(__i386__)
#include "mathlib/mathlib-i386.cpp"
#endif

#if defined(__x86_64__) && defined(__GNUC__) && defined(__SIZEOF_INT128__)
// Fused multiply-add without the C library (0.1.53; see mathlib-x86_64.hpp)
#include <cpuid.h>
#include <string.h>
#include <xmmintrin.h>

int mathlib_fma_way;

// FMA3 usable: the instruction (CPUID 1, ECX bit 12) and an OS that keeps
// the AVX registers (OSXSAVE bit 27, AVX bit 28, XCR0 bits 1 and 2)
static bool host_has_fma3(void)
{
	unsigned a, b, c, d;
	if (!__get_cpuid(1, &a, &b, &c, &d))
		return false;
	const unsigned need = (1u << 12) | (1u << 27) | (1u << 28);
	if ((c & need) != need)
		return false;
	unsigned lo, hi;
	__asm__ volatile("xgetbv" : "=a"(lo), "=d"(hi) : "c"(0));
	return (lo & 6) == 6;
}

// The way, once (environment SSS_FMA=fma3, int or libm: tests, comparisons)
int mathlib_fma_choose(void)
{
	const bool fma3 = host_has_fma3();
	int w = fma3 ? 1 : 2;
	const char *e = getenv("SSS_FMA");
	if (e && !strcmp(e, "int")) w = 2;
	else if (e && !strcmp(e, "libm")) w = 3;
	else if (e && !strcmp(e, "fma3") && fma3) w = 1;
	mathlib_fma_way = w;
	return w;
}

__attribute__((target("fma"))) double mathlib_fma_fma3(double x, double y, double z)
{
	return __builtin_fma(x, y, z);
}
__attribute__((target("fma"))) float mathlib_fmaf_fma3(float x, float y, float z)
{
	return __builtin_fmaf(x, y, z);
}

typedef unsigned __int128 ml_u128;
static inline uint64 ml_bits(double d) { uint64 u; memcpy(&u, &d, 8); return u; }
static inline double ml_double(uint64 u) { double d; memcpy(&d, &u, 8); return d; }
static inline int ml_len64(uint64 v) { return 64 - __builtin_clzll(v); }		// v != 0
static inline int ml_len128(ml_u128 v)
{
	const uint64 hi = (uint64)(v >> 64);
	return hi ? 128 - __builtin_clzll(hi) : ml_len64((uint64)v);
}

// One host operation on values hidden from the compiler, for its flags only
static inline void ml_flag_op(double a, double b, bool mul)
{
	__asm__ volatile("" : "+x"(a), "+x"(b));
	double r = mul ? a * b : a + b;
	__asm__ volatile("" : : "x"(r));
}

// R * 2^ea (st: plus a nonzero part below R's last bit, less than it) cut to
// a multiple of 2^lsb, then rounded in MXCSR mode `mode` (0 nearest, 1 down,
// 2 up, 3 toward zero; sign s): the multiple's count in m (it may reach the
// next power of two). Returns whether anything was cut off.
static bool ml_round_to(ml_u128 R, bool st, int ea, int lsb, int s, int mode, ml_u128 &m)
{
	const int c = lsb - ea;				// low bits to cut
	bool g = false, rest = st;
	if (c <= 0)
		m = R << -c;
	else if (c >= 128) {				// (R stays below 2^127)
		m = 0;
		rest = st || R != 0;
	} else {
		m = R >> c;
		g = ((R >> (c - 1)) & 1) != 0;
		rest = st || (R & (((ml_u128)1 << (c - 1)) - 1)) != 0;
	}
	bool up = false;
	if (mode == 0) up = g && (rest || (m & 1));
	else if (mode == 1) up = s && (g || rest);
	else if (mode == 2) up = !s && (g || rest);
	m += up ? 1 : 0;
	return g || rest;
}

// The rare results of mathlib_fma_int near the ends of the double range
// (0.1.64; was the C library: MinGW's fma rounded subnormal results wrongly
// and raised inexact for exact infinities, on Windows hosts without FMA3).
// Rounded here with integers in the host's SSE mode, with the flags the FMA3
// instruction raises (x86: overflow; underflow when tiny after rounding to
// 53 bits and inexact): the same result on every host. t: exponent of R's
// leading bit (exact value R * 2^ea).
static double ml_fma_edge(ml_u128 R, bool st, int ea, int t, int s)
{
	const uint64 F = UVAL64(0x000fffffffffffff), sign = (uint64)s << 63;
	const int mode = (int)((_mm_getcsr() >> 13) & 3);
	ml_u128 m;
	const bool inexact = ml_round_to(R, st, ea, t < -1022 ? -1074 : t - 52, s, mode, m);
	if (t >= -1022) {					// normal, unless it overflows
		int e = t;
		if ((uint64)(m >> 53)) { m >>= 1; e++; }
		if (e > 1023) {
			ml_flag_op(0x1p600, 0x1p600, true);		// overflow, inexact
			const bool inf = mode == 0 || (mode == 1 && s) || (mode == 2 && !s);
			return ml_double(sign | (inf ? UVAL64(0x7ff0000000000000) : UVAL64(0x7fefffffffffffff)));
		}
		if (inexact)
			ml_flag_op(1.0, 0x1p-60, false);		// inexact
		return ml_double(sign | ((uint64)(e + 1023) << 52) | ((uint64)m & F));
	}
	if (inexact) {						// below 2^-1022: underflow unless rounding to 53 bits reaches it
		ml_u128 m53;
		ml_round_to(R, st, ea, t - 52, s, mode, m53);
		if (t == -1023 && (uint64)(m53 >> 53))
			ml_flag_op(1.0, 0x1p-60, false);
		else
			ml_flag_op(0x1p-600, 0x1p-600, true);	// underflow, inexact
	}
	return ml_double(sign | (uint64)m);	// subnormal; m = 2^52 is 2^-1022, the same bits
}

// x*y+z with integers: the exact sum, cut to 53 bits toward zero; the part
// cut off goes back as 1/4, 1/2 or 3/4 of the last place (nothing, less than
// half, half, more than half), and one host addition rounds the two in the
// current rounding mode: the right result and the right inexact flag in every
// mode. Results near the ends of the double range (subnormal, overflow):
// ml_fma_edge (rare). No C library: the same results on every host.
double mathlib_fma_int(double x, double y, double z)
{
	const uint64 ux = ml_bits(x), uy = ml_bits(y), uz = ml_bits(z);
	const int bx = (int)(ux >> 52) & 0x7ff, by = (int)(uy >> 52) & 0x7ff, bz = (int)(uz >> 52) & 0x7ff;
	if (bx == 0x7ff || by == 0x7ff || bz == 0x7ff) {
		// NaN or infinity: nothing is rounded. An infinite or NaN x or y
		// makes the product exact (or invalid); else z alone is the result
		// (a finite product, even one too big for a double, cannot change it)
		if (bx == 0x7ff || by == 0x7ff) {
			double p = x * y;
			__asm__("" : "+x"(p));
			return p + z;
		}
		__asm__("" : "+x"(z));
		return z + 0.0;					// (an SNaN made quiet, invalid: as fma)
	}
	if (x == 0 || y == 0) {				// exact product +-0: the sum as the host does it
		double p = x * y;
		__asm__("" : "+x"(p));			// (never fused)
		return p + z;
	}
	if (z == 0)							// one rounding of the exact product
		return x * y;
	const uint64 F = UVAL64(0x000fffffffffffff), H = UVAL64(0x0010000000000000);
	// terms m * 2^e: the exact product, the addend
	ml_u128 A = (ml_u128)((ux & F) | (bx ? H : 0)) * ((uy & F) | (by ? H : 0));
	ml_u128 B = (uz & F) | (bz ? H : 0);
	int ea = (bx ? bx : 1) + (by ? by : 1) - 2150, eb = (bz ? bz : 1) - 1075;
	int sa = (int)((ux ^ uy) >> 63), sb = (int)(uz >> 63);
	int na = ml_len128(A), nb = ml_len128(B);
	if (eb + nb > ea + na) {			// the term with the higher top bit first
		const ml_u128 t = A; A = B; B = t;
		int i = ea; ea = eb; eb = i;
		i = sa; sa = sb; sb = i;
		na = nb;
	}
	const int k = 126 - na;				// its top bit to bit 125
	A <<= k; ea -= k;
	bool st = false;					// bits of the other term below bit 0
	const int d = eb - ea;
	if (d >= 0) B <<= d;				// (its top stays below bit 126)
	else if (d <= -127) { st = true; B = 0; }
	else { st = (B & (((ml_u128)1 << -d) - 1)) != 0; B >>= -d; }
	ml_u128 R; int s = sa;
	if (sa == sb) R = A + B;
	else if (A >= B) R = A - B - (st ? 1 : 0);	// (with st, B < 2^106 << A)
	else { R = B - A; s = sb; }
	if (R == 0)
		return z - z;					// exact zero: +0, -0 rounding downward
	const int n = ml_len128(R);
	const int t = ea + n - 1;			// exponent of the leading bit
	if (t < -960 || t > 1000 || (st && n <= 53))
		return ml_fma_edge(R, st, ea, t, s);	// (st with n <= 53 cannot happen: st leaves 54+ bits)
	uint64 hm; int ue, code;			// hi = hm * 2^ue, hm of 53 bits
	if (n > 53) {
		const int c = n - 53;
		hm = (uint64)(R >> c);
		const bool g = ((R >> (c - 1)) & 1) != 0;
		const bool rest = st || (R & (((ml_u128)1 << (c - 1)) - 1)) != 0;
		ue = ea + c;
		code = (g ? 2 : 0) + (rest ? 1 : 0);
	} else {
		hm = (uint64)R << (53 - n);
		ue = ea - (53 - n);
		code = 0;
	}
	const uint64 sign = (uint64)s << 63;
	const double hi = ml_double(sign | ((uint64)(t + 1023) << 52) | (hm & F));
	if (!code)
		return hi;
	const uint64 lu = code == 1 ? (uint64)(ue - 2 + 1023) << 52
						: ((uint64)(ue - 1 + 1023) << 52) | (code == 3 ? UVAL64(1) << 51 : 0);
	double lo = ml_double(sign | lu);
	__asm__("" : "+x"(lo));				// added at run time, in the current mode
	return hi + lo;
}

// Single x*y+z rounded to nearest (AltiVec): the product of two singles is
// exact in double; the sum is rounded to odd in double (TwoSum gives the
// error), then once to single: right in every case (53 >= 24 + 2 bits). The
// host must round to nearest (TwoSum).
float mathlib_fmaf_rn_int(float x, float y, float z)
{
	const double p = (double)x * (double)y, w = z;
	if (!(p - p == 0) || !(w - w == 0))
		return (float)(p + w);			// NaN, infinity: nothing rounded (NaNs rebuilt by the caller)
	const double s = p + w;
	const double bb = s - p;
	const double e = (p - (s - bb)) + (w - bb);
	if (e == 0)
		return (float)s;
	uint64 u = ml_bits(s);
	if (!(u & 1))						// the odd neighbor, on the side of the exact sum
		u += ((e > 0) == (s > 0)) ? 1 : (uint64)-1;
	return (float)ml_double(u);
}
#endif


/**
 *		Helper functions
 **/

static void unimplemented(const char *function)
{
	fprintf(stderr, "MATHLIB: unimplemented function '%s', aborting execution\n", function);
	abort();
}


/**
 *		7.12.3.1  The fpclassify macro
 **/

int mathlib_fpclassifyf (float x)
{
	uint32 wx;
	int retval = FP_NORMAL;

	MATHLIB_GET_FLOAT_WORD (wx, x);
	wx &= 0x7fffffff;
	if (wx == 0)
		retval = FP_ZERO;
	else if (wx < 0x800000)
		retval = FP_SUBNORMAL;
	else if (wx >= 0x7f800000)
		retval = wx > 0x7f800000 ? FP_NAN : FP_INFINITE;

	return retval;
}

int mathlib_fpclassify (double x)
{
	uint32 hx, lx;
	int retval = FP_NORMAL;

	MATHLIB_EXTRACT_WORDS (hx, lx, x);
	lx |= hx & 0xfffff;
	hx &= 0x7ff00000;
	if ((hx | lx) == 0)
		retval = FP_ZERO;
	else if (hx == 0)
		retval = FP_SUBNORMAL;
	else if (hx == 0x7ff00000)
		retval = lx != 0 ? FP_NAN : FP_INFINITE;

	return retval;
}

int mathlib_fpclassifyl(long double x)
{
	unimplemented("fpclassifyl");
	return -1;
}


/**
 *		7.12.3.6  The signbit macro
 **/

int mathlib_signbitf (float x)
{
	int32 hx;

	MATHLIB_GET_FLOAT_WORD (hx, x);
	return hx & 0x80000000;
}

int mathlib_signbit (double x)
{
	int32 hx;

	MATHLIB_GET_HIGH_WORD (hx, x);
	return hx & 0x80000000;
}

int mathlib_signbitl(long double x)
{
	unimplemented("signbitl");
	return -1;
}


/**
 *		7.12.9.5  The lrint and llrint functions
 **/

#ifndef mathlib_lrint
long mathlib_lrint(double x)
{
	int32 j0;
	uint32 i0, i1;
	volatile double w;
	double t;
	long int result;
	int sx;

	static const double two52[2] = {
		 4.50359962737049600000e+15, /* 0x43300000, 0x00000000 */
		-4.50359962737049600000e+15, /* 0xC3300000, 0x00000000 */
	};

	MATHLIB_EXTRACT_WORDS (i0, i1, x);
	j0 = ((i0 >> 20) & 0x7ff) - 0x3ff;
	sx = i0 >> 31;
	i0 &= 0xfffff;
	i0 |= 0x100000;

	if (j0 < 20) {
		if (j0 < -1)
			return 0;
		else {
			w = two52[sx] + x;
			t = w - two52[sx];
			MATHLIB_EXTRACT_WORDS (i0, i1, t);
			j0 = ((i0 >> 20) & 0x7ff) - 0x3ff;
			i0 &= 0xfffff;
			i0 |= 0x100000;

			result = i0 >> (20 - j0);
		}
	}
	else if (j0 < (int32) (8 * sizeof (long int)) - 1) {
		if (j0 >= 52)
			result = ((long int) i0 << (j0 - 20)) | (i1 << (j0 - 52));
		else {
			w = two52[sx] + x;
			t = w - two52[sx];
			MATHLIB_EXTRACT_WORDS (i0, i1, t);
			j0 = ((i0 >> 20) & 0x7ff) - 0x3ff;
			i0 &= 0xfffff;
			i0 |= 0x100000;

			if (j0 == 20)
				result = (long int) i0;
			else
				result = ((long int) i0 << (j0 - 20)) | (i1 >> (52 - j0));
		}
	}
	else {
		/* The number is too large.  It is left implementation defined
		   what happens.  */
		return (long int) x;
	}

	return sx ? -result : result;
}
#endif


/**
 *		7.12.9.6  The round functions
 **/

float mathlib_roundf(float x)
{
	int32 i0, j0;
	static const float huge = 1.0e30;

	MATHLIB_GET_FLOAT_WORD (i0, x);
	j0 = ((i0 >> 23) & 0xff) - 0x7f;
	if (j0 < 23) {
		if (j0 < 0) {
			if (huge + x > 0.0F) {
				i0 &= 0x80000000;
				if (j0 == -1)
					i0 |= 0x3f800000;
			}
		}
		else {
			uint32 i = 0x007fffff >> j0;
			if ((i0 & i) == 0)
				/* X is integral.  */
				return x;
			if (huge + x > 0.0F) {
				/* Raise inexact if x != 0.  */
				i0 += 0x00400000 >> j0;
				i0 &= ~i;
			}
		}
    }
	else {
		if (j0 == 0x80)
			/* Inf or NaN.  */
			return x + x;
		else
			return x;
    }

	MATHLIB_SET_FLOAT_WORD (x, i0);
	return x;
}
