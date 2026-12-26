// test_intjit.cpp - the JIT must do exactly what the interpreter does on
// mixed integer code (0.1.22, data integrity): random blocks of ALU, rotate,
// compare, CR, XER/CTR/LR moves, loads and stores of every width (update,
// indexed, byte-reversed, multiple, string, dcbz, lwarx/stwcx.), forward
// branches, bdnz loops, bcl/mflr, and computed jumps (bctr, blr) forward. The probe checks one instruction at a
// time; this checks them together (registers kept in host registers across
// instructions, flags, memory order). Also FP and vector loads and stores
// (lfs/stfs convert), and memory above 0x5ff80000 (kernel data, ShapeShift-
// Shaver's own memory: the arm64 JIT reaches it through helpers). Compared
// after each block: GPRs, FPRs, VRs, CR, XER, LR, CTR, FPSCR, 64 KB of memory.
// KP_MIX=1 (r82): as a game computes. Floating-point arithmetic, compares,
// fsel, conversions between the rest; all memory accesses in the same 96
// bytes (whole numbers read where singles were written, and the reverse);
// loops with any of it inside.
// Usage: test_intjit [blocks] [seed]     (JIT builds only; exit 1 on mismatch)
// KP_REPS=n: the JIT side runs each block n times from the same start (with
// KP_JIT_THRESHOLD: first interpreted, then compiled, then chained).
#include "glue.inc"
#include <math.h>

static uint64 rng_state;
static uint64 rnd() { rng_state ^= rng_state << 13; rng_state ^= rng_state >> 7; rng_state ^= rng_state << 17; return rng_state; }
static int rndn(int n) { return (int)(rnd() % (uint64)n); }

static uint32 D(int op, int t, int a, int imm)	{ return (op<<26)|(t<<21)|(a<<16)|(imm & 0xffff); }
static uint32 X(int t, int a, int b, int xo, int rc = 0)	{ return (31<<26)|(t<<21)|(a<<16)|(b<<11)|(xo<<1)|rc; }
static uint32 XO(int t, int a, int b, int oe, int xo, int rc)	{ return (31<<26)|(t<<21)|(a<<16)|(b<<11)|(oe<<10)|(xo<<1)|rc; }
static uint32 M(int op, int s, int a, int b, int mb, int me, int rc)	{ return (op<<26)|(s<<21)|(a<<16)|(b<<11)|(mb<<6)|(me<<1)|rc; }
static uint32 SPR(int xo, int r, int spr)	{ return (31<<26)|(r<<21)|((spr & 31)<<16)|((spr >> 5)<<11)|(xo<<1); }

// Fixed registers: r1 base (+-1 KB), r2 small index, r13 base of update forms;
// in a low region (the JIT's inline memory path) or a high one (helpers)
static const uint32 DATA = DATA_BASE, HIGH = 0x68000000;
static int W()		// a working register: r0, r3-r12, r14-r31
{
	static const int w[] = {0,3,4,5,6,7,8,9,10,11,12,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31};
	return w[rndn(sizeof(w) / sizeof(w[0]))];
}
static int Wn0() { int r; do r = W(); while (r == 0); return r; }
static bool mix;			// KP_MIX
static int off(int range, int align)	// a displacement: +-half the range, or +-48 bytes
{
	const int d = mix ? rndn(0x60) - 0x30 : rndn(range) - range / 2;
	return d & ~(align - 1);
}
static uint32 A(int op, int t, int a, int b, int c, int xo, int rc = 0)
	{ return (op<<26)|(t<<21)|(a<<16)|(b<<11)|(c<<6)|(xo<<1)|rc; }

// Floating point, few registers so that they meet again
static uint32 fp()
{
	const int d = rndn(8), a = rndn(8), b = rndn(8), c = rndn(8), op = rndn(3) ? 59 : 63;
	const int rc = rndn(24) == 0;
	switch (rndn(24)) {
	case 0: case 1: return A(op, d, a, b, 0, 21, rc);		// fadd(s)
	case 2: case 3: return A(op, d, a, b, 0, 20, rc);		// fsub(s)
	case 4: case 5: case 6: return A(op, d, a, 0, c, 25, rc);	// fmul(s)
	case 7: return A(op, d, a, b, 0, 18, rc);				// fdiv(s)
	case 8: case 9: case 10: return A(op, d, a, b, c, 28 + rndn(4), rc);	// fused
	case 11: return A(63, d, a, b, c, 23, rc);				// fsel
	case 12: return A(59, d, 0, b, 0, 24, 0);				// fres
	case 13: return A(63, d, 0, b, 0, 26, 0);				// frsqrte
	case 14: return (63<<26)|(d<<21)|(b<<11)|(12<<1)|rc;		// frsp
	case 15: return (63<<26)|(d<<21)|(b<<11)|(72<<1)|rc;		// fmr
	case 16: return (63<<26)|(d<<21)|(b<<11)|(40<<1)|rc;		// fneg
	case 17: return (63<<26)|(d<<21)|(b<<11)|((rndn(2) ? 264 : 136)<<1)|rc;	// fabs, fnabs
	case 18: return (63<<26)|(d<<21)|(b<<11)|((rndn(3) ? 15 : 14)<<1);	// fctiwz, fctiw
	case 19: case 20: case 21: return (63<<26)|(rndn(8)<<23)|(a<<16)|(b<<11)|((rndn(4) ? 0 : 32)<<1);	// fcmpu, fcmpo
	case 22:
		switch (rndn(6)) {
		case 0: return (63<<26)|(7<<23)|(rndn(8)<<12)|(134<<1);	// mtfsfi 7: rounding, NI
		case 1: return (63<<26)|((29 + rndn(3))<<21)|((rndn(2) ? 38 : 70)<<1);	// mtfsb1, mtfsb0
		case 2: return (63<<26)|(rndn(8)<<23)|(rndn(8)<<18)|(64<<1);	// mcrfs
		default: return (63<<26)|(d<<21)|(583<<1);			// mffs
		}
	default: return (63<<26)|(d<<21)|(b<<11)|(72<<1);
	}
}

// One random instruction (or a short group) at code[n]; returns how many
static int gen(uint32 *code, int n, int room)
{
	const int rc = rndn(4) == 0, oe = rndn(6) == 0;
	if (mix && rndn(3) == 0) {
		code[n] = fp();
		return 1;
	}
	if (mix && rndn(24) == 0 && room > 14) {	// a loop with any of this inside
		const int r = 14 + rndn(4), k = 2 + rndn(6), body = 3 + rndn(9);
		code[n] = D(14, r, 0, k);
		code[n + 1] = SPR(467, r, 9);
		for (int i = 0; i < body; ) {
			if (rndn(2)) { code[n + 2 + i++] = fp(); continue; }
			uint32 t[64];
			const int m = gen(t, 0, 1);
			const uint32 o = t[0] >> 26;
			if (m != 1 || o == 16 || (t[0] & 0xfc1fffff) == SPR(467, 0, 9)) continue;	// no jump, CTR kept
			code[n + 2 + i++] = t[0];
		}
		code[n + 2 + body] = (16<<26)|(16<<21)|((-4 * body) & 0xfffc);
		return 3 + body;
	}
	switch (mix && rndn(3) == 0 ? 25 : rndn(29)) {
	case 0: {		// D-form arithmetic and logic
		static const int ops[] = {14, 15, 12, 13, 8, 7, 24, 25, 26, 27, 28, 29};
		const int op = ops[rndn(12)];
		const int imm = rndn(3) ? rndn(65536) : (rndn(2) ? 0x7fff : 0x8000);
		code[n] = op >= 24 ? D(op, W(), W(), imm) : D(op, W(), op == 14 || op == 15 ? W() : Wn0(), imm);
		return 1;
	}
	case 1: case 2: {	// XO-form
		static const int xo[] = {266, 10, 138, 234, 202, 40, 8, 136, 232, 200, 104, 235, 75, 11, 491, 459};
		const int x = xo[rndn(16)];
		const bool hi = x == 75 || x == 11;		// mulhw(u): no OE
		const bool one = x == 234 || x == 202 || x == 232 || x == 200 || x == 104;	// no rB
		code[n] = XO(W(), W(), one ? 0 : W(), hi ? 0 : oe, x, rc);
		return 1;
	}
	case 3: case 4: {	// X-form logic, shifts, sign extension, count
		static const int xo[] = {28, 60, 444, 412, 316, 476, 124, 284, 954, 922, 26, 24, 536, 792};
		const int x = xo[rndn(14)];
		code[n] = X(W(), W(), x == 954 || x == 922 || x == 26 ? 0 : W(), x, rc);	// extsb/h, cntlzw: no rB
		return 1;
	}
	case 5:			// srawi
		code[n] = X(W(), W(), rndn(32), 824, rc);
		return 1;
	case 6: case 7:	// rotates
		code[n] = rndn(3) ? M(21, W(), W(), rndn(32), rndn(32), rndn(32), rc)
			: rndn(2) ? M(20, W(), W(), rndn(32), rndn(32), rndn(32), rc)
			: M(23, W(), W(), W(), rndn(32), rndn(32), rc);
		return 1;
	case 8: {		// compares
		const int crf = rndn(8);
		switch (rndn(4)) {
		case 0: code[n] = (11<<26)|(crf<<23)|(W()<<16)|rndn(65536); break;	// cmpi
		case 1: code[n] = (10<<26)|(crf<<23)|(W()<<16)|rndn(65536); break;	// cmpli
		case 2: code[n] = (31<<26)|(crf<<23)|(W()<<16)|(W()<<11); break;		// cmp
		default: code[n] = (31<<26)|(crf<<23)|(W()<<16)|(W()<<11)|(32<<1); break;	// cmpl
		}
		return 1;
	}
	case 9: {		// CR logic, mcrf, mfcr, mtcrf, mcrxr
		static const int xo[] = {257, 449, 193, 225, 33, 289, 129, 417};
		switch (rndn(5)) {
		case 0: case 1: code[n] = (19<<26)|(rndn(32)<<21)|(rndn(32)<<16)|(rndn(32)<<11)|(xo[rndn(8)]<<1); break;
		case 2: code[n] = (19<<26)|(rndn(8)<<23)|(rndn(8)<<18); break;		// mcrf
		case 3: code[n] = rndn(2) ? X(W(), 0, 0, 19) : (31<<26)|(W()<<21)|(rndn(256)<<12)|(144<<1); break;
		default: code[n] = (31<<26)|(rndn(8)<<23)|(512<<1); break;			// mcrxr
		}
		return 1;
	}
	case 10:		// XER, LR, CTR moves
		switch (rndn(6)) {
		case 0: code[n] = SPR(467, W(), 1); break;		// mtxer
		case 1: code[n] = SPR(339, W(), 1); break;		// mfxer
		case 2: code[n] = SPR(467, W(), 8); break;		// mtlr
		case 3: code[n] = SPR(339, W(), 8); break;		// mflr
		case 4: code[n] = SPR(467, W(), 9); break;		// mtctr
		default: code[n] = SPR(339, W(), 9); break;		// mfctr
		}
		return 1;
	case 11: case 12: case 13: {	// D-form loads and stores off r1
		static const int ops[] = {32, 34, 40, 42, 36, 38, 44};	// lwz lbz lhz lha stw stb sth
		const int op = ops[rndn(7)];
		const int sz = op == 32 || op == 36 ? 4 : op == 34 || op == 38 ? 1 : 2;
		const int d = off(0x800, rndn(4) ? sz : 1);	// sometimes unaligned
		code[n] = D(op, W(), 1, d);
		return 1;
	}
	case 14: {		// update forms off r13 (moves r13 a little)
		static const int ops[] = {33, 35, 41, 43, 37, 39, 45};	// lwzu lbzu lhzu lhau stwu stbu sthu
		int r;
		do r = W(); while (r == 0);
		code[n] = D(ops[rndn(7)], r, 13, (rndn(0x80) - 0x40) & ~1);
		return 1;
	}
	case 15: case 16: {	// indexed and byte-reversed, off r1 + r2
		static const int xo[] = {23, 87, 279, 343, 151, 215, 407, 534, 662, 790, 918};
		code[n] = X(W(), 1, 2, xo[rndn(11)]);
		return 1;
	}
	case 17: {		// indexed update off r13 + r2
		static const int xo[] = {55, 119, 311, 375, 183, 247, 439};
		int r;
		do r = W(); while (r == 0);
		code[n] = X(r, 13, 2, xo[rndn(7)]);
		return 1;
	}
	case 18: {		// lmw / stmw (r20-r31)
		const int r = 20 + rndn(12);
		code[n] = D(rndn(2) ? 46 : 47, r, 1, off(0x700, 4));
		return 1;
	}
	case 19: {		// lswi / stswi (r3.. never reaching r13)
		const int r = 3 + rndn(7);
		int nb = 1 + rndn(4 * (13 - r));
		if (nb > 32) nb = 32;
		code[n] = X(r, 1, nb & 31, rndn(2) ? 597 : 725);
		return 1;
	}
	case 20:		// dcbz
		code[n] = X(0, 1, 2, 1014);
		return 1;
	case 21:		// lwarx / stwcx.
		if (room < 2) return 0;
		code[n] = X(W(), 1, 2, 20);
		code[n + 1] = X(W(), 1, 2, 150, 1);
		return 2;
	case 22: case 23: {	// forward conditional branch (target set by the caller)
		static const int bo[] = {12, 4, 20, 16, 18, 13, 5};
		code[n] = (16<<26)|(bo[rndn(7)]<<21)|(rndn(32)<<16)|1;	// low bit: placeholder
		return 1;
	}
	case 24: {		// bdnz loop: li rX,k; mtctr rX; body (1-3); bdnz body
		if (room < 7) return 0;
		const int r = Wn0(), k = 1 + rndn(5), body = 1 + rndn(3);
		code[n] = D(14, r, 0, k);
		code[n + 1] = SPR(467, r, 9);
		for (int i = 0; i < body; i++)		// ALU only: CTR and flow untouched
			code[n + 2 + i] = rndn(2) ? XO(W(), W(), W(), 0, 266, rndn(2)) : M(21, W(), W(), rndn(32), rndn(32), rndn(32), 0);
		code[n + 2 + body] = (16<<26)|(16<<21)|((-4 * body) & 0xfffc);
		return 3 + body;
	}
	case 25: case 26: {	// FP and vector loads and stores
		const int f = rndn(mix ? 8 : 32);
		switch (rndn(mix ? 8 : 10)) {
		case 0: code[n] = D(50, f, 1, off(0x800, 8)); break;	// lfd
		case 1: code[n] = D(48, f, 1, off(0x800, 4)); break;	// lfs
		case 2: code[n] = D(54, f, 1, off(0x800, 8)); break;	// stfd
		case 3: code[n] = D(52, f, 1, off(0x800, 4)); break;	// stfs
		case 4: code[n] = X(f, 1, 2, rndn(2) ? 599 : 535); break;			// lfdx, lfsx
		case 5: code[n] = X(f, 1, 2, rndn(2) ? 727 : 663); break;			// stfdx, stfsx
		case 6: code[n] = mix && rndn(2) ? D(rndn(2) ? 49 : 53, f, 13, (rndn(0x80) - 0x40) & ~3)	// lfsu, stfsu
			: D(rndn(2) ? 51 : 55, f, 13, (rndn(0x80) - 0x40) & ~7); break;	// lfdu, stfdu
		case 7: code[n] = X(f, 1, 2, 983); break;							// stfiwx
		case 8: code[n] = X(f, 1, 2, 103); break;							// lvx
		default: code[n] = X(f, 1, 2, 231); break;							// stvx
		}
		return 1;
	}
	case 27: {		// computed jump: bcl $+4; mflr rX; addi rX,rX,d; mtctr/mtlr rX; bctr/blr
		if (room < 6) return 0;				// (d: set by the caller, a later instruction)
		const int r = Wn0(), lr = rndn(2);
		code[n] = (16<<26)|(20<<21)|(31<<16)|4|1;
		code[n + 1] = SPR(339, r, 8);
		code[n + 2] = D(14, r, r, 0);		// addi rX,rX,0 + 4*(target - (n+1))
		code[n + 3] = SPR(467, r, lr ? 8 : 9);
		code[n + 4] = lr ? 0x4e800020 : 0x4e800420;
		return 5;
	}
	default:		// bcl 20,31,$+4 ; mflr (position-independent code idiom)
		if (room < 2) return 0;
		code[n] = (16<<26)|(20<<21)|(31<<16)|4|1;
		code[n + 1] = SPR(339, W(), 8);
		return 2;
	}
}

int main(int argc, char **argv)
{
	const int blocks = argc > 1 ? atoi(argv[1]) : 20000;
	rng_state = argc > 2 ? strtoull(argv[2], NULL, 0) : 0x1e57ab1e5eedULL;
	map_fixed(CODE_BASE, 0x10000);
	map_fixed(DATA, 0x10000);
	map_fixed(HIGH, 0x10000);
	static uint8 mem0[0x10000], mem_i[0x10000];
	test_cpu *ci = new test_cpu;		// interpreter
	test_cpu *cj = new test_cpu;		// JIT
	cj->enable_jit();

	mix = getenv("KP_MIX") != NULL;
	extern void ppc_fp_forget_last_op(void);
	const char *re = getenv("KP_REPS");
	const int reps = re && atoi(re) > 0 ? atoi(re) : 1;
	int bad = 0, ops = 0;
	for (int k = 0; k < blocks && bad < 10; k++) {
		const uint32 base = CODE_BASE + (k & 63) * 0x100;
		uint32 code[64];
		int n = 0;
		const int len = 1 + rndn(40);
		if (mix)								// a game's modes, by an instruction (the host's rounding follows)
			code[n++] = (63<<26)|(7<<23)|((rndn(2) ? 0 : rndn(8))<<12)|(134<<1);	// mtfsfi 7: RN, NI
		int fwd[64], nf = 0, cj_at[16], ncj = 0;
		bool inside[64] = {false};				// no jumps in: a bdnz loop past its mtctr, a stwcx.
		while (n < len) {
			const int m = gen(code, n, 60 - n);
			if (m == 1 && (code[n] >> 26) == 16 && (code[n] & 3) == 1)
				fwd[nf++] = n;					// forward branch: target later
			if (m >= 4 && (code[n + 1] & 0xfc1fffff) == SPR(467, 0, 9))
				for (int i = 1; i < m; i++)
					inside[n + i] = true;
			if (m == 2 && (code[n + 1] & 0xfc0007ff) == X(0, 0, 0, 150, 1))
				inside[n + 1] = true;			// stwcx. only right after its lwarx
			if (m == 5 && (code[n + 4] == 0x4e800020 || code[n + 4] == 0x4e800420)) {
				cj_at[ncj++] = n;
				for (int i = 1; i < 5; i++)
					inside[n + i] = true;		// LR/CTR set just before the jump
			}
			n += m;
			ops += m;
		}
		for (int i = 0; i < nf; i++) {			// to a later instruction or the end
			const int at = fwd[i];
			int to = at + 1 + rndn(n - at);
			for (int t = 0; t < 8 && inside[to]; t++)
				to = at + 1 + rndn(n - at);
			if (inside[to])
				to = n;
			code[at] = (code[at] & ~0xffff) | ((4 * (to - at)) & 0xfffc);
		}
		for (int i = 0; i < ncj; i++) {			// computed jumps: past the group
			const int at = cj_at[i];
			int to = at + 5 + rndn(n - at - 4);
			for (int t = 0; t < 8 && to <= n && inside[to]; t++)
				to = at + 5 + rndn(n - at - 4);
			if (to > n || inside[to])
				to = n;
			code[at + 2] = (code[at + 2] & ~0xffff) | ((4 * (to - (at + 1))) & 0xffff);
		}
		if (mix)
			code[n++] = (63<<26)|(31<<21)|(583<<1),	// mffs f31: settles FR and FI
			code[n++] = (63<<26)|(7<<23)|(134<<1);	// back to nearest
		code[n++] = POWERPC_EMUL_OP;			// return
		for (int i = 0; i < n; i++)
			vm_write_memory_4(base + 4 * i, code[i]);

		// Same start for both: registers, flags, memory
		const uint32 region = rndn(4) ? DATA : HIGH;
		uint8 *mem = (uint8 *)vm_do_get_real_address(region);
		uint32 g0[32];
		for (int i = 0; i < 32; i++)
			g0[i] = rndn(4) ? (uint32)rnd() : rndn(3) ? (uint32)rndn(5) - 2 : 0x7fffffffu + rndn(3);
		g0[1] = region + 0x4000;
		g0[2] = 4 * rndn(16);
		g0[13] = region + (mix ? 0x4000 : 0x8000);
		uint64 f0[32], v0[64];
		for (int i = 0; i < 32; i++) {
			static const uint64 sp[] = {0, UVAL64(0x8000000000000000), UVAL64(0x7ff0000000000000),
				UVAL64(0x7ff8000000000000), UVAL64(0x7ff4000000000000), UVAL64(0x0000000000000001),
				UVAL64(0x3810000000000000), UVAL64(0x380fffffffffffff), UVAL64(0x47efffffe0000000),
				UVAL64(0x47effffff0000000), UVAL64(0x3ff0000000000000)};	// specials, single range edges
			f0[i] = rndn(3) ? rnd() : sp[rndn(sizeof(sp) / sizeof(sp[0]))];
			if (mix && rndn(8)) {					// mostly ordinary singles
				union { double d; uint64 u; } v;
				v.d = (rndn(2) ? -1 : 1) * (double)(float)ldexp(1.0 + (double)(rnd() & 0xffffff) / 0x1000000, rndn(24) - 8);
				f0[i] = v.u;
			}
		}
		for (int i = 0; i < 64; i++)
			v0[i] = rnd();
		uint32 fs0 = 0;									// no FP exceptions enabled, RN nearest
		if (mix && rndn(2))								// a game's modes: rounding, "non IEEE", XX already set
			fs0 = rndn(2) ? 0x82000000 : 0;
		const uint32 cr0 = (uint32)rnd(), xer0 = (uint32)rnd() & 0xe000ff7f;	// as a G4 keeps it
		const uint32 lr0 = (uint32)rnd(), ctr0 = (uint32)rnd();
		for (int i = 0; i < 0x10000; i++)
			mem0[i] = (uint8)rnd();
		if (mix)
			for (int i = 0x3f00; i < 0x4100; i += 4)	// singles there too
				if (rndn(8)) {
					const uint32 w = (uint32)(rnd() & 0x807fffff) | (uint32)(119 + rndn(24)) << 23;
					for (int j = 0; j < 4; j++)
						mem0[i + j] = (uint8)(w >> (24 - 8 * j));
				}

		for (int rep = 0; rep < reps && bad < 10; rep++) {
		test_cpu *c2[2] = { ci, cj };
		for (int e = rep ? 1 : 0; e < 2; e++) {
			test_cpu *c = c2[e];
			memcpy(mem, mem0, sizeof(mem0));
			for (int i = 0; i < 32; i++) {
				c->g(i) = g0[i];
				c->f(i) = f0[i];
				c->vr(i).j[0] = v0[2 * i];
				c->vr(i).j[1] = v0[2 * i + 1];
			}
			c->fs() = fs0;
			ppc_fp_forget_last_op();
			c->set_cr(cr0);
			c->set_xer(xer0);					// also XER bits 16-23 (kept outside the register)
			c->lr_() = lr0;
			c->ctr_() = ctr0;
			if (!rep)
				c->invalidate_cache_range(base, base + 4 * n);
			c->execute(base);
			if (e == 0)
				memcpy(mem_i, mem, sizeof(mem_i));
		}
		bool same = ci->get_cr() == cj->get_cr() && ci->get_xer() == cj->get_xer()
			&& ci->lr_() == cj->lr_() && ci->ctr_() == cj->ctr_() && !memcmp(mem_i, mem, sizeof(mem_i));
		for (int i = 0; i < 32; i++)
			same = same && ci->g(i) == cj->g(i) && ci->f(i) == cj->f(i)
				&& ci->vr(i).j[0] == cj->vr(i).j[0] && ci->vr(i).j[1] == cj->vr(i).j[1];
		same = same && ci->fs() == cj->fs();
		if (!same) {
			bad++;
			printf("MISMATCH block %d (run %d)\n", k, rep + 1);
			for (int i = 0; i < n - 1; i++) printf("  %08x: %08x\n", base + 4 * i, code[i]);
			for (int i = 0; i < 32; i++) {
				if (ci->g(i) != cj->g(i))
					printf("  r%d start %08x interp %08x jit %08x\n", i, g0[i], ci->g(i), cj->g(i));
				if (ci->f(i) != cj->f(i))
					printf("  f%d start %016llx interp %016llx jit %016llx\n", i, (unsigned long long)f0[i],
						   (unsigned long long)ci->f(i), (unsigned long long)cj->f(i));
				if (ci->vr(i).j[0] != cj->vr(i).j[0] || ci->vr(i).j[1] != cj->vr(i).j[1])
					printf("  v%d differs\n", i);
			}
			printf("  fpscr %08x -> %08x / %08x  region %08x\n", fs0, ci->fs(), cj->fs(), region);
			printf("  cr %08x -> %08x / %08x  xer %08x -> %08x / %08x\n", cr0, ci->get_cr(), cj->get_cr(),
				   xer0, ci->get_xer(), cj->get_xer());
			printf("  lr %08x / %08x  ctr %08x / %08x\n", ci->lr_(), cj->lr_(), ci->ctr_(), cj->ctr_());
			for (int i = 0; i < 0x10000; i++)
				if (mem_i[i] != mem[i]) {
					printf("  memory first differs at %08x: interp %02x jit %02x\n", region + i, mem_i[i], mem[i]);
					break;
				}
		}
		}
	}
#if PPC_ENABLE_JIT
	extern uint32 ppc_jit_blocks;
	printf("JIT blocks compiled: %u\n", ppc_jit_blocks);
#endif
	printf("integer JIT vs interpreter: %d blocks, %d instructions, %s\n", blocks, ops,
		   bad ? "MISMATCHES (bug)" : "all identical");
	return bad ? 1 : 0;
}
