/*
 *  test_engine_irq.c - the common engine: an interrupt that comes just when the
 *  engine passes an instruction on to us (r84)
 *
 *  A Mac program goes round: an instruction for the kernel (mfspr PVR), a trap,
 *  a system call, a word of ours (operation 6), and counts each of them; another thread asks
 *  for interrupts without a pause; each interrupt runs a second program with the
 *  same four. Every address given to us must be one of theirs, and the counts
 *  must be right at the end. r80 to r83: the address of return was lost, and the
 *  program jumped to fff00700, where Mac OS 9 has nothing (Unreal, Mac Pro 2013).
 *
 *  test_engine_irq [ROUNDS]     exit status 0: right
 */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "common_engine.h"

enum { A = 0x10000000, B = 0x10001000, OURS = 6u << 26, END = OURS | 1 };
static uint8_t *flat;
static uint32_t gpr[32];
static struct ce_regs R = { gpr };
static volatile int done;
static unsigned long irqs, others, ours, wrong, nested;

static void put(uint32_t at, uint32_t w)
{
	for (int i = 0; i < 4; i++)
		flat[at + i] = w >> (24 - 8 * i);
}
static uint32_t get(uint32_t at)
{
	return (uint32_t)flat[at] << 24 | flat[at + 1] << 16 | flat[at + 2] << 8 | flat[at + 3];
}
static void program(uint32_t at)		/* r7 rounds; r4, r5, r6, r8 count */
{
	const uint32_t code[] = {
		0x7c7f42a6,						/* mfspr r3,PVR */
		0x38840001, 0x7fe00008,			/* addi r4,r4,1 ; trap */
		0x38a50001, OURS,				/* addi r5,r5,1 ; ours */
		0x38c60001, 0x44000002,			/* addi r6,r6,1 ; sc */
		0x39080001,						/* addi r8,r8,1 */
		0x38e7ffff, 0x2c070000,			/* addi r7,r7,-1 ; cmpwi r7,0 */
		0x4082ffd8,						/* bne -40 */
		END };
	for (unsigned i = 0; i < sizeof(code) / 4; i++)
		put(at + 4 * i, code[i]);
}
static int known(uint32_t at)
{
	return (at >= A && at < A + 48) || (at >= B && at < B + 48);
}
static void next(uint32_t at)
{
	ce_take(&R);
	R.pc = at + 4;
	ce_give(&R);
}
void ce_on_sheep(uint32_t opcode, uint32_t at)
{
	if (!known(at)) wrong++;
	if (opcode == END) { ce_stop(); return; }
	ours++;
	next(at);
}
void ce_on_other(uint32_t at)
{
	others++;
	const uint32_t w = known(at) ? get(at) : 0;
	if (w != 0x7c7f42a6 && w != 0x7fe00008 && w != 0x44000002) {
		if (w == OURS) { ours++; next(at); return; }	/* (by the long way: allowed) */
		if (w == END) { ce_stop(); return; }
		if (!wrong++) printf("an instruction at %08x was said to be the program's\n", at);
		if (wrong > 1000) { printf("too many\n"); exit(1); }
	}
	next(at);
}
void ce_on_irq(void)
{
	static int inside;					/* as Mac OS: none inside another */
	if (inside)
		return;
	inside = 1;
	irqs++;
	uint32_t keep_gpr[32];
	ce_take(&R);
	struct ce_regs keep = R;
	memcpy(keep_gpr, gpr, sizeof(gpr));
	memset(gpr, 0, sizeof(gpr));
	gpr[7] = 3;
	R.pc = B;
	ce_give(&R);
	ce_run();
	ce_take(&R);
	if (gpr[4] != 3 || gpr[5] != 3 || gpr[6] != 3 || gpr[8] != 3) nested++;
	memcpy(gpr, keep_gpr, sizeof(gpr));
	R = keep;
	ce_give(&R);
	inside = 0;
}
static void *asks(void *x)
{
	unsigned s = 1;
	while (!done) {
		ce_irq();
		s = s * 1103515245 + 12345;
		for (volatile unsigned i = 0; i < (s >> 16) % 300; i++) ;
	}
	return x;
}
int main(int argc, char **argv)
{
	const uint32_t rounds = argc > 1 ? atoi(argv[1]) : 2000000;
	flat = mmap((void *)0x1000000000, ((size_t)1 << 32) + 0x20000, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
	if (flat == MAP_FAILED || mprotect(flat + A, 0x10000, PROT_READ | PROT_WRITE) || mprotect(flat + 0xfff00000u, 0x10000, PROT_READ | PROT_WRITE))
		return 2;
	program(A); program(B);
	if (!ce_init(flat, 1)) return 2;
	pthread_t t;
	pthread_create(&t, NULL, asks, NULL);
	memset(gpr, 0, sizeof(gpr));
	gpr[7] = rounds;
	R.pc = A;
	ce_give(&R);
	ce_run();
	ce_take(&R);
	done = 1;
	pthread_join(t, NULL);
	const int right = gpr[4] == rounds && gpr[5] == rounds && gpr[6] == rounds && gpr[8] == rounds && !wrong && !nested;
	printf("engine and interrupts: %u rounds, %lu interrupts, %lu instructions by the kernel's way, %lu ours; counts %u %u %u; %lu wrong addresses, %lu nested runs wrong: %s\n",
		   rounds, irqs, others, ours, gpr[4], gpr[5], gpr[6], wrong, nested, right ? "right" : "WRONG");
	return !right;
}
