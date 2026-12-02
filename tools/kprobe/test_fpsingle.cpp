// test_fpsingle.cpp - single-precision arithmetic (fadds fsubs fmuls fdivs
// fmadds fmsubs fnmadds fnmsubs) with ANY double operands, as the G4 does it:
// one rounding of the exact result to single (probe 1.3, fpscr-seq). Runs
// random cases on the interpreter, many of them built to land exactly
// half-way between two singles once rounded to double (where double rounding
// goes wrong), and prints one line per case; fpsingle_check.py recomputes each
// with exact fractions and checks the result and FPSCR (XX OX UX FR FI FPRF).
// Usage: test_fpsingle [cases] [seed] | python3 fpsingle_check.py
#include "glue.inc"
#include <float.h>

static uint32 A(int op, int t, int a, int b, int c, int xo)
	{ return (op<<26)|(t<<21)|(a<<16)|(b<<11)|(c<<6)|(xo<<1); }
static uint32 MFFS(int d)          { return (63<<26)|(d<<21)|(583<<1); }
static uint32 MTFSFI(int f, int i) { return (63<<26)|(f<<23)|(i<<12)|(134<<1); }

static uint64 rng_state;
static uint64 rnd() { rng_state ^= rng_state << 13; rng_state ^= rng_state >> 7; rng_state ^= rng_state << 17; return rng_state; }
static int rndn(int n) { return (int)(rnd() % (uint64)n); }
static uint64 bits(double d) { union { double d; uint64 u; } v; v.d = d; return v.u; }
static double dbl(uint64 u) { union { double d; uint64 u; } v; v.u = u; return v.d; }

// A finite double: single values, any double, tiny and huge ones
static double operand()
{
	const double s = rndn(2) ? -1.0 : 1.0;
	switch (rndn(6)) {
	case 0: return (double)dbl(bits(s * ldexp(1.0 + (double)(rnd() >> 41) / 8388608.0, rndn(60) - 30)) & ~UVAL64(0x1fffffff));
	case 1: return s * ldexp(1.0 + (double)(rnd() >> 12) * ldexp(1.0, -52), rndn(60) - 30);
	case 2: return s * ldexp(1.0 + (double)(rnd() >> 12) * ldexp(1.0, -52), rndn(80) - 170);	// near/below FLT_MIN
	case 3: return s * ldexp(1.0 + (double)(rnd() >> 12) * ldexp(1.0, -52), rndn(40) + 100);	// near FLT_MAX
	case 4: return s * (double)(rndn(2001) - 1000);
	default: return s * ldexp(1.0 + (double)(rnd() >> 12) * ldexp(1.0, -52), rndn(400) - 200);
	}
}

// A point half-way between two singles (normal, sometimes denormal)
static double midpoint()
{
	const double s = rndn(2) ? -1.0 : 1.0;
	if (rndn(8) == 0)							// denormal grid (2^-149)
		return s * ldexp((double)(rnd() >> 41) + 0.5, -149);
	return s * ldexp((double)((rnd() >> 41) | 0x800000) + 0.5, rndn(60) - 53);
}

int main(int argc, char **argv)
{
	const int cases = argc > 1 ? atoi(argv[1]) : 20000;
	rng_state = argc > 2 ? strtoull(argv[2], NULL, 0) : 0x51e9f1e5ULL;
	map_fixed(CODE_BASE, 0x10000);
	test_cpu *c = new test_cpu;
	extern void ppc_fp_forget_last_op(void);
	static const int xo[8] = { 21, 20, 25, 18, 29, 28, 31, 30 };
	static const char *name[8] = { "fadds", "fsubs", "fmuls", "fdivs", "fmadds", "fmsubs", "fnmadds", "fnmsubs" };

	for (int k = 0; k < cases; k++) {
		const int op = rndn(8), rn = rndn(4);
		double a = operand(), b = operand(), cc = operand();
		if (rndn(3)) {				// steer the double result onto a single half-way point
			const double m = midpoint();
			switch (op) {
			case 0: b = m - a; break;
			case 1: b = a - m; break;
			case 2: cc = m / a; break;
			case 3: a = m * b; break;
			case 4: b = m - a * cc; break;			// a*c + b = m
			case 5: b = a * cc - m; break;			// a*c - b = m
			case 6: b = -m - a * cc; break;			// -(a*c + b) = m
			default: b = a * cc + m; break;			// -(a*c - b) = m
			}
		}
		if (op == 3 && b == 0) b = 3.0;
		if (!(isfinite(a) && isfinite(b) && isfinite(cc))) { k--; continue; }

		const uint32 base = CODE_BASE + (k & 63) * 0x40;
		const uint32 code[] = { MTFSFI(7, rn), A(59, 4, 1, 2, op == 2 || op >= 4 ? 3 : 0, xo[op]),
								MFFS(31), MTFSFI(7, 0), POWERPC_EMUL_OP };
		for (int i = 0; i < 5; i++)
			vm_write_memory_4(base + 4 * i, code[i]);
		c->f(1) = bits(a); c->f(2) = bits(b); c->f(3) = bits(cc); c->f(4) = 0; c->f(31) = 0;
		const uint32 xx0 = rndn(2) ? FPSCR_XX_field::mask() : 0;	// fast path when set
		c->fs() = xx0;
		ppc_fp_forget_last_op();
		c->invalidate_cache_range(base, base + 4 * 5);
		c->execute(base);
		printf("%s %d %08x %016llx %016llx %016llx %016llx %08x\n", name[op], rn, xx0,
			   (unsigned long long)bits(a), (unsigned long long)bits(b), (unsigned long long)bits(cc),
			   (unsigned long long)c->f(4), (unsigned)(c->f(31) & 0xffffffff));
	}
	return 0;
}
