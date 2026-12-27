/*
 *  test_fault.cpp - accesses where no memory is, from compiled code (r85)
 *
 *  SheepShaver's own sigsegv.cpp and vm_alloc.cpp, on this very system. Real
 *  Windows does not walk a stack through compiled code: a fault that our first
 *  handler leaves ends the program without a word. So it was with the common
 *  engine from r80 to r84 (Alex, Windows 11, 27 Dec: "the window does not open,
 *  or so briefly that I miss it"), and Wine hid it. Built by build.sh, ENGINE=1.
 *  1. A piece of compiled code, its stack made hard to walk: an access of its
 *     own, one by a routine of this program, one by the C library's copy.
 *  2. The common engine with the Mac's memory in two views, as in the program:
 *     both show the same; every kind of load and store at four empty places; a
 *     copy by this computer; a jump where nothing is.
 *  test_fault          exit status 0: right. (Killed = the fault it was busy with)
 */
#ifdef _WIN32
#define HAVE_WIN32_VM 1
#define HAVE_WIN32_EXCEPTIONS 1
#else
#ifndef _GNU_SOURCE
#define _GNU_SOURCE 1
#endif
#define HAVE_MMAP_VM 1
#define HAVE_MMAP_ANON 1
#define HAVE_SIGINFO_T 1
#define HAVE_SIGACTION 1
#define HAVE_SIGSEGV_RECOVERY 1
#include <sys/mman.h>
#endif
#define HAVE_FCNTL_H 1
#define HAVE_SIGSEGV_SKIP_INSTRUCTION 1
#define SSS_NOZERO 1
#undef HAVE_CONFIG_H
#include <stdlib.h>
#include <unistd.h>
#include "../../SheepShaver/src/CrossPlatform/vm_alloc.cpp"
#ifdef _WIN32
#define SetUnhandledExceptionFilter(f) ((void)(f))	// the first handler must do it alone, under Wine too
#endif
#include "../../SheepShaver/src/CrossPlatform/sigsegv.cpp"
#include "common_engine.h"

uintptr_t kpx_jit_code_lo, kpx_jit_code_hi;
uint8_t *gZeroPage, *gKernelData;
uint32_t RAMBase, ROMBase, ROMEnd;

enum { NOWHERE = 0x4e560000, OURS = 6u << 26, COPY = OURS | 1, END = OURS | 2 };
static int checks, bad, faults;
static bool jump;							// a jump into nothing is being tried
static void is(const char *what, uint64_t got, uint64_t want)
{
	checks++;
	if (got != want && ++bad < 40)
		printf("%s: %llx, not %llx\n", what, (unsigned long long)got, (unsigned long long)want);
}

static sigsegv_return_t handler(sigsegv_info_t *sip)
{
	uintptr_t fa = (uintptr_t)sigsegv_get_fault_address(sip);
	const bool view = vm_mirror && fa - vm_mirror < (uintptr_t)1 << 32;
	if (view)
		fa -= vm_mirror;
	if (++faults > 100000) {
		puts("without end");
		exit(1);
	}
	if (jump && view && (fa ^ ce_now(CE_PC)) >> 12 == 0 && vm_mirror_blank(fa))
		return SIGSEGV_RETURN_SUCCESS;		// as sheepshaver_glue.cpp: a blank page, an unknown instruction
	return SIGSEGV_RETURN_SKIP_INSTRUCTION;
}

static uint8_t here[4096];
static void *(*volatile copy)(void *, const void *, size_t) = memcpy;	// the library's own, never the compiler's
static volatile uint32_t read_here = 1;
static void by_this_program(void)	{ read_here = *(volatile uint32_t *)(uintptr_t)NOWHERE; }
static void by_the_library(void)	{ copy(here, (void *)(uintptr_t)NOWHERE, sizeof(here)); }

/* 1. */
static void compiled_code(void)
{
	static const uint8_t code[] = {
		0x53,								// push rbx
		0x48, 0x83, 0xec, 0x40,				// sub rsp,64
		0x31, 0xc0,							// xor eax,eax: four times the same word where Windows looks for the way back
		0x48, 0x89, 0x44, 0x24, 0x20, 0x48, 0x89, 0x44, 0x24, 0x28, 0x48, 0x89, 0x44, 0x24, 0x30, 0x48, 0x89, 0x44, 0x24, 0x38,
		0x48, 0x89, 0x04, 0x24, 0x48, 0x89, 0x44, 0x24, 0x08, 0x48, 0x89, 0x44, 0x24, 0x10, 0x48, 0x89, 0x44, 0x24, 0x18,
#ifdef _WIN32
		0x48, 0x89, 0xd3, 0x8b, 0x01,		// mov rbx,rdx ; mov eax,[rcx]
#else
		0x48, 0x89, 0xf3, 0x8b, 0x07,		// mov rbx,rsi ; mov eax,[rdi]
#endif
		0xff, 0xd3,							// call rbx
		0x48, 0x83, 0xc4, 0x40, 0x5b, 0xc3 };	// add rsp,64 ; pop rbx ; ret
	uint8_t *p = (uint8_t *)vm_acquire(0x10000, VM_MAP_PRIVATE | VM_MAP_32BIT);
	if (p == VM_MAP_FAILED || vm_protect(p, 0x10000, VM_PAGE_READ | VM_PAGE_WRITE | VM_PAGE_EXECUTE) != 0) {
		puts("no place for compiled code");
		exit(2);
	}
	memcpy(p, code, sizeof(code));
	kpx_jit_code_lo = (uintptr_t)p, kpx_jit_code_hi = kpx_jit_code_lo + 0x10000;
	typedef void (*fn)(void *, void (*)(void));
	((fn)p)((void *)(uintptr_t)NOWHERE, by_this_program);
	is("compiled code, then a routine of this program: faults", faults, 2);
	is("  what it read", read_here, 0);
	((fn)p)((void *)(uintptr_t)NOWHERE, by_the_library);
	is("the library's copy: faults", faults > 3, 1);
	puts("compiled code: done");
}

/* 2. */
static uint32_t gpr[32], ram;
static struct ce_regs R = { gpr };
static int copies, unknown;
static uint32_t last_unknown;
static void put(uint32_t at, uint32_t w) { for (int i = 0; i < 4; i++) ((uint8_t *)(uintptr_t)at)[i] = w >> (24 - 8 * i); }
static uint32_t D(int op, int t, int a, int d) { return (uint32_t)op << 26 | t << 21 | a << 16 | (d & 0xffff); }
static uint32_t X(int xo, int t, int a, int b, int rc = 0) { return 31u << 26 | t << 21 | a << 16 | b << 11 | xo << 1 | rc; }
static void next(uint32_t at) { ce_take(&R); R.pc = at + 4; ce_give(&R); }
extern "C" void ce_on_irq(void) {}
extern "C" void ce_on_sheep(uint32_t opcode, uint32_t at)
{
	if (opcode == END) { ce_stop(); return; }
	copies++;
	by_the_library();
	next(at);
}
extern "C" void ce_on_other(uint32_t at)
{
	unknown++, last_unknown = at;
	if (jump) { ce_stop(); return; }
	next(at);
}
static void run(uint32_t pc)
{
	R.pc = pc;
	ce_give(&R);
	ce_run();
	ce_take(&R);
}
static void engine(void)
{
	gZeroPage = (uint8_t *)vm_acquire(0x10000);
	gKernelData = gZeroPage + 0xe000;
	void *const area = vm_acquire(0x100000);
	if (gZeroPage == VM_MAP_FAILED || area == VM_MAP_FAILED || vm_mirror_at(0, gZeroPage, 0x10000) != 0
	 || vm_mirror_at(0x68ff0000, gZeroPage, 0x10000) != 0 || vm_protect((void *)(vm_mirror + 0x3000), 0xd000, VM_PAGE_NOACCESS) != 0
	 || vm_protect((void *)(vm_mirror + 0x68ff0000), 0xe000, VM_PAGE_NOACCESS) != 0 || !ce_init((uint8_t *)vm_mirror, 1)) {
		puts("the common engine cannot have the Mac's memory");
		exit(2);
	}
	ram = (uint32_t)(uintptr_t)area;
	is("the Mac's memory below 4 GB", (uintptr_t)area >> 32, 0);

	// Loads and stores, then every kind of them at four places without memory (r4: where)
	uint32_t p = ram;
	enum { lwz = 32, lbz = 34, stw = 36, stb = 38, lhz = 40, lha = 42, sth = 44, lmw = 46, stmw = 47, lfs = 48, lfd = 50, stfs = 52, stfd = 54,
		   lwzx = 23, stwx = 151, lwbrx = 534, lhbrx = 790, stwbrx = 662, sthbrx = 918, lswi = 597, stswi = 725, lwarx = 20, stwcx = 150,
		   lvx = 103, stvx = 231, lvewx = 71, stvewx = 199, lvebx = 7, stvebx = 135, dcbz = 1014 };
	put(p, D(lwz, 5, 3, 0x100)), p += 4;					// r3: the RAM; what this computer wrote
	put(p, D(stw, 5, 3, 0x104)), p += 4;
	put(p, D(lwz, 6, 0, 0x20)), p += 4;						// low memory
	put(p, D(stw, 6, 0, 0x24)), p += 4;
	put(p, END), p += 4;
	*(uint32_t *)((uint8_t *)area + 0x100 + 0x8000) = 0x11223344;	// (this computer's order: read back turned)
	*(uint32_t *)(gZeroPage + 0x20) = 0x55667788;
	gpr[3] = ram + 0x8000;
	const int before = faults;
	run(ram);
	is("RAM read by the engine", gpr[5], 0x44332211);
	is("RAM written by the engine", *(uint32_t *)((uint8_t *)area + 0x104 + 0x8000), 0x11223344);
	is("low memory read", gpr[6], 0x88776655);
	is("low memory written", *(uint32_t *)(gZeroPage + 0x24), 0x55667788);
	is("  without a fault", faults, before);

	static const uint32_t places[] = { NOWHERE, 0xf3012000, 0xa000, 0x68ff8000 };
	static const int gives0[] = { lwz, lbz, lhz, lha }, d_form[] = { stw, stb, sth, lmw, stmw, lfs, lfd, stfs, stfd };
	static const int x0[] = { lwzx, lwbrx, lhbrx, lwarx }, x_form[] = { stwx, stwbrx, sthbrx, lvx, stvx, lvewx, stvewx, lvebx, stvebx, dcbz };
	const uint32_t first = p;
	int n = 0;
	for (int op : gives0) put(p, D(op, 8 + n++, 4, 16)), p += 4;	// r8...: must be 0 after it
	for (int op : x0) put(p, X(op, 8 + n++, 0, 4)), p += 4;
	for (int op : d_form) put(p, D(op, op == lmw || op == stmw ? 28 : 1, 4, 16)), p += 4;
	for (int op : x_form) put(p, X(op, 2, 0, 4)), p += 4;
	put(p, X(lswi, 28, 4, 12)), p += 4;
	put(p, X(stswi, 28, 4, 12)), p += 4;
	put(p, X(stwcx, 5, 0, 4, 1)), p += 4;
	put(p, COPY), p += 4;
	put(p, D(14, 7, 7, 1)), p += 4;							// addi r7,r7,1
	put(p, END), p += 4;
	for (uint32_t place : places) {
		char name[60];
		for (int i = 8; i < 32; i++) gpr[i] = 0xdead0000 + i;
		gpr[4] = place, gpr[7] = 41;
		const int f = faults, c = copies;
		run(first);
		for (int i = 0; i < n; i++) {
			snprintf(name, sizeof(name), "a load at %08x, number %d", place, i);
			is(name, gpr[8 + i], 0);
		}
		snprintf(name, sizeof(name), "to the end, at %08x", place);
		is(name, gpr[7], 42);
		is("  a copy by this computer", copies, c + 1);
		is("  faults seen", faults - f > 20, 1);
	}
	puts("common engine, loads and stores: done");

	jump = true;
	gpr[9] = NOWHERE + 0x12340;
	put(p, 0x7d2903a6), put(p + 4, 0x4e800420);				// mtctr r9 ; bctr
	run(p);
	is("a jump where nothing is: told as", last_unknown, NOWHERE + 0x12340);
	jump = false;
	gpr[4] = NOWHERE, gpr[7] = 41;
	run(first);												// and it goes on
	is("after it", gpr[7], 42);
}

int main(void)
{
	setvbuf(stdout, NULL, _IONBF, 0);						// (all is said, even if the program is ended)
	if (vm_init() < 0 || !sigsegv_install_handler(handler)) {
		puts("cannot start");
		return 2;
	}
	compiled_code();
	if (!vm_mirror_init()) {
		puts("no place for the Mac's 4 GB");
		return 2;
	}
	engine();
	printf("test_fault: %d checks, %d wrong, %d faults passed over\n", checks, bad, faults);
	return bad != 0;
}
