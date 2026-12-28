/*
 *  ppc-jit.cpp - PowerPC dynamic translation (mid-level)
 *
 *  Kheperix (C) 2003-2005 Gwenole Beauchesne
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

#include "sysdeps.h"

#if ENABLE_DYNGEN

#include "cpu/jit/dyngen-exec.h"
#include "cpu/ppc/ppc-jit.hpp"
#include "cpu/ppc/ppc-cpu.hpp"
#include "cpu/ppc/ppc-instructions.hpp"
#include "cpu/ppc/ppc-operands.hpp"
#include "utils/utils-cpuinfo.hpp"
#include "utils/utils-sentinel.hpp"
#include "cpu/ppc/ppc-fp-jit.hpp"
#include "mathlib/mathlib.hpp"
#include <stddef.h>
#include <string.h>

// Mid-level code generator info
const powerpc_jit::jit_info_t *powerpc_jit::jit_info[PPC_I(MAX)];

// PowerPC JIT initializer
powerpc_jit::powerpc_jit(dyngen_cpu_base cpu)
	: powerpc_dyngen(cpu)
{
}

#if defined(__i386__) || defined(__x86_64__)
// An operand that refers to an address relative to the emulated machine
static x86_memory_operand vm_memory_operand(int32 d, int b, int i = X86_NOREG, int s = 1) {
	return x86_memory_operand(d + VMBaseDiff, b, i, s);
}
#endif

bool powerpc_jit::initialize(void)
{
	if (!powerpc_dyngen::initialize())
		return false;

	static bool once = true;

	if (once) {
		once = false;

		// default to no handler
		static const jit_info_t jit_not_available = {
			-1,
			(gen_handler_t)&powerpc_jit::gen_not_available,
		};
		for (int i = 0; i < PPC_I(MAX); i++)
			jit_info[i] = &jit_not_available;

		// generic altivec handlers
		static const jit_info_t gen_vector[] = {
#define DEFINE_OP(MNEMO, GEN_OP, DYNGEN_OP) \
			{ PPC_I(MNEMO), (gen_handler_t)&powerpc_jit::gen_vector_generic_##GEN_OP, &powerpc_dyngen::gen_op_##DYNGEN_OP }
			DEFINE_OP(VADDFP,	2, vaddfp_VD_V0_V1),
			DEFINE_OP(VSUBFP,	2, vsubfp_VD_V0_V1),
			DEFINE_OP(VMADDFP,	3, vmaddfp_VD_V0_V1_V2),
			DEFINE_OP(VNMSUBFP,	3, vnmsubfp_VD_V0_V1_V2),
			DEFINE_OP(VAND,		2, vand_VD_V0_V1),
			DEFINE_OP(VANDC,	2, vandc_VD_V0_V1),
			DEFINE_OP(VNOR,		2, vnor_VD_V0_V1),
			DEFINE_OP(VOR,		2, vor_VD_V0_V1),
			DEFINE_OP(VXOR,		2, vxor_VD_V0_V1),
			DEFINE_OP(MFVSCR,	1, mfvscr_VD),
			DEFINE_OP(MTVSCR,	1, mtvscr_V0),
#undef DEFINE_OP
#define DEFINE_OP(MNEMO, GEN_OP) \
			{ PPC_I(MNEMO), (gen_handler_t)&powerpc_jit::gen_vector_generic_##GEN_OP, }
			DEFINE_OP(LVX,		load),
			DEFINE_OP(LVXL,		load),
			DEFINE_OP(LVEWX,	load_word),
			DEFINE_OP(STVX,		store),
			DEFINE_OP(STVXL,	store),
			DEFINE_OP(STVEWX,	store_word),
#undef DEFINE_OP
		};
		for (int i = 0; i < sizeof(gen_vector) / sizeof(gen_vector[0]); i++)
			jit_info[gen_vector[i].mnemo] = &gen_vector[i];

#if defined(__aarch64__)
		// NEON bodies of integer AltiVec ops (ppc-dyngen-ops-arm64.hpp,
		// PocketShaver). Vector float ops never get here: jit_needs_exact
		// sends them to the interpreter's exact handlers.
		static const jit_info_t neon_vector[] = {
#define DEFINE_OP(MNEMO, GEN_OP, DYNGEN_OP) \
			{ PPC_I(MNEMO), (gen_handler_t)&powerpc_jit::gen_vector_generic_##GEN_OP, &powerpc_dyngen::gen_op_##DYNGEN_OP }
			DEFINE_OP(VADDUBM,	2, mmx_vaddubm),
			DEFINE_OP(VADDUHM,	2, mmx_vadduhm),
			DEFINE_OP(VADDUWM,	2, mmx_vadduwm),
			DEFINE_OP(VSUBUBM,	2, mmx_vsububm),
			DEFINE_OP(VSUBUHM,	2, mmx_vsubuhm),
			DEFINE_OP(VSUBUWM,	2, mmx_vsubuwm),
			DEFINE_OP(VMAXSH,	2, mmx_vmaxsh),
			DEFINE_OP(VMAXUB,	2, mmx_vmaxub),
			DEFINE_OP(VMINSH,	2, mmx_vminsh),
			DEFINE_OP(VMINUB,	2, mmx_vminub),
			DEFINE_OP(VAVGUB,	2, neon_vavgub),
			DEFINE_OP(VAVGUH,	2, neon_vavguh),
			DEFINE_OP(VCMPEQUB,	c, mmx_vcmpequb),
			DEFINE_OP(VCMPEQUH,	c, mmx_vcmpequh),
			DEFINE_OP(VCMPEQUW,	c, mmx_vcmpequw),
			DEFINE_OP(VCMPGTSB,	c, mmx_vcmpgtsb),
			DEFINE_OP(VCMPGTSH,	c, mmx_vcmpgtsh),
			DEFINE_OP(VCMPGTSW,	c, mmx_vcmpgtsw),
			DEFINE_OP(VSEL,		3, neon_vsel),
			DEFINE_OP(VPERM,	3, neon_vperm),
#undef DEFINE_OP
#define DEFINE_OP(MNEMO, GEN_OP) \
			{ PPC_I(MNEMO), (gen_handler_t)&powerpc_jit::gen_neon_##GEN_OP, }
			DEFINE_OP(VSLDOI,	vsldoi),
			DEFINE_OP(VSPLTB,	vsplat),
			DEFINE_OP(VSPLTH,	vsplat),
			DEFINE_OP(VSPLTW,	vsplat),
			DEFINE_OP(VSPLTISB,	vsplatis),
			DEFINE_OP(VSPLTISH,	vsplatis),
			DEFINE_OP(VSPLTISW,	vsplatis),
#undef DEFINE_OP
		};
		for (int i = 0; i < sizeof(neon_vector) / sizeof(neon_vector[0]); i++)
			jit_info[neon_vector[i].mnemo] = &neon_vector[i];
#endif

#if defined(__i386__) || defined(__x86_64__)
		// x86 optimized handlers
		static const jit_info_t x86_vector[] = {
#define DEFINE_OP(MNEMO, GEN_OP) \
			{ PPC_I(MNEMO), (gen_handler_t)&powerpc_jit::gen_x86_##GEN_OP, }
			DEFINE_OP(MTVSCR,	mtvscr),
			DEFINE_OP(MFVSCR,	mfvscr),
			DEFINE_OP(LVX,		lvx),
			DEFINE_OP(LVXL,		lvx),
			DEFINE_OP(STVX,		stvx),
			DEFINE_OP(STVXL,	stvx)
#undef DEFINE_OP
		};
		for (int i = 0; i < sizeof(x86_vector) / sizeof(x86_vector[0]); i++)
			jit_info[x86_vector[i].mnemo] = &x86_vector[i];

		// MMX optimized handlers
		static const jit_info_t mmx_vector[] = {
#define DEFINE_OP(MNEMO, GEN_OP, DYNGEN_OP) \
			{ PPC_I(MNEMO), (gen_handler_t)&powerpc_jit::gen_mmx_arith_##GEN_OP, &powerpc_dyngen::gen_op_mmx_##DYNGEN_OP }
			DEFINE_OP(VADDUBM,	2, vaddubm),
			DEFINE_OP(VADDUHM,	2, vadduhm),
			DEFINE_OP(VADDUWM,	2, vadduwm),
			DEFINE_OP(VAND,		2, vand),
			DEFINE_OP(VANDC,	2, vandc),
			DEFINE_OP(VCMPEQUB,	c, vcmpequb),
			DEFINE_OP(VCMPEQUH,	c, vcmpequh),
			DEFINE_OP(VCMPEQUW,	c, vcmpequw),
			DEFINE_OP(VCMPGTSB,	c, vcmpgtsb),
			DEFINE_OP(VCMPGTSH,	c, vcmpgtsh),
			DEFINE_OP(VCMPGTSW,	c, vcmpgtsw),
			DEFINE_OP(VOR,		2, vor),
			DEFINE_OP(VSUBUBM,	2, vsububm),
			DEFINE_OP(VSUBUHM,	2, vsubuhm),
			DEFINE_OP(VSUBUWM,	2, vsubuwm),
			DEFINE_OP(VXOR,		2, vxor)
#undef DEFINE_OP
		};
		if (cpuinfo_check_mmx()) {
			for (int i = 0; i < sizeof(mmx_vector) / sizeof(mmx_vector[0]); i++)
				jit_info[mmx_vector[i].mnemo] = &mmx_vector[i];
		}

		// SSE optimized handlers
		static const jit_info_t sse_vector[] = {
			// new MMX instructions brought into SSE capable CPUs
#define DEFINE_OP(MNEMO, GEN_OP, DYNGEN_OP) \
			{ PPC_I(MNEMO), (gen_handler_t)&powerpc_jit::gen_mmx_arith_##GEN_OP, &powerpc_dyngen::gen_op_mmx_##DYNGEN_OP }
			DEFINE_OP(VMAXSH,	2, vmaxsh),
			DEFINE_OP(VMAXUB,	2, vmaxub),
			DEFINE_OP(VMINSH,	2, vminsh),
			DEFINE_OP(VMINUB,	2, vminub),
#undef DEFINE_OP
			// full SSE instructions
#define DEFINE_OP(MNEMO, GEN_OP, TYPE_OP, SSE_OP) \
			{ PPC_I(MNEMO), (gen_handler_t)&powerpc_jit::gen_sse_arith_##GEN_OP, (X86_INSN_SSE_##TYPE_OP << 8) | X86_SSE_##SSE_OP }
			DEFINE_OP(VADDFP,	2, PS,ADD),
			DEFINE_OP(VAND,		2, PS,AND),
			DEFINE_OP(VANDC,	s, PS,ANDN),
			DEFINE_OP(VMAXFP,	2, PS,MAX),
			DEFINE_OP(VMINFP,	2, PS,MIN),
			DEFINE_OP(VOR,		2, PS,OR),
			DEFINE_OP(VSUBFP,	2, PS,SUB),
			DEFINE_OP(VXOR,		2, PS,XOR),
			DEFINE_OP(VMINUB,	2, PI,PMINUB),
			DEFINE_OP(VMAXUB,	2, PI,PMAXUB),
			DEFINE_OP(VMINSH,	2, PI,PMINSW),
			DEFINE_OP(VMAXSH,	2, PI,PMAXSW),
			DEFINE_OP(VAVGUB,	2, PI,PAVGB),
			DEFINE_OP(VAVGUH,	2, PI,PAVGW),
#undef DEFINE_OP
#define DEFINE_OP(MNEMO, COND) \
			{ PPC_I(MNEMO), (gen_handler_t)&powerpc_jit::gen_sse_arith_c, X86_SSE_CC_##COND }
			DEFINE_OP(VCMPEQFP,	EQ),
			DEFINE_OP(VCMPGEFP,	GE),
			DEFINE_OP(VCMPGTFP,	GT),
#undef DEFINE_OP
#define DEFINE_OP(MNEMO, GEN_OP) \
			{ PPC_I(MNEMO), (gen_handler_t)&powerpc_jit::gen_sse_##GEN_OP }
			DEFINE_OP(VSEL,		vsel),
			DEFINE_OP(VMADDFP,	vmaddfp),
			DEFINE_OP(VNMSUBFP,	vnmsubfp)
#undef DEFINE_OP
		};

		if (cpuinfo_check_sse()) {
			for (int i = 0; i < sizeof(sse_vector) / sizeof(sse_vector[0]); i++)
				jit_info[sse_vector[i].mnemo] = &sse_vector[i];
		}

		// SSE2 optimized handlers
		static const jit_info_t sse2_vector[] = {
#define DEFINE_OP(MNEMO, GEN_OP, TYPE_OP, SSE_OP) \
			{ PPC_I(MNEMO), (gen_handler_t)&powerpc_jit::gen_sse2_arith_##GEN_OP, (X86_INSN_SSE_##TYPE_OP << 8) | X86_SSE_##SSE_OP }
			DEFINE_OP(VADDUBM,	2, PI,PADDB),
			DEFINE_OP(VADDUHM,	2, PI,PADDW),
			DEFINE_OP(VADDUWM,	2, PI,PADDD),
			DEFINE_OP(VSUBUBM,	2, PI,PSUBB),
			DEFINE_OP(VSUBUHM,	2, PI,PSUBW),
			DEFINE_OP(VSUBUWM,	2, PI,PSUBD),
			DEFINE_OP(VAND,		2, PI,PAND),
			DEFINE_OP(VANDC,	s, PI,PANDN),
			DEFINE_OP(VOR,		2, PI,POR),
			DEFINE_OP(VXOR,		2, PI,PXOR),
			DEFINE_OP(VCMPEQUB,	c, PI,PCMPEQB),
			DEFINE_OP(VCMPEQUH,	c, PI,PCMPEQW),
			DEFINE_OP(VCMPEQUW,	c, PI,PCMPEQD),
			DEFINE_OP(VCMPGTSB,	c, PI,PCMPGTB),
			DEFINE_OP(VCMPGTSH,	c, PI,PCMPGTW),
			DEFINE_OP(VCMPGTSW,	c, PI,PCMPGTD),
			DEFINE_OP(VREFP,	2, PS,RCP),
			DEFINE_OP(VRSQRTEFP,2, PS,RSQRT),
#undef DEFINE_OP
#define DEFINE_OP(MNEMO, GEN_OP) \
			{ PPC_I(MNEMO), (gen_handler_t)&powerpc_jit::gen_sse2_##GEN_OP, }
			DEFINE_OP(VSEL,		vsel),
			DEFINE_OP(VSLDOI,	vsldoi),
			DEFINE_OP(VSPLTB,	vspltb),
			DEFINE_OP(VSPLTH,	vsplth),
			DEFINE_OP(VSPLTW,	vspltw),
			DEFINE_OP(VSPLTISB,	vspltisb),
			DEFINE_OP(VSPLTISH,	vspltish),
			DEFINE_OP(VSPLTISW,	vspltisw)
#undef DEFINE_OP
		};

		if (cpuinfo_check_sse2()) {
			for (int i = 0; i < sizeof(sse2_vector) / sizeof(sse2_vector[0]); i++)
				jit_info[sse2_vector[i].mnemo] = &sse2_vector[i];
		}

		// SSSE3 optimized handlers
		static const jit_info_t ssse3_vector[] = {
#define DEFINE_OP(MNEMO, GEN_OP) \
			{ PPC_I(MNEMO), (gen_handler_t)&powerpc_jit::gen_ssse3_##GEN_OP, }
			DEFINE_OP(LVX,		lvx),
			DEFINE_OP(LVXL,		lvx),
			DEFINE_OP(STVX,		stvx),
			DEFINE_OP(STVXL,	stvx),
			DEFINE_OP(VPERM,	vperm)
#undef DEFINE_OP
		};

		if (cpuinfo_check_ssse3()) {
			for (int i = 0; i < sizeof(ssse3_vector) / sizeof(ssse3_vector[0]); i++)
				jit_info[ssse3_vector[i].mnemo] = &ssse3_vector[i];
		}
#endif
	}

	return true;
}

// Dispatch mid-level code generators
bool powerpc_jit::gen_vector_1(int mnemo, int vD)
{
    if (jit_info[mnemo]->handler == (gen_handler_t)&powerpc_jit::gen_not_available) return false;
	return (this->*((bool (powerpc_jit::*)(int, int))jit_info[mnemo]->handler))(mnemo, vD);
}

bool powerpc_jit::gen_vector_2(int mnemo, int vD, int vA, int vB)
{
    if (jit_info[mnemo]->handler == (gen_handler_t)&powerpc_jit::gen_not_available) return false;
	return (this->*((bool (powerpc_jit::*)(int, int, int, int))jit_info[mnemo]->handler))(mnemo, vD, vA, vB);
}

bool powerpc_jit::gen_vector_3(int mnemo, int vD, int vA, int vB, int vC)
{
    if (jit_info[mnemo]->handler == (gen_handler_t)&powerpc_jit::gen_not_available) return false;
	return (this->*((bool (powerpc_jit::*)(int, int, int, int, int))jit_info[mnemo]->handler))(mnemo, vD, vA, vB, vC);
}

bool powerpc_jit::gen_vector_compare(int mnemo, int vD, int vA, int vB, bool Rc)
{
    if (jit_info[mnemo]->handler == (gen_handler_t)&powerpc_jit::gen_not_available) return false;
	return (this->*((bool (powerpc_jit::*)(int, int, int, int, bool))jit_info[mnemo]->handler))(mnemo, vD, vA, vB, Rc);
}


bool powerpc_jit::gen_not_available(int mnemo)
{
	return false;
}

bool powerpc_jit::gen_vector_generic_1(int mnemo, int vD)
{
	gen_load_ad_VD_VR(vD);
	(this->*(jit_info[mnemo]->o.dyngen_handler))();
	return true;
}

bool powerpc_jit::gen_vector_generic_2(int mnemo, int vD, int vA, int vB)
{
	gen_load_ad_VD_VR(vD);
	gen_load_ad_V0_VR(vA);
	gen_load_ad_V1_VR(vB);
	(this->*(jit_info[mnemo]->o.dyngen_handler))();
	return true;
}

bool powerpc_jit::gen_vector_generic_3(int mnemo, int vD, int vA, int vB, int vC)
{
	gen_load_ad_VD_VR(vD);
	gen_load_ad_V0_VR(vA);
	gen_load_ad_V1_VR(vB);
	gen_load_ad_V2_VR(vC);
	(this->*(jit_info[mnemo]->o.dyngen_handler))();
	return true;
}

bool powerpc_jit::gen_vector_generic_c(int mnemo, int vD, int vA, int vB, bool Rc)
{
	gen_vector_generic_2(mnemo, vD, vA, vB);
	if (Rc)
		gen_record_cr6_VD();
	return true;
}

bool powerpc_jit::gen_vector_generic_load(int mnemo, int vD, int rA, int rB)
{
	// NOTE: T0/VD are clobbered in the following instructions!
	gen_load_T0_GPR(rB);
	if (rA != 0) {
		gen_load_T1_GPR(rA);
		gen_add_32_T0_T1();
	}
	gen_load_vect_VD_T0(vD);
	return true;
}

bool powerpc_jit::gen_vector_generic_store(int mnemo, int vS, int rA, int rB)
{
	// NOTE: T0/VS are clobbered in the following instructions!
	gen_load_T0_GPR(rB);
	if (rA != 0) {
		gen_load_T1_GPR(rA);
		gen_add_32_T0_T1();
	}
	gen_store_vect_VS_T0(vS);
	return true;
}

bool powerpc_jit::gen_vector_generic_load_word(int mnemo, int vD, int rA, int rB)
{
	// NOTE: T0/VD are clobbered in the following instructions!
	gen_load_T0_GPR(rB);
	if (rA != 0) {
		gen_load_T1_GPR(rA);
		gen_add_32_T0_T1();
	}
	gen_load_word_VD_T0(vD);
	return true;
}

bool powerpc_jit::gen_vector_generic_store_word(int mnemo, int vS, int rA, int rB)
{
	// NOTE: T0/VS are clobbered in the following instructions!
	gen_load_T0_GPR(rB);
	if (rA != 0) {
		gen_load_T1_GPR(rA);
		gen_add_32_T0_T1();
	}
	gen_store_word_VS_T0(vS);
	return true;
}

#if PPC_PROFILE_REGS_USE
// XXX update reginfo[] counts for xPPC_GPR() accesses
static uint8 dummy_ppc_context[sizeof(powerpc_cpu)];
#define xPPC_CONTEXT	((powerpc_cpu *)dummy_ppc_context)
#else
// Offsets into the CPU's registers, measured on the real CPU object (0.1.50;
// was a null pointer: undefined in C++, and the compiler's checkers crash on it)
#define xPPC_CONTEXT	((powerpc_cpu *)cpu())
#endif
#define xPPC_FIELD(M)	(((uintptr)&xPPC_CONTEXT->M) - (uintptr)xPPC_CONTEXT)
#define xPPC_GPR(N)		xPPC_FIELD(gpr(N))
#define xPPC_VR(N)		xPPC_FIELD(vr(N))
#define xPPC_CR			xPPC_FIELD(cr())
#define xPPC_VSCR		xPPC_FIELD(vscr())

/*
 *	fpu-to-fpu (0.1.5): fadd, fsub, fmul, fdiv (double, Rc=0) as SSE2 code,
 *	exact. The A5 fast path runs inline: a plain result (DBL_MIN < |d| <
 *	DBL_MAX) while FPSCR has XX set and VE clear only needs FPRF (+/- normal),
 *	the lazy FR/FI record and pc. Anything else (NaN, inf, zero, tiny, huge,
 *	XX clear, VE set) calls the exact handler, which does it all again from
 *	the operands, still untouched. Host rounding mode = FPSCR[RN] (mtfs*).
 *	Same results as the interpreter: SSE2 is IEEE double, like the C code.
 *	0.1.54: the single forms (fadds...fdivs) too, and the fused multiply-add
 *	family (fmadd, fmsub, fnmadd, fnmsub, and their single forms) when the
 *	processor has FMA3: the very instruction the exact handler uses there
 *	(mathlib_fma_fma3), so the same result in every rounding mode. Without
 *	FMA3 those keep the exact handler (integer fused multiply-add).
 */
#if defined(__x86_64__)
// Forward jumps: rel32 forms, patched once the target is known
static inline void fp_patch_rel32(uint8 *end_of_insn, uint8 *target)
{
	const int32 rel = (int32)(target - end_of_insn);
	memcpy(end_of_insn - 4, &rel, 4);
}
#endif

#if defined(__aarch64__)
#include "cpu/jit/arm64/arm64-emit.hpp"

// The same for arm64 (r86; the translator there called the exact handler for
// every one: 12 ns on a Raspberry Pi 5, 4 on a PC). A short piece of code made
// apart, for its jumps forward and its constants, then written out
struct a64_piece {
	uint32 w[96];
	int n;
	a64_piece() : n(0) { }
	void add(uint32 insn)				{ w[n++] = insn; }
	void mov(int rd, uint32 v)
	{
		add(a64_movz_w(rd, v & 0xffff, 0));
		if (v >> 16)
			add(a64_movk_w(rd, v >> 16, 1));
	}
	void quad(uint64 v)					{ add((uint32)v); add((uint32)(v >> 32)); }
	// The instruction at "i" (b, b.cond, cbz, tbz, ldr of a constant) reaches the place "to"
	void reach(int i, int to)
	{
		const uint32 d = to - i;
		if ((w[i] & 0x7c000000) == 0x14000000)
			w[i] |= d & 0x3ffffff;
		else if ((w[i] & 0x7e000000) == 0x36000000)
			w[i] |= (d & 0x3fff) << 5;
		else
			w[i] |= (d & 0x7ffff) << 5;
	}
	void write(basic_jit_cache &c) const	{ for (int i = 0; i < n; i++) c.emit_32(w[i]); }
};

// "flags": false = FPRF, FR and FI of this one are never seen (fp_flags_unseen,
// ppc-translate.cpp): the result is all there is to make
bool powerpc_jit::gen_fp_exact(int mnemo, uint32 opcode, void (JIT_ABI *slow)(dyngen_cpu_base, uint32), uint32 dpc, bool flags)
{
	uint32 op;
	bool single = false, negate = false, fused = false;
	switch (mnemo) {
	case PPC_I(FADDS): single = true; /* fall through */
	case PPC_I(FADD): op = 0x1e612803; break;						// fadd  d3, d0, d1
	case PPC_I(FSUBS): single = true; /* fall through */
	case PPC_I(FSUB): op = 0x1e613803; break;						// fsub
	case PPC_I(FMULS): single = true; /* fall through */
	case PPC_I(FMUL): op = 0x1e610803; break;						// fmul
	case PPC_I(FDIVS): single = true; /* fall through */
	case PPC_I(FDIV): op = 0x1e611803; break;						// fdiv
	case PPC_I(FNMADDS): case PPC_I(FNMADD): negate = true; /* fall through */
	case PPC_I(FMADDS): case PPC_I(FMADD): op = 0x1f410803; fused = true; break;	// fmadd  d3, d0, d1, d2: d0 * d1 + d2
	case PPC_I(FNMSUBS): case PPC_I(FNMSUB): negate = true; /* fall through */
	case PPC_I(FMSUBS): case PPC_I(FMSUB): op = 0x1f618803; fused = true; break;	// fnmsub d3, d0, d1, d2: d0 * d1 - d2
	default: return false;
	}
	if (fused)
		single = mnemo == PPC_I(FMADDS) || mnemo == PPC_I(FMSUBS) || mnemo == PPC_I(FNMADDS) || mnemo == PPC_I(FNMSUBS);
	void *eval;
	int kind;
	if (!ppc_fp_jit_record_info(mnemo, &eval, &kind))
		return false;
	// The places this code counts on
	if (FPSCR_XX_field::mask() != 1u << 25 || FPSCR_VE_field::mask() != 1u << 7 || FPSCR_FPRF_field::mask() != 0x1f000
		|| FPSCR_FPRF_FG_field::mask() != 0x4000 || FPSCR_FPRF_FL_field::mask() != 0x8000
		|| offsetof(ppc_fp_last_op, b) != offsetof(ppc_fp_last_op, a) + 8 || offsetof(ppc_fp_last_op, r) != offsetof(ppc_fp_last_op, c) + 8)
		return false;
	// Operands as above: d0 = fA, d1 = fB or fC (fmul, fused), d2 = 0, or fB (fused)
	const bool b_is_c = fused || mnemo == PPC_I(FMUL) || mnemo == PPC_I(FMULS);
	const uint32 fA = xPPC_FIELD(fpr_dw(frA_field::extract(opcode))), fD = xPPC_FIELD(fpr_dw(frD_field::extract(opcode)));
	const uint32 fB = xPPC_FIELD(fpr_dw(b_is_c ? frC_field::extract(opcode) : frB_field::extract(opcode)));
	const uint32 fC = xPPC_FIELD(fpr_dw(frB_field::extract(opcode)));
	const uint32 fpscr_at = xPPC_FIELD(fpscr()), pc_at = xPPC_FIELD(pc());
	const int X9 = A64_X9, X10 = A64_X10, X11 = A64_X11, X16 = A64_X16, X17 = A64_X17;	// scratch, like d0 to d4
	int to_slow[12], n_slow = 0, ldr_last = 0, ldr_eval = 0;
	a64_piece c;

	c.add(a64_ldr_d(0, A64_CPU, fA));
	c.add(a64_ldr_d(1, A64_CPU, fB));
	c.add(fused ? a64_ldr_d(2, A64_CPU, fC) : 0x2f00e402);				// movi d2, #0
	c.add(op);
	c.add(a64_fmov_x_d(X9, 3));
	if (single) {
		// Exactly half-way between two singles (low 29 bits 10000000): the handler
		c.add(0x6b000fff | (X9 << 16));									// cmp wzr, w9, lsl #3
		to_slow[n_slow++] = c.n; c.add(a64_b_cond(6 /* overflow: w9 << 3 is 80000000 */, 0));
		c.add(0x1e624064);												// fcvt s4, d3 (FPCR = FPSCR[RN])
		c.add(0x1e260000 | (4 << 5) | X9);								// fmov w9, s4
		c.add(a64_ubfx(X10, X9, 23, 8));
	} else
		c.add(0xd374f800 | (X9 << 5) | X10);							// ubfx x10, x9, #52, #11
	// Plain: exponent field 2 to the last but two. (The smallest and the largest
	// are left to the handler: a result rounded up to one, or down to it)
	c.add(a64_sub_imm(X10, X10, 2));
	c.add(a64_cmp_imm(X10, single ? 251 : 2043));
	const int not_plain = c.n; c.add(a64_b_cond(A64_HI, 0));

	// From here: once for a plain result, once for an exact zero (twice the
	// code, one jump less)
	int common = 0, to_common = 0, done1 = 0, done2 = 0;
	for (int zero = 0; zero < 2; zero++) {
		if (zero) {
			// 0, exactly: any sum that is 0, a product or a quotient of a 0. (Not
			// from a 0: too small for a double or for a single)
			c.reach(not_plain, c.n);
			c.add(a64_fmov_x_d(X10, 3));
			c.add(0x8b000000 | (X10 << 16) | (X10 << 5) | X10);			// x10 << 1: without the sign
			to_slow[n_slow++] = c.n; c.add(a64_cbz_x(X10, 0) | 1 << 24);	// cbnz
			if (op != 0x1e612803 && op != 0x1e613803) {
				c.add(0x1e602008);										// fcmp d0, #0.0
				const int first = c.n; c.add(a64_b_cond(A64_EQ, 0));
				if (op != 0x1e611803)
					c.add(0x1e602008 | (1 << 5));						// fcmp d1, #0.0 (not the divisor)
				to_slow[n_slow++] = c.n; c.add(a64_b_cond(A64_NE, 0));
				c.reach(first, c.n);
			}
		}
		c.add(a64_ldr_w(X11, A64_CPU, fpscr_at));
		to_slow[n_slow++] = c.n; c.add(0x36000000 | (25 << 19) | X11);	// tbz: XX not set yet
		to_slow[n_slow++] = c.n; c.add(0x37000000 | (7 << 19) | X11);	// tbnz: VE set
		if (!flags) {
			// ZE set: the next one could stop on a division by zero, and leave this one's FPRF
			to_slow[n_slow++] = c.n; c.add(0x37000000 | (4 << 19) | X11);
		}
		if (single)
			c.add(a64_fcvt_d_s(3, 4));									// the register holds it as a double
		if (negate)
			c.add(a64_fneg_d(3, 3));
		c.add(a64_str_d(3, A64_CPU, fD));								// the result
		if (flags) {
			// FPRF: 4 or 8 for a plain number, 2 or 12 (18) for a zero; + or -
			c.add(a64_fmov_x_d(X9, 3));
			c.add(a64_lsr_imm_x(X9, X9, 63));
			if (zero) {
				c.add(a64_lsl_imm(X9, X9, 4));
				c.add(a64_orr_run(X9, X9, 2));
				to_common = c.n; c.add(0x14000000);
				break;
			}
			c.add(a64_add_imm(X9, X9, 1));
			c.add(a64_lsl_imm(X9, X9, 2));
			common = c.n;
			// The lazy FR/FI record, as execute_fp_arith writes it
			ldr_last = c.n; c.add(0x58000000 | X16);					// ldr x16, =ppc_fp_last
			ldr_eval = c.n; c.add(0x58000000 | X17);					// ldr x17, =eval
			c.add(a64_stp_d(0, 1, X16, offsetof(ppc_fp_last_op, a)));
			c.add(a64_stp_d(2, 3, X16, offsetof(ppc_fp_last_op, c)));
			c.add(a64_str_x(X17, X16, offsetof(ppc_fp_last_op, eval)));
			c.mov(X10, kind);
			c.add(a64_str_w(X10, X16, offsetof(ppc_fp_last_op, kind)));
			c.add(a64_bfi(X11, X9, 12, 5));
			c.add(a64_str_w(X11, A64_CPU, fpscr_at));
		}
		(zero ? done2 : done1) = c.n; c.add(0x14000000);
	}
	if (to_common)
		c.reach(to_common, common);

	if ((((uintptr)code_ptr() >> 2) + c.n) & 1)
		c.add(a64_nop());
	if (flags) {
		c.reach(ldr_last, c.n); c.quad((uint64)(uintptr)&ppc_fp_last);
		c.reach(ldr_eval, c.n); c.quad((uint64)(uintptr)eval);
	}
	const int lit_slow = c.n; c.quad((uint64)(uintptr)slow);

	// Anything else: the exact handler, from the operands, still untouched
	for (int i = 0; i < n_slow; i++)
		c.reach(to_slow[i], c.n);
	c.mov(X10, dpc);
	c.add(a64_str_w(X10, A64_CPU, pc_at));
	c.add(a64_mov_x(0, A64_CPU));
	c.mov(1, opcode);
	const int ldr_slow = c.n; c.add(0x58000000 | X16);
	c.reach(ldr_slow, lit_slow);
	c.add(a64_blr(X16));
	c.reach(done1, c.n);
	if (done2)
		c.reach(done2, c.n);
	assert(c.n <= (int)(sizeof(c.w) / sizeof(c.w[0])));
	c.write(*this);
	return true;
}
#else

bool powerpc_jit::gen_fp_exact(int mnemo, uint32 opcode, void (JIT_ABI *slow)(dyngen_cpu_base, uint32), uint32 dpc, bool)
{
#if defined(__x86_64__)
	int sse_op = 0;
	int fma_op = 0;				// VEX opcode byte: vfmadd231sd b9, vfmsub231sd bb
	bool single = false;		// single forms (0.1.54): rounded once more, to single
	bool negate = false;		// fnmadd, fnmsub: the rounded result negated
	switch (mnemo) {
	case PPC_I(FADDS): single = true; /* fall through */
	case PPC_I(FADD): sse_op = X86_SSE_ADD; break;
	case PPC_I(FSUBS): single = true; /* fall through */
	case PPC_I(FSUB): sse_op = X86_SSE_SUB; break;
	case PPC_I(FMULS): single = true; /* fall through */
	case PPC_I(FMUL): sse_op = X86_SSE_MUL; break;
	case PPC_I(FDIVS): single = true; /* fall through */
	case PPC_I(FDIV): sse_op = X86_SSE_DIV; break;
	case PPC_I(FMADDS): single = true; /* fall through */
	case PPC_I(FMADD): fma_op = 0xb9; break;
	case PPC_I(FMSUBS): single = true; /* fall through */
	case PPC_I(FMSUB): fma_op = 0xbb; break;
	case PPC_I(FNMADDS): single = true; /* fall through */
	case PPC_I(FNMADD): fma_op = 0xb9; negate = true; break;
	case PPC_I(FNMSUBS): single = true; /* fall through */
	case PPC_I(FNMSUB): fma_op = 0xbb; negate = true; break;
	default: return false;
	}
	if (fma_op && mathlib_fma_how() != 1)
		return false;						// no FMA3 (or SSS_FMA): the exact handler
	void *eval;
	int kind;
	if (!ppc_fp_jit_record_info(mnemo, &eval, &kind))
		return false;
	// Operands as the handler takes them (ppc-decode.cpp): a = fA, b = fB or
	// fC (fmul), c = 0; fused: a = fA, b = fC, c = fB (fA*fC +- fB)
	const int fD = frD_field::extract(opcode);
	const int fA = frA_field::extract(opcode);
	const bool b_is_c = fma_op || mnemo == PPC_I(FMUL) || mnemo == PPC_I(FMULS);
	const int fB = b_is_c ? frC_field::extract(opcode) : frB_field::extract(opcode);
	const int fC = frB_field::extract(opcode);	// fused only: the addend

	// Scratch only (free between instructions): rax rcx rdx r11, xmm0.
	// Named registers: a plain 0 would mean "no register" in an address.
	// xmm1, xmm2: fused only (no precompiled op keeps a value there between
	// instructions: the JIT's own float registers are xmm4-xmm7)
	const int RAX = X86_RAX, RCX = X86_RCX, RDX = X86_RDX, R11 = X86_R11, XMM0 = X86_XMM0;
	const int XMM1 = X86_XMM1, XMM2 = X86_XMM2;
	const int EAX = X86_EAX, ECX = X86_ECX, EDX = X86_EDX;
	const x86_memory_operand a_mem(xPPC_FIELD(fpr_dw(fA)), REG_CPU_ID);
	const x86_memory_operand b_mem(xPPC_FIELD(fpr_dw(fB)), REG_CPU_ID);
	const x86_memory_operand c_mem(xPPC_FIELD(fpr_dw(fC)), REG_CPU_ID);
	const x86_memory_operand d_mem(xPPC_FIELD(fpr_dw(fD)), REG_CPU_ID);
	const x86_memory_operand fpscr_mem(xPPC_FIELD(fpscr()), REG_CPU_ID);
	const x86_memory_operand pc_mem(xPPC_FIELD(pc()), REG_CPU_ID);
	const uint32 XX = FPSCR_XX_field::mask(), VE = FPSCR_VE_field::mask();
	const uint32 FG = FPSCR_FPRF_FG_field::mask(), FL = FPSCR_FPRF_FL_field::mask();
	if (FL != 2 * FG)
		return false;						// layout assumed below (FG << sign)
	int fg_shift = 0;
	while ((1u << fg_shift) != FG)
		fg_shift++;

	if (fma_op) {
		// xmm0 = fB (addend), xmm1 = fA, xmm2 = fC; vfm(add|sub)231sd xmm0,
		// xmm1, xmm2: xmm0 = xmm1 * xmm2 +- xmm0, one rounding (VEX bytes)
		GEN_CODE(MOVQXDmr(c_mem.MD, c_mem.MB, c_mem.MI, c_mem.MS, XMM0));
		GEN_CODE(MOVQXDmr(a_mem.MD, a_mem.MB, a_mem.MI, a_mem.MS, XMM1));
		GEN_CODE(MOVQXDmr(b_mem.MD, b_mem.MB, b_mem.MI, b_mem.MS, XMM2));
		GEN_CODE((_B(0xc4), _B(0xe2), _B(0xf1), _B(fma_op), _B(0xc2)));
	} else {
		// xmm0 = a OP b (double: the exact handler's first result)
		GEN_CODE(MOVQXDmr(a_mem.MD, a_mem.MB, a_mem.MI, a_mem.MS, XMM0));
		gen_insn(X86_INSN_SSE_SD, sse_op, b_mem, XMM0);
	}
	GEN_CODE(MOVQXSrr(XMM0, RAX));

	uint8 *j_slow0 = NULL, *j_slow1;
	if (single) {
		// As fp_finish (ppc-execute.cpp): a double result exactly half-way
		// between two singles (low 29 bits 0x10000000) goes to the handler,
		// which rebuilds the exact value (no double rounding). Tiny results
		// go there anyway (not plain below), so this test is enough.
		gen_mov_32(EAX, ECX);
		gen_and_32(x86_immediate_operand(0x1fffffff), ECX);
		gen_cmp_32(x86_immediate_operand(0x10000000), ECX);
		GEN_CODE(JCCii(X86_CC_E, 0));
		j_slow0 = code_ptr();
		GEN_CODE(CVTSD2SSrr(XMM0, XMM0));		// rounded to single (MXCSR = FPSCR[RN])
		// Plain single? u = bits << 1 (32 bits): FLT_MIN < |d| < FLT_MAX <=>
		// 0x01000002 <= u <= 0xfefffffc (NaN, inf, FLT_MAX, 0, tiny: out)
		GEN_CODE(MOVDXSrr(XMM0, EAX));
		gen_lea_32(x86_memory_operand(0, RAX, RAX, 1), ECX);
		gen_sub_32(x86_immediate_operand(0x01000002), ECX);
		gen_cmp_32(x86_immediate_operand(0xfdfffffb), ECX);
		GEN_CODE(JCCii(X86_CC_AE, 0));
		j_slow1 = code_ptr();
		GEN_CODE(CVTSS2SDrr(XMM0, XMM0));		// the register holds it as a double
		GEN_CODE(MOVQXSrr(XMM0, RAX));
	} else {
		// Plain? u = bits << 1 (no sign): DBL_MIN < |d| < DBL_MAX <=>
		// 0x0020000000000002 <= u <= 0xffdffffffffffffc (NaN, inf, 0, tiny: out)
		gen_lea_64(x86_memory_operand(0, RAX, RAX, 1), RCX);
		GEN_CODE(MOVQir(UVAL64(0x0020000000000002), RDX));
		GEN_CODE(SUBQrr(RDX, RCX));
		GEN_CODE(MOVQir(UVAL64(0xffbffffffffffffb), RDX));
		GEN_CODE(CMPQrr(RDX, RCX));
		GEN_CODE(JCCii(X86_CC_AE, 0));
		j_slow1 = code_ptr();
	}

	// FPSCR: XX set, VE clear?
	gen_mov_32(fpscr_mem, EDX);
	gen_mov_32(EDX, ECX);
	gen_and_32(x86_immediate_operand(XX | VE), ECX);
	gen_cmp_32(x86_immediate_operand(XX), ECX);
	GEN_CODE(JCCii(X86_CC_NE, 0));
	uint8 *j_slow2 = code_ptr();

	// fnmadd, fnmsub: the rounded result negated (never a NaN here)
	if (negate) {
		GEN_CODE(MOVQir(UVAL64(0x8000000000000000), RCX));
		GEN_CODE(XORQrr(RCX, RAX));
	}

	// Fast path: the lazy FR/FI record (as execute_fp_arith writes it)
	GEN_CODE(MOVQir((uintptr)&ppc_fp_last, R11));
	gen_mov_64(a_mem, RCX);
	gen_mov_64(RCX, x86_memory_operand(offsetof(ppc_fp_last_op, a), R11));
	gen_mov_64(b_mem, RCX);
	gen_mov_64(RCX, x86_memory_operand(offsetof(ppc_fp_last_op, b), R11));
	if (fma_op) {
		gen_mov_64(c_mem, RCX);
		gen_mov_64(RCX, x86_memory_operand(offsetof(ppc_fp_last_op, c), R11));
	} else
		gen_mov_64(x86_immediate_operand(0), x86_memory_operand(offsetof(ppc_fp_last_op, c), R11));
	gen_mov_64(RAX, x86_memory_operand(offsetof(ppc_fp_last_op, r), R11));
	gen_mov_64(RAX, d_mem);					// the result (fD may be an operand: read above)
	GEN_CODE(MOVQir((uintptr)eval, RCX));
	gen_mov_64(RCX, x86_memory_operand(offsetof(ppc_fp_last_op, eval), R11));
	gen_mov_32(x86_immediate_operand(kind), x86_memory_operand(offsetof(ppc_fp_last_op, kind), R11));

	// FPRF = FG (positive normal) or FL (negative): FG << sign
	GEN_CODE(SHRQir(63, RAX));
	gen_lea_32(x86_memory_operand(1, RAX), ECX);
	gen_shl_32(x86_immediate_operand(fg_shift), ECX);
	gen_and_32(x86_immediate_operand(~FPSCR_FPRF_field::mask()), EDX);
	gen_or_32(ECX, EDX);
	gen_mov_32(EDX, fpscr_mem);

	// pc as the handler leaves it
	gen_mov_32(x86_immediate_operand(dpc + 4), pc_mem);
	GEN_CODE((_B(0xe9), _L(0)));			// jmp done
	uint8 *j_done = code_ptr();

	// Slow path: the exact handler (it sets pc to dpc + 4)
	if (j_slow0)
		fp_patch_rel32(j_slow0, code_ptr());
	fp_patch_rel32(j_slow1, code_ptr());
	fp_patch_rel32(j_slow2, code_ptr());
	gen_mov_32(x86_immediate_operand(dpc), pc_mem);
	gen_invoke_CPU_im(slow, opcode);
	fp_patch_rel32(j_done, code_ptr());
	return true;
#else
	return false;
#endif
}
#endif // __aarch64__

// stfs*: every nonzero value below the single normal range (|x| < 2^-126)
// takes the exact handler: a double denormal is stored by the G4 with
// exponent field 1 (Book I: undefined), and a value in the single denormal
// range is shifted down without rounding (Book I). The precompiled store op
// predates both rules: it rounded there (0.1.22, found by tools/kprobe
// test_intjit; it covered double denormals only). Rare in real code. Guard:
// 0 < bits<<1 < 897<<53 (exponent field <= 896), before the store ops; then
// gen_stfs_slow after them. NULL: none.
uint8 *powerpc_jit::gen_stfs_guard(int frS)
{
#if defined(__aarch64__) && defined(KPX_A64_FLAT_VMBASE)
	emit_32(a64_ldr_x(A64_X9, A64_CPU, xPPC_FIELD(fpr_dw(frS))));
	emit_32(0x8b000000 | (A64_X9 << 16) | (A64_X9 << 5) | A64_X9);	// x9 = bits << 1
	emit_32(0xd1000400 | (A64_X9 << 5) | A64_X9);						// - 1: 0 becomes the largest
	emit_32(a64_lsr_imm_x(A64_X9, A64_X9, 53));
	emit_32(a64_cmp_imm(A64_X9, 896));
	uint8 * const j = code_ptr();
	emit_32(a64_b_cond(A64_LS, 0));
	return j;
#elif defined(__x86_64__)
	const int RAX = X86_RAX, RCX = X86_RCX, RDX = X86_RDX;	// scratch here
	gen_mov_64(x86_memory_operand(xPPC_FIELD(fpr_dw(frS)), REG_CPU_ID), RAX);
	gen_lea_64(x86_memory_operand(-1, RAX, RAX, 1), RCX);	// (bits << 1) - 1
	GEN_CODE(MOVQir(UVAL64(0x701fffffffffffff), RDX));
	GEN_CODE(CMPQrr(RDX, RCX));
	GEN_CODE(JCCii(X86_CC_B, 0));
	return code_ptr();
#else
	return NULL;
#endif
}

// lfs*: the exact handler was called for all of them, for the sake of one kind
// of value: a signaling NaN keeps its bits on the G4, and a conversion by the
// host's processor quiets it. Now (r86) the host converts, and a NaN goes to
// the handler, which loads it again. After the load and the store of FD in the
// register, before rA changes; then gen_stfs_slow after the rest. arm64 only
uint8 *powerpc_jit::gen_lfs_guard(void)
{
#if defined(__aarch64__) && defined(KPX_A64_FLAT_VMBASE)
	emit_32(0x1e602000 | (11 << 16) | (11 << 5));						// fcmp d11, d11 (FD)
	uint8 * const j = code_ptr();
	emit_32(a64_b_cond(6 /* overflow: not a number */, 0));
	return j;
#else
	return NULL;
#endif
}

void powerpc_jit::gen_stfs_slow(uint8 *j_slow, void (JIT_ABI *slow)(dyngen_cpu_base, uint32), uint32 opcode, uint32 dpc)
{
#if defined(__aarch64__)
	uint8 * const j_done = code_ptr();
	emit_32(a64_b(0));
	dg_set_jmp_target_noflush(j_slow, code_ptr());
	gen_set_PC_im(dpc);
	gen_invoke_CPU_im(slow, opcode);
	dg_set_jmp_target_noflush(j_done, code_ptr());
#elif defined(__x86_64__)
	const x86_memory_operand pc_mem(xPPC_FIELD(pc()), REG_CPU_ID);
	gen_mov_32(x86_immediate_operand(dpc + 4), pc_mem);	// fast path done: pc as the handler leaves it
	GEN_CODE((_B(0xe9), _L(0)));
	uint8 *j_done = code_ptr();
	fp_patch_rel32(j_slow, code_ptr());
	gen_mov_32(x86_immediate_operand(dpc), pc_mem);
	gen_invoke_CPU_im(slow, opcode);
	fp_patch_rel32(j_done, code_ptr());
#endif
}

#if defined(__i386__) || defined(__x86_64__)
/*
 *	X86 optimizations
 */

// mtvscr
bool powerpc_jit::gen_x86_mtvscr(int mnemo, int vD)
{
	gen_mov_32(x86_memory_operand(xPPC_VR(vD) + 3*4, REG_CPU_ID), REG_T0_ID);
	gen_mov_32(REG_T0_ID, x86_memory_operand(xPPC_VSCR, REG_CPU_ID));
	return true;
}

// mfvscr
bool powerpc_jit::gen_x86_mfvscr(int mnemo, int vB)
{
	gen_xor_32(REG_T0_ID, REG_T0_ID);
	gen_mov_32(x86_memory_operand(xPPC_VSCR, REG_CPU_ID), REG_T1_ID);
#if SIZEOF_VOID_P == 8
	gen_mov_64(REG_T0_ID, x86_memory_operand(xPPC_VR(vB) + 0*4, REG_CPU_ID));
#else
	gen_mov_32(REG_T0_ID, x86_memory_operand(xPPC_VR(vB) + 0*4, REG_CPU_ID));
	gen_mov_32(REG_T0_ID, x86_memory_operand(xPPC_VR(vB) + 1*4, REG_CPU_ID));
#endif
	gen_mov_32(REG_T0_ID, x86_memory_operand(xPPC_VR(vB) + 2*4, REG_CPU_ID));
	gen_mov_32(REG_T1_ID, x86_memory_operand(xPPC_VR(vB) + 3*4, REG_CPU_ID));
	return true;
}

// lvx, lvxl
bool powerpc_jit::gen_x86_lvx(int mnemo, int vD, int rA, int rB)
{
	gen_mov_32(x86_memory_operand(xPPC_GPR(rB), REG_CPU_ID), REG_T0_ID);
	if (rA != 0)
		gen_add_32(x86_memory_operand(xPPC_GPR(rA), REG_CPU_ID), REG_T0_ID);
	gen_and_32(x86_immediate_operand(-16), REG_T0_ID);
#if SIZEOF_VOID_P == 8
	gen_mov_64(vm_memory_operand(0, REG_T0_ID), REG_T1_ID);
	gen_mov_64(vm_memory_operand(8, REG_T0_ID), REG_T2_ID);
	gen_bswap_64(REG_T1_ID);
	gen_bswap_64(REG_T2_ID);
	gen_rol_64(x86_immediate_operand(32), REG_T1_ID);
	gen_rol_64(x86_immediate_operand(32), REG_T2_ID);
	gen_mov_64(REG_T1_ID, x86_memory_operand(xPPC_VR(vD) + 0, REG_CPU_ID));
	gen_mov_64(REG_T2_ID, x86_memory_operand(xPPC_VR(vD) + 8, REG_CPU_ID));
#else
	gen_mov_32(vm_memory_operand(0*4, REG_T0_ID), REG_T1_ID);
	gen_mov_32(vm_memory_operand(1*4, REG_T0_ID), REG_T2_ID);
	gen_bswap_32(REG_T1_ID);
	gen_bswap_32(REG_T2_ID);
	gen_mov_32(REG_T1_ID, x86_memory_operand(xPPC_VR(vD) + 0*4, REG_CPU_ID));
	gen_mov_32(REG_T2_ID, x86_memory_operand(xPPC_VR(vD) + 1*4, REG_CPU_ID));
	gen_mov_32(vm_memory_operand(2*4, REG_T0_ID), REG_T1_ID);
	gen_mov_32(vm_memory_operand(3*4, REG_T0_ID), REG_T2_ID);
	gen_bswap_32(REG_T1_ID);
	gen_bswap_32(REG_T2_ID);
	gen_mov_32(REG_T1_ID, x86_memory_operand(xPPC_VR(vD) + 2*4, REG_CPU_ID));
	gen_mov_32(REG_T2_ID, x86_memory_operand(xPPC_VR(vD) + 3*4, REG_CPU_ID));
#endif
	return true;
}

// stvx, stvxl
bool powerpc_jit::gen_x86_stvx(int mnemo, int vS, int rA, int rB)
{
	// NOTE: primitive scheduling
	gen_mov_32(x86_memory_operand(xPPC_GPR(rB), REG_CPU_ID), REG_T0_ID);
#if SIZEOF_VOID_P == 8
	gen_mov_64(x86_memory_operand(xPPC_VR(vS) + 0, REG_CPU_ID), REG_T1_ID);
	gen_mov_64(x86_memory_operand(xPPC_VR(vS) + 8, REG_CPU_ID), REG_T2_ID);
	if (rA != 0)
		gen_add_32(x86_memory_operand(xPPC_GPR(rA), REG_CPU_ID), REG_T0_ID);
	gen_bswap_64(REG_T1_ID);
	gen_bswap_64(REG_T2_ID);
	gen_and_32(x86_immediate_operand(-16), REG_T0_ID);
	gen_rol_64(x86_immediate_operand(32), REG_T1_ID);
	gen_rol_64(x86_immediate_operand(32), REG_T2_ID);
	gen_mov_64(REG_T1_ID, vm_memory_operand(0, REG_T0_ID));
	gen_mov_64(REG_T2_ID, vm_memory_operand(8, REG_T0_ID));
#else
	gen_mov_32(x86_memory_operand(xPPC_VR(vS) + 0*4, REG_CPU_ID), REG_T1_ID);
	gen_mov_32(x86_memory_operand(xPPC_VR(vS) + 1*4, REG_CPU_ID), REG_T2_ID);
	if (rA != 0)
		gen_add_32(x86_memory_operand(xPPC_GPR(rA), REG_CPU_ID), REG_T0_ID);
	gen_bswap_32(REG_T1_ID);
	gen_bswap_32(REG_T2_ID);
	gen_and_32(x86_immediate_operand(-16), REG_T0_ID);
	gen_mov_32(REG_T1_ID, vm_memory_operand(0*4, REG_T0_ID));
	gen_mov_32(REG_T2_ID, vm_memory_operand(1*4, REG_T0_ID));
	gen_mov_32(x86_memory_operand(xPPC_VR(vS) + 2*4, REG_CPU_ID), REG_T1_ID);
	gen_mov_32(x86_memory_operand(xPPC_VR(vS) + 3*4, REG_CPU_ID), REG_T2_ID);
	gen_bswap_32(REG_T1_ID);
	gen_bswap_32(REG_T2_ID);
	gen_mov_32(REG_T1_ID, vm_memory_operand(2*4, REG_T0_ID));
	gen_mov_32(REG_T2_ID, vm_memory_operand(3*4, REG_T0_ID));
#endif
	return true;
}

/*
 *	MMX optimizations
 */

// Generic MMX arith
bool powerpc_jit::gen_mmx_arith_2(int mnemo, int vD, int vA, int vB)
{
	gen_load_ad_VD_VR(vD);
	gen_load_ad_V0_VR(vA);
	gen_load_ad_V1_VR(vB);
	(this->*(jit_info[mnemo]->o.dyngen_handler))();
	gen_op_emms();
	return true;
}

// MMX comparison
bool powerpc_jit::gen_mmx_arith_c(int mnemo, int vD, int vA, int vB, bool Rc)
{
	gen_mmx_arith_2(mnemo, vD, vA, vB);
	if (Rc)
		gen_record_cr6_VD();
	return true;
}

/*
 *	SSE optimizations
 */

// Record CR6 (vD contains the result of the CMP instruction)
void powerpc_jit::gen_sse_record_cr6(int vD)
{
	// NOTE: %ecx & %edx are caller saved registers and not static allocated at this time
	assert(REG_T2_ID != (int)X86_ECX && REG_T2_ID != (int)X86_EDX);
	gen_xor_32(X86_ECX, X86_ECX);										// xor %t0,%t0
	gen_xor_32(X86_EDX, X86_EDX);										// xor %t1,%t1
	gen_insn(X86_INSN_SSE_PS, X86_SSE_MOVMSK, vD, REG_T2_ID);			// movmskps %v0,%t2
	gen_cmp_32(x86_immediate_operand(0), REG_T2_ID);					// cmp $0,%t2
	gen_setcc(X86_CC_Z, X86_CL);										// sete %t0
	gen_cmp_32(x86_immediate_operand(0xf), REG_T2_ID);					// cmp $0xf,%t1
	gen_setcc(X86_CC_E, X86_DL);										// sete %t1
	gen_lea_32(x86_memory_operand(0, X86_ECX, X86_EDX, 4), REG_T2_ID);	// %t2 = %t0 + %t1*4
	gen_mov_32(x86_memory_operand(xPPC_CR, REG_CPU_ID), X86_ECX);		// mov $xPPC_CR(%cpu),%t0
	gen_shl_32(x86_immediate_operand(5), REG_T2_ID);					// %t2 holds new cr6
	gen_and_32(x86_immediate_operand(0xffffff0f), X86_ECX);				// and $0xffffff0f,%t0
	gen_or_32(X86_ECX, REG_T2_ID);										// or %t0,%t2
	gen_mov_32(REG_T2_ID, x86_memory_operand(xPPC_CR, REG_CPU_ID));		// mov %t0,$xPPC_CR(%cpu)
}

// Generic SSE arith
bool powerpc_jit::gen_sse_arith_2(int mnemo, int vD, int vA, int vB)
{
	gen_movaps(x86_memory_operand(xPPC_VR(vA), REG_CPU_ID), REG_V0_ID);
	const uint16 insn = jit_info[mnemo]->o.value;
	gen_insn(insn >> 8, insn & 0xff, x86_memory_operand(xPPC_VR(vB), REG_CPU_ID), REG_V0_ID);
	gen_movaps(REG_V0_ID, x86_memory_operand(xPPC_VR(vD), REG_CPU_ID));
	return true;
}

// Generic SSE arith with swapped operands (ANDPS)
bool powerpc_jit::gen_sse_arith_s(int mnemo, int vD, int vA, int vB)
{
	return gen_sse_arith_2(mnemo, vD, vB, vA);
}

// SSE comparison (CMPPS)
bool powerpc_jit::gen_sse_arith_c(int mnemo, int vD, int vA, int vB, bool Rc)
{
	// NOTE: this uses swapped operands for GT, GE (no change for EQ)
	gen_movaps(x86_memory_operand(xPPC_VR(vB), REG_CPU_ID), REG_V0_ID);
	gen_cmpps(jit_info[mnemo]->o.value, x86_memory_operand(xPPC_VR(vA), REG_CPU_ID), REG_V0_ID);
	gen_movaps(REG_V0_ID, x86_memory_operand(xPPC_VR(vD), REG_CPU_ID));
	if (Rc)
		gen_sse_record_cr6(REG_V0_ID);
	return true;
}

// vmaddfp
bool powerpc_jit::gen_sse_vmaddfp(int mnemo, int vD, int vA, int vB, int vC)
{
	gen_movaps(x86_memory_operand(xPPC_VR(vA), REG_CPU_ID), REG_V0_ID);
	gen_mulps(x86_memory_operand(xPPC_VR(vC), REG_CPU_ID), REG_V0_ID);
	gen_addps(x86_memory_operand(xPPC_VR(vB), REG_CPU_ID), REG_V0_ID);
	gen_movaps(REG_V0_ID, x86_memory_operand(xPPC_VR(vD), REG_CPU_ID));
	return true;
}

// vnmsubfp
bool powerpc_jit::gen_sse_vnmsubfp(int mnemo, int vD, int vA, int vB, int vC)
{
	gen_movaps(x86_memory_operand(xPPC_VR(vA), REG_CPU_ID), REG_V0_ID);
	gen_xorps(REG_V1_ID, REG_V1_ID);
	gen_mulps(x86_memory_operand(xPPC_VR(vC), REG_CPU_ID), REG_V0_ID);
	gen_subps(x86_memory_operand(xPPC_VR(vB), REG_CPU_ID), REG_V0_ID);
	gen_subps(REG_V0_ID, REG_V1_ID);
	gen_movaps(REG_V1_ID, x86_memory_operand(xPPC_VR(vD), REG_CPU_ID));
	return true;
}

// vsel
bool powerpc_jit::gen_sse_vsel(int mnemo, int vD, int vA, int vB, int vC)
{
	// NOTE: simplified into (vB & vC) | (vA & ~vC)
	gen_movaps(x86_memory_operand(xPPC_VR(vC), REG_CPU_ID), REG_V0_ID);
	gen_movaps(x86_memory_operand(xPPC_VR(vB), REG_CPU_ID), REG_V1_ID);
	gen_movaps(x86_memory_operand(xPPC_VR(vA), REG_CPU_ID), REG_V2_ID);
	gen_andps(REG_V0_ID, REG_V1_ID);
	gen_andnps(REG_V2_ID, REG_V0_ID);
	gen_orps(REG_V1_ID, REG_V0_ID);
	gen_movaps(REG_V0_ID, x86_memory_operand(xPPC_VR(vD), REG_CPU_ID));
	return true;
}

/*
 *	SSE2 optimizations
 */

// Record CR6 (vD contains the result of the CMP instruction)
void powerpc_jit::gen_sse2_record_cr6(int vD)
{
	// NOTE: %ecx & %edx are caller saved registers and not static allocated at this time
	assert(REG_T2_ID != (int)X86_ECX && REG_T2_ID != (int)X86_EDX);
	gen_xor_32(X86_ECX, X86_ECX);										// xor %t0,%t0
	gen_xor_32(X86_EDX, X86_EDX);										// xor %t1,%t1
	gen_pmovmskb(vD, REG_T2_ID);										// pmovmskb %v0,%t2
	gen_cmp_32(x86_immediate_operand(0), REG_T2_ID);					// cmp $0,%t2
	gen_setcc(X86_CC_Z, X86_CL);										// sete %t0
	gen_cmp_32(x86_immediate_operand(0xffff), REG_T2_ID);				// cmp $0xffff,%t1
	gen_setcc(X86_CC_E, X86_EDX);										// sete %t1
	gen_lea_32(x86_memory_operand(0, X86_ECX, X86_EDX, 4), REG_T2_ID);	// %t2 = %t0 + %t1*4
	gen_mov_32(x86_memory_operand(xPPC_CR, REG_CPU_ID), X86_ECX);		// mov $xPPC_CR(%cpu),%t0
	gen_shl_32(x86_immediate_operand(5), REG_T2_ID);					// %t2 holds new cr6
	gen_and_32(x86_immediate_operand(0xffffff0f), X86_ECX);				// and $0xffffff0f,%t0
	gen_or_32(X86_ECX, REG_T2_ID);										// or %t0,%t2
	gen_mov_32(REG_T2_ID, x86_memory_operand(xPPC_CR, REG_CPU_ID));		// mov %t0,$xPPC_CR(%cpu)
}

// Generic SSE2 arith
bool powerpc_jit::gen_sse2_arith_2(int mnemo, int vD, int vA, int vB)
{
	gen_movdqa(x86_memory_operand(xPPC_VR(vA), REG_CPU_ID), REG_V0_ID);
	const uint16 insn = jit_info[mnemo]->o.value;
	gen_insn(insn >> 8, insn & 0xff, x86_memory_operand(xPPC_VR(vB), REG_CPU_ID), REG_V0_ID);
	gen_movdqa(REG_V0_ID, x86_memory_operand(xPPC_VR(vD), REG_CPU_ID));
	return true;
}

// Generic SSE2 arith with swapped operands (PANDN)
bool powerpc_jit::gen_sse2_arith_s(int mnemo, int vD, int vA, int vB)
{
	return gen_sse2_arith_2(mnemo, vD, vB, vA);
}

// SSE2 comparison (PCMPEQ, PCMPGT)
bool powerpc_jit::gen_sse2_arith_c(int mnemo, int vD, int vA, int vB, bool Rc)
{
	gen_sse2_arith_2(mnemo, vD, vA, vB);
	if (Rc)
		gen_sse2_record_cr6(REG_V0_ID);
	return true;
}

// vsldoi
bool powerpc_jit::gen_sse2_vsldoi(int mnemo, int vD, int vA, int vB, int SH)
{
	// Optimize out vsldoi vX,vX,vB,0
	if (SH == 0 && vA == vD)
		return true;

	gen_movdqa(x86_memory_operand(xPPC_VR(vA), REG_CPU_ID), REG_V0_ID);
	if (SH) {
		gen_movdqa(x86_memory_operand(xPPC_VR(vB), REG_CPU_ID), REG_V1_ID);
		gen_pshufd(x86_immediate_operand(0x1b), REG_V0_ID, REG_V0_ID);
		gen_pshufd(x86_immediate_operand(0x1b), REG_V1_ID, REG_V1_ID);
		gen_pslldq(x86_immediate_operand(SH), REG_V0_ID);
		gen_psrldq(x86_immediate_operand(16 - SH), REG_V1_ID);
		gen_por(REG_V1_ID, REG_V0_ID);
		gen_pshufd(x86_immediate_operand(0x1b), REG_V0_ID, REG_V0_ID);
	}
	gen_movdqa(REG_V0_ID, x86_memory_operand(xPPC_VR(vD), REG_CPU_ID));
	return true;
}

// vsel
bool powerpc_jit::gen_sse2_vsel(int mnemo, int vD, int vA, int vB, int vC)
{
	// NOTE: simplified into (vB & vC) | (vA & ~vC)
	gen_movdqa(x86_memory_operand(xPPC_VR(vC), REG_CPU_ID), REG_V0_ID);
	gen_movdqa(x86_memory_operand(xPPC_VR(vB), REG_CPU_ID), REG_V1_ID);
	gen_movdqa(x86_memory_operand(xPPC_VR(vA), REG_CPU_ID), REG_V2_ID);
	gen_pand(REG_V0_ID, REG_V1_ID);
	gen_pandn(REG_V2_ID, REG_V0_ID);
	gen_por(REG_V1_ID, REG_V0_ID);
	gen_movdqa(REG_V0_ID, x86_memory_operand(xPPC_VR(vD), REG_CPU_ID));
	return true;
}

/*
 *	Vector splat instructions
 *
 *  Reference: "Optimizing subroutines in assembly language", Agner, table 13.6
 */

void powerpc_jit::gen_sse2_vsplat(int vD, int rValue)
{
	gen_movd_lx(rValue, REG_V0_ID);
	gen_pshufd(x86_immediate_operand(0), REG_V0_ID, REG_V0_ID);
	gen_movdqa(REG_V0_ID, x86_memory_operand(xPPC_VR(vD), REG_CPU_ID));
}

// vspltisb
bool powerpc_jit::gen_sse2_vspltisb(int mnemo, int vD, int SIMM, int unused)
{
	switch (SIMM) {
	case 0:
		gen_pxor(REG_V0_ID, REG_V0_ID);
		goto commit;
	case 1:
		gen_pcmpeqw(REG_V0_ID, REG_V0_ID);
		gen_psrlw(x86_immediate_operand(15), REG_V0_ID);
		gen_packuswb(REG_V0_ID, REG_V0_ID);
		goto commit;
	case 2:
		gen_pcmpeqw(REG_V0_ID, REG_V0_ID);
		gen_psrlw(x86_immediate_operand(15), REG_V0_ID);
		gen_psllw(x86_immediate_operand(1), REG_V0_ID);
		gen_packuswb(REG_V0_ID, REG_V0_ID);
		goto commit;
	case 3:
		gen_pcmpeqw(REG_V0_ID, REG_V0_ID);
		gen_psrlw(x86_immediate_operand(14), REG_V0_ID);
		gen_packuswb(REG_V0_ID, REG_V0_ID);
		goto commit;
	case 4:
		gen_pcmpeqw(REG_V0_ID, REG_V0_ID);
		gen_psrlw(x86_immediate_operand(15), REG_V0_ID);
		gen_psllw(x86_immediate_operand(2), REG_V0_ID);
		gen_packuswb(REG_V0_ID, REG_V0_ID);
		goto commit;
	case -1:
		gen_pcmpeqw(REG_V0_ID, REG_V0_ID);
		goto commit;
	case -2:
		gen_pcmpeqw(REG_V0_ID, REG_V0_ID);
		gen_psllw(x86_immediate_operand(1), REG_V0_ID);
		gen_packsswb(REG_V0_ID, REG_V0_ID);
		goto commit;
	{
	  commit:
		gen_movdqa(REG_V0_ID, x86_memory_operand(xPPC_VR(vD), REG_CPU_ID));
		break;
	}
	default:
		const uint32 value = (uint32)(uint8)SIMM * 0x01010101u;	// unsigned: no int overflow (0.1.50)
		gen_mov_32(x86_immediate_operand(value), REG_T0_ID);
		gen_sse2_vsplat(vD, REG_T0_ID);
		break;
	}
	return true;
}

// vspltish
bool powerpc_jit::gen_sse2_vspltish(int mnemo, int vD, int SIMM, int unused)
{
	switch (SIMM) {
	case 0:
		gen_pxor(REG_V0_ID, REG_V0_ID);
		goto commit;
	case 1:
		gen_pcmpeqw(REG_V0_ID, REG_V0_ID);
		gen_psrlw(x86_immediate_operand(15), REG_V0_ID);
		goto commit;
	case 2:
		gen_pcmpeqw(REG_V0_ID, REG_V0_ID);
		gen_psrlw(x86_immediate_operand(15), REG_V0_ID);
		gen_psllw(x86_immediate_operand(1), REG_V0_ID);
		goto commit;
	case 3:
		gen_pcmpeqw(REG_V0_ID, REG_V0_ID);
		gen_psrlw(x86_immediate_operand(14), REG_V0_ID);
		goto commit;
	case 4:
		gen_pcmpeqw(REG_V0_ID, REG_V0_ID);
		gen_psrlw(x86_immediate_operand(15), REG_V0_ID);
		gen_psllw(x86_immediate_operand(2), REG_V0_ID);
		goto commit;
	case -1:
		gen_pcmpeqw(REG_V0_ID, REG_V0_ID);
		goto commit;
	case -2:
		gen_pcmpeqw(REG_V0_ID, REG_V0_ID);
		gen_psllw(x86_immediate_operand(1), REG_V0_ID);
		goto commit;
	{
	  commit:
		gen_movdqa(REG_V0_ID, x86_memory_operand(xPPC_VR(vD), REG_CPU_ID));
		break;
	}
	default:
		const uint32 value = (uint32)(uint16)SIMM * 0x10001u;	// unsigned: no int overflow (0.1.50)
		gen_mov_32(x86_immediate_operand(value), REG_T0_ID);
		gen_sse2_vsplat(vD, REG_T0_ID);
		break;
	}
	return true;
}

// vspltisw
bool powerpc_jit::gen_sse2_vspltisw(int mnemo, int vD, int SIMM, int unused)
{
	switch (SIMM) {
	case 0:
		gen_pxor(REG_V0_ID, REG_V0_ID);
		goto commit;
	case 1:
		gen_pcmpeqd(REG_V0_ID, REG_V0_ID);
		gen_psrld(x86_immediate_operand(31), REG_V0_ID);
		goto commit;
	case 2:
		gen_pcmpeqd(REG_V0_ID, REG_V0_ID);
		gen_psrld(x86_immediate_operand(31), REG_V0_ID);
		gen_pslld(x86_immediate_operand(1), REG_V0_ID);
		goto commit;
	case 3:
		gen_pcmpeqd(REG_V0_ID, REG_V0_ID);
		gen_psrld(x86_immediate_operand(30), REG_V0_ID);
		goto commit;
	case 4:
		gen_pcmpeqd(REG_V0_ID, REG_V0_ID);
		gen_psrld(x86_immediate_operand(31), REG_V0_ID);
		gen_pslld(x86_immediate_operand(2), REG_V0_ID);
		goto commit;
	case -1:
		gen_pcmpeqd(REG_V0_ID, REG_V0_ID);
		goto commit;
	case -2:
		gen_pcmpeqd(REG_V0_ID, REG_V0_ID);
		gen_pslld(x86_immediate_operand(1), REG_V0_ID);
		goto commit;
	{
	  commit:
		gen_movdqa(REG_V0_ID, x86_memory_operand(xPPC_VR(vD), REG_CPU_ID));
		break;
	}
	default:
		const uint32 value = SIMM;
		gen_mov_32(x86_immediate_operand(value), REG_T0_ID);
		gen_sse2_vsplat(vD, REG_T0_ID);
	}
	return true;
}

// vspltb
bool powerpc_jit::gen_sse2_vspltb(int mnemo, int vD, int UIMM, int vB)
{
	const int N = ev_mixed::byte_element(UIMM & 15);
	gen_mov_zx_8_32(x86_memory_operand(xPPC_VR(vB) + N * 1, REG_CPU_ID), REG_T0_ID);
	gen_imul_32(x86_immediate_operand(0x01010101), REG_T0_ID, REG_T0_ID);
	gen_sse2_vsplat(vD, REG_T0_ID);
	return true;
}

// vsplth
bool powerpc_jit::gen_sse2_vsplth(int mnemo, int vD, int UIMM, int vB)
{
	const int N = ev_mixed::half_element(UIMM & 7);
	gen_mov_zx_16_32(x86_memory_operand(xPPC_VR(vB) + N * 2, REG_CPU_ID), REG_T0_ID);
	gen_imul_32(x86_immediate_operand(0x10001), REG_T0_ID, REG_T0_ID);
	gen_sse2_vsplat(vD, REG_T0_ID);
	return true;
}

// vspltw
bool powerpc_jit::gen_sse2_vspltw(int mnemo, int vD, int UIMM, int vB)
{
	const int N = UIMM & 3;
	gen_mov_32(x86_memory_operand(xPPC_VR(vB) + N * 4, REG_CPU_ID), REG_T0_ID);
	gen_sse2_vsplat(vD, REG_T0_ID);
	return true;
}

/*
 *	SSSE3 optimizations
 */

uintptr powerpc_jit::gen_ssse3_vswap_mask(void)
{
	// We must get the following bytes in memory
	// 0x3 0x2 0x1 0x0 0x7 0x6 0x5 0x4 0xb 0xa 0x9 0x8 0xf 0xe 0xd 0xc
	static uintptr control_mask = 0;
	if (control_mask == 0) {
		static const uint8 value[16] = {
			0x03, 0x02, 0x01, 0x00, 0x07, 0x06, 0x05, 0x04,
			0x0b, 0x0a, 0x09, 0x08, 0x0f, 0x0e, 0x0d, 0x0c
		};
		control_mask = (uintptr)copy_data(value, sizeof(value));
		assert(control_mask <= 0xffffffff);
	}
	return control_mask;
}

// lvx, lvxl
bool powerpc_jit::gen_ssse3_lvx(int mnemo, int vD, int rA, int rB)
{
	gen_mov_32(x86_memory_operand(xPPC_GPR(rB), REG_CPU_ID), REG_T0_ID);
	if (rA != 0)
		gen_add_32(x86_memory_operand(xPPC_GPR(rA), REG_CPU_ID), REG_T0_ID);
	gen_and_32(x86_immediate_operand(-16), REG_T0_ID);

	x86_memory_operand vswapmask(gen_ssse3_vswap_mask(), X86_NOREG);
	gen_pxor(REG_V0_ID, REG_V0_ID);				// a load from where nothing is, passed over, gives 0 (r86)
	gen_movdqa(vm_memory_operand(0, REG_T0_ID), REG_V0_ID);
	gen_insn(X86_INSN_SSE_3P, X86_SSSE3_PSHUFB, vswapmask, REG_V0_ID);
	gen_movdqa(REG_V0_ID, x86_memory_operand(xPPC_VR(vD), REG_CPU_ID));
	return true;
}

// stvx, stvxl
bool powerpc_jit::gen_ssse3_stvx(int mnemo, int vS, int rA, int rB)
{
	gen_mov_32(x86_memory_operand(xPPC_GPR(rB), REG_CPU_ID), REG_T0_ID);
	if (rA != 0)
		gen_add_32(x86_memory_operand(xPPC_GPR(rA), REG_CPU_ID), REG_T0_ID);
	gen_and_32(x86_immediate_operand(-16), REG_T0_ID);

	x86_memory_operand vswapmask(gen_ssse3_vswap_mask(), X86_NOREG);
	gen_movdqa(x86_memory_operand(xPPC_VR(vS), REG_CPU_ID), REG_V0_ID);
	gen_insn(X86_INSN_SSE_3P, X86_SSSE3_PSHUFB, vswapmask, REG_V0_ID);
	gen_movdqa(REG_V0_ID, vm_memory_operand(0, REG_T0_ID));
	return true;
}

// vperm
bool powerpc_jit::gen_ssse3_vperm(int mnemo, int vD, int vA, int vB, int vC)
{
	static uintptr zero_mask = 0;
	if (zero_mask == 0) {
		static const uint8 value[16] = {
			0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80,
			0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80
		};
		zero_mask = (uintptr)copy_data(value, sizeof(value));
		assert(zero_mask <= 0xffffffff);
	}

	static uintptr index_mask = 0;
	if (index_mask == 0) {
		static const uint8 value[16] = {
			0x1f, 0x1f, 0x1f, 0x1f, 0x1f, 0x1f, 0x1f, 0x1f,
			0x1f, 0x1f, 0x1f, 0x1f, 0x1f, 0x1f, 0x1f, 0x1f
		};
		index_mask = (uintptr)copy_data(value, sizeof(value));
		assert(index_mask <= 0xffffffff);
	};

	/*
	 * PROP_IMSB(T) = T.index|most significant bit of T.index (T.bit0 = T.bit3)
	 * --> used to handle one vector at a time
	 *
	 * T.A = PSHUFB(PROP_IMSB(vC & IndexMask), vA);
	 * T.B = PSHUFB(PROP_IMSB(vC & IndexMaxk) ^ ZeroMask, vB);
	 * vD = T.A | T.B
	 */
	x86_memory_operand swap_mask(gen_ssse3_vswap_mask(), X86_NOREG);
	gen_movdqa(x86_memory_operand(xPPC_VR(vC), REG_CPU_ID), REG_V2_ID);
	gen_movdqa(swap_mask, REG_V3_ID);
	gen_movdqa(x86_memory_operand(xPPC_VR(vA), REG_CPU_ID), REG_V0_ID);
	gen_pand(x86_memory_operand(index_mask, X86_NOREG), REG_V2_ID);
	gen_insn(X86_INSN_SSE_3P, X86_SSSE3_PSHUFB, REG_V3_ID, REG_V0_ID);
	gen_insn(X86_INSN_SSE_3P, X86_SSSE3_PSHUFB, REG_V3_ID, REG_V2_ID);
	gen_movdqa(REG_V2_ID, REG_V1_ID);
	gen_psllq(x86_immediate_operand(3), REG_V2_ID);
	gen_pand(x86_memory_operand(zero_mask, X86_NOREG), REG_V2_ID);
	gen_por(REG_V2_ID, REG_V1_ID);
	gen_movdqa(x86_memory_operand(xPPC_VR(vB), REG_CPU_ID), REG_V2_ID);
	gen_insn(X86_INSN_SSE_3P, X86_SSSE3_PSHUFB, REG_V1_ID, REG_V0_ID);
	gen_insn(X86_INSN_SSE_3P, X86_SSSE3_PSHUFB, REG_V3_ID, REG_V2_ID);
	gen_pxor(x86_memory_operand(zero_mask, X86_NOREG), REG_V1_ID);
	gen_insn(X86_INSN_SSE_3P, X86_SSSE3_PSHUFB, REG_V1_ID, REG_V2_ID);
	gen_por(REG_V2_ID, REG_V0_ID);
	gen_insn(X86_INSN_SSE_3P, X86_SSSE3_PSHUFB, REG_V3_ID, REG_V0_ID);
	gen_movdqa(REG_V0_ID, x86_memory_operand(xPPC_VR(vD), REG_CPU_ID));
	return true;
}
#endif

#if defined(__aarch64__)
// NEON splats (PocketShaver). The guest element number becomes a host lane
// by the byte-in-word involution: powerpc_vr.w[i] holds guest word i as a
// host-endian value, so guest byte k is host byte k^3 and guest halfword k
// is host half k^1 (words map identically).
bool powerpc_jit::gen_neon_vsplat(int mnemo, int vD, int uimm, int vB)
{
	gen_load_ad_VD_VR(vD);
	gen_load_ad_V0_VR(vB);
	switch (mnemo) {
	case PPC_I(VSPLTB): gen_op_neon_vsplat_b_im((uimm & 15) ^ 3); break;
	case PPC_I(VSPLTH): gen_op_neon_vsplat_h_im((uimm & 7) ^ 1); break;
	case PPC_I(VSPLTW): gen_op_neon_vsplat_w_im(uimm & 3); break;
	default: return false;
	}
	return true;
}

bool powerpc_jit::gen_neon_vsldoi(int mnemo, int vD, int vA, int vB, int SH)
{
	gen_load_ad_VD_VR(vD);
	gen_load_ad_V0_VR(vA);
	gen_load_ad_V1_VR(vB);
	gen_op_neon_vsldoi_im(SH);
	return true;
}

bool powerpc_jit::gen_neon_vsplatis(int mnemo, int vD, int simm, int unused)
{
	gen_load_ad_VD_VR(vD);
	switch (mnemo) {
	case PPC_I(VSPLTISB): gen_op_neon_vsplatis_b_im(simm); break;
	case PPC_I(VSPLTISH): gen_op_neon_vsplatis_h_im(simm); break;
	case PPC_I(VSPLTISW): gen_op_neon_vsplatis_w_im(simm); break;
	default: return false;
	}
	return true;
}
#endif

#endif //ENABLE_DYNGEN

// arm64 JIT helpers called by generated code (self-guarded: ENABLE_DYNGEN
// and __aarch64__), compiled here so no build file needs a new entry
#include "cpu/jit/arm64/arm64-helpers.cpp"
