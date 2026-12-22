/*
 *  tools/sigskip/test.cpp - a wild memory access is skipped, whatever the
 *  instruction (ShapeShiftShaver r77)
 *
 *  A Mac program that uses a bad address makes our own code fault: sigsegv.cpp
 *  decodes the host's instruction and goes on after it. Each instruction here
 *  runs twice: on a page of zeroes (what the processor does), then on a page
 *  that is not there (what sigsegv.cpp does). A load must give 0 or leave the
 *  register alone, everything else must be the same, the address register
 *  included, and the next instruction must be the right one.
 *
 *  x86-64: the host's; arm64: under qemu (sh run.sh).
 */

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>

#define HAVE_SIGINFO_T 1
#define HAVE_SIGACTION 1
#define HAVE_SIGSEGV_SKIP_INSTRUCTION 1
#define HAVE_SIGSEGV_RECOVERY 1
#ifndef SIGSEGV_CPP				// (each program has its own file)
#define SIGSEGV_CPP "../../SheepShaver/src/CrossPlatform/sigsegv.cpp"
#endif
#include SIGSEGV_CPP

static uint8_t *here, *nowhere;			// two pages each, used from their middle
static int faults, failed, done;
extern "C" { uint64_t in[17], out[17]; }

static sigsegv_return_t skip(sigsegv_info_t *sip)
{
	faults++;
	const uintptr_t a = (uintptr_t)sigsegv_get_fault_address(sip);
	if (a - (uintptr_t)nowhere >= 8192) {
		printf("fault at %p, not ours\n", (void *)a);
		exit(2);
	}
	return SIGSEGV_RETURN_SKIP_INSTRUCTION;
}

#if defined(__x86_64__)
#define NREG 15
static const char *const reg_name[NREG] = { "rax", "rbx", "rcx", "rdx", "rsi", "rdi", "rbp", "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15" };
#define BASE 5				// rdi: the address; r10: an index of 0; rcx: a count of 2
#define TEXT_LOAD "mov in(%rip),%rax; mov in+8(%rip),%rbx; mov in+16(%rip),%rcx; mov in+24(%rip),%rdx; mov in+32(%rip),%rsi; mov in+40(%rip),%rdi; mov in+48(%rip),%rbp; mov in+56(%rip),%r8; mov in+64(%rip),%r9; mov in+72(%rip),%r10; mov in+80(%rip),%r11; mov in+88(%rip),%r12; mov in+96(%rip),%r13; mov in+104(%rip),%r14; mov in+112(%rip),%r15\n"
#define TEXT_SAVE "\n mov %rax,out(%rip); mov %rbx,out+8(%rip); mov %rcx,out+16(%rip); mov %rdx,out+24(%rip); mov %rsi,out+32(%rip); mov %rdi,out+40(%rip); mov %rbp,out+48(%rip); mov %r8,out+56(%rip); mov %r9,out+64(%rip); mov %r10,out+72(%rip); mov %r11,out+80(%rip); mov %r12,out+88(%rip); mov %r13,out+96(%rip); mov %r14,out+104(%rip); mov %r15,out+112(%rip)\n"
#define FN(N, T) asm(".text\n.type f" #N ",@function\nf" #N ": push %rbx; push %rbp; push %r12; push %r13; push %r14; push %r15; sub $8,%rsp\n" TEXT_LOAD T TEXT_SAVE \
	"add $8,%rsp; pop %r15; pop %r14; pop %r13; pop %r12; pop %rbp; pop %rbx; ret\n"); extern "C" void f##N(void);
#elif defined(__aarch64__)
#define NREG 16
static const char *const reg_name[NREG] = { "x0", "x1", "x2", "x3", "x4", "x5", "x6", "x7", "x8", "x9", "x10", "x11", "x12", "x13", "x14", "x15" };
#define BASE 0				// x0: the address; x10: an index of 0
#define TEXT_LOAD "adrp x16,in; add x16,x16,:lo12:in; ldp x0,x1,[x16]; ldp x2,x3,[x16,#16]; ldp x4,x5,[x16,#32]; ldp x6,x7,[x16,#48]; ldp x8,x9,[x16,#64]; ldp x10,x11,[x16,#80]; ldp x12,x13,[x16,#96]; ldp x14,x15,[x16,#112]\n"
#define TEXT_SAVE "\n adrp x16,out; add x16,x16,:lo12:out; stp x0,x1,[x16]; stp x2,x3,[x16,#16]; stp x4,x5,[x16,#32]; stp x6,x7,[x16,#48]; stp x8,x9,[x16,#64]; stp x10,x11,[x16,#80]; stp x12,x13,[x16,#96]; stp x14,x15,[x16,#112]\n"
#define FN(N, T) asm(".text\n.type f" #N ",%function\nf" #N ":\n" TEXT_LOAD T TEXT_SAVE "ret\n"); extern "C" void f##N(void);
#endif

// kept: the register that a skipped load leaves alone (-1: none, all as on the page of zeroes)
struct test_t { const char *text; void (*f)(void); int kept; };

static void one(const test_t &t)
{
	uint64_t real[NREG], skipped[NREG];
	for (int pass = 0; pass < 2; pass++) {
		uint8_t *const page = pass ? nowhere : here;
		memset(here, 0, 8192);
		for (int i = 0; i < NREG; i++)
			in[i] = 0x0102030405060708ull * (i + 1);
		in[BASE] = (uint64_t)(page + 4096);
#if defined(__x86_64__)
		in[9] = 0; in[2] = 2;
#else
		in[10] = 0;
#endif
		faults = 0;
		t.f();
		if ((faults != 0) != pass) {
			printf("%-40s %d faults in pass %d\n", t.text, faults, pass);
			failed++;
		}
		for (int i = 0; i < NREG; i++)
			(pass ? skipped : real)[i] = out[i] - (out[i] - (uint64_t)page < 8192 ? (uint64_t)page : 0);
	}
	for (int i = 0; i < NREG; i++)
		if (skipped[i] != real[i] && !(i == t.kept && skipped[i] == in[i])) {
			printf("%-40s %s: %llx, the processor %llx\n", t.text, reg_name[i], (unsigned long long)skipped[i], (unsigned long long)real[i]);
			failed++;
		}
	done++;
}

#include "cases.h"

int main(void)
{
	here = (uint8_t *)mmap(NULL, 8192, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	nowhere = (uint8_t *)mmap(NULL, 8192, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (here == MAP_FAILED || nowhere == MAP_FAILED || !sigsegv_install_handler(skip))
		return 3;
	for (const test_t &t : tests)
		one(t);
	printf("%d instructions skipped, %d differences\n", done, failed);
	return failed != 0;
}
