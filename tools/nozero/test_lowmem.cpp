// test_lowmem.cpp - the Linux engine without address 0 (0.1.31). Mac OS's
// low memory (0-0x3000) and kernel data (0x5fffe000, 0x68ffe000) live in a
// block elsewhere; the JIT and the interpreter redirect their accesses, except
// a few JIT operations (lmw, stmw, lwarx, stwcx., dcbz). Those fault, and the
// fault handler (sigsegv.cpp) must do their instruction on the block and go
// on; any other fault must stay a fault. Run by run.sh, in CI.
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <setjmp.h>
#include "sigsegv.h"

uint8_t *gZeroPage, *gKernelData;
uint32_t RAMBase = 0x10000000, ROMBase = 0x14000000, ROMEnd = 0x14500000;
extern volatile uint32_t sigsegv_lowmem_emulated;

static sigjmp_buf env;
static sigsegv_return_t not_ours(sigsegv_info_t *) { siglongjmp(env, 1); }

static int fails;
static void check(const char *what, uint64_t got, uint64_t want)
{
	printf("%s %s", got == want ? "ok  " : "FAIL", what);
	if (got != want)
		printf(": %llx, want %llx", (unsigned long long)got, (unsigned long long)want), fails++;
	printf("\n");
}

int main()
{
	uint8_t *b = (uint8_t *)calloc(1, 0x5000);
	gZeroPage = b;
	gKernelData = b + 0x3000;
	for (int i = 0; i < 0x3000; i++)
		gZeroPage[i] = (uint8_t)(i * 7 + 1);
	for (int i = 0; i < 0x2000; i++)
		gKernelData[i] = (uint8_t)(i * 13 + 5);
	if (!sigsegv_install_handler(not_ours))
		return puts("no fault handler"), 1;
	uint64_t a, d;

	a = 0x100;										// 8b 00: mov (%rax),%eax
	asm volatile(".byte 0x8b,0x00" : "+a"(a) :: "memory");
	check("mov (%rax),%eax, low memory", a, *(uint32_t *)&gZeroPage[0x100]);
	a = 0x68ffe010;									// 0f b7 00: movzwl (%rax),%eax
	asm volatile(".byte 0x0f,0xb7,0x00" : "+a"(a) :: "memory");
	check("movzwl (%rax),%eax, kernel data 68ffe010", a, *(uint16_t *)&gKernelData[0x10]);
	a = 0x5ffff004;
	asm volatile(".byte 0x8b,0x00" : "+a"(a) :: "memory");
	check("mov (%rax),%eax, kernel data 5ffff004", a, *(uint32_t *)&gKernelData[0x1004]);
	{
		register uint64_t r12 asm("r12") = 0xdeadbeefcafeULL;	// 44 0f b6 20: movzbl (%rax),%r12d
		a = 0x2fff;
		asm volatile(".byte 0x44,0x0f,0xb6,0x20" : "+r"(r12) : "a"(a) : "memory");
		check("movzbl (%rax),%r12d", r12, gZeroPage[0x2fff]);
	}
	a = 0x200;										// 48 c7 00 imm32 (sign-extended)
	asm volatile(".byte 0x48,0xc7,0x00,0x78,0x56,0x34,0x92" :: "a"(a) : "memory");
	check("movq $imm32,(%rax)", *(uint64_t *)&gZeroPage[0x200], 0xffffffff92345678ULL);
	a = 0x308;										// 48 c7 40 f8 imm32: -8(%rax)
	asm volatile(".byte 0x48,0xc7,0x40,0xf8,0x11,0x22,0x33,0x44" :: "a"(a) : "memory");
	check("movq $imm32,-8(%rax)", *(uint64_t *)&gZeroPage[0x300], 0x44332211ULL);
	a = 0xa1b2c3d4, d = 0x400;						// 89 02: mov %eax,(%rdx)
	asm volatile(".byte 0x89,0x02" :: "a"(a), "d"(d) : "memory");
	check("mov %eax,(%rdx)", *(uint32_t *)&gZeroPage[0x400], 0xa1b2c3d4);
	a = 0x68ffe800, d = 0x01020304;					// 89 10: mov %edx,(%rax)
	asm volatile(".byte 0x89,0x10" :: "a"(a), "d"(d) : "memory");
	check("mov %edx,(%rax), kernel data", *(uint32_t *)&gKernelData[0x800], 0x01020304);

	int left = 0;									// elsewhere: a real fault
	if (sigsetjmp(env, 1) == 0) {
		a = 0x5000;
		asm volatile(".byte 0x8b,0x00" : "+a"(a) :: "memory");
	} else
		left = 1;
	check("a fault at 5000 stays a fault", left, 1);
	check("accesses done by the handler", sigsegv_lowmem_emulated, 8);
	printf("%s\n", fails ? "FAILED" : "all ok");
	return fails != 0;
}
