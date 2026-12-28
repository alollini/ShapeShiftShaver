/*
 *  common_engine.c - the adapter between ShapeShiftShaver and the common
 *  engine: see common_engine.h
 */
#include "exec_backend.h"
#include "ppc.h"
#include <time.h>
#include <xmmintrin.h>
#include <emmintrin.h>
#include "common_engine.h"

static CPU cpu __attribute__((aligned(4096)));
static volatile int busy;					/* translated code, or the translator, has the processor */
/* Mac OS's programs are user programs: what a user may not do (mfmsr, mfspr...)
   comes to ce_on_other, as traps and unknown instructions do. The vectors are
   those of a Mac started from its ROM (IP), a place that Mac OS 9 here has not */
enum { MODE = MSR_PR | MSR_FP | MSR_VEC | MSR_IP | MSR_ME, VECTORS = 0xfff00000 };

/* Back to translated code, which counts on these: SSE rounds to nearest, raises
   nothing, keeps small numbers; the old unit computes with 64 bits (fma.h).
   What we called may have changed them (a driver of the computer: 0.1.14) */
static inline void back(void)
{
	uint16_t cw;
	if ((_mm_getcsr() & 0xffc0) != 0x1f80)
		_mm_setcsr(0x1f80);
	__asm__ volatile("fnstcw %0" : "=m"(cw));
	if ((cw & 0x0f3f) != 0x033f) {
		cw = 0x037f;
		__asm__ volatile("fldcw %0" : : "m"(cw));
	}
	busy = 1;
}

/* An exception on its way to on_call, and an interrupt just then (r84). Taken at
   once, its own exceptions wrote over SRR0, the program's address; and the
   engine's interpreter, which runs our word when an interrupt waits, knows no
   operation 6: a second exception, SRR0 at the vector itself. The program was
   sent to fff00700, where Mac OS 9 has nothing (Unreal, Mac Pro 2013, 27 Dec).
   So: the address and the vector are kept, the interrupt comes right after */
static uint32_t late, late_at, late_vector;

static int on_call(CPU *c, uint32_t w)
{
	const uint32_t pc = c->pc - 4;
	busy = 0;
	if (pc >= VECTORS) {					/* an exception: SRR0 says where (sc: the next one) */
		uint32_t vector = pc, at = c->spr[SPR_SRR0];
		const uint32_t irq = late;
		if (at >= VECTORS)
			at = late_at, vector = late_vector;
		late = 0;
		c->msr = MODE;
		c->pc = at - ((vector & 0xffff) == 0xc00 ? 4 : 0);
		ce_on_other(c->pc);
		if (irq)
			c->irq = 1;
	} else
		ce_on_sheep(w, pc);
	back();
	return 0;
}

static uint32_t on_irq(CPU *c, uint32_t ack)	/* called between two instructions, c->irq already 0 */
{
	if (!ack) {
		if (c->pc >= VECTORS) {
			if (c->spr[SPR_SRR0] < VECTORS)
				late_at = c->spr[SPR_SRR0], late_vector = c->pc;
			late = 1;
			return 0;
		}
		busy = 0;
		ce_on_irq();
		back();
	}
	return 0;
}

int sys_call(CPU *c)						/* sc */
{
	ppc_exception(c, 0xc00, c->pc, 0);
	return 0;
}

int ce_init(uint8_t *flat, int tell_pc)
{
	pt_jit_flat = 1;
	pt_jit_flat_base = (uintptr_t)flat;
	pt_jit_count = 0;
	pt_jit_pc = tell_pc;
	pt_jit_call = on_call;
	trace_unimpl = 0;						/* not its business: ce_on_other */
	cpu.mem = flat;
	cpu.preg[0] = (PRegion){ 0, 0x80000000u, flat, 0 };
	cpu.preg[1] = (PRegion){ 0x80000000u, 0x80000000u, flat + 0x80000000u, 0 };
	cpu.npreg = 2;
	cpu.sys = 1;
	cpu.spr[287] = 0x80030102;				/* the engine's G4 tables; what Mac OS sees: ours (ce_on_other) */
	cpu.msr = MODE;
	cpu.env_irq = on_irq;
	{										/* r87: its time base counts from the program's start, as GetTicks_usec */
		struct timespec t;
		clock_gettime(CLOCK_MONOTONIC, &t);
		cpu.tb_off = 0 - (((uint64_t)t.tv_sec - 10) * 1000000000u + (uint64_t)t.tv_nsec) / 40;
	}
	for (int i = 0; i < 16; i++)
		cpu.crtab[i] = cr_make(i >> 3 & 1, i >> 2 & 1, i >> 1 & 1, i & 1);
	for (uint32_t v = 0x100; v < 0x3000; v += 4)
		wbe32(flat + VECTORS + v, 6u << 26 | v);
	return 1;
}

void ce_give(const struct ce_regs *r)
{
	CPU *c = &cpu;
	memcpy(c->gpr, r->gpr, sizeof(c->gpr));
	for (int f = 0; f < 8; f++)
		c->cr[f] = c->crtab[r->cr >> (28 - 4 * f) & 15];
	xer_set(c, r->xer);
	c->lr = r->lr;
	c->ctr = r->ctr;
	c->pc = r->pc;
}

void ce_take(struct ce_regs *r)
{
	const CPU *c = &cpu;
	memcpy(r->gpr, c->gpr, sizeof(c->gpr));
	r->cr = cr_get(c);
	r->xer = xer_get(c);
	r->lr = c->lr;
	r->ctr = c->ctr;
	r->pc = c->pc;
}

/* AltiVec: bytes in the Mac's order there, words in this computer's here */
static inline __m128i turned(__m128i v)
{
	v = _mm_or_si128(_mm_slli_epi16(v, 8), _mm_srli_epi16(v, 8));
	return _mm_or_si128(_mm_slli_epi32(v, 16), _mm_srli_epi32(v, 16));
}

void ce_give_fp(const struct ce_fp_regs *r)
{
	CPU *c = &cpu;
	memcpy(c->fpr, r->fpr, sizeof(c->fpr));
	for (int i = 0; i < 32; i++)
		_mm_store_si128((__m128i *)c->vr[i], turned(_mm_loadu_si128((const __m128i *)(r->vr + 4 * i))));
	c->fpscr = r->fpscr;
	c->fs_kind = 0;
	c->vscr = r->vscr;
	c->spr[256] = r->vrsave;
}

void ce_take_fp(struct ce_fp_regs *r)
{
	CPU *c = &cpu;
	ppc_fp_settle(c);
	memcpy(r->fpr, c->fpr, sizeof(c->fpr));
	for (int i = 0; i < 32; i++)
		_mm_storeu_si128((__m128i *)(r->vr + 4 * i), turned(_mm_load_si128((const __m128i *)c->vr[i])));
	r->fpscr = c->fpscr;
	r->vscr = c->vscr;
	r->vrsave = c->spr[256];
}

void ce_run(void)
{
	cpu.halted = 0;
	back();
	jit_run(&cpu);
	busy = 0;
	cpu.halted = 0;							/* the one around it goes on */
}

int ce_busy(void)
{
	return busy;
}

uint32_t ce_now(int r)
{
	return r < 32 ? cpu.gpr[r] : r == CE_PC ? cpu.pc : r == CE_LR ? cpu.lr : cpu.ctr;
}

void ce_stop(void)
{
	cpu.halted = 1;
}

void ce_irq(void)
{
	cpu.irq = 1;
}

void ce_flush(uint32_t start, uint32_t end)
{
	CPU *c = &cpu;
	if (end <= start)
		return;
	for (uint32_t p = start >> 12; p <= (end - 1) >> 12; p++)
		if (pt_jit_has_code(p << 12)) {		/* most of what a program loads has never run */
			if (c->icbi_n < 64)
				c->icbi_ea[c->icbi_n] = p << 12;
			c->icbi_n++;					/* more than 64: all the code */
		}
	c->cgen++;
}
