/*
 *  ppc-operations.cpp - PowerPC specific operations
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

#ifndef PPC_OPERATIONS_H
#define PPC_OPERATIONS_H

#include <math.h>
#include "mathlib/mathlib.hpp"

/**
 *	Define an unary/binary/trinary operation
 *
 *		NAME	Name of the operation
 *		TYPE	Type of operands and result
 *		EXPR	C++ expression defining the operation, parameters are x/y/z/t
 **/

#define DEFINE_ALIAS_OP(NAME, T_NAME, TYPE)		\
typedef op_template_##T_NAME<TYPE> op_##NAME

#define DEFINE_OP1(NAME, TYPE, EXPR)			\
struct op_##NAME {								\
	static inline TYPE apply(TYPE x) {			\
		return EXPR;							\
	}											\
}

#define DEFINE_TEMPLATE_OP1(NAME, EXPR)			\
template< class TYPE >							\
DEFINE_OP1(template_##NAME, TYPE, EXPR)

#define DEFINE_OP2(NAME, TYPE, EXPR)			\
struct op_##NAME {								\
	static inline TYPE apply(TYPE x, TYPE y) {	\
		return EXPR;							\
	}											\
}

#define DEFINE_TEMPLATE_OP2(NAME, EXPR)			\
template< class TYPE >							\
DEFINE_OP2(template_##NAME, TYPE, EXPR)

#define DEFINE_OP3(NAME, TYPE, EXPR)					\
struct op_##NAME {										\
	static inline TYPE apply(TYPE x, TYPE y, TYPE z) {	\
		return EXPR;									\
	}													\
}

#define DEFINE_OP4(NAME, TYPE, EXPR)							\
struct op_##NAME {												\
	static inline TYPE apply(TYPE x, TYPE y, TYPE z, TYPE t) {	\
		return EXPR;											\
	}															\
}

// Basic operations

DEFINE_TEMPLATE_OP1(nop, x);
DEFINE_TEMPLATE_OP2(add, x + y);
DEFINE_TEMPLATE_OP2(sub, x - y);
DEFINE_TEMPLATE_OP2(mul, x * y);
DEFINE_TEMPLATE_OP2(div, x / y);
DEFINE_TEMPLATE_OP2(and, x & y);
DEFINE_TEMPLATE_OP2(or,  x | y);
DEFINE_TEMPLATE_OP2(xor, x ^ y);
DEFINE_TEMPLATE_OP2(orc, x | ~y);
DEFINE_TEMPLATE_OP2(andc,x & ~y);
DEFINE_TEMPLATE_OP2(nand,~(x & y));
DEFINE_TEMPLATE_OP2(nor, ~(x | y));
DEFINE_TEMPLATE_OP2(eqv, ~(x ^ y));

// Integer basic operations

DEFINE_ALIAS_OP(nop, nop, uint32);
DEFINE_ALIAS_OP(add, add, uint32);
DEFINE_ALIAS_OP(sub, sub, uint32);
DEFINE_ALIAS_OP(mul, mul, uint32);
// Signed multiply keeps the low 32 bits, as the PowerPC does: done in
// unsigned, since a signed overflow is undefined in C++ (0.1.50)
DEFINE_OP2(smul, int32, (int32)((uint32)x * (uint32)y));
DEFINE_ALIAS_OP(div, div, uint32);
DEFINE_ALIAS_OP(sdiv,div, int32);
DEFINE_OP1(neg, uint32, -x);
DEFINE_OP1(compl, uint32, ~x);
DEFINE_OP2(mod, uint32, x % y);
DEFINE_ALIAS_OP(and, and, uint32);
DEFINE_ALIAS_OP(or,  or,  uint32);
DEFINE_ALIAS_OP(xor, xor, uint32);
DEFINE_ALIAS_OP(orc, orc, uint32);
DEFINE_ALIAS_OP(andc,andc,uint32);
DEFINE_ALIAS_OP(nand,nand,uint32);
DEFINE_ALIAS_OP(nor, nor, uint32);
DEFINE_ALIAS_OP(eqv, eqv, uint32);
DEFINE_OP2(shll, uint32, x << y);
DEFINE_OP2(shrl, uint32, x >> y);
DEFINE_OP2(shra, uint32, (int32)x >> y);
// Rotations: "& 31" so a rotation by 0 never shifts by 32, which C++ leaves
// undefined (x86 and arm64 happened to give the right answer; a compiler
// that sees the 0 may not). rlwinm with SH 0 is common. (0.1.50)
DEFINE_OP2(rotl, uint32, ((x << (y & 31)) | (x >> ((32 - y) & 31))));
DEFINE_OP2(rotr, uint32, ((x >> (y & 31)) | (x << ((32 - y) & 31))));

DEFINE_OP4(ppc_rlwimi, uint32, (op_rotl::apply(x, y) & z) | (t & ~z));
DEFINE_OP3(ppc_rlwinm, uint32, (op_rotl::apply(x, y) & z));
DEFINE_OP3(ppc_rlwnm, uint32, (op_rotl::apply(x, (y & 0x1f)) & z));

DEFINE_ALIAS_OP(add_64, add, uint64);
DEFINE_ALIAS_OP(sub_64, sub, uint64);
DEFINE_ALIAS_OP(smul_64,mul,  int64);
DEFINE_ALIAS_OP(and_64, and, uint64);
DEFINE_ALIAS_OP(andc_64,andc,uint64);
DEFINE_ALIAS_OP(or_64,  or,  uint64);
DEFINE_ALIAS_OP(nor_64, nor, uint64);
DEFINE_ALIAS_OP(xor_64, xor, uint64);

// Floating-point basic operations

DEFINE_OP1(fnop, double, x);
DEFINE_OP1(fabs, double, fabs(x));
DEFINE_OP2(fadd, double, x + y);
DEFINE_OP2(fdiv, double, x / y);
DEFINE_OP3(fmadd, double, mathlib_fmadd(x, y, z));
DEFINE_OP3(fmsub, double, mathlib_fmsub(x, y, z));
DEFINE_OP2(fmul, double, x * y);
DEFINE_OP1(fnabs, double, -fabs(x));
DEFINE_OP1(fneg, double, -x);
// fnmadd/fnmsub negate after rounding, and a NaN keeps its sign (Book I).
// The empty asm keeps the negation apart from the fused multiply-add: clang
// merges -fma() into arm64 "fnmadd", which rounds the NEGATED value (1 ulp
// off when rounding toward +/-infinity; seen on the M4 against a real G4).
static inline double fp_negate_unless_nan(double r)
{
#if defined(__GNUC__) && defined(__aarch64__)
	__asm__("" : "+w"(r));
#elif defined(__GNUC__) && defined(__x86_64__)
	__asm__("" : "+x"(r));
#elif defined(__GNUC__)
	__asm__("" : "+m"(r));
#endif
	return isnan(r) ? r : -r;
}
DEFINE_OP3(fnmadd, double, fp_negate_unless_nan(mathlib_fmadd(x, y, z)));
DEFINE_OP3(fnmsub, double, fp_negate_unless_nan(mathlib_fmsub(x, y, z)));
// Single-precision fused forms: the G4 rounds the exact x*y+z of the FULL
// double operands once to single, even when an operand is not a single value
// (probe 1.3 fpscr-seq; casting the operands to float first was wrong).
// Here fma() in double; the single rounding, and the negation of fnmadds/
// fnmsubs after it, are done by ppc-execute.cpp (fp_finish).
DEFINE_OP3(fmadds, double, mathlib_fmadd(x, y, z));
DEFINE_OP3(fmsubs, double, mathlib_fmsub(x, y, z));
DEFINE_OP3(fnmadds, double, mathlib_fmadd(x, y, z));	// negated by fp_finish
DEFINE_OP3(fnmsubs, double, mathlib_fmsub(x, y, z));	// negated by fp_finish
DEFINE_OP2(fsub, double, x - y);
DEFINE_OP3(fsel, double, (x >= 0.0) ? y : z);
// A6: the four estimate instructions, bit-exact with the G4 (7447A). Tables
// read from ShapeShift Probe 1.2 sweeps run on the real G4 (1 Dec 2026),
// checked on every G4 sample: tools/probe/results/G4-...-probe1.2.txt.
// Special values (0, inf, NaN, negative) give the IEEE results; FPSCR bits
// for fres/frsqrte are set by the caller (A5, ppc-execute.cpp).
// vrefp: out = B - S*t, t = mantissa bits 9..17 (s = top 5 bits)
static const uint32 g4_vrefp_B[32] = {
	16775168, 16267264, 15788544, 15337472, 14911488, 14508544, 14127104, 13764608,
	13420544, 13093376, 12781568, 12484608, 12200960, 11929600, 11670528, 11422208,
	11184128, 10955776, 10737152, 10526208, 10323968, 10129408, 9940480, 9762816,
	9585664, 9420288, 9254912, 9100800, 8946688, 8802304, 8657920, 8522752
};
static const uint16 g4_vrefp_S[32] = {
	993, 935, 881, 832, 787, 746, 708, 672,
	639, 609, 581, 554, 530, 507, 485, 465,
	446, 428, 411, 395, 380, 366, 347, 347,
	323, 323, 301, 301, 282, 282, 264, 262
};
// vrsqrtefp: out = ((B << 10) - S*t) >> 2, t = mantissa bits 9..18,
// index = (biased exponent & 1) << 4 | top 4 mantissa bits
static const uint16 g4_vrsqrtefp_B[32] = {
	46333, 44951, 43685, 42520, 41444, 40446, 39516, 38648,
	37834, 37070, 36350, 35671, 35028, 34419, 33841, 33291,
	65524, 63570, 61780, 60132, 58610, 57198, 55884, 54656,
	53506, 52426, 51408, 50446, 49538, 48676, 47858, 47080
};
static const uint16 g4_vrsqrtefp_S[32] = {
	1384, 1267, 1165, 1077, 999, 930, 869, 814,
	764, 720, 680, 643, 609, 579, 550, 523,
	1956, 1792, 1648, 1522, 1412, 1316, 1228, 1150,
	1082, 1018, 962, 910, 862, 818, 778, 742
};
// frsqrte: result = T/256 * 2^-j; index = (unbiased exponent & 1) << 4 | top 4 bits
static const uint8 g4_frsqrte_T[32] = {
	252, 245, 238, 232, 226, 221, 216, 211,
	207, 203, 199, 195, 192, 189, 185, 182,
	178, 173, 168, 164, 160, 156, 153, 149,
	146, 143, 141, 138, 136, 133, 131, 129
};

static inline uint64 fp_bits(double x) { union { double d; uint64 i; } u; u.d = x; return u.i; }
static inline uint32 fp_bits(float x) { union { float f; uint32 i; } u; u.f = x; return u.i; }

// fres: 1/x truncated to 12 significant bits. The caller (FP = float) then
// rounds it to single with FPSCR[RN]: overflow and tiny results come out as
// on the G4 (inf or FLT_MAX, 0 or the smallest denormal, by rounding mode).
// No host FP operation here: the G4's flags (A5) are those of that final
// rounding only, the estimate itself counts as exact.
static inline double g4_fres(double x)
{
	uint64 u = fp_bits(x);
	int e = (int)((u >> 52) & 0x7ff);
	uint64 m = u & UVAL64(0x000fffffffffffff);
	if (e == 0x7ff)
		return m ? x : copysign(0.0, x);		// NaN (rebuilt by the caller), +-inf -> +-0
	if (e == 0)							// +-0 -> +-inf (ZX set by the caller)
		return copysign(m ? ldexp(1.0, 200) : HUGE_VAL, x);	// denormal: far above FLT_MAX
	int E = e - 1023;
	if (E < -130) return copysign(ldexp(1.0, 200), x);	// rounds like any overflow
	if (E > 160) return copysign(ldexp(1.0, -200), x);	// rounds like any tiny value
	uint64 mx = m | UVAL64(0x0010000000000000);		// f = mx / 2^52 in [1,2)
	uint64 n = m ? UVAL64(0xffffffffffffffff) / mx : 4096;	// floor(2^12 / f)
	return copysign(ldexp((double)n, -12 - E), x);
}

// The same estimate for any finite x but 0, in two parts: n * 2^(-12 - E),
// n = 4096 for a power of two, else 2048..4095; a denormal double counts with
// its true exponent (2^-1074: E = -1074). For the results with the overflow
// or underflow exception enabled, whose exponent moves by 192 (0.1.67).
static inline int g4_fres_parts(double x, int &E)
{
	const uint64 u = fp_bits(x);
	int e = (int)((u >> 52) & 0x7ff);
	uint64 m = u & UVAL64(0x000fffffffffffff);
	if (e == 0) {
		e = 1;
		while (!(m & UVAL64(0x0010000000000000))) { m <<= 1; e--; }
		m &= UVAL64(0x000fffffffffffff);
	}
	E = e - 1023;
	return m ? (int)(UVAL64(0xffffffffffffffff) / (m | UVAL64(0x0010000000000000))) : 4096;
}

// frsqrte: a 32-entry table (exponent parity, top 4 mantissa bits), 8 bits.
// No host FP operation (A5: the G4 never sets XX/FI/FR for frsqrte).
static inline double g4_frsqrte(double x)
{
	uint64 u = fp_bits(x);
	int e = (int)((u >> 52) & 0x7ff);
	uint64 m = u & UVAL64(0x000fffffffffffff);
	if (e == 0x7ff && m) return x;				// NaN (rebuilt by the caller)
	if (e == 0 && m == 0) return copysign(HUGE_VAL, x);	// +-0 -> +-inf (ZX)
	if (u >> 63) return __builtin_nan("");			// negative: default NaN (VXSQRT)
	if (e == 0x7ff) return 0.0;				// +inf -> +0
	int E = e - 1023;
	if (e == 0) {						// denormal: normalize
		int sh = 0;
		while (!(m & UVAL64(0x0010000000000000))) { m <<= 1; sh++; }
		E = -1022 - sh; m &= UVAL64(0x000fffffffffffff);
	}
	int p = E & 1, j = (E - p) / 2;			// x = f * 4^j * 2^p
	return ldexp((double)g4_frsqrte_T[(p << 4) | (int)(m >> 48)], -8 - j);
}

// vrefp/vrsqrtefp (AltiVec): linear interpolation in 32-entry tables.
// Denormal operands only arrive in Java mode (NJ=0); the G4 then rescales
// them and uses the same tables, which is what we do (vrsqrtefp: see there).
static inline int g4_float_norm(uint32 u, uint32 &m)	// biased exponent, 23-bit m
{
	int e = (int)((u >> 23) & 0xff); m = u & 0x7fffff;
	if (e == 0) {
		while (!(m & 0x800000)) { m <<= 1; e--; }
		e++; m &= 0x7fffff;
	}
	return e;
}

static inline float g4_vrefp(float x)
{
	float r = 1 / x;					// NaN, +-0, +-inf as IEEE
	if (!(fabsf(r) > 0 && fabsf(r) < HUGE_VALF) || isinf(x))
		return r;
	uint32 m; int e = g4_float_norm(fp_bits(x), m);
	double v;
	if (m == 0)						// powers of two: exact on the G4
		v = ldexp(1.0, 127 - e);
	else {
		uint32 out = g4_vrefp_B[m >> 18] - g4_vrefp_S[m >> 18] * ((m >> 9) & 511);
		v = ldexp((double)out, 103 - e);		// out/2^24 * 2^(127-e) * 2
	}
	return (float)copysign(v, x);			// one rounding (nearest) if denormal
}

static inline double g4_vrsqrtefp_tab(int e, uint32 m)	// biased exponent, 23-bit m
{
	const int i = ((e & 1) << 4) | (int)(m >> 19);
	const uint32 out = (((uint32)g4_vrsqrtefp_B[i] << 10) - g4_vrsqrtefp_S[i] * ((m >> 9) & 1023)) >> 2;
	const int E = e - 127, p = E & 1, j = (E - p) / 2;
	return ldexp((double)out, -24 - j);
}

static inline float g4_vrsqrtefp(float x)
{
	float r = (x < 0) ? __builtin_nanf("") : 1 / sqrtf(x);
	if (!(r > 0 && r < HUGE_VALF) || isinf(x))
		return r;
	uint32 m; int e = g4_float_norm(fp_bits(x), m);
	if (e > 0)
		return (float)g4_vrsqrtefp_tab(e, m);
	// A denormal (Java mode). The G4 scales it up to the smallest normal
	// exponent and multiplies that estimate by the estimate for the scale
	// factor, which the table gives a little short (0.99982 for 1): one
	// rounding, to nearest. Read from the two real G4s, the same in Classic
	// and in Mac OS 9 started natively (0.1.67, probe 1.4: 5 samples of 5;
	// the product of two 24-bit values is exact in a double).
	return (float)(g4_vrsqrtefp_tab(1, m) * g4_vrsqrtefp_tab(126 + e, 0));
}

// vlogefp: log2(x) ~ E + L/4096, E = unbiased exponent, L = A + T>>11 (slope
// 1) or A + T>>12 (slope 1/2: segments 24 25 29 30); s = top 5 mantissa
// bits, T = the other 18. Read from G4 probe 1.3 sweeps (2 Dec 2026): all
// 1,184 G4 samples (NJ and Java mode) match. The sum fits a float exactly.
static const uint16 g4_vlogefp_A[32] = {
	0, 192, 384, 512, 704, 832, 1024, 1152, 1280, 1408, 1536, 1664, 1792, 1920, 2048, 2176,
	2304, 2432, 2560, 2688, 2816, 2944, 3072, 3200, 3328, 3392, 3456, 3584, 3712, 3840, 3904, 3968
};
static inline float g4_vlogefp(float x)
{
	// A negative denormal (Java mode): a G4 in Mac OS 9 gives the estimate of
	// log2(-x), not the books' NaN (MDD 7455, Mac OS 9.2.2 started natively,
	// probe 1.4, 16 Dec 2026: 4 samples of 4; Tiger's Classic gives the NaN).
	// We are a Mac started in Mac OS 9 (0.1.67).
	if ((fp_bits(x) & 0xff800000) == 0x80000000 && (fp_bits(x) & 0x007fffff))
		x = -x;
	if (!(x > 0) || isinf(x))				// NaN, +-0 (-inf), negative (NaN), +inf
		return log2f(x);
	uint32 m; const int e = g4_float_norm(fp_bits(x), m);	// Java mode: denormals too
	const int s = (int)(m >> 18);
	const uint32 T = m & 0x3ffff;
	const uint32 L = g4_vlogefp_A[s] + (((0x63000000u >> s) & 1) ? T >> 12 : T >> 11);
	return (float)((double)(e - 127) + (double)L / 4096.0);
}

// vexptefp: 2^x ~ 2^I * (1 + L/4096). x in fixed point with 15 fraction
// bits, cut toward zero; I = its integer part (two's complement floor),
// F = the top 12 fraction bits, s = F>>7, t = F&127: L = A + t/2 (s < 4),
// A + t, and segment 31 steps up by 64 at its middle. Read from G4 probe 1.3
// sweeps: all 1,184 G4 samples match. Tiny results: the caller (NJ) flushes.
static const uint16 g4_vexptefp_A[32] = {
	0, 64, 128, 192, 256, 384, 512, 640, 768, 896, 1024, 1152, 1280, 1408, 1536, 1664,
	1792, 1920, 2048, 2176, 2304, 2432, 2560, 2688, 2816, 2944, 3136, 3264, 3456, 3584, 3776, 3904
};
static inline float g4_vexptefp(float x)
{
	if (isnan(x)) return x;					// NaN (rebuilt by the caller)
	if (x >= 128) return HUGE_VALF;				// I >= 128 (also +inf)
	if (x <= -256) return 0.0f;				// I far below the denormals (also -inf)
	const int32 X = (int32)(x * 32768.0f);			// exact scaling, cut toward zero
	const int I = X >> 15;					// arithmetic shift: floor
	const int F = (X & 0x7fff) >> 3, s = F >> 7, t = F & 127;
	const int L = s < 4 ? g4_vexptefp_A[s] + (t >> 1) : g4_vexptefp_A[s] + t + (s == 31 && t >= 64 ? 64 : 0);
	return (float)ldexp(1.0 + L / 4096.0, I);		// one rounding (nearest) if denormal
}

DEFINE_OP1(fres_scalar, double, g4_fres(x));
DEFINE_OP1(frsqrte_scalar, double, g4_frsqrte(x));
DEFINE_OP1(frim, double, floor(x));
DEFINE_OP1(frin, double, round(x));
DEFINE_OP1(frip, double, ceil(x));
DEFINE_OP1(friz, double, trunc(x));

DEFINE_OP2(fadds, float, x + y);
DEFINE_OP2(fsubs, float, x - y);
DEFINE_OP1(exp2, float, g4_vexptefp(x));		// AltiVec vexptefp (A6)
DEFINE_OP1(log2, float, g4_vlogefp(x));		// AltiVec vlogefp (A6)
DEFINE_OP1(fres, float, g4_vrefp(x));		// AltiVec vrefp (A6)
DEFINE_OP1(frsqrte, float, g4_vrsqrtefp(x));	// AltiVec vrsqrtefp (A6)
// AltiVec float helpers (NaN results are rebuilt in execute_vector_arith)
static inline float vfp_quiet(float x)		// a NaN result: that NaN, made quiet
{
	union { float f; uint32 i; } u; u.f = x; u.i |= 0x00400000; return u.f;
}

static inline bool vfp_signbit(float x)
{
	union { float f; uint32 i; } u; u.f = x; return (u.i >> 31) != 0;
}

static inline float vfp_round_even(float x)	// vrfin: ties to even, always
{
	float r = roundf(x);			// ties away from zero...
	if (fabsf(x - truncf(x)) == 0.5f)	// ...so exact ties go to even
		r = 2.0f * roundf(x * 0.5f);
	return r;
}

DEFINE_OP1(frsim, float, floorf(x));
DEFINE_OP1(frsin, float, vfp_round_even(x));
DEFINE_OP1(frsip, float, ceilf(x));
DEFINE_OP1(frsiz, float, truncf(x));

// Misc operations used in AltiVec instructions

template< class TYPE >
struct op_vrl {
	static inline TYPE apply(TYPE v, TYPE n) {
		const int sh = n & ((8 * sizeof(TYPE)) - 1);
		// "& (bits - 1)": vrlw by 0 must not shift a word by 32 (0.1.50)
		return ((v << sh) | (v >> (((8 * sizeof(TYPE)) - sh) & ((8 * sizeof(TYPE)) - 1))));
	}
};

template< class TYPE >
struct op_vsl {
	static inline TYPE apply(TYPE v, TYPE n) {
		const int sh = n & ((8 * sizeof(TYPE)) - 1);
		return v << sh;
	}
};

template< class TYPE >
struct op_vsr {
	static inline TYPE apply(TYPE v, TYPE n) {
		const int sh = n & ((8 * sizeof(TYPE)) - 1);
		return v >> sh;
	}
};

template< uint16 round = 0 >
struct op_mhraddsh {
	static inline int32 apply(int32 a, int32 b, int32 c) {
		return (((a * b) + round) >> 15) + c;
	}
};

struct op_cvt_fp2si {
	static inline int64 apply(uint32 a, float b) {
		// Delegate saturation to upper level. Scale in double (exact) and clamp
		// before converting: an out-of-range float-to-int64 cast is undefined in
		// C (x86 gives INT64_MIN, so huge positive values saturated negative).
		if (mathlib_isnan(b))
			return 0;
		const double v = (double)b * (double)(1U << a);
		if (v >= 9223372036854775807.0)
			return (int64)0x7fffffffffffffffULL;
		if (v <= -9223372036854775808.0)
			return (int64)0x8000000000000000ULL;
		return (int64)v;		// truncates toward zero, as vctsxs/vctuxs
	}
};

template< class TYPE >
struct op_cvt_si2fp {
	static inline float apply(uint32 a, TYPE b) {
		return ((float)b) / ((float)(1U << a));
	}
};

template< class TYPE >
struct op_max {
	static inline TYPE apply(TYPE a, TYPE b) {
		return (a > b) ? a : b;
	}
};

template<>
struct op_max<float> {
	static inline float apply(float a, float b) {
		// The maximum of any value and a NaN is that NaN, made quiet
		if (mathlib_isnan(a))
			return vfp_quiet(a);
		if (mathlib_isnan(b))
			return vfp_quiet(b);
		if (a == b)		// +0 and -0: +0 is the maximum
			return vfp_signbit(a) ? b : a;
		return a > b ? a : b;
	}
};

template< class TYPE >
struct op_min {
	static inline TYPE apply(TYPE a, TYPE b) {
		return (a < b) ? a : b;
	}
};

template<>
struct op_min<float> {
	static inline float apply(float a, float b) {
		// The minimum of any value and a NaN is that NaN, made quiet
		if (mathlib_isnan(a))
			return vfp_quiet(a);
		if (mathlib_isnan(b))
			return vfp_quiet(b);
		if (a == b)		// +0 and -0: -0 is the minimum
			return vfp_signbit(a) ? a : b;
		return a < b ? a : b;
	}
};

template< int nbytes >
struct op_all_ones {
	static const uint32 value = (1U << (8 * nbytes)) - 1;
};

template<>
struct op_all_ones<4> {
	static const uint32 value = 0xffffffff;
};

template< class VX >
struct op_cmp {
	static const uint32 result = op_all_ones<sizeof(VX)>::value;
};

template< class VX >
struct op_cmp_eq {
	static inline uint32 apply(VX a, VX b) {
		return a == b ? op_cmp<VX>::result : 0;
	}
};

template< class VX >
struct op_cmp_ge {
	static inline uint32 apply(VX a, VX b) {
		return a >= b ? op_cmp<VX>::result : 0;
	}
};

template< class VX >
struct op_cmp_gt {
	static inline uint32 apply(VX a, VX b) {
		return a > b ? op_cmp<VX>::result : 0;
	}
};

struct op_cmpbfp {
	static inline uint32 apply(float a, float b) {
		const bool le = a <= b;
		const bool ge = a >= -b;
		return (le ? 0 : (1 << 31)) | (ge ? 0 : (1 << 30));
	}
};

DEFINE_OP3(vsel, uint32, ((y & z) | (x & ~z)));
DEFINE_OP3(vmaddfp, float, mathlib_vmaddf(x, z, y));
DEFINE_OP3(vnmsubfp, float, (float)fp_negate_unless_nan(mathlib_vmaddf(x, z, -y)));
DEFINE_OP3(mladduh, uint32, ((x * y) + z) & 0xffff);
DEFINE_OP2(addcuw, uint32, ((uint64)x + (uint64)y) >> 32);
DEFINE_OP2(subcuw, uint32, (~((int64)x - (int64)y) >> 32) & 1);
DEFINE_OP2(avgsb, int8,   (((int16)x + (int16)y + 1) >> 1));
DEFINE_OP2(avgsh, int16,  (((int32)x + (int32)y + 1) >> 1));
DEFINE_OP2(avgsw, int32,  (((int64)x + (int64)y + 1) >> 1));
DEFINE_OP2(avgub, uint8,  ((uint16)x + (uint16)y + 1) >> 1);
DEFINE_OP2(avguh, uint16, ((uint32)x + (uint32)y + 1) >> 1);
DEFINE_OP2(avguw, uint32, ((uint64)x + (uint64)y + 1) >> 1);


#undef DEFINE_OP1
#undef DEFINE_OP2
#undef DEFINE_OP3
#undef DEFINE_OP4

#undef DEFINE_TEMPLATE_OP1
#undef DEFINE_TEMPLATE_OP2
#undef DEFINE_TEMPLATE_OP3

#undef DEFINE_ALIAS_OP


// Sign/Zero-extend operation

struct op_sign_extend_5_32 {
	static inline uint32 apply(uint32 value) {
		if (value & 0x10)
			value -= 0x20;
		return value;
	}
};

struct op_sign_extend_16_32 {
	static inline uint32 apply(uint32 value) {
		return (uint32)(int32)(int16)value;
	}
};

struct op_sign_extend_8_32 {
	static inline uint32 apply(uint32 value) {
		return (uint32)(int32)(int8)value;
	}
};

struct op_zero_extend_16_32 {
	static inline uint32 apply(uint32 value) {
		return (uint32)(uint16)value;
	}
};

struct op_zero_extend_8_32 {
	static inline uint32 apply(uint32 value) {
		return (uint32)(uint8)value;
	}
};

struct op_sign_extend_16_32_shifted {
	static inline uint32 apply(uint32 value) {
		return op_sign_extend_16_32::apply(value) << 16;
	}
};

struct op_zero_extend_16_32_shifted {
	static inline uint32 apply(uint32 value) {
		return op_zero_extend_16_32::apply(value) << 16;
	}
};

struct op_sign_extend_BD_32 {
	static inline uint32 apply(uint32 value) {
		return op_sign_extend_16_32::apply(value << 2);
	}
};

struct op_sign_extend_LI_32 {
	static inline uint32 apply(uint32 value) {
		if (value & 0x800000)
			value |= 0xff000000;
		return value << 2;
	}
};


// And Word with Immediate value

template< uint32 value >
struct op_andi {
	static inline uint32 apply(uint32 x) {
		return x & value;
	}
};


// Count Leading Zero Word

struct op_cntlzw {
	static inline uint32 apply(uint32 x) {
		uint32 n;
		uint32 m = 0x80000000;
		for (n = 0; n < 32; n++, m >>= 1)
			if (x & m)
				break;
		return n;
	}
};

#endif /* PPC_OPERATIONS_H */
