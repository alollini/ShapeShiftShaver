// test_fpmpfr.cpp - Basilisk II's exact 68k FPU (uae_cpu_2021/fpu/fpu_mpfr.cpp:
// Apple silicon, Raspberry Pi): its quick path for ordinary numbers (r86) must
// give what MPFR gives. Random instructions, each done both ways from the same
// state: registers, condition codes, exceptions, memory and addresses must be
// equal. Any computer with GMP and MPFR (libgmp-dev libmpfr-dev); built and
// run by tools/ports/arm64_gate.sh. r86: 0 differences on 3 million; the two
// ways, from this program compiled for ARM and for a PC, give the same bytes.
//   test_fpmpfr [cases in thousands] [seed] [one case]     then the speed of both ways
//   -DFPU_FILE='"another.cpp"' and "dump": one line a case, to compare two files
#include "sysdeps.h"
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <time.h>
#ifndef FPU_FILE
#define FPU_FILE "../../BasiliskII/src/uae_cpu_2021/fpu/fpu_mpfr.cpp"
#define BOTH 1
#endif
#include FPU_FILE
#ifndef BOTH
static bool fpu_quick;
#endif

// What the FPU file needs of the rest of the program
struct regstruct regs;
uintptr MEMBaseDiff;
int CPUType = 4;
static bool illegal;
void REGPARAM2 op_illg(uae_u32) { illegal = true; }
void Exception(int, uaecptr) { illegal = true; }
uae_u32 get_disp_ea_020(uae_u32 base, uae_u32) { return base; }

static uint64_t s = 1;
static uint64_t rnd() { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return s; }
static unsigned rn(unsigned n) { return (unsigned)(rnd() % n); }

static uae_u8 mem[256], start[256];
enum { CODE = 0x10, DATA = 0x80 };		// addresses in mem

// 12 bytes as a program may have them, in format SIZE (0 L, 1 S, 2 X, 3 P, 4 W, 5 D, 6 B)
static uint64_t man()
{
	uint64_t m = rnd();
	switch (rn(8)) {
		case 0: m = 0; break;
		case 1: m = ~0ULL; break;
		case 2: m &= 0xfff0000000000000ULL; break;							// few bits
		case 3: m = (m & ~0x7ffULL) | (0x3ff + rn(3)); break;				// about half a double's unit
		case 4: m = (m & ~0xffffffffffULL) | (0x7fffffffffULL + rn(3)); break;	// about half a single's
		case 5: m >>= rn(64); break;
	}
	return m;
}
static int near_exp;						// so that sums cancel and quotients stay ordinary
static void number(uae_u8 *p, int size)
{
	uint32_t w[3] = { (uint32_t)rnd(), (uint32_t)rnd(), (uint32_t)rnd() };
	const uint32_t sign = rn(2) << 31;
	const int kind = rn(16);				// 0 zero, 1 the greatest exponent, 2 the least, 3 any, else near the others
	int e = near_exp + (int)rn(kind < 8 ? 3 : kind < 13 ? 70 : 600);
	const uint64_t m = man();
	if (size == 1) {
		e = kind == 1 ? 255 : kind == 2 || kind == 0 ? 0 : kind == 3 ? rn(256) : 127 + e % 120;
		w[0] = sign | e << 23 | (kind == 0 ? 0 : (uint32_t)(m >> 41));
	} else if (size == 5) {
		e = kind == 1 ? 2047 : kind == 2 || kind == 0 ? 0 : kind == 3 ? rn(2048) : 1023 + e % 1000;
		const uint64_t d = kind == 0 ? 0 : m >> 12;
		w[0] = sign | e << 20 | (uint32_t)(d >> 32); w[1] = (uint32_t)d;
	} else if (size == 2) {
		e = kind == 1 ? 32767 : kind == 2 || kind == 0 ? 0 : kind == 3 ? rn(32768) : 16383 + e;
		const uint64_t x = kind == 0 || (kind == 1 && rn(2)) ? 0 : rn(40) && kind != 2 ? m | 1ULL << 63 : m;
		w[0] = sign | e << 16; w[1] = (uint32_t)(x >> 32); w[2] = (uint32_t)x;
	} else if (rn(2))
		w[0] = (uint32_t)(int32_t)(rn(2001) - 1000) << (size == 4 ? 16 : size == 6 ? 24 : 0);
	for (int i = 0; i < 12; i++)
		p[i] = w[i / 4] >> (24 - i % 4 * 8);
}

struct State {
	uint32_t r[16], fpsr, fpcr, iar, pc, ill;
	struct { int sign; long e; uint64_t m, nan_bits; int nan_sign; } f[8];
	uae_u8 m[256];
};
static void save(State &t)
{
	memset(&t, 0, sizeof t);
	memcpy(t.r, regs.regs, sizeof t.r);
	t.fpsr = fpu_get_fpsr(); t.fpcr = fpu_get_fpcr(); t.iar = fpu.instruction_address;
	t.pc = m68k_getpc(); t.ill = illegal;
	for (int i = 0; i < 8; i++) {
		fpu_register &r = fpu.registers[i];
		const bool nan = mpfr_nan_p(r.f), plain = mpfr_regular_p(r.f);
		t.f[i].sign = mpfr_signbit(r.f) != 0;
		t.f[i].e = plain ? mpfr_get_exp(r.f) : nan ? 99999 : mpfr_inf_p(r.f) ? 99998 : 99997;
		t.f[i].m = plain ? r.f->_mpfr_d[0] : 0;
		if (nan) { t.f[i].nan_bits = r.nan_bits; t.f[i].nan_sign = r.nan_sign; }
	}
	memcpy(t.m, mem, sizeof mem);
}
static uint64_t digest(const State &t)
{
	uint64_t h = 1469598103934665603ULL;
	for (size_t i = 0; i < sizeof t; i++) h = (h ^ ((const uae_u8 *)&t)[i]) * 1099511628211ULL;
	return h;
}

static uae_u32 op, ext, new_fpcr, new_fpsr, words[8][3], ireg[16];
static void make_case()
{
	near_exp = (int)rn(60) - 30;
	memset(mem, 0, sizeof mem);
	for (int i = 0; i < 8; i++) {
		uae_u8 b[12];
		number(b, rn(4) ? 2 : 5);
		if (rn(4) == 0) {					// a double's or a single's worth of bits
			number(b, 2);
			b[11] = 0; b[10] &= 0xf8;
		}
		for (int j = 0; j < 3; j++)
			words[i][j] = (uae_u32)b[4 * j] << 24 | b[4 * j + 1] << 16 | b[4 * j + 2] << 8 | b[4 * j + 3];
		words[i][0] &= 0xffff0000;
	}
	new_fpcr = rn(4) ? 0 : rn(16) << 4 | (rn(4) ? 0 : (uae_u32)rnd() & 0xff00);
	new_fpsr = (uae_u32)rnd() & 0x0ffffff8;
	for (int i = 0; i < 16; i++)
		ireg[i] = i < 8 ? (uae_u32)rnd() >> rn(32) : (uae_u32)(DATA + 16);
	static const int mode[] = { 0, 2, 2, 3, 4, 5, 7 }, size[] = { 0, 1, 2, 4, 5, 5, 6, 5, 2, 0, 1, 3 };
	int m = mode[rn(7)], reg = rn(8), z = size[rn(12)];
	if (m == 0 && (z == 2 || z == 3 || z == 5))
		z = rn(2);
	if (m == 7)
		reg = rn(3) == 0 ? 0 : rn(2) ? 1 : 4;
	op = 0xf200 | m << 3 | reg;
	const int kind = rn(20);
	const int dst = rn(8);
	static const int common[] = { 0, 1, 3, 4, 24, 26, 32, 34, 35, 36, 39, 40, 56, 58, 0x40, 0x44, 0x41, 0x45, 0x58, 0x5c,
								  0x5a, 0x5e, 0x60, 0x64, 0x62, 0x66, 0x63, 0x67, 0x68, 0x6c, 34, 35, 40, 32, 0, 56 };
	const int what = rn(30) ? common[rn(36)] : rn(128);
	if (kind < 8) {							// FPm,FPn
		ext = (uae_u32)rn(8) << 10 | dst << 7 | what; op = 0xf200;
	} else if (kind < 15)					// <ea>,FPn
		ext = 0x4000 | z << 10 | dst << 7 | what;
	else if (kind < 18)						// FMOVE FPn,<ea>
		ext = 0x6000 | z << 10 | dst << 7 | (z == 3 ? rn(128) : 0);
	else {									// FMOVEM (An),list and back
		op = 0xf200 | 2 << 3 | rn(8);
		ext = (rn(2) ? 0xd000 : 0xf000) | (1 << rn(8));
	}
	if ((op & 0x3f) == 0x3c && ((ext & 0xe000) != 0x4000))
		op = 0xf210;
	number(mem + DATA + 16, kind < 15 ? z : 2);
	static const int bytes[] = { 4, 4, 12, 12, 2, 8, 1 };
	if ((op & 0x38) == 0x20)				// -(An)
		ireg[8 + (op & 7)] += z == 6 && (op & 7) == 7 ? 2 : bytes[z];
	uae_u8 *c = mem + CODE;
	c[0] = op >> 8; c[1] = op; c[2] = ext >> 8; c[3] = ext;
	if ((op & 0x3f) == 0x3c) number(c + 4, z);
	else if ((op & 0x3f) == 0x38) c[5] = DATA + 16;
	else if ((op & 0x3f) == 0x39) c[7] = DATA + 16;
	else if ((op & 0x38) == 0x28) c[5] = 0;
	memcpy(start, mem, sizeof mem);
}
static void run_case(bool quick)
{
	memcpy(mem, start, sizeof mem);
	fpu_reset();
	illegal = false;
	memcpy(regs.regs, ireg, sizeof ireg);
	for (int i = 0; i < 8; i++) {			// as a program loads them
		uae_u32 w[3] = { words[i][0], words[i][1], words[i][2] };
		set_format(EXTENDED_PREC);
		set_from_extended(fpu.registers[i], w, false);
	}
	fpu_set_fpcr(new_fpcr); fpu_set_fpsr(new_fpsr); fpu.instruction_address = 0;
	fpu_quick = quick;
	m68k_setpc(CODE + 4);
	fpuop_arithmetic(op, ext);
}
static void show(const char *w, const State &t)
{
	printf("  %-6s fpsr %08x fpcr %04x iar %x pc %x ill %u D0-7", w, t.fpsr, t.fpcr, t.iar, t.pc, t.ill);
	for (int i = 0; i < 8; i++) printf(" %x", t.r[i]);
	const int d = ext >> 7 & 7;
	printf("\n         FP%d %c %ld %016llx nan %016llx %d  mem", d, "+-"[t.f[d].sign], t.f[d].e, (unsigned long long)t.f[d].m,
		   (unsigned long long)t.f[d].nan_bits, t.f[d].nan_sign);
	for (int i = 0; i < 12; i++) printf(" %02x", t.m[DATA + 16 + i]);
	printf("\n");
}

static double now() { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
static void speed(const char *name, uae_u32 o, uae_u32 x)
{
	printf("%-22s", name);
	for (int q = 0; q < 2; q++) {
		s = 12345; near_exp = 0; memset(mem, 0, sizeof mem);
		static const uae_u8 d[8] = { 0x3f, 0xf1, 0x99, 0x99, 0x99, 0x99, 0x99, 0x9a };	// 1.1
		memcpy(mem + DATA, d, 8); memcpy(mem + CODE + 4, d, 8);
		fpu_reset(); fpu_set_fpcr(0);
		for (int i = 0; i < 8; i++) fpu.registers[i] = 1.0L + i / 7.0L;
		for (int i = 8; i < 16; i++) regs.regs[i] = DATA;
		regs.regs[0] = 12345; fpu_quick = q;
		double n = 0, t = now(), took;
		do {
			for (int i = 0; i < 16; i++) {
				m68k_setpc(CODE + 4);
				fpuop_arithmetic(o, x);
			}
			fpu.registers[1].f->_mpfr_exp = 1;		// stays ordinary
			n += 16;
		} while (((long)n & 1023) || (took = now() - t) < 0.1);
		printf("  %s %6.1f million/s", q ? "quick" : "MPFR", n / took / 1e6);
	}
	printf("\n");
}

int main(int argc, char **argv)
{
	const bool dump = argc > 1 && !strcmp(argv[1], "dump");
	if (dump) argc--, argv++;
	const long n = (argc > 1 ? atol(argv[1]) : 3000) * 1000L;
	uint64_t seed = argc > 2 ? strtoull(argv[2], NULL, 0) : 1;
	const long only = argc > 3 ? atol(argv[3]) : -1;
	MEMBaseDiff = (uintptr)mem;
	fpu_init(true);
	long bad = 0;
	State a, b;
	for (long i = only >= 0 ? only : 0; i < (only >= 0 ? only + 1 : n); i++) {
		s = (seed * 1000003 + i) * 0x9e3779b97f4a7c15ULL | 1; rnd(); rnd();
		fpu.is_integral = true;
		make_case();
		if (getenv("SHOW")) fprintf(stderr, "case %ld op %04x ext %04x fpcr %04x src %08x %08x %08x\n", i, op, ext, new_fpcr, words[ext >> 10 & 7][0], words[ext >> 10 & 7][1], words[ext >> 10 & 7][2]);
		run_case(true); save(a);
		if (dump) {
			if (getenv("RAW")) {				// for a check against exact fractions
				printf("%04x %04x %04x", op, ext, new_fpcr);
				for (int k = 0; k < 24; k++) printf(" %x", words[k / 3][k % 3]);
				for (int k = 0; k < 8; k++) printf(" %x", ireg[k]);
				for (int k = 0; k < 12; k++) printf(" %02x", start[((op & 0x3f) == 0x3c ? CODE + 4 : DATA + 16) + k]);
				const int d = ext >> 7 & 7;
				printf(" %c %ld %016llx %08x\n", "+-"[a.f[d].sign], a.f[d].e, (unsigned long long)a.f[d].m, a.fpsr);
			} else if (only >= 0) { printf("case %ld: op %04x ext %04x fpcr %04x\n", i, op, ext, new_fpcr); show("this", a); }
			else printf("%016llx\n", (unsigned long long)digest(a));
			continue;
		}
		run_case(false); save(b);
		if (memcmp(&a, &b, sizeof a) && ++bad <= 10) {
			printf("case %ld (seed %llu): op %04x ext %04x fpcr %04x\n", i, (unsigned long long)seed, op, ext, new_fpcr);
			show("quick", a); show("MPFR", b);
		}
	}
	if (dump) return 0;
	printf("test_fpmpfr: %ld instructions both ways, %ld differences\n", n, bad);
	speed("FADD.X FP0,FP1", 0xf200, 0x00a2);
	speed("FMUL.X FP0,FP1", 0xf200, 0x00a3);
	speed("FDIV.X FP0,FP1", 0xf200, 0x00a0);
	speed("FSQRT.X FP0,FP1", 0xf200, 0x0084);
	speed("FMOVE.X FP0,FP1", 0xf200, 0x0080);
	speed("FCMP.X FP0,FP1", 0xf200, 0x00b8);
	speed("FADD.D (A0),FP1", 0xf210, 0x54a2);
	speed("FMUL.D #1.1,FP1", 0xf23c, 0x54a3);
	speed("FMOVE.L D0,FP1", 0xf200, 0x4080);
	speed("FMOVE.D FP2,(A0)", 0xf210, 0x7500);
	speed("FMOVE.L FP2,D0", 0xf200, 0x6100);
	speed("FMOVEM.X FP2-3,(A0)", 0xf210, 0xf030);
	speed("FSIN.X FP2,FP1", 0xf200, 0x088e);
	return bad != 0;
}
