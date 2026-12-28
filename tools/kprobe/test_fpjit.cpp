// test_fpjit.cpp - fpu-to-fpu: the JIT's native fadd/fsub/fmul/fdiv and, since
// 0.1.54, fadds/fsubs/fmuls/fdivs and the fused multiply-add family (fmadd,
// fmsub, fnmadd, fnmsub and single forms: native with FMA3; run SSS_FMA=int
// too) must give exactly what the interpreter gives: results, FPSCR (FPRF, sticky bits, FR/FI settled by mffs) and CR, in
// all four rounding modes, with FPSCR[XX] mostly set (the native fast path)
// and sometimes clear or VE set (the exact handler). Random blocks of FP
// instructions with aliased registers and special values; single-precision
// edge values too (near FLT_MAX / FLT_MIN, single denormals, doubles exactly
// half-way between two singles: the handler's exact path).
// Since r86 other instructions stand between them: some leave FPSCR alone (the
// flags of the operation before need not be made: fp_flags_unseen), some read
// it. KP_ENABLE=1: the exceptions enabled at random too (FPSCR VE OE UE ZE XE).
// Usage: test_fpjit [blocks] [seed]     (JIT builds only; exit 1 on mismatch)
#include "glue.inc"
#include <float.h>

static uint32 A(int op, int t, int a, int b, int c, int xo, int rc = 0)
	{ return (op<<26)|(t<<21)|(a<<16)|(b<<11)|(c<<6)|(xo<<1)|rc; }
static uint32 MFFS(int d)        { return (63<<26)|(d<<21)|(583<<1); }
static uint32 MTFSFI(int f, int i) { return (63<<26)|(f<<23)|(i<<12)|(134<<1); }

static uint64 rng_state;
static uint64 rnd() { rng_state ^= rng_state << 13; rng_state ^= rng_state >> 7; rng_state ^= rng_state << 17; return rng_state; }
static int rndn(int n) { return (int)(rnd() % (uint64)n); }

static uint64 bits(double d) { union { double d; uint64 u; } v; v.d = d; return v.u; }
static double dbl(uint64 u) { union { double d; uint64 u; } v; v.u = u; return v.d; }

// Operands that reach every branch: plain, exact, tiny, huge, specials
static uint64 rand_operand()
{
	const double s = rndn(2) ? -1.0 : 1.0;
	switch (rndn(15)) {
	case 0: return rnd();										// any bit pattern
	case 1: return bits(s * (double)(rndn(2001) - 1000));		// small integers
	case 2: return bits(s * ldexp(1.0, rndn(2110) - 1075));		// powers of two (some subnormal)
	case 3: return bits(s * DBL_MAX * (1.0 - ldexp((double)rndn(1000), -60)));	// near DBL_MAX
	case 4: return bits(s * DBL_MIN * (1.0 + ldexp((double)rndn(1000), -12)));	// near DBL_MIN
	case 5: return bits(s * ldexp((double)(rnd() & 0xfffff), -1074));			// subnormal
	case 6: {
		static const uint64 sp[] = { 0, UVAL64(0x8000000000000000), UVAL64(0x7ff0000000000000),
			UVAL64(0xfff0000000000000), UVAL64(0x7ff8000000000000), UVAL64(0x7ff4000000000000),
			UVAL64(0xfff8000000000001), bits(DBL_MIN), bits(-DBL_MIN), bits(DBL_MAX), bits(-DBL_MAX) };
		return sp[rndn(sizeof(sp) / sizeof(sp[0]))];
	}
	case 7: return bits(s * (double)rndn(100000) / 10.0);		// decimals
	case 9: case 10: {											// single values (most real code)
		const float f = (float)((1.0 + (double)(rnd() >> 12) * ldexp(1.0, -52)) * ldexp(1.0, rndn(80) - 40));
		return bits(s * (double)f);
	}
	case 11: return bits(s * (double)FLT_MAX * (1.0 + ldexp((double)(rndn(2001) - 1000), -26)));	// near FLT_MAX
	case 12: return bits(s * (double)FLT_MIN * (1.0 + ldexp((double)(rndn(2001) - 1000), -14)));	// near FLT_MIN
	case 13: return bits(s * ldexp((double)(rnd() & 0x7fffff), -149));						// single denormals
	case 14: {													// half-way between two singles
		const float f = (float)((1.0 + (double)(rnd() >> 12) * ldexp(1.0, -52)) * ldexp(1.0, rndn(60) - 30));
		return bits(s * (double)f) + (UVAL64(1) << 28);
	}
	default: return bits(s * (1.0 + (double)(rnd() >> 12) * ldexp(1.0, -52)) * ldexp(1.0, rndn(200) - 100));
	}
}

int main(int argc, char **argv)
{
	const int blocks = argc > 1 ? atoi(argv[1]) : 20000;
	rng_state = argc > 2 ? strtoull(argv[2], NULL, 0) : 0x5eed1234abcdULL;
	map_fixed(CODE_BASE, 0x10000);
	test_cpu *ci = new test_cpu;		// interpreter
	test_cpu *cj = new test_cpu;		// JIT
	cj->enable_jit();
	extern void ppc_fp_forget_last_op(void);
	const bool enable = getenv("KP_ENABLE") != NULL;

	int bad = 0, ops = 0;
	for (int k = 0; k < blocks && bad < 10; k++) {
		const uint32 base = CODE_BASE + (k & 63) * 0x100;
		uint32 code[64];
		int n = 0;
		const int rn = rndn(4);
		code[n++] = MTFSFI(7, rn);								// RN (and host rounding)
		const int len = 1 + rndn(12);
		for (int i = 0; i < len; i++) {
			const int d = rndn(8), a = rndn(8), b = rndn(8), c = rndn(8);
			const int rc = rndn(16) == 0;						// Rc=1: exact handler
			if (rndn(4) == 0) {			// something else
				static const uint32 quiet[] = { 0x38630001, 0x5463103a, 0x7c641b78, 0x2c030005, 0x60000000 };	// addi, rlwinm, mr, cmpwi, nop
				switch (rndn(11)) {
				case 0: case 1: code[n++] = quiet[rndn(5)]; break;
				case 2: code[n++] = (63<<26)|(rndn(8)<<23)|(a<<16)|(b<<11)|((rndn(2) ? 0 : 32)<<1); break;	// fcmpu, fcmpo
				case 3: { static const int xo[] = { 72, 40, 136, 264 };		// fmr, fneg, fnabs, fabs
					code[n++] = (63<<26)|(d<<21)|(b<<11)|(xo[rndn(4)]<<1)|(rndn(8) == 0); break; }
				case 4: code[n++] = A(63, d, a, b, c, 23); break;							// fsel
				case 5: code[n++] = (63<<26)|(d<<21)|(b<<11)|(12<<1)|rc; break;			// frsp
				case 6: code[n++] = MFFS(24 + rndn(4)); break;
				case 7: code[n++] = (63<<26)|(rndn(8)<<23)|(rndn(8)<<18)|(64<<1); break;	// mcrfs
				case 8: code[n++] = (63<<26)|(d<<21)|(b<<11)|((rndn(2) ? 14 : 15)<<1)|rc; break;	// fctiw(z)
				case 9: code[n++] = (63<<26)|((rndn(2) ? 6 : 3 + rndn(13))<<21)|((rndn(3) ? 38 : 70)<<1); break;	// mtfsb1, mtfsb0
				case 10: code[n++] = A(59, d, 0, b, 0, 24, rc); break;						// fres
				}
			}
			if (rndn(3) == 0) {			// fused: fD = +-(fA*fC +- fB), opcodes 63 / 59, XO 28-31
				code[n++] = A(rndn(2) ? 63 : 59, d, a, b, c, 28 + rndn(4), rc);
				ops++;
				continue;
			}
			switch (rndn(12)) {
			case 0: case 1: code[n++] = A(63, d, a, b, 0, 21, rc); break;	// fadd
			case 2: code[n++] = A(63, d, a, b, 0, 20, rc); break;			// fsub
			case 3: case 4: code[n++] = A(63, d, a, 0, b, 25, rc); break;	// fmul
			case 5: code[n++] = A(63, d, a, b, 0, 18, rc); break;			// fdiv
			case 6: case 7: code[n++] = A(59, d, a, b, 0, 21, rc); break;	// fadds
			case 8: code[n++] = A(59, d, a, b, 0, 20, rc); break;			// fsubs
			case 9: case 10: code[n++] = A(59, d, a, 0, b, 25, rc); break;	// fmuls
			default: code[n++] = A(59, d, a, b, 0, 18, rc); break;			// fdivs
			}
			ops++;
		}
		code[n++] = MFFS(31);									// settles FR/FI
		code[n++] = MTFSFI(7, 0);								// host back to nearest
		code[n++] = POWERPC_EMUL_OP;
		for (int i = 0; i < n; i++)
			vm_write_memory_4(base + 4 * i, code[i]);

		// Same start state for both: FPRs, FPSCR (XX mostly set), CR
		uint64 f0[8];
		for (int i = 0; i < 8; i++)
			f0[i] = rand_operand();
		uint32 fs0 = (uint32)rnd() & ~(FPSCR_RN_field::mask() | 0x800 | 0x60000000);
		if (rndn(5)) fs0 |= FPSCR_XX_field::mask(); else fs0 &= ~FPSCR_XX_field::mask();
		if (rndn(10)) fs0 &= ~FPSCR_VE_field::mask();
		fs0 &= ~(FPSCR_OE_field::mask() | FPSCR_UE_field::mask() | FPSCR_ZE_field::mask() |
				 FPSCR_XE_field::mask() | FPSCR_NI_field::mask());
		if (enable)
			fs0 = (fs0 & ~FPSCR_VE_field::mask()) | (rndn(3) ? 0 : (uint32)rnd() & 0xf8);
		const uint32 cr0 = (uint32)rnd();

		test_cpu *c2[2] = { ci, cj };
		for (int e = 0; e < 2; e++) {
			test_cpu *c = c2[e];
			for (int i = 0; i < 8; i++) c->f(i) = f0[i];
			for (int i = 24; i < 32; i++) c->f(i) = 0;
			c->g(3) = 7; c->g(4) = 0;
			c->fs() = fs0;
			c->set_cr(cr0);
			ppc_fp_forget_last_op();
			c->invalidate_cache_range(base, base + 4 * n);
			c->execute(base);
		}
		bool same = ci->fs() == cj->fs() && ci->get_cr() == cj->get_cr() && ci->f(31) == cj->f(31);
		for (int i = 0; i < 8; i++)
			same = same && ci->f(i) == cj->f(i) && ci->f(24 + i) == cj->f(24 + i);
		same = same && ci->g(3) == cj->g(3) && ci->g(4) == cj->g(4);
		if (!same) {
			bad++;
			printf("MISMATCH block %d (rn %d) fpscr0 %08x\n", k, rn, fs0);
			for (int i = 1; i < n - 3; i++) printf("  op %08x\n", code[i]);
			for (int i = 0; i < 8; i++)
				printf("  f%d start %016llx interp %016llx jit %016llx%s\n", i, (unsigned long long)f0[i],
					   (unsigned long long)ci->f(i), (unsigned long long)cj->f(i), ci->f(i) != cj->f(i) ? "  <--" : "");
			printf("  fpscr interp %08x jit %08x   cr interp %08x jit %08x   mffs %016llx %016llx\n",
				   ci->fs(), cj->fs(), ci->get_cr(), cj->get_cr(),
				   (unsigned long long)ci->f(31), (unsigned long long)cj->f(31));
		}
	}
	printf("fpu-to-fpu JIT vs interpreter: %d blocks, %d FP ops, %s\n", blocks, ops,
		   bad ? "MISMATCHES (bug)" : "all identical");
	return bad ? 1 : 0;
}
