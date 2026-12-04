// test_smc.cpp - rewritten code must run after it is flushed (icbi,
// MakeDataExecutable): JIT blocks and the interpreter's decode cache.
#include "glue.inc"

static int failures = 0;
static void check(const char *what, uint32 before, uint32 after, uint32 want)
{
	const bool ok = after == want;
	printf("%s: first run r3=%u, after patch r3=%u -> %s\n", what, before, after, ok ? "OK" : "STALE CODE (bug)");
	failures += !ok;
}

static void put(uint32 addr, const uint32 *code, int n)
{
	for (int i = 0; i < n; i++)
		vm_write_memory_4(addr + 4 * i, code[i]);
}

int main()
{
	map_fixed(CODE_BASE, 0x10000);
	test_cpu *cpu = new test_cpu;
#if PPC_ENABLE_JIT
	cpu->enable_jit();
#endif
	// 1. Patch in the middle of a block that already ran
	const uint32 code[] = { 0x38600000, 0x60000000, 0x60000000, 0x60000000,   // li r3,0 ; nop x3
	                        0x60000000, 0x60000000, POWERPC_EMUL_OP };        // slot (nop) ; nop ; return
	put(CODE_BASE, code, 7);
	cpu->execute(CODE_BASE);
	uint32 first = cpu->g(3);
	vm_write_memory_4(CODE_BASE + 16, 0x38600007);                           // slot := li r3,7
	cpu->invalidate_cache_range(CODE_BASE + 16, CODE_BASE + 20);              // like MakeDataExecutable/icbi
	cpu->execute(CODE_BASE);
	check("mid-block patch", first, cpu->g(3), 7);

	// 2. A block jumps (conditional branch, same page: chained directly) to
	// code that runs on into the next page; only the next page is rewritten.
	// The chained jump must not keep the old code alive.
	const uint32 P = CODE_BASE + 0x1000, Q = CODE_BASE + 0x2000;
	const uint32 a[] = { 0x38600000, 0x2c030000, 0x41820fe8 };               // li r3,0 ; cmpwi r3,0 ; beq P+0xff0
	const uint32 b[] = { 0x60000000, 0x60000000, 0x60000000, 0x60000000 };   // P+0xff0: nop x4, runs on into Q
	const uint32 c[] = { 0x38600005, POWERPC_EMUL_OP };                      // Q: li r3,5 ; return
	put(P, a, 3); put(P + 0xff0, b, 4); put(Q, c, 2);
	cpu->execute(P);
	first = cpu->g(3);
	vm_write_memory_4(Q, 0x38600009);                                         // li r3,9
	cpu->invalidate_cache_range(Q, Q + 4);
	cpu->execute(P);
	check("chained block running into a rewritten page", first, cpu->g(3), 9);

	// 3. Flushing a page without code changes nothing; then a rewrite of the
	// first page's code is still seen
	cpu->invalidate_cache_range(CODE_BASE + 0x8000, CODE_BASE + 0x8020);
	cpu->execute(P);
	first = cpu->g(3);
	vm_write_memory_4(P, 0x38600003);                                         // li r3,3 (then r3 != 0: no beq)
	put(P + 12, c, 2);                                                        // P+12: li r3,5 ; return
	vm_write_memory_4(P + 12, 0x38600004);                                    // li r3,4
	cpu->invalidate_cache_range(P, P + 32);
	cpu->execute(P);
	check("data page flushed, then code page rewritten", first, cpu->g(3), 4);

	// 4. A hot loop across a page end (one block since 0.1.11, its back edge
	// chained), entered by a conditional branch from a block that stays in the
	// first page (chained to the loop too); only the second page is rewritten.
	// Both blocks must go: the loop holds old code, the other jumps into it.
	const uint32 R = CODE_BASE + 0x4000, S = R + 0x1000;
	const uint32 e[] = { 0x38600000, 0x38800003, 0x7C8903A6,                 // R: li r3,0 ; li r4,3 ; mtctr r4
	                     0x2C030000, 0x41820FE4 };                            //    cmpwi r3,0 ; beq R+0xff4
	const uint32 f[] = { 0x38630001, 0x60000000, 0x60000000 };               // R+0xff4: addi r3,r3,1 ; nop ; nop
	const uint32 g[] = { 0x60000000, 0x4200FFF0, POWERPC_EMUL_OP };          // S: nop (slot) ; bdnz R+0xff4 ; return
	put(R, e, 5); put(R + 0xff4, f, 3); put(S, g, 3);
	cpu->execute(R);
	first = cpu->g(3);
	vm_write_memory_4(S, 0x3863000A);                                         // slot := addi r3,r3,10
	cpu->invalidate_cache_range(S, S + 4);
	cpu->execute(R);
	check("loop across a page end, second page rewritten", first, cpu->g(3), 33);

	// 5. A conditional branch in the last word of a page: its fall-through is
	// the first word of the next page, a block of its own. Its block does not
	// reach into that page; only that page is rewritten. A chained jump into
	// the old block would run old code (up to 0.1.11, and in SheepShaver: the
	// fall-through was chained across the page end). Entered from another
	// block (SheepShaver recompiles the block where it notices a flush), run a
	// few times first so every jump is chained whatever the JIT's threshold.
	const uint32 T = CODE_BASE + 0x6000, U = T + 0x1000;
	const uint32 m[] = { 0x38600000, 0x2C030000, 0x418200EC };               // T+0xf00: li r3,0 ; cmpwi r3,0 ; beq T+0xff4
	const uint32 h[] = { 0x38600000, 0x2C030001, 0x4182FFF8 };               // T+0xff4: li r3,0 ; cmpwi r3,1 ; beq T+0xff4
	const uint32 k[] = { 0x38630001, POWERPC_EMUL_OP };                      // U: addi r3,r3,1 ; return
	put(T + 0xf00, m, 3); put(T + 0xff4, h, 3); put(U, k, 2);
	for (int i = 0; i < 6; i++)
		cpu->execute(T + 0xf00);
	first = cpu->g(3);
	vm_write_memory_4(U, 0x3863000A);                                         // addi r3,r3,10
	cpu->invalidate_cache_range(U, U + 4);
	cpu->execute(T + 0xf00);
	check("branch in a page's last word, next page rewritten", first, cpu->g(3), 10);
	return failures ? 1 : 0;
}
