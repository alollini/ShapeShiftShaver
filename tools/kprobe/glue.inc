#include "sysdeps.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <fenv.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif
#include "cpu/ppc/ppc-cpu.hpp"
#include "cpu/ppc/ppc-instructions.hpp"

// ---- glue the kpx core expects (same as test-altivec-alias.cpp) ----------
uint32 ROMBase = 0x40800000;
int64 TimebaseSpeed = 25000000;
uint32 PVR = 0x000c0000;
bool PrefsFindBool(const char *) { return false; }
uint64 GetTicks_usec(void) { return clock(); }
void HandleInterrupt(powerpc_registers *) {}
void HandleInterruptNested(powerpc_registers *) {}
void objc_displayRamAllocFailedAlert(void) {}
void objc_displayEncounteredIllegalInstructionAlert(void) {}
bool objc_getIgnoreIllegalInstructions(void) { return false; }
bool objc_getAltivec(void) { return true; }
uint32 RAMBase = 0x10000000, RAMSize = 0x10000;
#ifdef _WIN32
// 64-bit Windows (config_jit_win, 0.1.64): VirtualAlloc. The JIT code cache
// (VM_MAP_32BIT) must sit below 2 GB, as on the other x86-64 hosts: the
// precompiled ops load 32-bit values with rip-relative arithmetic
void *vm_acquire(size_t size, int options)
{
	if (options & 0x08) {
		for (uintptr a = 0x50000000; a + size < 0x7ff00000; a += 0x01000000)
			if (void *p = VirtualAlloc((void *)a, size, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE))
				return p;
		return 0;
	}
	return VirtualAlloc(NULL, size, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
}
int vm_release(void *addr, size_t) { return VirtualFree(addr, 0, MEM_RELEASE) ? 0 : -1; }
int vm_protect(void *addr, size_t size, int prot)
{
	DWORD old, p = (prot & 4) ? ((prot & 2) ? PAGE_EXECUTE_READWRITE : PAGE_EXECUTE_READ)
	                          : ((prot & 2) ? PAGE_READWRITE : (prot & 1) ? PAGE_READONLY : PAGE_NOACCESS);
	return VirtualProtect(addr, size, p, &old) ? 0 : -1;
}
#else
#ifdef __HAIKU__
// Haiku (config_jit_haiku, r80) maps anywhere in 47 bits: exact places below
// 2 GB asked for one after the other, as vm_alloc.cpp does
#include <OS.h>
static void *kp_low(size_t size, uintptr a)
{
	size = (size + B_PAGE_SIZE - 1) & ~(size_t)(B_PAGE_SIZE - 1);
	for (; a + size < 0x7ff00000; a += 0x00100000) {
		void *p = (void *)a;
		if (create_area("kprobe", &p, B_EXACT_ADDRESS, size, B_NO_LOCK, B_READ_AREA | B_WRITE_AREA) >= 0)
			return p;
	}
	return 0;
}
#endif
void *vm_acquire(size_t size, int options)
{
#ifdef __HAIKU__
	if (options & 0x08) return kp_low(size, 0x50000000);
#endif
	int flags = MAP_PRIVATE | MAP_ANONYMOUS;
#ifdef MAP_32BIT
	if (options & 0x08) flags |= MAP_32BIT;		// VM_MAP_32BIT: JIT code cache (x86-64)
#endif
	void *p = mmap(0, size, PROT_READ | PROT_WRITE, flags, -1, 0);
	return p == MAP_FAILED ? (void *)-1 : p;
}
int vm_release(void *addr, size_t size) { return munmap(addr, size); }
int vm_protect(void *addr, size_t size, int prot) { return mprotect(addr, size, prot); }
#endif
int vm_get_page_size(void) { return 4096; }
#if PPC_ENABLE_JIT
#include "cpu/jit/basic-dyngen.hpp"
void init_emul_op_trampolines(basic_dyngen &) {}	// SheepShaver's EMUL_OP helpers: not used here
#endif
#ifdef SSS_NOZERO
// Low memory and kernel data in one block below 2 GB (the ops add its
// address as a signed 32-bit number), as main_unix.cpp does without address 0
uint8 *gZeroPage, *gKernelData;
static struct kp_lowmem {
	kp_lowmem() {
#ifdef __HAIKU__
		gZeroPage = (uint8 *)kp_low(0x5000, 0x08000000);
#else
		for (uintptr a = 0x0f000000; a > 0x00100000 && !gZeroPage; a -= 0x00100000)
			gZeroPage = (uint8 *)VirtualAlloc((void *)a, 0x5000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
#endif
		if (!gZeroPage) { fprintf(stderr, "no low block\n"); exit(2); }
		gKernelData = gZeroPage + 0x3000;
	}
} kp_lowmem_;
#else
uint8 gZeroPage[0x3000];
#endif
#if defined(SSS_NOZERO)
#elif defined(KP_MACOS_OPS)
uint8 gKernelData[0x2000];		// the size vm.hpp declares (Intel-Mac ops test)
// This build is not PIE (the Intel-Mac ops need gZeroPage/gKernelData below
// 4 GB), and recent Linux then puts the malloc heap anywhere in the first
// gigabyte, where the tests map guest memory at fixed addresses: 2.5 % of
// runs stopped with "mmap: File exists" (0.1.28). Start again once without
// address randomization: the heap then begins right after the program.
// glibc gives constructors argc/argv/envp.
#include <sys/personality.h>
#include <unistd.h>
__attribute__((constructor(101))) static void kp_fixed_layout(int, char **argv, char **envp)
{
	const int p = personality(0xffffffff);
	if (p == -1 || (p & ADDR_NO_RANDOMIZE) || personality(p | ADDR_NO_RANDOMIZE) == -1)
		return;
	execve("/proc/self/exe", argv, envp);	// returns only if it failed: run as we are
}
#else
uint8 gKernelData[0x4000];
#endif
bool RsrcLocksTryRepair(uint32, uint32 *, uint32 *) { return false; }
void RsrcLocksDumpOnCrash(void) {}

static const uint32 POWERPC_EMUL_OP = 0x18000000;	// primary op 6 -> return
static const uint32 CODE_BASE = 0x10000000;
static const uint32 DATA_BASE = 0x20000000;
static const int    MEM_SIZE  = 512;
static const int    MAX_INSNS = 16;

// Tiered JIT: threshold 0 (compile at once) unless KP_JIT_THRESHOLD says
// otherwise: the probe then runs mixed interpreted / compiled blocks
#if PPC_ENABLE_JIT
extern int ppc_jit_threshold;
static struct kp_threshold_init {
	kp_threshold_init() { const char *e = getenv("KP_JIT_THRESHOLD"); if (e) ppc_jit_threshold = atoi(e); }
} kp_threshold_init_;
#endif

#ifdef KP_ENGINE
// The common engine (r80; ENGINE=1 ./build.sh) in the JIT's place: the same
// tests through SheepShaver/src/engine and its adapter. Mac memory is here
// at its own addresses, so its flat memory begins at 0
#include "engine/engine_regs.hpp"
#endif

struct test_cpu : public powerpc_cpu {
	test_cpu() : powerpc_cpu() { init_return_op(); }
#ifdef KP_ENGINE
	bool engine = false;
	static test_cpu *running;
	void enable_jit(int = 0);
	void give()			{ engine_regs_give(loop_regs()); engine_fp_give(loop_regs()); }
	void take()			{ engine_regs_take(loop_regs()); engine_fp_take(loop_regs()); }
	void execute(uint32 entry) {
		if (!engine) { powerpc_cpu::execute(entry); return; }
		test_cpu * const outer = running;
		running = this;
		pc() = entry;
		give(); ce_run(); take();
		running = outer;
	}
	void after() {
		bool go = true;
		while (go && !spcflags().empty())
			go = loop_check();
		give();
		if (!go)
			ce_stop();
	}
	void invalidate_cache()	{ powerpc_cpu::invalidate_cache(); if (engine) ce_flush(0, 0xffffffff); }
	void invalidate_cache_range(uintptr a, uintptr b) { powerpc_cpu::invalidate_cache_range(a, b); if (engine) ce_flush(a, b); }
#endif
	// 0x18000000 returns; 0x18000001 calls kp_nested, which may run more code
	// (as an EMUL_OP that runs Mac OS routines does), and goes on after it
	void execute_return(uint32 opcode) {
		if (opcode & 1) { kp_nested(this); pc() += 4; }
		else spcflags().set(SPCFLAG_CPU_EXEC_RETURN);
	}
	static void (*kp_nested)(test_cpu *);
	uint32 &pc_()          { return pc(); }
	void init_return_op() {
		static const instr_info_t ii = {
			"return", (execute_pmf)&test_cpu::execute_return,
			PPC_I(MAX), D_form, 6, 0, CFLOW_JUMP
		};
		init_decoder_entry(&ii);
	}
	uint32 &g(int i)       { return gpr(i); }
	uint64 &f(int i)       { return fpr_dw(i); }
	uint32 &fs()           { return fpscr(); }
	uint32 get_cr()        { return cr().get(); }
	void   set_cr(uint32 v){ cr().set(v); }
	uint32 get_xer()       { return xer().get(); }
	void   set_xer(uint32 v){ xer().set(v); }
	uint32 &lr_()          { return lr(); }
	uint32 &ctr_()         { return ctr(); }
	uint32 &fpscr_()       { return fpscr(); }
};
void (*test_cpu::kp_nested)(test_cpu *) = 0;
#ifdef KP_ENGINE
test_cpu *test_cpu::running;
extern "C" void ce_on_sheep(uint32_t w, uint32_t at) { test_cpu *c = test_cpu::running; c->take(); c->pc_() = at; c->execute_return(w); c->after(); }
extern "C" void ce_on_irq(void) { test_cpu *c = test_cpu::running; c->take(); c->after(); }
extern "C" void ce_on_other(uint32_t at) { test_cpu *c = test_cpu::running; c->take(); c->pc_() = at; c->interpret_one(); c->after(); }
#endif

// MEM_BULK builds (PocketShaver's arm64 JIT): guest memory sits at a 64-bit
// offset from host memory, like in the app; elsewhere host == guest address
#ifdef MEM_BULK
uintptr VMBaseDiff = (uintptr)1 << 32;
#if PPC_ENABLE_JIT && defined(__aarch64__) && !defined(__APPLE__)
// PocketShaver defines these only for Apple (MAP_JIT shadow). Linux uses its
// plain RWX cache: no shadow, publishing = instruction cache flush.
uint8 *jit_wx_writable(void *p) { return (uint8 *)p; }
void jit_wx_publish_range(uintptr a, uintptr b) { __builtin___clear_cache((char *)a, (char *)b); }
extern "C" void kpx_jit_unimplemented_op(const char *name)
{ fprintf(stderr, "FATAL: JIT reached unimplemented op %s\n", name); abort(); }
#endif
#endif
#ifndef MAP_FIXED_NOREPLACE			// macOS: plain MAP_FIXED (nothing mapped there)
#define MAP_FIXED_NOREPLACE MAP_FIXED
#endif
#ifdef _WIN32
// Windows reserves in 64 KB units: reserve each free unit, then commit
static void map_fixed(uint32 addr, size_t size)
{
	const uintptr a = (uintptr)vm_do_get_real_address(addr), e = a + size;
	for (uintptr p = a & ~(uintptr)0xffff; p < e; p += 0x10000) {
		MEMORY_BASIC_INFORMATION mi;
		if ((VirtualQuery((void *)p, &mi, sizeof(mi)) && mi.State == MEM_FREE
			 && !VirtualAlloc((void *)p, 0x10000, MEM_RESERVE, PAGE_READWRITE))
			|| !VirtualAlloc((void *)p, 0x10000, MEM_COMMIT, PAGE_READWRITE)) {
			fprintf(stderr, "VirtualAlloc %p failed\n", (void *)p); exit(2);
		}
	}
}
#else
static void map_fixed(uint32 addr, size_t size)
{
	void *h = (void *)vm_do_get_real_address(addr);
	void *p = mmap(h, size, PROT_READ | PROT_WRITE,
				   MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
	if (p != h) { perror("mmap"); exit(2); }
}
#endif
#ifdef KP_ENGINE
void test_cpu::enable_jit(int)
{
	static bool there = false;
	if (!there)
		map_fixed(0xfff00000, 0x10000);			// the engine's exceptions (common_engine.c)
	there = true;
	engine = ce_init((uint8_t *)0, 1);
}
#endif
