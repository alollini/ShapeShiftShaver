/*
 *  tools/sigskip/carry.cpp - an address that passes 4 GB, or goes below 0
 *  (ShapeShiftShaver r80; the Linux engine that uses address 0)
 *
 *  A PowerPC drops the carry: base fffffff8 + 8 is address 0. The x86-64
 *  JIT's loads and stores with a displacement add in 64 bits, so they fault
 *  there; sigsegv.cpp takes the carry off and does the instruction again.
 *  Here with those operations' own bytes (basic-dyngen-ops-x86_64.hpp): below
 *  0 they must find the memory at the top of the 4 GB; past 4 GB they must
 *  come to address 0 (nothing there in this program: one fault, at 0).
 */

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#define HAVE_SIGINFO_T 1
#define HAVE_SIGACTION 1
#define HAVE_SIGSEGV_SKIP_INSTRUCTION 1
#define HAVE_SIGSEGV_RECOVERY 1
#include "../../SheepShaver/src/CrossPlatform/sigsegv.cpp"

static uintptr_t seen;
static int faults;
static sigsegv_return_t note(sigsegv_info_t *sip)
{
	seen = (uintptr_t)sigsegv_get_fault_address(sip);
	faults++;
	return SIGSEGV_RETURN_SKIP_INSTRUCTION;
}

// base in r13d, value in r12d; im: where the displacement stands
static const struct { const char *name; int n; uint8_t b[24]; int im; uint32_t want; } ops[] = {
	{ "load_s8", 15, { 0x44,0x89,0xea,0x48,0x8d,0x05,0,0,0,0,0x44,0x0f,0xbe,0x24,0x02 }, 6, 0x12 },
	{ "load_u8", 15, { 0x44,0x89,0xea,0x48,0x8d,0x05,0,0,0,0,0x44,0x0f,0xb6,0x24,0x02 }, 6, 0x12 },
	{ "load_u16", 17, { 0x44,0x89,0xea,0x48,0x8d,0x05,0,0,0,0,0x0f,0xb7,0x04,0x02,0x41,0x89,0xc4 }, 6, 0x3412 },
	{ "load_u32", 19, { 0x44,0x89,0xea,0x48,0x8d,0x05,0,0,0,0,0x8b,0x04,0x02,0x41,0x89,0xc4,0x41,0x0f,0xcc }, 6, 0x12345678 },
	{ "store_8", 14, { 0x44,0x89,0xea,0x48,0x8d,0x05,0,0,0,0,0x44,0x88,0x24,0x02 }, 6, 0xdd345678 },
	{ "store_16", 21, { 0x44,0x89,0xe9,0x44,0x89,0xe2,0x66,0xc1,0xc2,0x08,0x48,0x8d,0x05,0,0,0,0,0x66,0x89,0x14,0x01 }, 13, 0xccdd5678 },
	{ "store_32", 18, { 0x44,0x89,0xe1,0x0f,0xc9,0x44,0x89,0xe8,0x48,0x8d,0x15,0,0,0,0,0x89,0x0c,0x10 }, 11, 0xaabbccdd } };

int main(void)
{
	uint8_t *const code = (uint8_t *)mmap(0, 4096, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
	uint8_t *const top = (uint8_t *)mmap((void *)0xfffff000ul, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
	if (code == MAP_FAILED || top != (void *)0xfffff000ul || !sigsegv_install_handler(note)) {
		puts("carry: cannot start");
		return 1;
	}
	int bad = 0;
	for (unsigned i = 0; i < sizeof(ops) / sizeof(ops[0]); i++) {
		for (int past = 0; past < 2; past++) {
			static const uint8_t in[] = { 0x41,0x54,0x41,0x55,0x41,0x89,0xfd,0x41,0x89,0xf4 };	// push r12, r13; mov edi, r13d; mov esi, r12d
			static const uint8_t out[] = { 0x44,0x89,0xe0,0x41,0x5d,0x41,0x5c,0xc3 };			// mov r12d, eax; pop; ret
			const uint32_t base = past ? 0xfffffff8 : 0x1000;
			uint8_t *p = code;
			memcpy(p, in, sizeof(in)); p += sizeof(in);
			memcpy(p, ops[i].b, ops[i].n);
			const int32_t rel = (int32_t)((past ? 8 : -0x2000) - (long)(p + ops[i].im + 4));	// "lea disp(%rip)"
			memcpy(p + ops[i].im, &rel, 4); p += ops[i].n;
			memcpy(p, out, sizeof(out));
			memcpy(top, "\x12\x34\x56\x78", 4);
			faults = 0; seen = 1;
			const uint32_t r = ((uint32_t (*)(uint32_t, uint32_t))code)(base, 0xaabbccdd);
			const uint32_t got = ops[i].name[0] == 'l' ? r : top[0] << 24 | top[1] << 16 | top[2] << 8 | top[3];
			if (past ? faults != 1 || seen != 0 : faults || got != ops[i].want) {
				printf("carry: %s, %s: %08x, %d fault(s) told, at %lx\n", ops[i].name, past ? "past 4 GB" : "below 0", got, faults, (long)seen);
				bad++;
			}
		}
	}
	if (!bad)
		printf("carry: %u operations, below 0 and past 4 GB: all good\n", (unsigned)(sizeof(ops) / sizeof(ops[0])));
	return bad != 0;
}
