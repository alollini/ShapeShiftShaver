#include "sysdeps.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <fenv.h>
#include <sys/mman.h>
#include "cpu/ppc/ppc-cpu.hpp"
#include "cpu/ppc/ppc-instructions.hpp"

// ---- glue the kpx core expects (same as test-altivec-alias.cpp) ----------
uint32 ROMBase = 0x40800000;
int64 TimebaseSpeed = 25000000;
uint32 PVR = 0x000c0000;
bool PrefsFindBool(const char *) { return false; }
uint64 GetTicks_usec(void) { return clock(); }
void HandleInterrupt(powerpc_registers *) {}
void objc_displayRamAllocFailedAlert(void) {}
void objc_displayEncounteredIllegalInstructionAlert(void) {}
bool objc_getIgnoreIllegalInstructions(void) { return false; }
bool objc_getAltivec(void) { return true; }
uint32 RAMBase = 0x10000000, RAMSize = 0x10000;
void *vm_acquire(size_t size, int options)
{
	int flags = MAP_PRIVATE | MAP_ANONYMOUS;
#ifdef MAP_32BIT
	if (options & 0x08) flags |= MAP_32BIT;		// VM_MAP_32BIT: JIT code cache (x86-64)
#endif
	void *p = mmap(0, size, PROT_READ | PROT_WRITE, flags, -1, 0);
	return p == MAP_FAILED ? (void *)-1 : p;
}
int vm_release(void *addr, size_t size) { return munmap(addr, size); }
int vm_protect(void *addr, size_t size, int prot) { return mprotect(addr, size, prot); }
int vm_get_page_size(void) { return 4096; }
#if PPC_ENABLE_JIT
#include "cpu/jit/basic-dyngen.hpp"
void init_emul_op_trampolines(basic_dyngen &) {}	// SheepShaver's EMUL_OP helpers: not used here
#endif
uint8 gZeroPage[0x3000];
#ifdef KP_MACOS_OPS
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

struct test_cpu : public powerpc_cpu {
	test_cpu() : powerpc_cpu() { init_return_op(); }
	void execute_return(uint32) { spcflags().set(SPCFLAG_CPU_EXEC_RETURN); }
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
static void map_fixed(uint32 addr, size_t size)
{
	void *h = (void *)vm_do_get_real_address(addr);
	void *p = mmap(h, size, PROT_READ | PROT_WRITE,
				   MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
	if (p != h) { perror("mmap"); exit(2); }
}
