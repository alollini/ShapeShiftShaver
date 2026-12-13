/*
 *  ppc-fp-jit.hpp - what the x86-64 JIT needs from the exact FPU code
 *
 *  ShapeShiftShaver (C) 2026 alollini, GPL v2 (see ppc-execute.cpp).
 *
 *  fpu-to-fpu (0.1.5): fadd/fsub/fmul/fdiv run as SSE2 code in the JIT and
 *  keep the A5 bookkeeping of ppc-execute.cpp: the record of the last
 *  FR/FI-setting operation lives here so both sides can write it. 0.1.54:
 *  the single forms too, and the fused multiply-add family with FMA3.
 */

#ifndef PPC_FP_JIT_H
#define PPC_FP_JIT_H

// Last FR/FI-setting operation (FR/FI computed lazily): eval NULL = none
struct ppc_fp_last_op {
	double (*eval)(double, double, double);	// the operation again (exact handler's)
	double a, b, c, r;							// operands, result
	int kind;									// FPK_* (ppc-execute.cpp)
};
extern ppc_fp_last_op ppc_fp_last;

// fadd/fsub/fmul/fdiv, their single forms and the fused multiply-add family:
// eval function and kind to record; false: none
extern bool ppc_fp_jit_record_info(int mnemo, void **eval, int *kind);

#endif /* PPC_FP_JIT_H */
