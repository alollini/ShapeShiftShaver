// test_jitfault.cpp - loads and stores where no memory is, from compiled code
// (r86: the arm64 translator reaches the whole Mac memory inline, and lfs, lvx,
// stvx too; before, C did it). SheepShaver's own sigsegv.cpp passes over each
// one: a load gives 0, an update form still moves its register, the code after
// goes on. The interpreter is held to the same. test_jitfault: exit 0 = right.
#include "glue.inc"
#ifndef _GNU_SOURCE
#define _GNU_SOURCE 1
#endif
#undef HAVE_SIGINFO_T
#undef HAVE_MACH_EXCEPTIONS
#undef HAVE_SIGSEGV_RECOVERY
#undef HAVE_SIGACTION
#undef HAVE_SIGSEGV_SKIP_INSTRUCTION
#ifdef __APPLE__
#define HAVE_MACH_EXCEPTIONS 1		// as the Mac app
#else
#define HAVE_SIGINFO_T 1
#define HAVE_SIGSEGV_RECOVERY 1
#endif
#define HAVE_SIGACTION 1
#define HAVE_SIGSEGV_SKIP_INSTRUCTION 1
#include "../../SheepShaver/src/CrossPlatform/sigsegv.cpp"

static int faults;
static sigsegv_return_t handler(sigsegv_info_t *) { faults++; return SIGSEGV_RETURN_SKIP_INSTRUCTION; }

static uint32 D(int op, int t, int a, int d) { return (op << 26) | (t << 21) | (a << 16) | (d & 0xffff); }
static uint32 X(int t, int a, int b, int xo) { return (31 << 26) | (t << 21) | (a << 16) | (b << 11) | (xo << 1); }

int main(void)
{
	enum { GPR = 1, FPR = 2, VR = 4, MOVES = 8 };			// what the load fills; does rA move?
	static const struct { const char *name; uint32 insn; int what; } t[] = {
		{ "lwz", D(32, 5, 3, 16), GPR }, { "lwzu", D(33, 5, 3, 16), GPR | MOVES }, { "lwzx", X(5, 3, 4, 23), GPR },
		{ "lbz", D(34, 5, 3, 3), GPR }, { "lbzu", D(35, 5, 3, 16), GPR | MOVES }, { "lhz", D(40, 5, 3, 2), GPR },
		{ "lha", D(42, 5, 3, 2), GPR }, { "lhzx", X(5, 3, 4, 279), GPR }, { "lwz 0", D(32, 5, 3, 0), GPR }, { "lwz far", D(32, 5, 3, 0x7ffc), GPR },
		{ "lfs", D(48, 5, 3, 8), FPR }, { "lfsu", D(49, 5, 3, 16), FPR | MOVES }, { "lfsx", X(5, 3, 4, 535), FPR },
		{ "lfd", D(50, 5, 3, 8), FPR }, { "lfdu", D(51, 5, 3, 16), FPR | MOVES }, { "lfdx", X(5, 3, 4, 599), FPR },
		{ "lvx", X(5, 3, 4, 103), VR }, { "lwarx", X(5, 3, 4, 20), GPR },
		{ "stw", D(36, 5, 3, 16), 0 }, { "stwu", D(37, 5, 3, 16), MOVES }, { "stwx", X(5, 3, 4, 151), 0 }, { "stb", D(38, 5, 3, 1), 0 },
		{ "sth", D(44, 5, 3, 2), 0 }, { "stfs", D(52, 5, 3, 8), 0 }, { "stfsu", D(53, 5, 3, 16), MOVES }, { "stfsx", X(5, 3, 4, 663), 0 },
		{ "stfd", D(54, 5, 3, 8), 0 }, { "stfdu", D(55, 5, 3, 16), MOVES }, { "stfdx", X(5, 3, 4, 727), 0 }, { "stvx", X(5, 3, 4, 231), 0 } };
	static const uint32 nowhere[] = { 0x4e560000, 0x5ff90000, 0x9c340000, 0xe0010000 };	// under and over 5ff80000 (r85's filter)
	int bad = 0, checks = 0;
	map_fixed(CODE_BASE, 0x10000);
	sigsegv_install_handler(handler);
	for (int jit = 0; jit < 2; jit++) {
		test_cpu *cpu = new test_cpu;
#if PPC_ENABLE_JIT
		if (jit) cpu->enable_jit();
#else
		if (jit) break;
#endif
		uint32 pc = CODE_BASE + 0x1000 * jit;
		for (unsigned i = 0; i < sizeof(t) / sizeof(t[0]); i++)
			for (unsigned k = 0; k < sizeof(nowhere) / 4; k++, pc += 16) {
				vm_write_memory_4(pc, t[i].insn);
				vm_write_memory_4(pc + 4, D(14, 7, 7, 1));		// addi r7,r7,1
				vm_write_memory_4(pc + 8, POWERPC_EMUL_OP);
				if (pc + 32 > CODE_BASE + 0x10000) return 3;
				cpu->g(3) = nowhere[k]; cpu->g(4) = 0x20; cpu->g(5) = 0x12345678; cpu->g(7) = 41;
				cpu->f(5) = UVAL64(0x3ff8000000000000);
				for (int w = 0; w < 4; w++) cpu->vr(5).w[w] = 0x11111111 * (w + 1);
				const int before = faults;
				cpu->execute(pc);
				const uint32 *v = cpu->vr(5).w;
				const bool load = t[i].what & 7;
				const bool ok = faults > before && cpu->g(7) == 42
					&& cpu->g(3) == nowhere[k] + (t[i].what & MOVES ? 16 : 0)
					&& cpu->g(5) == (t[i].what & GPR ? 0 : 0x12345678)
					&& cpu->f(5) == (t[i].what & FPR ? 0 : UVAL64(0x3ff8000000000000))
					&& (load && (t[i].what & VR) ? !(v[0] | v[1] | v[2] | v[3]) : v[0] == 0x11111111 && v[3] == 0x44444444);
				checks++;
				if (!ok && ++bad < 30)
					printf("%s %s at %08x: faults %d, r3 %08x r5 %08x r7 %d f5 %016llx v5 %08x..%08x\n", jit ? "JIT" : "interpreter", t[i].name, nowhere[k],
						   faults - before, cpu->g(3), cpu->g(5), cpu->g(7), (unsigned long long)cpu->f(5), v[0], v[3]);
			}
	}
	printf("test_jitfault: %d checks, %d wrong, %d faults passed over\n", checks, bad, faults);
	return bad != 0;
}
