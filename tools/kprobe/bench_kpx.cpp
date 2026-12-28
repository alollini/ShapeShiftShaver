// bench_kpx: speed of the PPC core (interpreter / exact JIT / fast JIT) on the
// probe's own benchmark loops (int: 20M LCG steps, fp: 4M x {fmadd, fdiv, fadd}).
#include "glue.inc"
#include <time.h>
extern bool ppc_jit_fast_fpu;
static uint32 A(int op, int t, int a, int b, int c, int xo) { return (op<<26)|(t<<21)|(a<<16)|(b<<11)|(c<<6)|(xo<<1); }
static double now() { timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec + ts.tv_nsec * 1e-9; }
// "inval": cost of a code flush (icbi, MakeDataExecutable) with 68,000 blocks
// compiled, one of them following jumps across 3 MB (as the 68k emulator's
// ROM blocks do). Mac OS flushed a data page 3,400 times a second in Alex's
// 0.1.9 profile (M4).
static int bench_inval(test_cpu *cpu)
{
	const uint32 FAR_B = CODE_BASE + 0x300000, RUN = CODE_BASE + 0x20000, DATA = CODE_BASE + 0x380000;
	const int PAGES = 200;
	map_fixed(CODE_BASE + 0x10000, 0x3f0000);
	vm_write_memory_4(CODE_BASE + 0x10000, 0x48000000 | ((FAR_B - (CODE_BASE + 0x10000)) & 0x03fffffc));	// b FAR_B
	vm_write_memory_4(FAR_B, 0x48000000 | ((RUN - FAR_B) & 0x03fffffc));									// b RUN
	uint32 a = RUN;
	for (; a + 12 <= RUN + PAGES * 4096; a += 12) {		// addi r4,r4,1 ; cmpwi r4,-1 ; bne .+4
		vm_write_memory_4(a, 0x38840001);
		vm_write_memory_4(a + 4, 0x2c04ffff);
		vm_write_memory_4(a + 8, 0x40820004);
	}
	vm_write_memory_4(a, POWERPC_EMUL_OP);
	cpu->g(4) = 0;
	double t = now();
	cpu->execute(CODE_BASE + 0x10000);
	const double tc = now() - t;
	const int N = 20000;
	t = now();
	for (int i = 0; i < N; i++)
		cpu->invalidate_cache_range(DATA, DATA + 32);
	const double td = now() - t;
	t = now();
	for (int i = 0; i < PAGES; i++)
		cpu->invalidate_cache_range(RUN + i * 4096 + 64, RUN + i * 4096 + 96);
	const double tp = now() - t;
	printf("inval   %u blocks compiled in %.0f ms; flush of a page without code %.2f us, of a code page %.2f us\n",
		   cpu->g(4), tc * 1000, td * 1e6 / N, tp * 1e6 / PAGES);
	return 0;
}

// JIT: the int loop inside a page, then across a page end (KP_INT_OFF style).
// A block split at the page end (0.1.10) made the second run 2x slower: fail
// if it is more than 1.5x the first. Best of 5 runs each, taken in turn: one
// run each failed once on GitHub's shared macOS machine (65 vs 105 ms; the
// next run there: 122 vs 91), noise from other jobs, not the code (0.1.32)
static int bench_straddle(test_cpu *cpu)
{
	const uint32 ip[] = { 0x3C800131, 0x60842D00, 0x7C8903A6,			// ctr = 20,000,000
		0x7CA531D6, 0x38A53039, 0x54A7C9FE, 0x7D083A78, 0x4200FFF0,		// mullw; addi; srwi 7; xor; bdnz
		POWERPC_EMUL_OP };
	const uint32 at[2] = { CODE_BASE + 0x1000, CODE_BASE + 0x2ff0 };	// [1]: mullw at 0x2ffc, addi at 0x3000
	for (int k = 0; k < 2; k++)
		for (unsigned i = 0; i < sizeof(ip)/4; i++) vm_write_memory_4(at[k] + 4*i, ip[i]);
	double ms[2] = { 1e9, 1e9 };
	for (int round = 0; round < 5; round++)
		for (int k = 0; k < 2; k++) {
			cpu->g(5) = 1; cpu->g(6) = 1103515245; cpu->g(8) = 0;
			const double t = now(); cpu->execute(at[k]);
			const double d = (now() - t) * 1000;
			if (d < ms[k]) ms[k] = d;
		}
	const bool ok = ms[1] < ms[0] * 1.5 + 5;
	printf("straddle int20M in a page %6.0f ms, across a page end %6.0f ms -> %s\n",
		   ms[0], ms[1], ok ? "OK" : "SLOW (block split at the page end)");
	return ok ? 0 : 1;
}

// "mem": a memory loop like the probe's mem6MB (6 MB copied word by word with
// lwzu/stwu), best of 5. Compares the Linux ops with the Intel-Mac ops, which
// check every address for low memory and kernel data first (0.1.28).
static int bench_mem(test_cpu *cpu)
{
	const uint32 SRC = 0x20000000, DST = 0x21000000, N = 6 << 20;
	map_fixed(SRC - 0x1000, N + 0x2000);
	map_fixed(DST - 0x1000, N + 0x2000);
	const uint32 code[] = {
		0x3C602000, 0x3863FFFC, 0x3C802100, 0x3884FFFC,	// r3 = SRC - 4, r4 = DST - 4
		0x3CA00018, 0x7CA903A6,							// ctr = 6 MB / 4
		0x84A30004, 0x94A40004, 0x4200FFF8,				// lwzu r5,4(r3); stwu r5,4(r4); bdnz
		POWERPC_EMUL_OP };
	for (unsigned i = 0; i < sizeof(code)/4; i++) vm_write_memory_4(CODE_BASE + 0x400 + 4*i, code[i]);
	for (uint32 a = 0; a < N; a += 4) vm_write_memory_4(SRC + a, a * 2654435761u);
	double best = 1e9;
	for (int k = 0; k < 5; k++) {
		const double t = now(); cpu->execute(CODE_BASE + 0x400);
		const double d = (now() - t) * 1000;
		if (d < best) best = d;
	}
	const bool same = vm_read_memory_4(DST + N - 4) == vm_read_memory_4(SRC + N - 4);
	printf("mem     mem6MB %.2f ms (best of 5)%s\n", best, same ? "" : "  COPY WRONG");
	return same ? 0 : 1;
}

// "store": the probe's mem6MB loop exactly as Retro68's GCC compiled it (the
// source array is never written, so GCC reads it as zero: only stores are left):
// 400 x 1024 x {stw, stw, stw, stwu} + bdnz = 1,638,400 stores into 16 KB.
// The G4 (7447A) does one store per cycle there: 1.34 ms.
static int bench_store(test_cpu *cpu)
{
	const uint32 DST = 0x21000000;
	map_fixed(DST - 0x1000, 0x8000);
	const uint32 code[] = {
		0x39400000, 0x3CE02100,							// li r10,0; lis r7,0x2100
		0x38A00400, 0x7CE93B78, 0x7CA903A6,				// li r5,1024; mr r9,r7; mtctr r5
		0x91490004, 0x91490008, 0x9149000C, 0x95490010, 0x4200FFF0,	// stw x3; stwu; bdnz
		0x394A0001, 0x280A0190, 0x4082FFD8,				// addi r10,1; cmplwi r10,400; bne
		POWERPC_EMUL_OP };
	for (unsigned i = 0; i < sizeof(code)/4; i++) vm_write_memory_4(CODE_BASE + 0x400 + 4*i, code[i]);
	double best = 1e9;
	for (int k = 0; k < 5; k++) {
		const double t = now(); cpu->execute(CODE_BASE + 0x400);
		const double d = (now() - t) * 1000;
		if (d < best) best = d;
	}
	const bool same = vm_read_memory_4(DST + 16384) == 399;
	printf("store   mem6MB as compiled %.2f ms (best of 5; G4 1.34)%s\n", best, same ? "" : "  STORE WRONG");
	return same ? 0 : 1;
}

// Fused multiply-add, one per loop turn (0.1.53: without FMA3 the C library
// took ~260 ns per fmadd): fmadd, fmadds, vmaddfp. ns per instruction.
static int bench_fma(test_cpu *cpu)
{
	const uint32 ops[3] = { A(63,1,1,3,2,29), A(59,1,1,3,2,29),			// fmadd, fmadds f1=f1*f2+f3
		0x1000002E | (1 << 21) | (1 << 16) | (3 << 11) | (2 << 6) };		// vmaddfp v1=v1*v2+v3
	const char *name[3] = { "fmadd", "fmadds", "vmaddfp" };
	printf("fma    ");
	for (int k = 0; k < 3; k++) {
		const uint32 code[] = { 0x3C80003D, 0x60840900, 0x7C8903A6, ops[k], 0x4200FFFC, POWERPC_EMUL_OP };
		for (unsigned i = 0; i < sizeof(code)/4; i++) vm_write_memory_4(CODE_BASE + 0x300 + 0x40 * k + 4*i, code[i]);
		union { double d; uint64 u; } v;
		v.d = 1.0; cpu->f(1) = v.u; v.d = 0.9999999; cpu->f(2) = v.u; v.d = 1e-7; cpu->f(3) = v.u;
		for (int e = 0; e < 4; e++) { cpu->vr(1).f[e] = 1.0f; cpu->vr(2).f[e] = 0.9999999f; cpu->vr(3).f[e] = 1e-7f; }
		const double t = now(); cpu->execute(CODE_BASE + 0x300 + 0x40 * k);
		printf("  %s %5.1f ns", name[k], (now() - t) * 1e9 / 4000000);
	}
	printf("\n");
	return 0;
}

// Single precision (0.1.54: native in the x86-64 JIT), one of each per loop
// turn, inexact (FPSCR[XX] set: the fast path): fadds, fmuls, fsubs, fdivs.
// ns per instruction.
static int bench_single(test_cpu *cpu)
{
	const uint32 code[] = { 0x3C80003D, 0x60840900, 0x7C8903A6,		// ctr = 4,000,000
		A(59,1,1,2,0,21), A(59,3,3,0,4,25), A(59,5,5,6,0,20), A(59,7,7,8,0,18), 0x4200FFF0,
		POWERPC_EMUL_OP };
	for (unsigned i = 0; i < sizeof(code)/4; i++) vm_write_memory_4(CODE_BASE + 0x600 + 4*i, code[i]);
	const double init[9] = { 0, 1.0, 1e-7, 1.0, 0.9999999, 1e6, 0.1, 1e30, 1.0000001 };
	double best = 1e9;
	union { double d; uint64 u; } v;
	for (int k = 0; k < 3; k++) {
		for (int i = 1; i <= 8; i++) { v.d = (double)(float)init[i]; cpu->f(i) = v.u; }
		cpu->fs() = 0;
		const double t = now(); cpu->execute(CODE_BASE + 0x600);
		const double d = (now() - t) * 1e9 / (4000000.0 * 4);
		if (d < best) best = d;
	}
	v.u = cpu->f(7);
	printf("single  fadds/fmuls/fsubs/fdivs %5.1f ns each (best of 3; check %.6g fs %08x)\n", best, v.d, cpu->fs());
	return 0;
}

// Singles in memory (r86), the points of a 3D game: a triple is loaded,
// scaled and stored back (lfs, fmuls, stfs, three of each). ns per triple.
static int bench_points(test_cpu *cpu)
{
	const uint32 LFS = 48u << 26, STFS = 52u << 26, R3 = 3 << 16, F1 = 1 << 21;
	const uint32 code[] = { 0x3C80003D, 0x60840900, 0x7C8903A6,		// ctr = 4,000,000
		LFS | F1 | R3, LFS | 2 * F1 | R3 | 4, LFS | 3 * F1 | R3 | 8,
		A(59,1,1,0,4,25), A(59,2,2,0,4,25), A(59,3,3,0,4,25),
		STFS | F1 | R3, STFS | 2 * F1 | R3 | 4, STFS | 3 * F1 | R3 | 8, 0x4200FFDC,
		POWERPC_EMUL_OP };
	for (unsigned i = 0; i < sizeof(code)/4; i++) vm_write_memory_4(CODE_BASE + 0x700 + 4*i, code[i]);
	double best = 1e9;
	union { double d; uint64 u; } v;
	for (int k = 0; k < 3; k++) {
		vm_write_memory_4(CODE_BASE + 0x780, 0x3f800000); vm_write_memory_4(CODE_BASE + 0x784, 0xc2480000); vm_write_memory_4(CODE_BASE + 0x788, 0);
		cpu->g(3) = CODE_BASE + 0x780; v.d = 0.99999988079071044921875; cpu->f(4) = v.u; cpu->fs() = 0;
		const double t = now(); cpu->execute(CODE_BASE + 0x700);
		const double d = (now() - t) * 1e9 / 4000000.0;
		if (d < best) best = d;
	}
	printf("points  lfs, fmuls, stfs x 3 %5.1f ns (best of 3; check %08x %08x)\n", best, vm_read_memory_4(CODE_BASE + 0x780), vm_read_memory_4(CODE_BASE + 0x784));
	return 0;
}

// Calls and returns (0.1.55): Mac OS's PowerPC code is C and C++, full of
// small functions: bl f / f: addi; blr, and the same through a pointer
// (lwz/mtctr/bctrl, as cross-library calls do). ns per call + return.
static int bench_call(test_cpu *cpu)
{
	const uint32 F = CODE_BASE + 0x900, G = CODE_BASE + 0x940;
	const uint32 loop1[] = { 0x3C80003D, 0x60840900, 0x7C8903A6,		// ctr = 4,000,000
		0x7C0802A6, 0x90010008,										// mflr r0; stw r0,8(r1) (not used)
		0x48000000 | ((F - (CODE_BASE + 0x814)) & 0x03fffffc) | 1,		// bl F
		0x4200FFFC, POWERPC_EMUL_OP };								// bdnz (to the bl)
	const uint32 f[] = { 0x38630001, 0x4E800020 };					// F: addi r3,r3,1; blr
	const uint32 loop2[] = { 0x3C80003D, 0x60840900, 0x7C8903A6,		// ctr = 4,000,000
		0x7D6802A6,													// mflr r11 (unused)
		0x81850000, 0x7D8803A6, 0x4E800021, 0x4200FFF4,				// lwz r12,0(r5); mtlr r12; blrl; bdnz
		POWERPC_EMUL_OP };
	const uint32 g[] = { 0x38630001, 0x4E800020 };
	for (unsigned i = 0; i < sizeof(loop1)/4; i++) vm_write_memory_4(CODE_BASE + 0x800 + 4*i, loop1[i]);
	for (unsigned i = 0; i < sizeof(f)/4; i++) vm_write_memory_4(F + 4*i, f[i]);
	for (unsigned i = 0; i < sizeof(loop2)/4; i++) vm_write_memory_4(CODE_BASE + 0x880 + 4*i, loop2[i]);
	for (unsigned i = 0; i < sizeof(g)/4; i++) vm_write_memory_4(G + 4*i, g[i]);
	vm_write_memory_4(CODE_BASE + 0x9f0, G);						// the pointer
	double best[2] = { 1e9, 1e9 };
	for (int k = 0; k < 3; k++) {
		cpu->g(1) = CODE_BASE + 0xe000; cpu->g(3) = 0; cpu->g(5) = CODE_BASE + 0x9f0;
		double t = now(); cpu->execute(CODE_BASE + 0x800);
		double d = (now() - t) * 1e9 / 4000000;
		if (d < best[0]) best[0] = d;
		cpu->g(3) = 0;
		t = now(); cpu->execute(CODE_BASE + 0x880);
		d = (now() - t) * 1e9 / 4000000;
		if (d < best[1]) best[1] = d;
	}
	printf("call    bl/blr %.1f ns per turn, pointer call (blrl) %.1f ns per turn (check %u)\n", best[0], best[1], cpu->g(3));
	return 0;
}

int main(int argc, char **argv)
{
	const char *mode = argc > 1 ? argv[1] : "interp";
	map_fixed(CODE_BASE, 0x10000);
	test_cpu *cpu = new test_cpu;
	if (!strcmp(mode, "inval")) { cpu->enable_jit(); return bench_inval(cpu); }
	if (!strcmp(mode, "straddle")) { cpu->enable_jit(); return bench_straddle(cpu); }
	if (!strcmp(mode, "mem")) { cpu->enable_jit(); return bench_mem(cpu); }
	if (!strcmp(mode, "store")) { cpu->enable_jit(); return bench_store(cpu); }
	if (!strcmp(mode, "store-interp")) return bench_store(cpu);
	if (!strcmp(mode, "fma")) { cpu->enable_jit(); return bench_fma(cpu); }
	if (!strcmp(mode, "fma-interp")) return bench_fma(cpu);
	if (!strcmp(mode, "single")) { cpu->enable_jit(); return bench_single(cpu); }
	if (!strcmp(mode, "call")) { cpu->enable_jit(); return bench_call(cpu); }
	if (!strcmp(mode, "points")) { cpu->enable_jit(); return bench_points(cpu); }
	if (!strcmp(mode, "call-interp")) return bench_call(cpu);
	if (!strcmp(mode, "single-interp")) return bench_single(cpu);
	if (strcmp(mode, "interp")) { ppc_jit_fast_fpu = !strcmp(mode, "fast"); cpu->enable_jit(); }
	// int loop at CODE_BASE, fp loop at CODE_BASE+0x100
	const uint32 ip[] = { 0x3C800131, 0x60842D00, 0x7C8903A6,			// ctr = 20,000,000
		0x7CA531D6, 0x38A53039, 0x54A7C9FE, 0x7D083A78, 0x4200FFF0,		// mullw; addi; srwi 7; xor; bdnz
		POWERPC_EMUL_OP };
	const uint32 fp[] = { 0x3C80003D, 0x60840900, 0x7C8903A6,			// ctr = 4,000,000
		A(63,1,1,3,2,29), A(63,4,4,5,0,18), A(63,4,4,1,0,21), 0x4200FFF4,	// fmadd; fdiv; fadd; bdnz
		POWERPC_EMUL_OP };
	// exact loop at CODE_BASE+0x200: FPSCR[XX] never set (worst case for A5)
	const uint32 fx[] = { 0x3C80003D, 0x60840900, 0x7C8903A6,			// ctr = 4,000,000
		A(63,6,6,7,0,21), A(63,8,8,0,7,25), A(63,9,9,7,0,20), 0x4200FFF4,	// fadd; fmul; fsub; bdnz
		POWERPC_EMUL_OP };
	for (unsigned i = 0; i < sizeof(fx)/4; i++) vm_write_memory_4(CODE_BASE + 0x200 + 4*i, fx[i]);
	for (unsigned i = 0; i < sizeof(ip)/4; i++) vm_write_memory_4(CODE_BASE + 4*i, ip[i]);
	for (unsigned i = 0; i < sizeof(fp)/4; i++) vm_write_memory_4(CODE_BASE + 0x100 + 4*i, fp[i]);
	cpu->g(5) = 1; cpu->g(6) = 1103515245; cpu->g(8) = 0;
	double t = now(); cpu->execute(CODE_BASE); double ti = now() - t;
	union { double d; uint64 u; } v;
	v.d = 1.0; cpu->f(1) = v.u; v.d = 0.9999999; cpu->f(2) = v.u; v.d = 0.5; cpu->f(3) = v.u;
	v.d = 2.0; cpu->f(4) = v.u; v.d = 1.0000001; cpu->f(5) = v.u;
	t = now(); cpu->execute(CODE_BASE + 0x100); double tf = now() - t;
	v.u = cpu->f(4); const double check = v.d;
	v.d = 0.0; cpu->f(6) = v.u; cpu->f(9) = v.u; v.d = 1.0; cpu->f(7) = v.u; cpu->f(8) = v.u;
	cpu->fs() = 0;
	t = now(); cpu->execute(CODE_BASE + 0x200); double tx = now() - t;
	printf("%-7s int20M %6.0f ms   fp4M %6.0f ms   fpexact4M %6.0f ms   (check %08x %.6f fs %08x)\n",
		   mode, ti * 1000, tf * 1000, tx * 1000, cpu->g(8), check, cpu->fs());
	return 0;
}
