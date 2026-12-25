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

// Case 9: what an EMUL_OP does when it runs Mac OS code: registers kept, a
// nested execute(), here of ten long blocks, the next ten each time
static uint32 nest_code, nest_step;
static int nest_n;
static void nested_run(test_cpu *cpu)
{
	uint32 r[32], pc = cpu->pc_(), ctr = cpu->ctr_();
	for (int i = 0; i < 32; i++)
		r[i] = cpu->g(i);
	for (int i = 0; i < 10; i++)
		cpu->execute(nest_code + (nest_n++ % 200) * nest_step);
	for (int i = 0; i < 32; i++)
		cpu->g(i) = r[i];
	cpu->pc_() = pc;
	cpu->ctr_() = ctr;
	if (nest_n % 300 == 0)
		cpu->trigger_interrupt();		// a tick: the outermost loop may empty the cache
}

int main()
{
	map_fixed(CODE_BASE, 0x240000);			// before the JIT takes its own memory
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

	// 6. Three pages V, W, X. A block starting at V's end runs on into W, where
	// its conditional branch chains its fall-through to a block of W; that one
	// runs on into X; only X is rewritten. The W block goes (it reaches X), so
	// the V block, jumping straight into it, must go too: up to 0.1.32 only W
	// was searched for such jumps (Mac OS's 68k DR emulator: "jumped to
	// ffffffff"). Entered from a third block, run a few times first.
	const uint32 V = CODE_BASE + 0xA000, W = V + 0x1000, X = V + 0x2000;
	const uint32 z[] = { 0x38600000, 0x2C030000, 0x418200E8 };               // V+0xf00: li r3,0 ; cmpwi r3,0 ; beq V+0xff0
	const uint32 y[] = { 0x38600000, 0x60000000, 0x60000000, 0x60000000,     // V+0xff0: li r3,0 ; nop x3
	                     0x2C030001, 0x4182FFEC, 0x48000FF0 };               // W: cmpwi r3,1 ; beq V+0xff0 ; W+8: b W+0xff8
	const uint32 x[] = { 0x60000000, 0x60000000, 0x38630001, POWERPC_EMUL_OP }; // W+0xff8: nop x2 ; X: addi r3,r3,1 ; return
	put(V + 0xf00, z, 3); put(V + 0xff0, y, 7); put(W + 0xff8, x, 4);
	for (int i = 0; i < 6; i++)
		cpu->execute(V + 0xf00);
	first = cpu->g(3);
	vm_write_memory_4(X, 0x3863000A);                                         // addi r3,r3,10
	cpu->invalidate_cache_range(X, X + 4);
	cpu->execute(V + 0xf00);
	check("block two pages back chained into a dropped one", first, cpu->g(3), 10);

	// 7. A block runs on from page P2 into P3, then jumps back into P2 (a
	// followed constant jump) and ends there; only P3 is rewritten. Its bounds
	// must cover the piece in P3: up to 0.1.32 they held the jump target - 4 and
	// the end, both in P2, so the block stayed. Entered from another block.
	const uint32 P2 = CODE_BASE + 0xD000, P3 = P2 + 0x1000;
	const uint32 d[] = { 0x38600000, 0x2C030000, 0x418200F0 };               // P2+0xf00: li r3,0 ; cmpwi r3,0 ; beq P2+0xff8
	const uint32 cc[] = { 0x38600000, 0x60000000, 0x38630001, 0x4BFFF7FC };  // P2+0xff8: li r3,0 ; nop ; P3: addi r3,r3,1 ; b P2+0x800
	const uint32 bb[] = { 0x60000000, POWERPC_EMUL_OP };                     // P2+0x800: nop ; return
	put(P2 + 0xf00, d, 3); put(P2 + 0xff8, cc, 4); put(P2 + 0x800, bb, 2);
	for (int i = 0; i < 6; i++)
		cpu->execute(P2 + 0xf00);
	first = cpu->g(3);
	vm_write_memory_4(P3, 0x3863000A);                                        // addi r3,r3,10
	cpu->invalidate_cache_range(P3, P3 + 4);
	cpu->execute(P2 + 0xf00);
	check("block back in its first page, second page rewritten", first, cpu->g(3), 10);

	// 8. Long straight blocks (the interpreter's go on to the first branch),
	// patched deep inside: the patch must drop them, also among many. 0.1.49
	// fixed the interpreter's block bounds (they began at execute()'s entry
	// point, so every flush dropped nearly every block: Mac OS's 68k DR
	// emulator, 3,200 flushes a second, made the interpreter 8 times slower)
	const uint32 L0 = CODE_BASE + 0x10000, LSTEP = 0x1800;
	const int LN = 1500;                                                      // 6,000 bytes each
	for (int blk = 0; blk < 70; blk++) {
		const uint32 L = L0 + blk * LSTEP;
		vm_write_memory_4(L, 0x38600000);                                     // li r3,0
		for (int i = 1; i < LN; i++)
			vm_write_memory_4(L + 4 * i, 0x60000000);                         // nop
		vm_write_memory_4(L + 4 * LN, POWERPC_EMUL_OP);                       // return
	}
	cpu->execute(L0);
	first = cpu->g(3);
	vm_write_memory_4(L0 + 4 * 1200, 0x38600008);                             // li r3,8 (4,800 bytes in)
	cpu->invalidate_cache_range(L0 + 4 * 1200, L0 + 4 * 1201);
	cpu->execute(L0);
	check("long block (over 4 KB) patched deep inside", first, cpu->g(3), 8);
	for (int blk = 0; blk < 70; blk++)
		cpu->execute(L0 + blk * LSTEP);                                       // 70 long blocks
	const uint32 L69 = L0 + 69 * LSTEP, L3 = L0 + 3 * LSTEP;
	first = cpu->g(3);
	vm_write_memory_4(L69 + 4 * 1300, 0x38600006);                            // li r3,6
	cpu->invalidate_cache_range(L69 + 4 * 1300, L69 + 4 * 1301);
	cpu->execute(L69);
	check("70 long blocks, the last one patched", first, cpu->g(3), 6);
	vm_write_memory_4(L3 + 4 * 1100, 0x38600005);                             // li r3,5
	cpu->invalidate_cache_range(L3 + 4 * 1100, L3 + 4 * 1101);
	cpu->execute(L3);
	check("70 long blocks, an early one patched", 0, cpu->g(3), 5);

	// 9. (r77) The code cache fills up while nested code runs, called from
	// compiled code that goes on afterwards. New code must not be written over
	// it: up to r76 the cache was emptied there and then (on Apple silicon,
	// where an EMUL_OP is called from the block itself: once a minute the
	// cache is full in XPress with the 68k DR). Small cache, 200 nested runs.
#if PPC_ENABLE_JIT
	cpu->invalidate_cache();
	cpu->enable_jit(2048);
#endif
	const uint32 N0 = CODE_BASE + 0x3000;
	const uint32 nn[] = { 0x38600000, 0x388000C8, 0x7C8903A6,                 // li r3,0 ; li r4,200 ; mtctr r4
	                      0x38630001, 0x18000001, 0x38630064, 0x4200FFF4,     // addi r3,r3,1 ; nested ; addi r3,r3,100 ; bdnz
	                      POWERPC_EMUL_OP };
	put(N0, nn, 8);
	cpu->invalidate_cache_range(N0, N0 + 32);
	nest_code = CODE_BASE + 0x100000;                                         // 200 blocks: over 4 MB of code
	for (int blk = 0; blk < 200; blk++) {
		for (int i = 0; i < LN; i++)
			vm_write_memory_4(nest_code + blk * LSTEP + 4 * i, 0x38A50001);   // addi r5,r5,1 (a nop makes no code)
		vm_write_memory_4(nest_code + blk * LSTEP + 4 * LN, POWERPC_EMUL_OP); // return
	}
#if PPC_ENABLE_JIT
	extern uint32 ppc_jit_full;
	const uint32 drops = ppc_jit_full;
#endif
	nest_step = LSTEP;
	test_cpu::kp_nested = nested_run;
	cpu->execute(N0);
	check("code cache filled by nested code", 0, cpu->g(3), 200 * 101);
#if PPC_ENABLE_JIT
	printf("   (emptied %u times)\n", ppc_jit_full - drops);
#ifndef KP_ENGINE						// (Ptolemy-Ports' translator has its own)
	failures += ppc_jit_full == drops;	// a cache that never filled proves nothing
#endif
#endif
	return failures ? 1 : 0;
}
