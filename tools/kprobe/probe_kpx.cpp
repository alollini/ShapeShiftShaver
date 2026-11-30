// probe_kpx.cpp - run ShapeShift Probe on kpx_cpu, the CPU core of SheepShaver
// and ShapeShiftShaver (interpreter, like the arm64 builds). Same cases, same
// runner code, same output format as the Mac app, so compare.py can put it
// next to the real G4. Mode "range" reproduces the emulator's own way of
// flushing (only the patched slot); default flushes everything (semantics only).
#include "glue.inc"
extern "C" {
#include "probe_core.h"
}
#include "runner_code.h"

static const uint32 RET_ADDR = CODE_BASE + 0x8000, STACK_TOP = 0x3000ff00;
static test_cpu *cpu;
static bool range_flush;

static void kexec(void *, unsigned char *ctx, const unsigned long *insns, int n)
{
	for (int i = 0; i < SLOT_WORDS; i++)
		vm_write_memory_4(CODE_BASE + 4 * (RUNNER_VEC_SLOT + i), i < n ? (uint32)insns[i] : 0x60000000);
	if (range_flush)	// what MakeDataExecutable(slot, 16) does in SheepShaver
		cpu->invalidate_cache_range(CODE_BASE + 4 * RUNNER_VEC_SLOT, CODE_BASE + 4 * (RUNNER_VEC_SLOT + SLOT_WORDS));
	else
		cpu->invalidate_cache();
	cpu->g(1) = STACK_TOP;
	cpu->g(3) = DATA_BASE;				// ctx: guest address of the data area
	cpu->lr_() = RET_ADDR;
	cpu->execute(CODE_BASE);
}

static void kout(void *, const char *s, long n) { fwrite(s, 1, n, stdout); }

int main(int argc, char **argv)
{
	range_flush = argc > 1 && !strcmp(argv[1], "range");
	map_fixed(CODE_BASE, 0x10000);
	map_fixed(DATA_BASE, 0x10000);
	map_fixed(0x30000000, 0x10000);
	cpu = new test_cpu;
#if PPC_ENABLE_JIT
	cpu->enable_jit();		// JIT build (JIT=1 ./build.sh): run every case through the JIT
#endif
	for (int i = 0; i < RUNNER_VEC_WORDS; i++) vm_write_memory_4(CODE_BASE + 4 * i, (uint32)runner_vec[i]);
	vm_write_memory_4(RET_ADDR, POWERPC_EMUL_OP);
	unsigned char *ctx = vm_do_get_real_address(DATA_BASE);	// host view of it
	ProbeEnv env = { kexec, kout, 0, 1, "\n" };
	probe_init();
	printf("# ShapeShift Probe on kpx_cpu (%s, %s flush)\n# start cases=%ld crc=%08lx\n",
		   PPC_ENABLE_JIT ? "JIT" : "interpreter", range_flush ? "slot-only" : "full", probe_ncases, probe_blob_crc());
	for (int g = 0; g < probe_ngroups; g++) {
		printf("## %s\n", probe_groups[g].name);
		probe_run_group(&env, g, ctx);
		printf("# end\n");
	}
	printf("# done\n");
	return 0;
}
