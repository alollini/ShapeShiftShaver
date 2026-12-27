/*
 *  test_engine_smc.c - the common engine: code that is rewritten, reached by
 *  every road, under both values of the overflow bit (r85)
 *
 *  Mac OS's 68k translator lives on that: it writes over its own code all the
 *  time, and works with XER. Functions of random instructions in two pages,
 *  called by bl or bctrl, with a branch in the middle or a jump into another
 *  one; between two runs some are rewritten (new, the same again, or as they
 *  were before) and flushed. Every register, CR and XER must be those of a small
 *  model written apart. Then the speed, only told: calls of functions never
 *  rewritten, then of the same after 200 changes. It should not fall: the
 *  engine of r80 to r85 falls to a tenth (docs/threads.txt, request 4 to PP).
 *
 *  test_engine_smc [RUNS] [SEED]     exit status 0: right
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/mman.h>
#include "common_engine.h"

enum { A = 0x10000000, F = 0x10000400, NF = 40, FLEN = 24, OURS = 6u << 26, END = OURS | 1 };
static uint8_t *flat;
static uint32_t gpr[32], shift;		/* shift: the same program elsewhere, where no code ever was */
static struct ce_regs R = { gpr };

static void put(uint32_t at, uint32_t w) { for (int i = 0; i < 4; i++) flat[at + i] = w >> (24 - 8 * i); }
static uint32_t get(uint32_t at) { return (uint32_t)flat[at] << 24 | flat[at + 1] << 16 | flat[at + 2] << 8 | flat[at + 3]; }
void ce_on_sheep(uint32_t opcode, uint32_t at) { (void)at; if (opcode == END) ce_stop(); else { printf("not ours: %08x at %08x\n", opcode, at); exit(1); } }
void ce_on_other(uint32_t at)
{
	if (get(at) == END) { ce_stop(); return; }
	printf("an instruction at %08x (%08x) was said to be the program's\n", at, get(at)); exit(1);
}
void ce_on_irq(void) {}

static uint32_t seed = 1;
static uint32_t rnd(uint32_t n) { seed = seed * 1664525u + 1013904223u; return (uint32_t)(((uint64_t)seed * n) >> 32); }

/* ---- the model: what the PowerPC books say, one instruction at a time ---- */
static struct { uint32_t r[32], cr, xer, lr, ctr, pc; unsigned long n; } M;
#define SO (M.xer >> 31)
static void cr0(uint32_t v) { M.cr = (M.cr & 0x0fffffff) | (uint32_t)((int32_t)v < 0 ? 8 : v ? 4 : 2) << 28 | SO << 28; }
static void add(int d, uint32_t a, uint32_t b, uint32_t c, int oe, int rc, int ca)
{
	const uint64_t s = (uint64_t)a + b + c;
	const uint32_t v = (uint32_t)s;
	if (ca) M.xer = (M.xer & ~0x20000000u) | (uint32_t)(s >> 32) << 29;
	if (oe) { const uint32_t o = (~(a ^ b) & (a ^ v)) >> 31; M.xer = (M.xer & ~0x40000000u) | o << 30 | o << 31; }
	M.r[d] = v;
	if (rc) cr0(v);
}
static int step(void)
{
	const uint32_t w = get(M.pc), op = w >> 26, xo = w >> 1 & 1023;
	const int d = w >> 21 & 31, a = w >> 16 & 31, b = w >> 11 & 31, rc = w & 1;
	const uint32_t si = (uint32_t)(int32_t)(int16_t)w;
	uint32_t next = M.pc + 4;
	M.n++;
	switch (op) {
	case 6: return 0;
	case 14: M.r[d] = (a ? M.r[a] : 0) + si; break;
	case 15: M.r[d] = (a ? M.r[a] : 0) + (si << 16); break;
	case 24: M.r[a] = M.r[d] | (w & 0xffff); break;
	case 11: M.cr = (M.cr & 0x0fffffff) | (uint32_t)((int32_t)M.r[a] < (int32_t)si ? 8 : M.r[a] == si ? 2 : 4) << 28 | SO << 28; break;
	case 16: {					/* bc: on a CR bit only (BO 4 or 12) */
		const int bit = M.cr >> (31 - a) & 1;
		if (bit == (d >> 3 & 1)) next = M.pc + (uint32_t)(int32_t)(int16_t)(w & 0xfffc);
		break; }
	case 18: if (w & 1) M.lr = M.pc + 4; next = M.pc + ((uint32_t)((int32_t)(w << 6) >> 6) & ~3u); break;
	case 19: next = xo == 16 ? M.lr : M.ctr; if (w & 1) M.lr = M.pc + 4; break;
	case 31:
		switch (xo & 511) {
		case 266: add(d, M.r[a], M.r[b], 0, xo >> 9, rc, 0); break;							/* add */
		case 10: add(d, M.r[a], M.r[b], 0, xo >> 9, rc, 1); break;								/* addc */
		case 138: add(d, M.r[a], M.r[b], M.xer >> 29 & 1, xo >> 9, rc, 1); break;				/* adde */
		case 40: add(d, ~M.r[a], M.r[b], 1, xo >> 9, rc, 0); break;							/* subf */
		case 8: add(d, ~M.r[a], M.r[b], 1, xo >> 9, rc, 1); break;								/* subfc */
		case 136: add(d, ~M.r[a], M.r[b], M.xer >> 29 & 1, xo >> 9, rc, 1); break;			/* subfe */
		default: switch (xo) {
			case 19: M.r[d] = M.cr; break;														/* mfcr */
			case 339: M.r[d] = (a | b << 5) == 1 ? M.xer : (a | b << 5) == 8 ? M.lr : M.ctr; break;
			case 467: if ((a | b << 5) == 1) M.xer = M.r[d] & 0xe000ff7f; else if ((a | b << 5) == 8) M.lr = M.r[d]; else M.ctr = M.r[d]; break;
			case 316: M.r[a] = M.r[d] ^ M.r[b]; if (rc) cr0(M.r[a]); break;						/* xor */
			default: printf("the model does not know %08x\n", w); exit(1);
		} }
		break;
	default: printf("the model does not know %08x at %08x\n", w, M.pc); exit(1);
	}
	M.pc = next;
	return 1;
}

/* ---- the program ---- */
static uint32_t now[NF][FLEN], before[NF][FLEN];
#define XO(d, a, b, o, xo, rc) (31u << 26 | (d) << 21 | (a) << 16 | (b) << 11 | (o) << 10 | (xo) << 1 | (rc))
static uint32_t at(int f) { return F + shift + 4 * FLEN * f + (f >= NF / 2 ? 0x1000 - 4 * FLEN * (NF / 2) - 0x100 : 0); }	/* the second half runs over a page's end */
static void body(int f, uint32_t *w)
{
	int n = 0;
	const int branch = rnd(3) == 0 ? 3 + rnd(8) : 0;
	while (n < FLEN - 1) {
		const int d = 10 + rnd(12), a = 10 + rnd(12), b = 10 + rnd(12), o = rnd(3) == 0, rc = rnd(2);
		static const int alu[] = { 266, 10, 138, 40, 8, 136 };
		if (n == branch && branch) { w[n++] = 16u << 26 | (rnd(2) ? 12 : 4) << 21 | rnd(4) << 16 | 4 * (2 + rnd(6)); continue; }
		switch (rnd(12)) {
		case 0: w[n++] = 14u << 26 | d << 21 | a << 16 | rnd(65536); break;
		case 1: w[n++] = 11u << 26 | a << 16 | rnd(65536); break;
		case 2: w[n++] = 31u << 26 | d << 21 | 19 << 1; break;						/* mfcr */
		case 3: w[n++] = 31u << 26 | d << 21 | 1 << 16 | 339 << 1; break;			/* mfxer */
		case 4: if (rnd(2)) { w[n++] = 31u << 26 | d << 21 | 1 << 16 | 467 << 1; break; }	/* mtxer */ /* fall through */
		case 5: w[n++] = XO(d, a, b, 0, 316, rc); break;
		case 6: w[n++] = 15u << 26 | d << 21 | a << 16 | rnd(65536); break;
		default: w[n++] = XO(d, a, b, o, alu[rnd(6)], rc);
		}
		if (f + 1 < NF && f + 1 != NF / 2 && n > 4 && rnd(30) == 0) {					/* ends in a later one of its half */
			const int half = f < NF / 2 ? NF / 2 : NF, g = f + 1 + rnd(half - f - 1);
			w[n] = 18u << 26 | ((at(g) - (at(f) + 4 * n)) & 0x03fffffc); n++;
			break;
		}
		if (n > 4 && rnd(14) == 0) break;
	}
	while (n < FLEN) w[n++] = 0x4e800020;													/* blr */
}
static void write_function(int f) { for (int i = 0; i < FLEN; i++) put(at(f) + 4 * i, now[f][i]); ce_flush(at(f), at(f) + 4 * FLEN); }
static void caller(void)
{
	uint32_t p = A + shift;
	for (int f = 0; f < NF; f++) {
		if (f % 3 == 2) {			/* bctrl */
			put(p, 15u << 26 | 3 << 21 | at(f) >> 16); put(p + 4, 24u << 26 | 3 << 21 | 3 << 16 | (at(f) & 0xffff));
			put(p + 8, 0x7c6903a6); put(p + 12, 0x4e800421); p += 16;
		} else { put(p, 18u << 26 | ((at(f) - p) & 0x03fffffc) | 1); p += 4; }
	}
	put(p, 0x38e7ffff); put(p + 4, 0x2c070000);										/* addi r7,r7,-1 ; cmpwi r7,0 */
	put(p + 8, 16u << 26 | 4 << 21 | 2 << 16 | ((A + shift - (p + 8)) & 0xfffc)); put(p + 12, END);	/* bne */
	if (p + 12 >= F + shift) { printf("the caller is too long\n"); exit(1); }
}
static double seconds(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
static double go(uint32_t passes)
{
	gpr[7] = passes; R.pc = A + shift;
	const double t = seconds();
	ce_give(&R); ce_run(); ce_take(&R);
	return seconds() - t;
}

int main(int argc, char **argv)
{
	const int runs = argc > 1 ? atoi(argv[1]) : 3000;
	if (argc > 2) seed = strtoul(argv[2], NULL, 0);
	flat = mmap((void *)0x1000000000, ((size_t)1 << 32) + 0x20000, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
	if (flat == MAP_FAILED || mprotect(flat + A, 0x10000, PROT_READ | PROT_WRITE) || mprotect(flat + 0xfff00000u, 0x10000, PROT_READ | PROT_WRITE)) return 2;
	if (!ce_init(flat, 0)) return 2;
	caller();
	for (int f = 0; f < NF; f++) { body(f, now[f]); memcpy(before[f], now[f], sizeof(now[f])); write_function(f); }
	for (int i = 0; i < 32; i++) gpr[i] = rnd(0) ^ seed * 2654435761u;
	int wrong = 0; unsigned long with_so = 0;
	for (int run = 0; run < runs && wrong < 5; run++) {
		if (run) for (int k = rnd(6); k > 0; k--) {
			const int f = rnd(NF);
			uint32_t keep[FLEN];
			memcpy(keep, now[f], sizeof(keep));
			switch (rnd(4)) {
			case 0: break;											/* the same again */
			case 1: memcpy(now[f], before[f], sizeof(keep)); break;	/* as before */
			default: body(f, now[f]);
			}
			memcpy(before[f], keep, sizeof(keep));
			write_function(f);
		}
		if (rnd(4) == 0) R.xer = rnd(2) ? 0 : 0x80000000;
		for (int i = 10; i < 22; i++) if (rnd(8) == 0) gpr[i] = seed * 2654435761u;
		const uint32_t passes = 1 + rnd(8);
		memcpy(M.r, gpr, sizeof(gpr)); M.r[7] = passes; M.cr = R.cr; M.xer = R.xer; M.lr = R.lr; M.ctr = R.ctr; M.pc = A;
		while (step()) ;
		with_so += SO;
		go(passes);
		if (memcmp(gpr, M.r, sizeof(gpr)) || R.cr != M.cr || (R.xer & 0xe000ff7f) != M.xer || R.lr != M.lr || R.ctr != M.ctr) {
			printf("run %d: wrong:", run); wrong++;
			for (int i = 0; i < 32; i++) if (gpr[i] != M.r[i]) printf(" r%d %08x for %08x", i, gpr[i], M.r[i]);
			printf(" cr %08x/%08x xer %08x/%08x lr %08x/%08x\n", R.cr, M.cr, R.xer, M.xer, R.lr, M.lr);
			memcpy(gpr, M.r, sizeof(gpr)); R.cr = M.cr; R.xer = M.xer; R.lr = M.lr; R.ctr = M.ctr;
		}
	}
	printf("engine and rewritten code: %d runs, %lu instructions, %lu runs end with SO set: %s\n", runs, M.n, with_so, wrong ? "WRONG" : "right");

	for (int kind = 0; kind < 2; kind++) {
		shift = 0x4000 * (kind + 1);
		caller();
		for (int f = 0; f < NF; f++) {
			for (int i = 0; i < FLEN; i++) now[f][i] = 0x4e800020;							/* blr */
			for (int i = 0; i < 6; i++) now[f][i] = 14u << 26 | (10 + i) << 21 | (10 + i) << 16 | 1;	/* addi */
			if (kind) {				/* lis r3,0x7fff ; addo r3,r3,r3 ; li r3,0 ; mtxer r3 */
				now[f][2] = 0x3c607fff; now[f][3] = XO(3, 3, 3, 1, 266, 0); now[f][4] = 0x38600000; now[f][5] = 0x7c6103a6;
			}
			write_function(f);
		}
		R.xer = 0;
		go(1000);
		const uint32_t n = 50000;
		const double first = go(n);
		for (int again = 1; again <= 200; again++) {
			for (int f = 0; f < NF; f++) { now[f][0] = 14u << 26 | 10 << 21 | 10 << 16 | (1 + again); write_function(f); }
			go(20);
		}
		const double last = go(n);
		printf("%s: %.0f million calls a second, %.0f after 200 changes\n", kind ? "with an overflow and an mtxer in each" : "plain functions",
			   n * (double)NF / first / 1e6, n * (double)NF / last / 1e6);
	}
	return wrong != 0;
}
