/*
 *  common_engine.h - the common engine in ShapeShiftShaver (r80; ORCHESTRE 005)
 *
 *  epicycle/ and ports/ are Ptolemy-Ports' translator from PowerPC to x86-64
 *  (PsychoSync, dadanobel and Alex's PP; GPL 2 or later), whole and as they
 *  are: FROM.txt says from where, tools/engine/update.sh brings the next one.
 *  This file and common_engine.c are the adapter, the only place where the two
 *  meet: the engine has its own registers (epicycle/ppc.h), copied in and out;
 *  the Mac's 4 GB lie at one address of this program (vm_alloc.cpp, vm_mirror).
 *  Setting commonengine, off. x86-64 only.
 */
#ifndef COMMON_ENGINE_H
#define COMMON_ENGINE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The registers as our CPU keeps them (kpx: words in this computer's order) */
struct ce_regs {
	uint32_t *gpr;							/* 32 */
	uint32_t cr, xer, lr, ctr, pc;
};
struct ce_fp_regs {
	uint64_t *fpr;							/* 32 */
	uint32_t *vr;							/* 32 x 4 words */
	uint32_t fpscr, vscr, vrsave;
};

/* flat: the Mac's address 0; tell_pc: ce_now(CE_PC) always tells the block
   that runs, for the profile. 0: no such engine here */
int ce_init(uint8_t *flat, int tell_pc);
void ce_give(const struct ce_regs *r);		/* ours to the engine's */
void ce_take(struct ce_regs *r);			/* and back */
void ce_give_fp(const struct ce_fp_regs *r);	/* the floating-point and vector ones, only when somebody looks at them */
void ce_take_fp(struct ce_fp_regs *r);
void ce_run(void);							/* from pc until ce_stop */
void ce_stop(void);							/* the innermost ce_run returns */
void ce_irq(void);							/* any thread: ce_on_irq at the next block */
void ce_flush(uint32_t start, uint32_t end);	/* this code has changed */

/* Any thread, a fault's handler too: does translated code have the processor,
   and its registers as they were at the start of the block (0-31: GPR) */
enum { CE_PC = 32, CE_LR, CE_CTR };
int ce_busy(void);
uint32_t ce_now(int r);

/* What the engine asks of us (sheepshaver_glue.cpp), registers in its hands:
   an instruction of ours (operation 6) at pc; a look at the interrupts; one
   instruction it leaves to us (privileged, a trap, unknown) */
void ce_on_sheep(uint32_t opcode, uint32_t pc);
void ce_on_irq(void);
void ce_on_other(uint32_t pc);

#ifdef __cplusplus
}
#endif
#endif
