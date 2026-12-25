/*
 *  engine_regs.hpp - our registers (kpx) to the common engine's and back:
 *  sheepshaver_glue.cpp, and the tests of tools/kprobe (ENGINE=1)
 */
#ifndef ENGINE_REGS_HPP
#define ENGINE_REGS_HPP

#include "common_engine.h"

void ppc_fp_settle_fpscr(uint32 &);					// ppc-execute.cpp
void ppc_fp_restore_fpscr(uint32 &, uint32);

static inline void engine_regs_give(const powerpc_registers & r)
{
	const ce_regs x = { (uint32_t *)r.gpr, r.cr.get(), r.xer.get(), r.lr, r.ctr, r.pc };
	ce_give(&x);
}

static inline void engine_regs_take(powerpc_registers & r)
{
	ce_regs x = { (uint32_t *)r.gpr };
	ce_take(&x);
	r.cr.set(x.cr);
	r.xer.set(x.xer);
	r.lr = x.lr;
	r.ctr = x.ctr;
	r.pc = x.pc;
}

static inline void engine_fp_give(powerpc_registers & r)
{
	ppc_fp_settle_fpscr(r.fpscr);
	const ce_fp_regs y = { (uint64_t *)&r.fpr[0].j, (uint32_t *)r.vr[0].w, r.fpscr, r.vscr.get(), r.vrsave };
	ce_give_fp(&y);
}

static inline void engine_fp_take(powerpc_registers & r)
{
	ce_fp_regs y = { (uint64_t *)&r.fpr[0].j, (uint32_t *)r.vr[0].w };
	ce_take_fp(&y);
	r.vscr.set(y.vscr);
	r.vrsave = y.vrsave;
	ppc_fp_restore_fpscr(r.fpscr, y.fpscr);
}

#endif
