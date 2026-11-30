// test_smc.cpp - code patched in the middle of an already-run block must run.
#include "glue.inc"
int main()
{
	map_fixed(CODE_BASE, 0x10000);
	test_cpu *cpu = new test_cpu;
#if PPC_ENABLE_JIT
	cpu->enable_jit();
#endif
	const uint32 code[] = { 0x38600000, 0x60000000, 0x60000000, 0x60000000,   // li r3,0 ; nop x3
	                        0x60000000, 0x60000000, POWERPC_EMUL_OP };        // slot (nop) ; nop ; return
	for (int i = 0; i < 7; i++) vm_write_memory_4(CODE_BASE + 4 * i, code[i]);
	cpu->execute(CODE_BASE);
	uint32 first = cpu->g(3);
	vm_write_memory_4(CODE_BASE + 16, 0x38600007);                           // slot := li r3,7
	cpu->invalidate_cache_range(CODE_BASE + 16, CODE_BASE + 20);              // like MakeDataExecutable/icbi
	cpu->execute(CODE_BASE);
	printf("mid-block patch: first run r3=%u, after patch r3=%u -> %s\n", first, cpu->g(3),
		   cpu->g(3) == 7 ? "OK" : "STALE CODE (bug)");
	return cpu->g(3) == 7 ? 0 : 1;
}
