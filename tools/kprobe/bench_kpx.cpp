// bench_kpx: speed of the PPC core (interpreter / exact JIT / fast JIT) on the
// probe's own benchmark loops (int: 20M LCG steps, fp: 4M x {fmadd, fdiv, fadd}).
#include "glue.inc"
#include <time.h>
extern bool ppc_jit_fast_fpu;
static uint32 A(int op, int t, int a, int b, int c, int xo) { return (op<<26)|(t<<21)|(a<<16)|(b<<11)|(c<<6)|(xo<<1); }
static double now() { timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec + ts.tv_nsec * 1e-9; }
int main(int argc, char **argv)
{
	const char *mode = argc > 1 ? argv[1] : "interp";
	map_fixed(CODE_BASE, 0x10000);
	test_cpu *cpu = new test_cpu;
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
