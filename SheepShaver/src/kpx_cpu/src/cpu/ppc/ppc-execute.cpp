/*
 *  ppc-execute.cpp - PowerPC semantics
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

#include <stdio.h>
#include <math.h>
#include <time.h>
#include <float.h>
#ifdef __MINGW64__
#include <fenv.h>
#endif
#include "cpu/vm.hpp"
#include "cpu/ppc/ppc-cpu.hpp"
#include "cpu/ppc/ppc-bitfields.hpp"
#include "cpu/ppc/ppc-operands.hpp"
#include "cpu/ppc/ppc-operations.hpp"
#include "cpu/ppc/ppc-execute.hpp"
#include "cpu/ppc/ppc-fp-jit.hpp"

#ifndef SHEEPSHAVER
#include "basic-kernel.hpp"
#endif

#ifdef SHEEPSHAVER
#include "main.h"
#include "prefs.h"
#endif

#if ENABLE_MON
#include "mon.h"
#include "mon_disass.h"
#endif

#define DEBUG 0
#include "debug.h"

/**
 *	Illegal & NOP instructions
 **/

// Skipped illegal instructions, for the profile's crash evidence (0.1.15):
// on a real Mac each one is a crash of the program that ran it
uint32 ppc_illegal_count, ppc_illegal_last_pc, ppc_illegal_last_op;
uint32 ppc_trap_count;						// tw/twi whose condition held (0.1.22)
// The profile's list of places (sheepshaver_glue.cpp); kind 0 illegal, 1 trap
void (*ppc_illegal_hook)(uint32 pc, uint32 opcode, int kind);
// r69: two illegal instructions in a row = a program running through data
// (one alone may be an instruction we do not know: skipped as before). The
// loop then asks the program's owner to stop it, at this block's end
// (check_spcflags): no engine's block is cut short here.
void (*ppc_crash_stop_hook)(void);
static uint32 ppc_illegal_prev_pc = 1;

void powerpc_cpu::execute_illegal(uint32 opcode)
{
	// tw/twi ("trap if": a check, e.g. "pointer not nil") are not in the
	// decode tables and come here. A check that passes does nothing on a
	// G4, and most do: only one that fails stops the program there (0.1.22:
	// before, every one was counted and printed as illegal)
	int kind = 0;
	const uint32 primop = opcode >> 26;
	if (primop == 3 || (primop == 31 && ((opcode >> 1) & 0x3ff) == 4)) {
		const uint32 to = (opcode >> 21) & 0x1f;
		const int32 a = gpr((opcode >> 16) & 0x1f);
		const int32 b = primop == 3 ? (int32)(int16)opcode : (int32)gpr((opcode >> 11) & 0x1f);
		if (!(((to & 0x10) && a < b) || ((to & 0x08) && a > b) || ((to & 0x04) && a == b)
			  || ((to & 0x02) && (uint32)a < (uint32)b) || ((to & 0x01) && (uint32)a > (uint32)b))) {
			increment_pc(4);
			return;
		}
		kind = 1;
		ppc_trap_count++;
	} else
		ppc_illegal_count++;
	static uint32 printed;					// a program running wild can print millions
	if (printed < 20 && ++printed)
		fprintf(stderr, "%s at %08x, opcode = %08x\n", kind ? "Trap (tw/twi) taken" : "Illegal instruction", pc(), opcode);
	ppc_illegal_last_pc = pc();
	ppc_illegal_last_op = opcode;
	if (ppc_illegal_hook)
		ppc_illegal_hook(pc(), opcode, kind);

#ifdef SHEEPSHAVER
	if (PrefsFindBool("ignoreillegal")) {
		if (kind == 0) {
			if (pc() == ppc_illegal_prev_pc + 4 && ppc_crash_stop_hook)
				spcflags().set(SPCFLAG_CPU_CRASH_STOP);
			ppc_illegal_prev_pc = pc();
		}
		increment_pc(4);
		return;
	}
#endif

#if ENABLE_MON
	disass_ppc(stdout, pc(), opcode);

	// Start up mon in real-mode
	const char *arg[4] = {"mon", "-m", "-r", NULL};
	mon(3, arg);
#endif
	abort();
}

void powerpc_cpu::execute_nop(uint32 opcode)
{
	increment_pc(4);
}

/**
 *  Floating-point rounding modes conversion
 **/

static inline int ppc_to_native_rounding_mode(int round)
{
	switch (round) {
	case 0: return FE_TONEAREST;
	case 1: return FE_TOWARDZERO;
	case 2: return FE_UPWARD;
	case 3: return FE_DOWNWARD;
	}
	return FE_TONEAREST;
}

/**
 *	Helper class to compute the overflow/carry condition
 *
 *		OP		Operation to perform
 */

template< class OP >
struct op_carry {
	static inline bool apply(uint32, uint32, uint32) {
		return false;
	}
};

template<>
struct op_carry<op_add> {
	static inline bool apply(uint32 a, uint32 b, uint32 c) {
		// TODO: use 32-bit arithmetic
		uint64 carry = (uint64)a + (uint64)b + (uint64)c;
		return (carry >> 32) != 0;
	}
};

template< class OP >
struct op_overflow {
	static inline bool apply(uint32, uint32, uint32) {
		return false;
	}
};

template<>
struct op_overflow<op_neg> {
	static inline bool apply(uint32 a, uint32, uint32) {
		return a == 0x80000000;
	};
};

template<>
struct op_overflow<op_add> {
	static inline bool apply(uint32 a, uint32 b, uint32 c) {
		// TODO: use 32-bit arithmetic
		int64 overflow = (int64)(int32)a + (int64)(int32)b + (int64)(int32)c;
		return (((uint64)overflow) >> 63) ^ (((uint32)overflow) >> 31);
	}
};

/**
 *	Perform an addition/subtraction
 *
 *		RA		Input operand register, possibly 0
 *		RB		Input operand either register or immediate
 *		RC		Input carry
 *		CA		Predicate to compute the carry out of the operation
 *		OE		Predicate to compute the overflow flag
 *		Rc		Predicate to record CR0
 **/

template< class RA, class RB, class RC, class CA, class OE, class Rc >
void powerpc_cpu::execute_addition(uint32 opcode)
{
	const uint32 a = RA::get(this, opcode);
	const uint32 b = RB::get(this, opcode);
	const uint32 c = RC::get(this, opcode);
	uint32 d = a + b + c;

	// Set XER (CA) if instruction affects carry bit
	if (CA::test(opcode))
		xer().set_ca(op_carry<op_add>::apply(a, b, c));

	// Set XER (OV, SO) if instruction has OE set
	if (OE::test(opcode))
		xer().set_ov(op_overflow<op_add>::apply(a, b, c));

	// Set CR0 (LT, GT, EQ, SO) if instruction has Rc set
	if (Rc::test(opcode))
		record_cr0((int32)d);

	// Commit result to output operand
	operand_RD::set(this, opcode, d);

	increment_pc(4);
}

/**
 *	Generic arithmetic instruction
 *
 *		OP		Operation to perform
 *		RD		Output register
 *		RA		Input operand register
 *		RB		Input operand register or immediate (optional: operand_NONE)
 *		RC		Input operand register or immediate (optional: operand_NONE)
 *		OE		Predicate to compute overflow flag
 *		Rc		Predicate to record CR0
 **/

template< class OP, class RD, class RA, class RB, class RC, class OE, class Rc >
void powerpc_cpu::execute_generic_arith(uint32 opcode)
{
	const uint32 a = RA::get(this, opcode);
	const uint32 b = RB::get(this, opcode);
	const uint32 c = RC::get(this, opcode);

	uint32 d = op_apply<uint32, OP, RA, RB, RC>::apply(a, b, c);

	// Set XER (OV, SO) if instruction has OE set
	if (OE::test(opcode))
		xer().set_ov(op_overflow<OP>::apply(a, b, c));

	// Set CR0 (LT, GT, EQ, SO) if instruction has Rc set
	if (Rc::test(opcode))
		record_cr0((int32)d);

	// commit result to output operand
	RD::set(this, opcode, d);

	increment_pc(4);
}

/**
 *	Rotate Left Word Immediate then Mask Insert
 *
 *		SH		Shift count
 *		MA		Mask value
 *		Rc		Predicate to record CR0
 **/

template< class SH, class MA, class Rc >
void powerpc_cpu::execute_rlwimi(uint32 opcode)
{
	const uint32 n = SH::get(this, opcode);
	const uint32 m = MA::get(this, opcode);
	const uint32 rs = operand_RS::get(this, opcode);
	const uint32 ra = operand_RA::get(this, opcode);
	uint32 d = op_ppc_rlwimi::apply(rs, n, m, ra);

	// Set CR0 (LT, GT, EQ, SO) if instruction has Rc set
	if (Rc::test(opcode))
		record_cr0((int32)d);

	// Commit result to output operand
	operand_RA::set(this, opcode, d);

	increment_pc(4);
}

/**
 *	Shift instructions
 *
 *		OP		Operation to perform
 *		RD		Output operand
 *		RA		Source operand
 *		SH		Shift count
 *		SO		Shift operation
 *		CA		Predicate to compute carry bit
 *		Rc		Predicate to record CR0
 **/

template< class OP >
struct invalid_shift {
	static inline uint32 value(uint32) {
		return 0;
	}
};

template<>
struct invalid_shift<op_shra> {
	static inline uint32 value(uint32 r) {
		return 0 - (r >> 31);
	}
};

template< class OP, class RD, class RA, class SH, class SO, class CA, class Rc >
void powerpc_cpu::execute_shift(uint32 opcode)
{
	const uint32 n = SO::apply(SH::get(this, opcode));
	const uint32 r = RA::get(this, opcode);
	uint32 d;

	// Shift operation is valid only if rB[26] = 0
	if (n & 0x20) {
		d = invalid_shift<OP>::value(r);
		if (CA::test(opcode))
			xer().set_ca(d >> 31);
	}
	else {
		d = OP::apply(r, n);
		if (CA::test(opcode)) {
			const uint32 ca = (r & 0x80000000) && (r & ~(0xffffffff << n));
			xer().set_ca(ca);
		}
	}

	// Set CR0 (LT, GT, EQ, SO) if instruction has Rc set
	if (Rc::test(opcode))
		record_cr0((int32)d);

	// Commit result to output operand
	RD::set(this, opcode, d);

	increment_pc(4);
}

/**
 *	Branch conditional instructions
 *
 *		PC		Input program counter (PC, LR, CTR)
 *		BO		BO operand
 *		DP		Displacement operand
 *		AA		Predicate for absolute address
 *		LK		Predicate to record NPC into link register
 **/

template< class PC, class BO, class DP, class AA, class LK >
void powerpc_cpu::execute_branch(uint32 opcode)
{
	const int bo = BO::get(this, opcode);
	bool ctr_ok = true;
	bool cond_ok = true;

	if (BO_CONDITIONAL_BRANCH(bo)) {
		cond_ok = cr().test(BI_field::extract(opcode));
		if (!BO_BRANCH_IF_TRUE(bo))
			cond_ok = !cond_ok;
	}

	if (BO_DECREMENT_CTR(bo)) {
		ctr_ok = (ctr() -= 1) == 0;
		if (!BO_BRANCH_IF_CTR_ZERO(bo))
			ctr_ok = !ctr_ok;
	}

	const uint32 npc = pc() + 4;
	if (ctr_ok && cond_ok)
		pc() = ((AA::test(opcode) ? 0 : PC::get(this, opcode)) + DP::get(this, opcode)) & -4;
	else
		pc() = npc;

	if (LK::test(opcode))
		lr() = npc;
}

/**
 *	Compare instructions
 *
 *		RB		Second operand (GPR, SIMM, UIMM)
 *		CT		Type of variables to be compared (uint32, int32)
 **/

template< class RB, typename CT >
void powerpc_cpu::execute_compare(uint32 opcode)
{
	const uint32 a = operand_RA::get(this, opcode);
	const uint32 b = RB::get(this, opcode);
	const uint32 crfd = crfD_field::extract(opcode);
	record_cr(crfd, (CT)a < (CT)b ? -1 : ((CT)a > (CT)b ? +1 : 0));
	increment_pc(4);
}

/**
 *	Operations on condition register
 *
 *		OP		Operation to perform
 **/

template< class OP >
void powerpc_cpu::execute_cr_op(uint32 opcode)
{
	const uint32 crbA = crbA_field::extract(opcode);
	uint32 a = (cr().get() >> (31 - crbA)) & 1;
	const uint32 crbB = crbB_field::extract(opcode);
	uint32 b = (cr().get() >> (31 - crbB)) & 1;
	const uint32 crbD = crbD_field::extract(opcode);
	uint32 d = OP::apply(a, b) & 1;
	cr().set((cr().get() & ~(1 << (31 - crbD))) | (d << (31 - crbD)));
	increment_pc(4);
}

/**
 *	Divide instructions
 *
 *		SB		Signed division
 *		OE		Predicate to compute overflow
 *		Rc		Predicate to record CR0
 **/

template< bool SB, class OE, class Rc >
void powerpc_cpu::execute_divide(uint32 opcode)
{
	const uint32 a = operand_RA::get(this, opcode);
	const uint32 b = operand_RB::get(this, opcode);
	uint32 d;

	// Specialize divide semantic action
	if (OE::test(opcode))
		d = do_execute_divide<SB, true>(a, b);
	else
		d = do_execute_divide<SB, false>(a, b);

	// Set CR0 (LT, GT, EQ, SO) if instruction has Rc set
	if (Rc::test(opcode))
		record_cr0((int32)d);

	// Commit result to output operand
	operand_RD::set(this, opcode, d);

	increment_pc(4);
}

/**
 *	Multiply instructions
 *
 *		HI		Predicate for multiply high word
 *		SB		Predicate for signed operation
 *		OE		Predicate to compute overflow
 *		Rc		Predicate to record CR0
 **/

template< bool HI, bool SB, class OE, class Rc >
void powerpc_cpu::execute_multiply(uint32 opcode)
{
	const uint32 a = operand_RA::get(this, opcode);
	const uint32 b = operand_RB::get(this, opcode);
	uint64 d = SB ? (int64)(int32)a * (int64)(int32)b : (uint64)a * (uint64)b;

	// Overflow if the product cannot be represented in 32 bits
	if (OE::test(opcode)) {
		xer().set_ov((d & UVAL64(0xffffffff80000000)) != 0 &&
					 (d & UVAL64(0xffffffff80000000)) != UVAL64(0xffffffff80000000));
	}

	// Only keep high word if multiply high instruction
	if (HI)
		d >>= 32;

	// Set CR0 (LT, GT, EQ, SO) if instruction has Rc set
	if (Rc::test(opcode))
		record_cr0((uint32)d);

	// Commit result to output operand
	operand_RD::set(this, opcode, (uint32)d);

	increment_pc(4);
}

/**
 *  Record FPSCR
 *
 *		Update FP exception bits
 **/

void powerpc_cpu::record_fpscr(int exceptions)
{
#if PPC_ENABLE_FPU_EXCEPTIONS
	// Reset non-sticky bits
	fpscr() &= ~(FPSCR_VX_field::mask() | FPSCR_FEX_field::mask());

	// Always update FX if any exception bit was set
	if (exceptions)
		fpscr() |= FPSCR_FX_field::mask() | exceptions;

	// Always update VX
	if (fpscr() & (FPSCR_VXSNAN_field::mask() | FPSCR_VXISI_field::mask() |
				   FPSCR_VXISI_field::mask() | FPSCR_VXIDI_field::mask() |
				   FPSCR_VXZDZ_field::mask() | FPSCR_VXIMZ_field::mask() |
				   FPSCR_VXVC_field::mask() | FPSCR_VXSOFT_field::mask() |
				   FPSCR_VXSQRT_field::mask() | FPSCR_VXCVI_field::mask()))
		fpscr() |= FPSCR_VX_field::mask();

	// Always update FEX
	if (((fpscr() & FPSCR_VX_field::mask()) && (fpscr() & FPSCR_VE_field::mask())) ||
		((fpscr() & FPSCR_OX_field::mask()) && (fpscr() & FPSCR_OE_field::mask())) ||
		((fpscr() & FPSCR_UX_field::mask()) && (fpscr() & FPSCR_UE_field::mask())) ||
		((fpscr() & FPSCR_ZX_field::mask()) && (fpscr() & FPSCR_ZE_field::mask())) ||
		((fpscr() & FPSCR_XX_field::mask()) && (fpscr() & FPSCR_XE_field::mask())))
		fpscr() |= FPSCR_FEX_field::mask();
#endif
}

// VX = OR of the VX* bits, FEX = any enabled exception. Called after the
// instructions that write FPSCR directly (mtfsf, mtfsfi, mtfsb0/1), so mffs
// and CR1 read what a G4 shows even without FP exception emulation.
void powerpc_cpu::update_fpscr_summary()
{
	uint32 f = fpscr() & ~(FPSCR_VX_field::mask() | FPSCR_FEX_field::mask());
	if (f & 0x01f80700)
		f |= FPSCR_VX_field::mask();
	if ((f >> 25) & (f >> 3) & 0x1f)	// VX,OX,UX,ZX,XX against VE,OE,UE,ZE,XE
		f |= FPSCR_FEX_field::mask();
	fpscr() = f;
}

/**
 *	Floating-point arithmetic
 *
 *		FP		Floating Point type
 *		OP		Operation to perform
 *		RD		Output register
 *		RA		Input operand
 *		RB		Input operand (optional)
 *		RC		Input operand (optional)
 *		Rc		Predicate to record CR1
 *		FPSCR	Predicate to compute FPSCR bits
 **/

// PowerPC NaN rule (Book I; the G4 follows it): a NaN result is the first
// NaN among frA, frB, frC, made quiet, else the default QNaN 7ff8000000000000.
// Hosts differ (x86 takes its first source and makes a negative default NaN,
// arm64 takes signaling NaNs first, compilers swap a+b): the NaN is rebuilt.
template< class T > struct fp_rank { static const int value = 3; };
template<> struct fp_rank<operand_fp_RA> { static const int value = 0; };
template<> struct fp_rank<operand_fp_RB> { static const int value = 1; };
template<> struct fp_rank<operand_fp_RC> { static const int value = 2; };

template< class RA, class RB, class RC >
static double fp_nan_result(double a, double b, double c)
{
	union { double d; uint64 i; } u;
	for (int k = 0; k < 3; k++) {
		u.d = fp_rank<RA>::value == k ? a : fp_rank<RB>::value == k ? b : c;
		if ((fp_rank<RA>::value == k || fp_rank<RB>::value == k || fp_rank<RC>::value == k) && mathlib_isnan(u.d)) {
			u.i |= UVAL64(0x0008000000000000);
			return u.d;
		}
	}
	u.i = UVAL64(0x7ff8000000000000);
	return u.d;
}

/**
 *	A5: FPSCR exception bits like the G4, the same on every host
 *
 *	Sticky bits (OX UX ZX XX, VX*) are found at once, but only on a slow path:
 *	XX still clear, or a result that is not a plain normal number (NaN, inf,
 *	0, tiny, huge). Usual case, XX already set and a normal result: free.
 *	FR and FI belong to the last instruction only: a record of it is kept and
 *	they are computed when FPSCR is read or written (mffs, mcrfs, mtfs*).
 *	Host flags give XX, OX, ZX (IEEE-exact on x86 and arm64; the operation
 *	is redone between clear and test); UX is ours: hosts detect tininess
 *	differently (x86 after rounding, arm64 before), the G4 before rounding.
 **/

#define FPX_FX		FPSCR_FX_field::mask()
#define FPX_OX		FPSCR_OX_field::mask()
#define FPX_UX		FPSCR_UX_field::mask()
#define FPX_ZX		FPSCR_ZX_field::mask()
#define FPX_XX		FPSCR_XX_field::mask()
#define FPX_FR		FPSCR_FR_field::mask()
#define FPX_FI		FPSCR_FI_field::mask()
#define FPX_VXSNAN	FPSCR_VXSNAN_field::mask()
#define FPX_VXSQRT	FPSCR_VXSQRT_field::mask()
#define FPX_VXCVI	FPSCR_VXCVI_field::mask()
#define FPX_VXVC	FPSCR_VXVC_field::mask()
#define FPX_RESERVED 0x00000800		// bit 20: always 0 on the G4

#if defined(__GNUC__)
#define FP_NOINLINE __attribute__((noinline))
#else
#define FP_NOINLINE
#endif

// Single-precision fused forms and the estimates: their invalid/ZX conditions
template<> struct fp_exception_condition<op_fmadds> : fp_fma_exception_condition<double, false> { };
template<> struct fp_exception_condition<op_fmsubs> : fp_fma_exception_condition<double, true> { };
template<> struct fp_exception_condition<op_fnmadds> : fp_fma_exception_condition<double, false> { };
template<> struct fp_exception_condition<op_fnmsubs> : fp_fma_exception_condition<double, true> { };
template<> struct fp_exception_condition<op_fres_scalar> {
	static inline uint32 apply(double b) {
		return (is_SNaN(b) ? FPX_VXSNAN : 0) | (b == 0 ? FPX_ZX : 0);
	}
};
template<> struct fp_exception_condition<op_frsqrte_scalar> {
	static inline uint32 apply(double b) {
		return (is_SNaN(b) ? FPX_VXSNAN : 0) | (b < 0 ? FPX_VXSQRT : 0) | (b == 0 ? FPX_ZX : 0);
	}
};

template< class FP > struct fp_lim;
template<> struct fp_lim<double> {
	static const bool single = false;
	static double min_normal() { return DBL_MIN; } static double max() { return DBL_MAX; }
};
template<> struct fp_lim<float> {
	static const bool single = true;
	static double min_normal() { return FLT_MIN; } static double max() { return FLT_MAX; }
};

// Precision whose limits decide tiny/huge for the flags: FP, except the two
// single-precision forms computed as double (rounded to single inside)
template< class OP, class FP > struct fp_flag_lim : fp_lim<FP> { };
template< class FP > struct fp_flag_lim<op_fnmadds, FP> : fp_lim<float> { };
template< class FP > struct fp_flag_lim<op_fnmsubs, FP> : fp_lim<float> { };

// FR on overflow to infinity: the G4 sets it when the significand was rounded
// up, as if the exponent had no limit (rounding first, then inf). Found by
// redoing the operation on operands scaled by powers of 2 (exact), which
// needs the kind of operation. fres: never (its estimate has no extra bits).
enum { FPK_OTHER, FPK_ADD, FPK_MUL, FPK_DIV, FPK_FMA };
template< class OP > struct fp_kind { static const int value = FPK_OTHER; };
template<> struct fp_kind<op_fadd> { static const int value = FPK_ADD; };
template<> struct fp_kind<op_fsub> { static const int value = FPK_ADD; };
template<> struct fp_kind<op_fmul> { static const int value = FPK_MUL; };
template<> struct fp_kind<op_fdiv> { static const int value = FPK_DIV; };
template<> struct fp_kind<op_fmadd> { static const int value = FPK_FMA; };
template<> struct fp_kind<op_fmsub> { static const int value = FPK_FMA; };
template<> struct fp_kind<op_fnmadd> { static const int value = FPK_FMA; };
template<> struct fp_kind<op_fnmsub> { static const int value = FPK_FMA; };
template<> struct fp_kind<op_fmadds> { static const int value = FPK_FMA; };
template<> struct fp_kind<op_fmsubs> { static const int value = FPK_FMA; };
template<> struct fp_kind<op_fnmadds> { static const int value = FPK_FMA; };
template<> struct fp_kind<op_fnmsubs> { static const int value = FPK_FMA; };

// x * 2^e. One that becomes too small to count stays a tiny number, not 0: the
// exact sum still lies beside the other operand (r80: 2^900 - 2^-900 in single
// precision lost its FR; found by the common engine's test, tools/kprobe)
static double fp_scaled(double x, int e)
{
	const double tiny = ldexp(1.0, -300), y = ldexp(x, e);
	return x != 0 && fabs(y) < tiny ? copysign(tiny, x) : y;
}

// Operands scaled so the result is about 1: same significand, no overflow
static void fp_unbound(int kind, double &a, double &b, double &c)
{
	int ea, eb, ec, S;
	double ma, mb;
	switch (kind) {
	case FPK_MUL: case FPK_DIV:					// x*y, x/y
		a = frexp(a, &ea); b = frexp(b, &eb);
		break;
	case FPK_ADD:								// x+y, x-y: one common scale
		frexp(a, &ea); frexp(b, &eb); S = ea > eb ? ea : eb;
		a = fp_scaled(a, -S); b = fp_scaled(b, -S);
		break;
	case FPK_FMA:								// x*y+z family: product and z alike
		ma = frexp(a, &ea); mb = frexp(b, &eb); frexp(c, &ec);
		S = (ea + eb > ec && a != 0 && b != 0) || c == 0 ? ea + eb : ec;
		a = ma; b = fp_scaled(mb, ea + eb - S); c = fp_scaled(c, -S);
		break;
	}
}

// Single-precision arithmetic (fadds ... fnmsubs): ONE rounding of the exact
// result to single, like the G4, whatever the operands (a double operand that
// is no single value is "undefined" in Book I; the G4 uses all its bits).
// The double result r, rounded again to single, is the same except when r
// lies exactly half-way between two singles (round to nearest) or is tiny:
// then the exact value is rebuilt with integers (fp_single_exact).
enum { FSK_NONE, FSK_ADD, FSK_SUB, FSK_MUL, FSK_DIV, FSK_FMA, FSK_FMS, FSK_RSP, FSK_RES };
template< class OP > struct fp_single_kind { static const int value = FSK_NONE; static const bool negate = false; };
template<> struct fp_single_kind<op_fadd> { static const int value = FSK_ADD; static const bool negate = false; };
template<> struct fp_single_kind<op_fsub> { static const int value = FSK_SUB; static const bool negate = false; };
template<> struct fp_single_kind<op_fmul> { static const int value = FSK_MUL; static const bool negate = false; };
template<> struct fp_single_kind<op_fdiv> { static const int value = FSK_DIV; static const bool negate = false; };
template<> struct fp_single_kind<op_fmadds> { static const int value = FSK_FMA; static const bool negate = false; };
template<> struct fp_single_kind<op_fmsubs> { static const int value = FSK_FMS; static const bool negate = false; };
template<> struct fp_single_kind<op_fnmadds> { static const int value = FSK_FMA; static const bool negate = true; };
template<> struct fp_single_kind<op_fnmsubs> { static const int value = FSK_FMS; static const bool negate = true; };

static double fp_single_exact(int kind, double x, double y, double z, double r);

static inline bool fp_single_hazard(double r)
{
	union { double d; uint64 i; } u; u.d = r;
	const int e = (int)((u.i >> 52) & 0x7ff);
	if (e >= 897)						// single normal range and above
		return e != 0x7ff && (u.i & 0x1fffffff) == 0x10000000;
	return (u.i << 1) != 0;				// tiny, not zero (rare)
}

// The double result r of OP -> the result in precision FP (as a double)
template< class FP, class OP >
static inline double fp_finish(double x, double y, double z, double r)
{
	typedef fp_single_kind<OP> K;
	if (K::value == FSK_NONE || !fp_flag_lim<OP, FP>::single)
		return (double)(FP)r;
	if (fp_single_hazard(r))
		r = fp_single_exact(K::value, x, y, z, r);
	r = (double)(float)r;
	return K::negate ? fp_negate_unless_nan(r) : r;
}

// The operation again, in the current host rounding mode, rounded to FP
typedef double (*fp_eval_t)(double, double, double);
template< class FP, class OP, class RA, class RB, class RC >
static FP_NOINLINE double fp_eval(double a, double b, double c)
{
	return (double)(FP)fp_finish<FP, OP>(a, b, c, op_apply<double, OP, RA, RB, RC>::apply(a, b, c));
}

// Same operation rounded down and up: lo == hi <=> exact
static void fp_bracket(fp_eval_t f, double a, double b, double c, double &lo, double &hi)
{
	fp_eval_t volatile g = f;			// calls stay after each fesetround
	const int m = fegetround();
	fesetround(FE_DOWNWARD);	lo = g(a, b, c);
	fesetround(FE_UPWARD);		hi = g(a, b, c);
	fesetround(m);
}

// Host FPU flags, read directly (fenv calls cost ~270 ns on x86 glibc: an
// exact-only FP loop, XX never set, ran 30x slower). Nothing else uses the
// host flags, so they are cleared without being saved. x86: SSE MXCSR, and
// for fused multiply-add the x87 status word too (glibc's software fma, on
// hosts without FMA3 such as the Mac Pro 2013, may raise flags there).
#if (defined(__x86_64__) || defined(__i386__)) && defined(__SSE2__) && defined(__GNUC__)
#include <xmmintrin.h>
enum { FPH_DIVBYZERO = 0x04, FPH_OVERFLOW = 0x08, FPH_INEXACT = 0x20 };
static inline void fph_clear(bool x87)
{
	_mm_setcsr(_mm_getcsr() & ~0x3f);
	if (x87) __asm__ volatile("fnclex");
}
static inline int fph_test(bool x87)
{
	uint16 sw = 0;
	if (x87) __asm__ volatile("fnstsw %0" : "=am"(sw));
	return (int)((_mm_getcsr() | sw) & 0x3f);
}
#elif defined(__aarch64__) && defined(__GNUC__)
enum { FPH_DIVBYZERO = 0x02, FPH_OVERFLOW = 0x04, FPH_INEXACT = 0x10 };
static inline void fph_clear(bool) { __asm__ volatile("msr fpsr, %0" : : "r"((uint64)0)); }
static inline int fph_test(bool) { uint64 v; __asm__ volatile("mrs %0, fpsr" : "=r"(v)); return (int)v; }
#else
enum { FPH_DIVBYZERO = FE_DIVBYZERO, FPH_OVERFLOW = FE_OVERFLOW, FPH_INEXACT = FE_INEXACT };
static inline void fph_clear(bool) { feclearexcept(FE_ALL_EXCEPT); }
static inline int fph_test(bool) { return fetestexcept(FE_ALL_EXCEPT); }
#endif

// Sticky XX OX ZX UX of one operation (slow path); LIM: fp_lim<float/double>,
// X87: fused multiply-add (may run as glibc software code on x86)
template< class LIM, bool X87 >
static uint32 fp_ieee_flags(fp_eval_t f, double a, double b, double c, double r)
{
	fp_eval_t volatile g = f;
	fph_clear(X87);
	volatile double rr = g(a, b, c); (void)rr;
	const int raised = fph_test(X87);

	uint32 x = 0;
	if (raised & FPH_OVERFLOW) x |= FPX_OX;
	if (raised & FPH_DIVBYZERO) x |= FPX_ZX;
	if (raised & FPH_INEXACT) {
		x |= FPX_XX;
		// UX (UE=0): tiny before rounding and inexact
		if (!(raised & FPH_OVERFLOW) && fabs(r) <= LIM::min_normal()) {
			double lo, hi;
			fp_bracket(f, a, b, c, lo, hi);
			if (fmax(fabs(lo), fabs(hi)) <= LIM::min_normal())
				x |= FPX_UX;
		}
	}
	return x;
}

// fpu-to-fpu: XX still clear and a plain result (no NaN, inf, 0, tiny, huge),
// so XX is the only bit that can be raised. Exact or not is then decided with
// integers on the significands: no host flags to clear and read, no second
// run of the operation (an exact-only FP loop ran 9x slower than without
// flags). Same answer on every host. |x| = m * 2^e with m odd (x != 0).
#if defined(__GNUC__) && defined(__SIZEOF_INT128__)
struct fp_parts { uint64 m; int e; int s; };
static inline fp_parts fp_split(double x)
{
	union { double d; uint64 u; } v;
	v.d = x;
	fp_parts p;
	const int ex = (int)((v.u >> 52) & 0x7ff);
	p.m = v.u & UVAL64(0x000fffffffffffff);
	p.e = ex ? ex - 1075 : -1074;
	if (ex)
		p.m |= UVAL64(0x0010000000000000);
	const int tz = __builtin_ctzll(p.m);
	p.m >>= tz;
	p.e += tz;
	p.s = (int)(v.u >> 63);
	return p;
}
static inline int fp_bitlen(uint64 m) { return 64 - __builtin_clzll(m); }

// a + b fits in 53 bits? (subtraction: b negated by the caller)
static inline bool fp_exact_add(double a, double b)
{
	if (a == 0 || b == 0)
		return true;
	fp_parts p = fp_split(a), q = fp_split(b);
	if (p.e < q.e) { const fp_parts t = p; p = q; q = t; }
	const int sh = p.e - q.e;
	if (sh > 53)						// odd low part 54+ bits below the high part
		return false;
	typedef unsigned __int128 u128;
	const u128 A = (u128)p.m << sh, B = q.m;
	u128 S = p.s == q.s ? A + B : (A > B ? A - B : B - A);
	if (S == 0)
		return true;
	const uint64 lo = (uint64)S;
	S >>= lo ? __builtin_ctzll(lo) : 64 + __builtin_ctzll((uint64)(S >> 64));
	return (S >> 53) == 0;
}

// a * b: odd significands of bit lengths la, lb give la+lb-1 or la+lb bits
static inline bool fp_exact_mul(double a, double b)
{
	if (a == 0 || b == 0)
		return true;
	const fp_parts p = fp_split(a), q = fp_split(b);
	const int n = fp_bitlen(p.m) + fp_bitlen(q.m);
	return n <= 53 || (n == 54 && fp_bitlen(p.m * q.m) <= 53);
}

// a / b: exact iff the odd significand of b divides that of a
static inline bool fp_exact_div(double a, double b)
{
	if (a == 0)
		return true;
	const fp_parts p = fp_split(a), q = fp_split(b);
	return q.m == 1 || p.m % q.m == 0;
}

// Exact single results (see fp_finish). Value (-1)^s * (m + d) * 2^e with
// 0 <= d < 1, d > 0 iff st -> the double next to it toward zero, last bit
// set if anything was dropped ("round to odd"): rounding that once more to
// single gives the single rounding of the exact value in every rounding
// mode (53 >= 24 + 2 bits). Integers only: no host flags, same on every host.
// Outside the double range: +-DBL_MAX (overflows as a single too) or
// +-2^-1000 (rounds like any value far below the smallest single denormal).
typedef unsigned __int128 fp_u128;
static inline int fp_bitlen128(fp_u128 x)
{
	const uint64 hi = (uint64)(x >> 64);
	return hi ? 128 - __builtin_clzll(hi) : fp_bitlen((uint64)x);
}
static double fp_odd(int s, fp_u128 m, int e, bool st)	// m != 0; st only with 55+ bits
{
	const int n = fp_bitlen128(m);
	if (n > 53) {
		const int k = n - 53;
		st |= (m & (((fp_u128)1 << k) - 1)) != 0;
		m >>= k; e += k;
	} else {
		m <<= 53 - n; e -= 53 - n;
	}
	if (st) m |= 1;
	const int t = e + 52;					// exponent of the leading bit
	uint64 u;
	if (t > 1023) u = UVAL64(0x7fefffffffffffff);
	else if (t < -1022) u = (uint64)(1023 - 1000) << 52;
	else u = ((uint64)(t + 1023) << 52) | ((uint64)m & UVAL64(0x000fffffffffffff));
	union { uint64 i; double d; } v; v.i = u | ((uint64)s << 63);
	return v.d;
}

// (-1)^s1 * m1 * 2^e1 + (-1)^s2 * m2 * 2^e2, m < 2^107, round to odd
static double fp_odd_sum(int s1, fp_u128 m1, int e1, int s2, fp_u128 m2, int e2, double r)
{
	if (e2 + fp_bitlen128(m2) > e1 + fp_bitlen128(m1)) {	// term 1: the higher top bit
		const int ts = s1; s1 = s2; s2 = ts;
		const fp_u128 tm = m1; m1 = m2; m2 = tm;
		const int te = e1; e1 = e2; e2 = te;
	}
	const int k = 126 - fp_bitlen128(m1);			// its top bit to bit 125
	m1 <<= k; e1 -= k;
	bool st = false;
	const int d = e2 - e1;
	if (d >= 0) m2 <<= d;					// top of term 2 <= bit 125
	else if (d <= -127) { st = true; m2 = 0; }		// far below: sticky only
	else { st = (m2 & (((fp_u128)1 << -d) - 1)) != 0; m2 >>= -d; }
	fp_u128 R; int s = s1;
	if (s1 == s2) R = m1 + m2;
	else if (m1 >= m2) R = m1 - m2 - (st ? 1 : 0);		// (with st, m2 < 2^125 <= m1)
	else { R = m2 - m1; s = s2; }
	if (R == 0) return r;					// exact zero: r already right
	return fp_odd(s, R, e1, st);
}

static double fp_single_exact(int kind, double x, double y, double z, double r)
{
	if (!(isfinite(x) && isfinite(y) && isfinite(z)))
		return r;
	fp_parts p, q, w;
	switch (kind) {
	case FSK_ADD: case FSK_SUB:
		if (kind == FSK_SUB) y = -y;
		if (fp_exact_add(x, y)) return r;			// r is the exact value
		p = fp_split(x); q = fp_split(y);
		return fp_odd_sum(p.s, p.m, p.e, q.s, q.m, q.e, r);
	case FSK_MUL:
		if (fp_exact_mul(x, y)) return r;
		p = fp_split(x); q = fp_split(y);
		return fp_odd(p.s ^ q.s, (fp_u128)p.m * q.m, p.e + q.e, false);
	case FSK_DIV: {
		if (y == 0 || fp_exact_div(x, y)) return r;
		p = fp_split(x); q = fp_split(y);
		const int k = 127 - fp_bitlen(p.m);			// quotient of 74+ bits
		const fp_u128 n = (fp_u128)p.m << k;
		return fp_odd(p.s ^ q.s, n / q.m, p.e - k - q.e, (n % q.m) != 0);
	}
	case FSK_FMA: case FSK_FMS:
		if (kind == FSK_FMS) z = -z;
		if (x == 0 || y == 0) return z == 0 ? r : z;		// exact value: z
		p = fp_split(x); q = fp_split(y);
		if (z == 0) return fp_odd(p.s ^ q.s, (fp_u128)p.m * q.m, p.e + q.e, false);
		w = fp_split(z);
		return fp_odd_sum(p.s ^ q.s, (fp_u128)p.m * q.m, p.e + q.e, w.s, w.m, w.e, r);
	}
	return r;
}

template< class OP > struct fp_exact_test { static const bool known = false; static bool apply(double, double) { return false; } };
template<> struct fp_exact_test<op_fadd> { static const bool known = true; static bool apply(double a, double b) { return fp_exact_add(a, b); } };
template<> struct fp_exact_test<op_fsub> { static const bool known = true; static bool apply(double a, double b) { return fp_exact_add(a, -b); } };
template<> struct fp_exact_test<op_fmul> { static const bool known = true; static bool apply(double a, double b) { return fp_exact_mul(a, b); } };
template<> struct fp_exact_test<op_fdiv> { static const bool known = true; static bool apply(double a, double b) { return fp_exact_div(a, b); } };

// Exact value of an operation for the enabled exceptions (0.1.63, below):
// (-1)^s * (m + d) * 2^e, 0 <= d < 1, d > 0 iff st (st only with 120+ bits)
struct fp_xval { int s; fp_u128 m; int e; bool st; };

static inline void fp_xset(fp_xval &v, int s, fp_u128 m, int e, bool st) { v.s = s; v.m = m; v.e = e; v.st = st; }

// a + b, aligned as in fp_odd_sum; false: exactly 0
static bool fp_xsum(int s1, fp_u128 m1, int e1, int s2, fp_u128 m2, int e2, fp_xval &v)
{
	if (e2 + fp_bitlen128(m2) > e1 + fp_bitlen128(m1)) {
		const int ts = s1; s1 = s2; s2 = ts;
		const fp_u128 tm = m1; m1 = m2; m2 = tm;
		const int te = e1; e1 = e2; e2 = te;
	}
	const int k = 126 - fp_bitlen128(m1);
	m1 <<= k; e1 -= k;
	bool st = false;
	const int d = e2 - e1;
	if (d >= 0) m2 <<= d;
	else if (d <= -127) { st = true; m2 = 0; }
	else { st = (m2 & (((fp_u128)1 << -d) - 1)) != 0; m2 >>= -d; }
	fp_u128 R; int s = s1;
	if (s1 == s2) R = m1 + m2;
	else if (m1 >= m2) R = m1 - m2 - (st ? 1 : 0);
	else { R = m2 - m1; s = s2; }
	if (R == 0 && !st) return false;
	fp_xset(v, s, R, e1, st);
	return true;
}

// The exact value of kind (FSK_*) on finite x, y, z (frsp: x); false if 0
static bool fp_xexact(int kind, double x, double y, double z, fp_xval &v)
{
	fp_parts p, q, w;
	switch (kind) {
	case FSK_RSP:
		if (x == 0) return false;
		p = fp_split(x); fp_xset(v, p.s, p.m, p.e, false);
		return true;
	case FSK_ADD: case FSK_SUB:
		if (kind == FSK_SUB) y = -y;
		if (x == 0) { if (y == 0) return false; x = y; y = 0; }
		p = fp_split(x);
		if (y == 0) { fp_xset(v, p.s, p.m, p.e, false); return true; }
		q = fp_split(y);
		return fp_xsum(p.s, p.m, p.e, q.s, q.m, q.e, v);
	case FSK_MUL:
		if (x == 0 || y == 0) return false;
		p = fp_split(x); q = fp_split(y);
		fp_xset(v, p.s ^ q.s, (fp_u128)p.m * q.m, p.e + q.e, false);
		return true;
	case FSK_DIV: {
		if (x == 0 || y == 0) return false;			// y == 0: zero divide
		p = fp_split(x); q = fp_split(y);
		const int k = 127 - fp_bitlen(p.m);
		const fp_u128 n = (fp_u128)p.m << k;
		fp_xset(v, p.s ^ q.s, n / q.m, p.e - k - q.e, (n % q.m) != 0);
		return true;
	}
	case FSK_FMA: case FSK_FMS:
		if (kind == FSK_FMS) z = -z;
		if (x == 0 || y == 0) {
			if (z == 0) return false;
			w = fp_split(z); fp_xset(v, w.s, w.m, w.e, false);
			return true;
		}
		p = fp_split(x); q = fp_split(y);
		if (z == 0) { fp_xset(v, p.s ^ q.s, (fp_u128)p.m * q.m, p.e + q.e, false); return true; }
		w = fp_split(z);
		return fp_xsum(p.s ^ q.s, (fp_u128)p.m * q.m, p.e + q.e, w.s, w.m, w.e, v);
	}
	return false;
}

// v rounded to p bits in mode rn (FPSCR[RN]), exponent unbounded: m * 2^e,
// m < 2^p; inexact and up (magnitude rounded up) give FI and FR
static void fp_xround(const fp_xval &v, int p, int rn, fp_u128 &m, int &e, bool &inexact, bool &up)
{
	m = v.m; e = v.e;
	const int n = fp_bitlen128(m);
	bool half = false, rest = v.st;
	if (n > p) {
		const int k = n - p;
		half = ((m >> (k - 1)) & 1) != 0;
		if (k > 1) rest = rest || (m & (((fp_u128)1 << (k - 1)) - 1)) != 0;
		m >>= k; e += k;
	}
	inexact = half || rest;
	switch (rn) {
	case 0:  up = half && (rest || (m & 1)); break;		// nearest, ties to even
	case 1:  up = false; break;							// toward zero
	case 2:  up = !v.s && inexact; break;				// toward +inf
	default: up = v.s && inexact; break;				// toward -inf
	}
	if (up && fp_bitlen128(++m) > p) { m >>= 1; e++; }
}
#define FP_ENABLED_RANGE 1
#else
template< class OP > struct fp_exact_test { static const bool known = false; static bool apply(double, double) { return false; } };
static double fp_single_exact(int, double, double, double, double r) { return r; }	// double rounding left
#endif

// New exception bits: FX if one of them was clear, then VX and FEX
static inline void fp_raise(uint32 &fpscr, uint32 x)
{
	if (!x) return;
	uint32 f = fpscr;
	if (x & ~f) f |= FPX_FX;
	f |= x;
	f &= ~(FPSCR_VX_field::mask() | FPSCR_FEX_field::mask());
	if (f & 0x01f80700) f |= FPSCR_VX_field::mask();
	if ((f >> 25) & (f >> 3) & 0x1f) f |= FPSCR_FEX_field::mask();
	fpscr = f;
}

/*
 *	Enabled exceptions, Book I 4.4 (0.1.63). Mac OS 9 runs with MSR[FE0,FE1]
 *	= 0: no interrupt, but the enabled results. Invalid (VE) or zero divide
 *	(ZE): the target is left alone, FR FI cleared, FPRF kept. Overflow (OE)
 *	or underflow (UE): the exact result with its exponent moved by 1536
 *	(double) or 192 (single) back into range, rounded once; UE counts every
 *	tiny result, exact or not. XE changes no result. Only looked at with an
 *	enable bit set and a result that is not a plain number: free otherwise.
 *	GaiaVoyage's rob.fpu_extremes (15 Dec 2026) found SSS without them.
 */
#define FPX_VE		FPSCR_VE_field::mask()
#define FPX_OE		FPSCR_OE_field::mask()
#define FPX_UE		FPSCR_UE_field::mask()
#define FPX_ZE		FPSCR_ZE_field::mask()
#define FPX_VXALL	0x01f80700					// VXSNAN ... VXCVI
template< class OP > struct fp_x_kind { static const int value = FSK_NONE; static const bool negate = false; };
#define FP_X_KIND(OP, K, N) template<> struct fp_x_kind<op_##OP> { static const int value = K; static const bool negate = N; };
FP_X_KIND(fadd, FSK_ADD, false)		FP_X_KIND(fsub, FSK_SUB, false)
FP_X_KIND(fmul, FSK_MUL, false)		FP_X_KIND(fdiv, FSK_DIV, false)
FP_X_KIND(fmadd, FSK_FMA, false)	FP_X_KIND(fmsub, FSK_FMS, false)
FP_X_KIND(fnmadd, FSK_FMA, true)	FP_X_KIND(fnmsub, FSK_FMS, true)
FP_X_KIND(fmadds, FSK_FMA, false)	FP_X_KIND(fmsubs, FSK_FMS, false)
FP_X_KIND(fnmadds, FSK_FMA, true)	FP_X_KIND(fnmsubs, FSK_FMS, true)
FP_X_KIND(fres_scalar, FSK_RES, false)
#undef FP_X_KIND

// The enabled overflow (OE) or underflow (UE) result of an operation (kind
// FSK_*), as a double holding a value of the target precision; false: none
// of the two happened (or is not enabled). x: new bits (OX or UX, XX),
// frfi: FR and FI. Not negated (fnmadd...: the caller, after rounding)
static bool fp_enabled_range(int kind, bool single, double a, double b, double c, uint32 fpscr,
                             double &r, uint32 &x, uint32 &frfi)
{
#ifdef FP_ENABLED_RANGE
	if (!(fpscr & (FPX_OE | FPX_UE)) || kind == FSK_NONE)
		return false;
	if (!(isfinite(a) && isfinite(b) && isfinite(c)))
		return false;
	const int emax = single ? 127 : 1023, emin = single ? -126 : -1022, adj = single ? 192 : 1536;
	if (kind == FSK_RES) {
		// fres: its 12-bit estimate with the exponent moved by 192, handed
		// over as it is, a double, even where it stays outside the single
		// range, and never inexact. A G4 in Mac OS 9 (MDD, 16 Dec; 0.1.67):
		// OE on, fres(2^-1074) = 2^882 with FX FEX OX only. Before, such
		// operands (below 2^-130, or double denormals) got the result of
		// the exception disabled (infinity or FLT_MAX, XX).
		if (a == 0) return false;
		int E; const int n = g4_fres_parts(a, E);
		const int t = (n == 4096 ? 0 : -1) - E;		// the estimate is in [2^t, 2^(t+1))
		int k;
		if (t > emax && (fpscr & FPX_OE)) { k = -adj; x = FPX_OX; }
		else if (t < emin && (fpscr & FPX_UE)) { k = adj; x = FPX_UX; }
		else return false;
		r = copysign(ldexp((double)n, -12 - E + k), a);
		frfi = 0;
		return true;
	}
	fp_xval v;
	if (!fp_xexact(kind, a, b, c, v))
		return false;
	const int T = v.e + fp_bitlen128(v.m) - 1;		// value in [2^T, 2^(T+1))
	fp_u128 m; int e; bool inexact, up;
	fp_xround(v, single ? 24 : 53, FPSCR_RN_field::extract(fpscr), m, e, inexact, up);
	int k;
	if (e + fp_bitlen128(m) - 1 > emax && (fpscr & FPX_OE)) { k = -adj; x = FPX_OX; }	// rounded, unbounded: too big
	else if (T < emin && (fpscr & FPX_UE)) { k = adj; x = FPX_UX; }						// tiny before rounding
	else return false;
	if (inexact) x |= FPX_XX;
	frfi = (inexact ? FPX_FI : 0) | (up ? FPX_FR : 0);
	r = ldexp((double)(uint64)m, e + k);
	if (v.s) r = -r;
	return true;
#else
	return false;
#endif
}

// Last FR/FI-setting operation whose FR/FI are still due (eval NULL: none).
// kind (FPK_*): how to redo it without overflow. The x86-64 JIT writes it
// too (fpu-to-fpu, ppc-jit.cpp): see ppc-fp-jit.hpp.
ppc_fp_last_op ppc_fp_last;
#define fp_last_eval	ppc_fp_last.eval
#define fp_last_a		ppc_fp_last.a
#define fp_last_b		ppc_fp_last.b
#define fp_last_c		ppc_fp_last.c
#define fp_last_r		ppc_fp_last.r
#define fp_last_kind	ppc_fp_last.kind

// For the JIT: what execute_fp_arith records for these (the template
// arguments as in ppc-decode.cpp; singles and fused since 0.1.54)
bool ppc_fp_jit_record_info(int mnemo, void **eval, int *kind)
{
	switch (mnemo) {
	case PPC_I(FADD): *eval = (void *)fp_eval<double, op_fadd, operand_fp_RA, operand_fp_RB, operand_fp_NONE>; *kind = FPK_ADD; return true;
	case PPC_I(FSUB): *eval = (void *)fp_eval<double, op_fsub, operand_fp_RA, operand_fp_RB, operand_fp_NONE>; *kind = FPK_ADD; return true;
	case PPC_I(FMUL): *eval = (void *)fp_eval<double, op_fmul, operand_fp_RA, operand_fp_RC, operand_fp_NONE>; *kind = FPK_MUL; return true;
	case PPC_I(FDIV): *eval = (void *)fp_eval<double, op_fdiv, operand_fp_RA, operand_fp_RB, operand_fp_NONE>; *kind = FPK_DIV; return true;
	case PPC_I(FADDS): *eval = (void *)fp_eval<float, op_fadd, operand_fp_RA, operand_fp_RB, operand_fp_NONE>; *kind = FPK_ADD; return true;
	case PPC_I(FSUBS): *eval = (void *)fp_eval<float, op_fsub, operand_fp_RA, operand_fp_RB, operand_fp_NONE>; *kind = FPK_ADD; return true;
	case PPC_I(FMULS): *eval = (void *)fp_eval<float, op_fmul, operand_fp_RA, operand_fp_RC, operand_fp_NONE>; *kind = FPK_MUL; return true;
	case PPC_I(FDIVS): *eval = (void *)fp_eval<float, op_fdiv, operand_fp_RA, operand_fp_RB, operand_fp_NONE>; *kind = FPK_DIV; return true;
#define FP_FMA_INFO(M, FP, OP) case PPC_I(M): *eval = (void *)fp_eval<FP, op_##OP, operand_fp_RA, operand_fp_RC, operand_fp_RB>; *kind = FPK_FMA; return true;
	FP_FMA_INFO(FMADD, double, fmadd)	FP_FMA_INFO(FMSUB, double, fmsub)
	FP_FMA_INFO(FNMADD, double, fnmadd)	FP_FMA_INFO(FNMSUB, double, fnmsub)
	FP_FMA_INFO(FMADDS, float, fmadds)	FP_FMA_INFO(FMSUBS, float, fmsubs)
	FP_FMA_INFO(FNMADDS, double, fnmadds)	FP_FMA_INFO(FNMSUBS, double, fnmsubs)	// decoded as double (fp_flag_lim: single)
#undef FP_FMA_INFO
	}
	return false;
}

void ppc_fp_forget_last_op(void) { fp_last_eval = NULL; }	// CPU reset

// Interrupts (sheepshaver_glue.cpp) save FPSCR, then give it back
static void fp_settle(uint32 &fpscr);
void ppc_fp_settle_fpscr(uint32 &f) { fp_settle(f); }
void ppc_fp_restore_fpscr(uint32 &fpscr, uint32 saved)
{
	fp_last_eval = NULL;				// the saved value already holds its FR/FI
	if ((fpscr ^ saved) & FPSCR_RN_field::mask())	// host rounding follows RN
		fesetround(ppc_to_native_rounding_mode(FPSCR_RN_field::extract(saved)));
	fpscr = saved;
}

// Host FPU control settings the emulator relies on between instructions:
// exceptions masked, no flush-to-zero or denormals-are-zero, x87 64-bit
// precision (glibc's software fma, on hosts without FMA3, uses the x87).
// Rounding follows FPSCR[RN] and is left alone here. Host code that runs on
// the emulator's thread (SDL events, the OpenGL driver drawing the screen in
// VIDEO_VBL) could change them: checked after it, repaired and counted for
// the profile (0.1.14; one lost FI flag on the Mac Pro 2013, cause unknown)
uint32 ppc_fp_env_repairs;		// times repaired
uint32 ppc_fp_env_bad[2];		// last wrong values: MXCSR and x87 CW, or FPCR
void ppc_fp_host_env_check(void)
{
#if (defined(__x86_64__) || defined(__i386__)) && defined(__SSE2__) && defined(__GNUC__)
	const uint32 m = _mm_getcsr();
	uint16 cw = 0x037f;
#ifndef _WIN32
	__asm__ volatile("fnstcw %0" : "=m"(cw));
#endif
	if ((m & 0xff80 & ~0x6000) != 0x1f80 || (m & 0x40) || (cw & 0x0f3f & ~0x0c00) != 0x033f) {
		ppc_fp_env_bad[0] = m;
		ppc_fp_env_bad[1] = cw;
		ppc_fp_env_repairs++;
		_mm_setcsr((m & 0x6000) | 0x1f80);		// keep the rounding, flags cleared
#ifndef _WIN32
		const uint16 ncw = (cw & 0x0c00) | 0x037f;
		__asm__ volatile("fldcw %0" : : "m"(ncw));
#endif
	}
#elif defined(__aarch64__) && defined(__GNUC__)
	uint64 fpcr;
	__asm__ volatile("mrs %0, fpcr" : "=r"(fpcr));
	if (fpcr & ~(uint64)(3u << 22)) {			// anything but the rounding mode
		ppc_fp_env_bad[0] = (uint32)fpcr;
		ppc_fp_env_bad[1] = 0;
		ppc_fp_env_repairs++;
		fpcr &= (uint64)(3u << 22);
		__asm__ volatile("msr fpcr, %0" : : "r"(fpcr));
	}
#endif
}

// FR and FI of that operation into FPSCR, before FPSCR is read or written
static void fp_settle(uint32 &fpscr)
{
	const fp_eval_t f = fp_last_eval;
	if (!f) return;
	fp_last_eval = NULL;
	uint32 s = fpscr & ~(FPX_FR | FPX_FI);
	const double r = fp_last_r;
	if (!mathlib_isnan(r)) {
		double lo, hi;
		fp_bracket(f, fp_last_a, fp_last_b, fp_last_c, lo, hi);
		if (lo != hi) {					// inexact
			s |= FPX_FI;
			bool up = fabs(r) == fmax(fabs(lo), fabs(hi));	// magnitude rounded up
			if (isinf(r)) {				// overflow: was the significand rounded up?
				up = false;
				if (fp_last_kind != FPK_OTHER) {
					double ua = fp_last_a, ub = fp_last_b, uc = fp_last_c, l2, h2;
					fp_unbound(fp_last_kind, ua, ub, uc);
					fp_bracket(f, ua, ub, uc, l2, h2);
					fp_eval_t volatile g = f;
					const double r2 = g(ua, ub, uc);
					up = l2 != h2 && fabs(r2) == fmax(fabs(l2), fabs(h2));
				}
			}
			if (up) s |= FPX_FR;
		}
	}
	fpscr = s;
}

template< class FP, class OP, class RD, class RA, class RB, class RC, class Rc, bool FPSCR >
void powerpc_cpu::execute_fp_arith(uint32 opcode)
{
	const double a = RA::get(this, opcode);
	const double b = RB::get(this, opcode);
	const double c = RC::get(this, opcode);

	const double rd = op_apply<double, OP, RA, RB, RC>::apply(a, b, c);
	FP d = (FP)fp_finish<FP, OP>(a, b, c, rd);
	if (FPSCR && mathlib_isnan(d)) {	// arithmetic only (not fmr/fneg/fsel)
		d = (FP)fp_nan_result<RA, RB, RC>(a, b, c);
		if (fp_flag_lim<OP, FP>::single)	// single forms: payload cut to single (G4)
			d = (FP)(float)d;
	}

	if (FPSCR) {

		typedef fp_flag_lim<OP, FP> LIM;
		const double ad = fabs((double)d);
		const bool plain = ad > LIM::min_normal() && ad < LIM::max();

		// Enabled exceptions (see above): not for a plain result
		if (!plain && (fpscr() & (FPX_VE | FPX_OE | FPX_UE | FPX_ZE))) {
			const uint32 f = fpscr();
			const uint32 x = op_apply<uint32, fp_exception_condition<OP>, RA, RB, RC>::apply(a, b, c);
			if (((x & FPX_VXALL) && (f & FPX_VE)) || ((x & FPX_ZX) && (f & FPX_ZE))) {
				fp_last_eval = NULL;
				fpscr() = f & ~(FPX_FR | FPX_FI);
				fp_raise(fpscr(), x);
				if (Rc::test(opcode))
					record_cr1();
				increment_pc(4);
				return;						// target and FPRF left alone
			}
			double r; uint32 y, frfi;
			if (fp_enabled_range(fp_x_kind<OP>::value, LIM::single, a, b, c, f, r, y, frfi)) {
				if (fp_x_kind<OP>::negate) r = -r;
				fp_last_eval = NULL;
				fpscr() = (f & ~(FPX_FR | FPX_FI)) | frfi;
				fp_raise(fpscr(), x | y);
				// FPRF and the target: the value as it is, a double, also
				// where a single operation's result with its exponent moved
				// stays outside the single range (the G4: class "normal";
				// 0.1.67, before: its class and value once cut to single)
				fp_classify(r);
				if (Rc::test(opcode))
					record_cr1();
				RD::set(this, opcode, r);
				increment_pc(4);
				return;
			}
		}

		// A5: record the operation for FR/FI (computed lazily), then the
		// sticky bits, unless XX is already set and the result is plain
		fp_last_eval = fp_eval<FP, OP, RA, RB, RC>;
		fp_last_a = a; fp_last_b = b; fp_last_c = c; fp_last_r = d;
		fp_last_kind = fp_kind<OP>::value;
		if (!(FPSCR_XX_field::test(fpscr()) && plain)) {
			if (fp_exact_test<OP>::known && plain) {
				// only XX possible: exact test on the integers (see above);
				// single precision also checks the rounding to single
				if (!fp_exact_test<OP>::apply(a, b) || (LIM::single && (double)d != rd))
					fp_raise(fpscr(), FPX_XX);
			} else {
				uint32 x = op_apply<uint32, fp_exception_condition<OP>, RA, RB, RC>::apply(a, b, c);
				if (!mathlib_isnan(d))
					x |= fp_ieee_flags<LIM, fp_kind<OP>::value == FPK_FMA>(fp_last_eval, a, b, c, d);
				fp_raise(fpscr(), x);
			}
		}

		// FPSCR[FPRF] is set to the class and sign of the result (in the
		// precision of the instruction: fnmadds/fnmsubs are computed as double).
		// Also with VE set (0.1.63): only an enabled invalid keeps it (above)
		if (LIM::single) fp_classify((float)d);
		else fp_classify(d);
	}
	
	// Set CR1 (FX, FEX, VX, VOX) if instruction has Rc set
	if (Rc::test(opcode))
		record_cr1();

	// Commit result to output operand
	RD::set(this, opcode, d);
	increment_pc(4);
}

/**
 *	Load/store instructions
 *
 *		OP		Operation to perform on loaded value
 *		RA		Base operand
 *		RB		Displacement (GPR(RB), EXTS(d))
 *		LD		Load operation?
 *		SZ		Size of load/store operation
 *		UP		Update RA with EA
 *		RX		Reverse operand
 **/

template< int SZ, bool RX >
struct memory_helper;

#define DEFINE_MEMORY_HELPER(SIZE)																\
template< bool RX >																				\
struct memory_helper<SIZE, RX>																	\
{																								\
	static inline uint32 load(uint32 ea) {														\
		return RX ? vm_read_memory_##SIZE##_reversed(ea) : vm_read_memory_##SIZE(ea);			\
	}																							\
	static inline void store(uint32 ea, uint32 value) {											\
		RX ? vm_write_memory_##SIZE##_reversed(ea, value) : vm_write_memory_##SIZE(ea, value);	\
	}																							\
}

DEFINE_MEMORY_HELPER(1);
DEFINE_MEMORY_HELPER(2);
DEFINE_MEMORY_HELPER(4);

template< class OP, class RA, class RB, bool LD, int SZ, bool UP, bool RX >
void powerpc_cpu::execute_loadstore(uint32 opcode)
{
	const uint32 a = RA::get(this, opcode);
	const uint32 b = RB::get(this, opcode);
	const uint32 ea = a + b;

	if (LD)
		operand_RD::set(this, opcode, OP::apply(memory_helper<SZ, RX>::load(ea)));
	else
		memory_helper<SZ, RX>::store(ea, operand_RS::get(this, opcode));

	if (UP)
		RA::set(this, opcode, ea);

	increment_pc(4);
}

template< class RA, class DP, bool LD >
void powerpc_cpu::execute_loadstore_multiple(uint32 opcode)
{
	const uint32 a = RA::get(this, opcode);
	const uint32 d = DP::get(this, opcode);
	uint32 ea = a + d;
/*
	// FIXME: generate exception if ea is not word-aligned
	if ((ea & 3) != 0) {
#ifdef SHEEPSHAVER
		D(bug("unaligned load/store multiple to %08x\n", ea));
		increment_pc(4);
		return;
#else
		abort();
#endif
	}
*/
	int r = LD ? rD_field::extract(opcode) : rS_field::extract(opcode);
	while (r <= 31) {
		if (LD)
			gpr(r) = vm_read_memory_4(ea);
		else
			vm_write_memory_4(ea, gpr(r));
		r++;
		ea += 4;
	}

	increment_pc(4);
}

/**
 *	Floating-point load/store instructions
 *
 *		RA		Base operand
 *		RB		Displacement (GPR(RB), EXTS(d))
 *		LD		Load operation?
 *		DB		Predicate for double value
 *		UP		Predicate to update RA with EA
 **/

template< class RA, class RB, bool LD, bool DB, bool UP >
void powerpc_cpu::execute_fp_loadstore(uint32 opcode)
{
	const uint32 a = RA::get(this, opcode);
	const uint32 b = RB::get(this, opcode);
	const uint32 ea = a + b;
	uint64 v;

	if (LD) {
		if (DB)
			v = vm_read_memory_8(ea);
		else
			v = fp_load_single_convert(vm_read_memory_4(ea));
		operand_fp_dw_RD::set(this, opcode, v);
	}
	else {
		v = operand_fp_dw_RS::get(this, opcode);
		if (DB)
			vm_write_memory_8(ea, v);
		else
			vm_write_memory_4(ea, fp_store_single_convert(v));
	}

	if (UP)
		RA::set(this, opcode, ea);

	increment_pc(4);
}

void powerpc_cpu::execute_stfiwx(uint32 opcode)
{
	const uint32 ea = operand_RA_or_0::get(this, opcode) + operand_RB::get(this, opcode);
	vm_write_memory_4(ea, (uint32)operand_fp_dw_RS::get(this, opcode));
	increment_pc(4);
}

/**
 *	Load/Store String Word instruction
 *
 *		RA		Input operand as base EA
 *		IM		lswi mode?
 *		NB		Number of bytes to transfer
 **/

template< class RA, bool IM, class NB >
void powerpc_cpu::execute_load_string(uint32 opcode)
{
	uint32 ea = RA::get(this, opcode);
	if (!IM)
		ea += operand_RB::get(this, opcode);

	int nb = NB::get(this, opcode);
	if (IM && nb == 0)
		nb = 32;

	int rd = rD_field::extract(opcode);
#if 1
	int i;
	for (i = 0; nb - i >= 4; i += 4, rd = (rd + 1) & 0x1f)
		gpr(rd) = vm_read_memory_4(ea + i);
	switch (nb - i) {
	case 1:
		gpr(rd) = vm_read_memory_1(ea + i) << 24;
		break;
	case 2:
		gpr(rd) = vm_read_memory_2(ea + i) << 16;
		break;
	case 3:
		gpr(rd) = (vm_read_memory_2(ea + i) << 16) + (vm_read_memory_1(ea + i + 2) << 8);
		break;
	}
#else
	for (int i = 0; i < nb; i++) {
		switch (i & 3) {
		case 0:
			gpr(rd) = vm_read_memory_1(ea + i) << 24;
			break;
		case 1:
			gpr(rd) = (gpr(rd) & 0xff00ffff) | (vm_read_memory_1(ea + i) << 16);
			break;
		case 2:
			gpr(rd) = (gpr(rd) & 0xffff00ff) | (vm_read_memory_1(ea + i) << 8);
			break;
		case 3:
			gpr(rd) = (gpr(rd) & 0xffffff00) | vm_read_memory_1(ea + i);
			rd = (rd + 1) & 0x1f;
			break;
		}
	}
#endif

	increment_pc(4);
}

template< class RA, bool IM, class NB >
void powerpc_cpu::execute_store_string(uint32 opcode)
{
	uint32 ea = RA::get(this, opcode);
	if (!IM)
		ea += operand_RB::get(this, opcode);

	int nb = NB::get(this, opcode);
	if (IM && nb == 0)
		nb = 32;

	int rs = rS_field::extract(opcode);
	int sh = 24;
	for (int i = 0; i < nb; i++) {
		vm_write_memory_1(ea + i, gpr(rs) >> sh);
		sh -= 8;
		if (sh < 0) {
			sh = 24;
			rs = (rs + 1) & 0x1f;
		}
	}

	increment_pc(4);
}

/**
 *	Load Word and Reserve Indexed / Store Word Conditional Indexed
 *
 *		RA		Input operand as base EA
 **/

template< class RA >
void powerpc_cpu::execute_lwarx(uint32 opcode)
{
	const uint32 ea = RA::get(this, opcode) + operand_RB::get(this, opcode);
	uint32 reserve_data = vm_read_memory_4(ea);
	regs().reserve_valid = 1;
	regs().reserve_addr = ea;
#if KPX_MAX_CPUS != 1
	regs().reserve_data = reserve_data;
#endif
	operand_RD::set(this, opcode, reserve_data);
	increment_pc(4);
}

template< class RA >
void powerpc_cpu::execute_stwcx(uint32 opcode)
{
	const uint32 ea = RA::get(this, opcode) + operand_RB::get(this, opcode);
	cr().clear(0);
	if (regs().reserve_valid) {
		if (regs().reserve_addr == ea /* physical_addr(EA) */
#if KPX_MAX_CPUS != 1
			/* HACK: if another processor wrote to the reserved block,
			   nothing happens, i.e. we should operate as if reserve == 0 */
			&& regs().reserve_data == vm_read_memory_4(ea)
#endif
			) {
			vm_write_memory_4(ea, operand_RS::get(this, opcode));
			cr().set(0, standalone_CR_EQ_field::mask());
		}
		regs().reserve_valid = 0;
	}
	cr().set_so(0, xer().get_so());
	increment_pc(4);
}

/**
 *	Floating-point compare instruction
 *
 *		OC		Predicate for ordered compare
 **/

template< bool OC >
void powerpc_cpu::execute_fp_compare(uint32 opcode)
{
	const double a = operand_fp_RA::get(this, opcode);
	const double b = operand_fp_RB::get(this, opcode);
	const int crfd = crfD_field::extract(opcode);
	int c;

	if (is_NaN(a) || is_NaN(b))
		c = 1;
	else if (isless(a, b))
		c = 8;
	else if (isgreater(a, b))
		c = 4;
	else
		c = 2;

	FPSCR_FPCC_field::insert(fpscr(), c);
	cr().set(crfd, c);

	// Update FPSCR exception bits (A5)
	uint32 x = 0;
	if (is_SNaN(a) || is_SNaN(b)) {
		x |= FPX_VXSNAN;
		if (OC && !FPSCR_VE_field::test(fpscr()))
			x |= FPX_VXVC;
	}
	else if (OC && (is_QNaN(a) || is_QNaN(b)))
		x |= FPX_VXVC;
	fp_raise(fpscr(), x);

	increment_pc(4);
}

/**
 *	Floating Convert to Integer Word instructions
 *
 *		RN		Rounding mode
 *		Rc		Predicate to record CR1
 **/

static inline double fp_round_even(double x)	// any host rounding mode
{
	double r = round(x);				// ties away from zero...
	if (fabs(x - trunc(x)) == 0.5)		// ...so exact ties go to even
		r = 2.0 * round(x * 0.5);
	return r;
}

template< class RN, class Rc >
void powerpc_cpu::execute_fp_int_convert(uint32 opcode)
{
	const double b = operand_fp_RB::get(this, opcode);
	const uint32 r = RN::get(this, opcode);
	any_register d;

	// Round to an integer value first, the same code on every host (x86 used
	// lrint, arm64 round(): -0.5 gave -1 there, the G4 gives 0); then check
	// that the ROUNDED value fits (2147483647.5 rounds to 2^31: out of range)
	double R = 0;
	bool fits = false;
	if (!mathlib_isnan(b)) {
		switch (r) {
		case 0: R = fp_round_even(b); break;		// nearest, ties to even
		case 1: R = trunc(b); break;				// toward zero
		case 2: R = ceil(b); break;					// toward +inf
		case 3: R = floor(b); break;				// toward -inf
		}
		fits = R >= -2147483648.0 && R <= 2147483647.0;
	}

	// A5: exact bits here (the exact value is b); FR/FI set now, not lazily
	fp_last_eval = NULL;
	uint32 x = 0, s = fpscr() & ~(FPX_FR | FPX_FI);
	if (fits) {
		d.j = (uint32)(int32)R;
		if (R != b) {							// fraction dropped
			x |= FPX_XX; s |= FPX_FI;
			if (fabs(R) > fabs(b)) s |= FPX_FR;
		}
	}
	else {										// NaN, inf, out of range
		d.j = (!mathlib_isnan(b) && b > 0) ? 0x7fffffff : 0x80000000;
		x |= FPX_VXCVI;
		if (is_SNaN(b)) x |= FPX_VXSNAN;
		if (fpscr() & FPX_VE) {					// enabled (0.1.63): target left alone
			fpscr() = s;
			fp_raise(fpscr(), x);
			if (Rc::test(opcode))
				record_cr1();
			increment_pc(4);
			return;
		}
	}
	fpscr() = s;
	fp_raise(fpscr(), x);

	// High word: left free by the books, so copy the G4 (7447A, probe):
	// fff80000, or fff80001 when a negative operand gives 0
	any_register bb(b);
	d.j = (d.j & 0xffffffff) | ((uint64)(0xfff80000 | ((uint32)d.j == 0 && (bb.j >> 63))) << 32);

	// Set CR1 (FX, FEX, VX, VOX) if instruction has Rc set
	if (Rc::test(opcode))
		record_cr1();

	// Commit result to output operand
	operand_fp_RD::set(this, opcode, d.d);
	increment_pc(4);
}

/**
 *	Floating-point Round to Single
 *
 *		Rc		Predicate to record CR1
 **/

#ifndef FPCLASSIFY_RETURN_T
#ifdef __MINGW32__
#define FPCLASSIFY_RETURN_T int
#else
#define FPCLASSIFY_RETURN_T uint8
#endif
#endif

template< class FP >
void powerpc_cpu::fp_classify(FP x)
{
	uint32 c = fpscr() & ~FPSCR_FPRF_field::mask();
	FPCLASSIFY_RETURN_T fc = fpclassify(x);
	switch (fc) {
	case FP_NAN:
		c |= FPSCR_FPRF_FU_field::mask() | FPSCR_FPRF_C_field::mask();
		break;
	case FP_ZERO:
		c |= FPSCR_FPRF_FE_field::mask();
		if (signbit(x))
			c |= FPSCR_FPRF_C_field::mask();
		break;
	case FP_INFINITE:
		c |= FPSCR_FPRF_FU_field::mask();
		goto FL_FG_field;
	case FP_SUBNORMAL:
		c |= FPSCR_FPRF_C_field::mask();
		// fall-through
	case FP_NORMAL:
	  FL_FG_field:
		if (x < 0)
			c |= FPSCR_FPRF_FL_field::mask();
		else
			c |= FPSCR_FPRF_FG_field::mask();
		break;
	}
	fpscr() = c;
}

template< class Rc >
void powerpc_cpu::execute_fp_round(uint32 opcode)
{
	const double b = operand_fp_RB::get(this, opcode);
	float d = (float)b;

	// Enabled exceptions (0.1.63, see execute_fp_arith): an SNaN with VE
	// leaves the target alone; OE/UE move the exponent by 192
	const uint32 f = fpscr();
	if ((f & (FPX_VE | FPX_OE | FPX_UE)) && !(fabs(b) > FLT_MIN && fabs(b) < FLT_MAX)) {
		double r; uint32 y, frfi;
		if (is_SNaN(b) && (f & FPX_VE)) {
			fp_last_eval = NULL;
			fpscr() = f & ~(FPX_FR | FPX_FI);
			fp_raise(fpscr(), FPX_VXSNAN);
			if (Rc::test(opcode))
				record_cr1();
			increment_pc(4);
			return;
		}
		if (fp_enabled_range(FSK_RSP, true, b, 0, 0, f, r, y, frfi)) {
			fp_last_eval = NULL;
			fpscr() = (f & ~(FPX_FR | FPX_FI)) | frfi;
			fp_raise(fpscr(), y);
			fp_classify(r);			// the double handed over (0.1.67, see execute_fp_arith)
			if (Rc::test(opcode))
				record_cr1();
			operand_fp_RD::set(this, opcode, r);
			increment_pc(4);
			return;
		}
	}

	// A5: exact bits here (the exact value is b); FR/FI set now, not lazily
	fp_last_eval = NULL;
	uint32 x = 0, s = fpscr() & ~(FPX_FR | FPX_FI);
	if (mathlib_isnan(b)) {
		if (is_SNaN(b)) x |= FPX_VXSNAN;
	}
	else if (!isinf(b) && (double)d != b) {		// rounded
		x |= FPX_XX; s |= FPX_FI;
		if (isinf(d) || fabs(b) >= ldexp(1.0, 128))
			x |= FPX_OX;						// overflow (2^128: also in RZ/RM)
		else if (fabs(b) < FLT_MIN)
			x |= FPX_UX;						// tiny before rounding, inexact
		if (isinf(d)) {							// overflow: significand rounded up?
			int e;
			const double b2 = frexp(b, &e);		// same significand, in [0.5,1)
			if (fabs((double)(float)b2) > fabs(b2)) s |= FPX_FR;
		}
		else if (fabs((double)d) > fabs(b))
			s |= FPX_FR;
	}
	fpscr() = s;
	fp_raise(fpscr(), x);

	// FPSCR[FPRF] is set to the class and sign of the result (also with VE
	// set, 0.1.63: only an enabled invalid keeps it, above)
	fp_classify(d);

	// Set CR1 (FX, FEX, VX, VOX) if instruction has Rc set
	if (Rc::test(opcode))
		record_cr1();

	// Commit result to output operand
	operand_fp_RD::set(this, opcode, (double)d);
	increment_pc(4);
}

/**
 *		System Call instruction
 **/

void powerpc_cpu::execute_syscall(uint32 opcode)
{
#ifdef SHEEPSHAVER
	execute_illegal(opcode);
#else
	cr().set_so(0, execute_do_syscall && !execute_do_syscall(this));
#endif
	increment_pc(4);
}

/**
 *		Instructions dealing with system registers
 **/

void powerpc_cpu::execute_mcrf(uint32 opcode)
{
	const int crfS = crfS_field::extract(opcode);
	const int crfD = crfD_field::extract(opcode);
	cr().set(crfD, cr().get(crfS));
	increment_pc(4);
}

void powerpc_cpu::execute_mcrfs(uint32 opcode)
{
	const int crfS = crfS_field::extract(opcode);
	const int crfD = crfD_field::extract(opcode);
	fp_settle(fpscr());				// A5: FR/FI of the last operation

	// The contents of FPSCR field crfS are copied to CR field crfD
	const uint32 m = 0xf << (28 - 4 * crfS);
	cr().set(crfD, (fpscr() & m) >> (28 - 4 * crfS));

	// All exception bits copied (except FEX and VX) are cleared in the FPSCR
	fpscr() &= ~(m & (FPSCR_FX_field::mask() | FPSCR_OX_field::mask() |
					  FPSCR_UX_field::mask() | FPSCR_ZX_field::mask() |
					  FPSCR_XX_field::mask() | FPSCR_VXSNAN_field::mask() |
					  FPSCR_VXISI_field::mask() | FPSCR_VXIDI_field::mask() |
					  FPSCR_VXZDZ_field::mask() | FPSCR_VXIMZ_field::mask() |
					  FPSCR_VXVC_field::mask() | FPSCR_VXSOFT_field::mask() |
					  FPSCR_VXSQRT_field::mask() | FPSCR_VXCVI_field::mask()));
	update_fpscr_summary();			// VX/FEX follow what is left (G5 probe 1.3)

	increment_pc(4);
}

void powerpc_cpu::execute_mcrxr(uint32 opcode)
{
	const int crfD = crfD_field::extract(opcode);
	const uint32 x = xer().get();
	cr().set(crfD, x >> 28);
	xer().set(x & 0x0fffffff);
	increment_pc(4);
}

void powerpc_cpu::execute_mtcrf(uint32 opcode)
{
	uint32 mask = field2mask[CRM_field::extract(opcode)];
	cr().set((operand_RS::get(this, opcode) & mask) | (cr().get() & ~mask));
	increment_pc(4);
}

template< class FM, class RB, class Rc >
void powerpc_cpu::execute_mtfsf(uint32 opcode)
{
	const uint64 fsf = RB::get(this, opcode);
	const uint32 f = FM::get(this, opcode);
	uint32 m = field2mask[f] & ~FPX_RESERVED;	// bit 20 stays 0 (G4)
	fp_settle(fpscr());				// A5: unwritten FR/FI keep their value

	// FPSCR[FX] is altered only if FM[0] = 1
	if ((f & 0x80) == 0)
		m &= ~FPSCR_FX_field::mask();

	// The mtfsf instruction cannot alter FPSCR[FEX] nor FPSCR[VX] explicitly
	int exceptions = fsf & m;
	exceptions &= ~(FPSCR_FEX_field::mask() | FPSCR_VX_field::mask());

	// Move frB bits to FPSCR according to field mask
	fpscr() = (fpscr() & ~m) | exceptions;

	// Update FPSCR exception bits (don't implicitly update FX)
	record_fpscr(0);
	update_fpscr_summary();

	// Update native FP control word
	if (m & FPSCR_RN_field::mask())
		fesetround(ppc_to_native_rounding_mode(FPSCR_RN_field::extract(fpscr())));

	// Set CR1 (FX, FEX, VX, VOX) if instruction has Rc set
	if (Rc::test(opcode))
		record_cr1();

	increment_pc(4);
}

template< class RB, class Rc >
void powerpc_cpu::execute_mtfsfi(uint32 opcode)
{
	const uint32 crfD = crfD_field::extract(opcode);
	uint32 m = (0xf << (4 * (7 - crfD))) & ~FPX_RESERVED;	// bit 20 stays 0 (G4)
	fp_settle(fpscr());				// A5: unwritten FR/FI keep their value

	// FPSCR[FX] is altered only if crfD = 0, and then it is part of m

	// The mtfsfi instruction cannot alter FPSCR[FEX] nor FPSCR[VX] explicitly
	// (the 4-bit immediate is moved to field crfD: without the shift, only
	// field 7 could be written)
	int exceptions = (RB::get(this, opcode) << (4 * (7 - crfD))) & m;
	exceptions &= ~(FPSCR_FEX_field::mask() | FPSCR_VX_field::mask());

	// Move immediate to FPSCR according to field crfD
	fpscr() = (fpscr() & ~m) | exceptions;

	// Update native FP control word
	if (m & FPSCR_RN_field::mask())
		fesetround(ppc_to_native_rounding_mode(FPSCR_RN_field::extract(fpscr())));

	// Update FPSCR exception bits (don't implicitly update FX)
	record_fpscr(0);
	update_fpscr_summary();

	// Set CR1 (FX, FEX, VX, VOX) if instruction has Rc set
	if (Rc::test(opcode))
		record_cr1();

	increment_pc(4);
}

template< class RB, class Rc >
void powerpc_cpu::execute_mtfsb(uint32 opcode)
{
	const bool set_bit = RB::get(this, opcode);

	// The mtfsb0 and mtfsb1 instructions cannot alter FPSCR[FEX] nor FPSCR[VX] explicitly
	uint32 m = 1 << (31 - crbD_field::extract(opcode));
	m &= ~(FPSCR_FEX_field::mask() | FPSCR_VX_field::mask() | FPX_RESERVED);
	fp_settle(fpscr());				// A5: FR/FI of the last operation first

	// Bit crbD of the FPSCR is set or clear. Set it here: record_fpscr() does
	// nothing unless PPC_ENABLE_FPU_EXCEPTIONS, so mtfsb1 never set a bit
	// (not even RN, the rounding mode)
	const uint32 old_fpscr = fpscr();
	fpscr() &= ~m;
	if (set_bit) {
		fpscr() |= m;
		// Setting a clear exception bit (OX UX ZX XX, VXSNAN..VXVC,
		// VXSOFT VXSQRT VXCVI) also sets FX
		if ((m & 0x1ff80700) && !(old_fpscr & m))
			fpscr() |= FPSCR_FX_field::mask();
	}

	// Update FPSCR summary bits (VX, FEX) if FPU exceptions are emulated
	record_fpscr(0);
	update_fpscr_summary();

	// Update native FP control word if FPSCR[RN] changed
	if (m & FPSCR_RN_field::mask())
		fesetround(ppc_to_native_rounding_mode(FPSCR_RN_field::extract(fpscr())));

	// Set CR1 (FX, FEX, VX, VOX) if instruction has Rc set
	if (Rc::test(opcode))
		record_cr1();

	increment_pc(4);
}

template< class Rc >
void powerpc_cpu::execute_mffs(uint32 opcode)
{
	fp_settle(fpscr());				// A5: FR/FI of the last operation

	// Move FPSCR to FPR(FRD); high word fff80000 like the G4 (books: undefined)
	operand_fp_dw_RD::set(this, opcode, UVAL64(0xfff8000000000000) | fpscr());

	// Set CR1 (FX, FEX, VX, VOX) if instruction has Rc set
	if (Rc::test(opcode))
		record_cr1();

	increment_pc(4);
}

void powerpc_cpu::execute_mfmsr(uint32 opcode)
{
	operand_RD::set(this, opcode, 0xf072);
	increment_pc(4);
}

template< class SPR >
void powerpc_cpu::execute_mfspr(uint32 opcode)
{
	const uint32 spr = SPR::get(this, opcode);
	uint32 d;
	switch (spr) {
	case powerpc_registers::SPR_XER:	d = xer().get();break;
	case powerpc_registers::SPR_LR:		d = lr();		break;
	case powerpc_registers::SPR_CTR:	d = ctr();		break;
	case powerpc_registers::SPR_VRSAVE:	d = vrsave();	break;
#ifdef SHEEPSHAVER
	case powerpc_registers::SPR_SDR1:	d = 0xdead001f;	break;
	case powerpc_registers::SPR_PVR: {
		extern uint32 PVR;
		d = PVR;
		break;
	}
	default: d = 0;
#else
	default: execute_illegal(opcode);
#endif
	}
	operand_RD::set(this, opcode, d);
	increment_pc(4);
}

template< class SPR >
void powerpc_cpu::execute_mtspr(uint32 opcode)
{
	const uint32 spr = SPR::get(this, opcode);
	const uint32 s = operand_RS::get(this, opcode);

	switch (spr) {
	case powerpc_registers::SPR_XER:	xer().set(s);	break;
	case powerpc_registers::SPR_LR:		lr() = s;		break;
	case powerpc_registers::SPR_CTR:	ctr() = s;		break;
	case powerpc_registers::SPR_VRSAVE:	vrsave() = s;	break;
#ifndef SHEEPSHAVER
	default: execute_illegal(opcode);
#endif
	}

	increment_pc(4);
}

// Compute with 96 bit intermediate result: (a * b) / c
static uint64 muldiv64(uint64 a, uint32 b, uint32 c)
{
	union {
		uint64 ll;
		struct {
#ifdef WORDS_BIGENDIAN
			uint32 high, low;
#else
			uint32 low, high;
#endif
		} l;
	} u, res;

	u.ll = a;
	uint64 rl = (uint64)u.l.low * (uint64)b;
	uint64 rh = (uint64)u.l.high * (uint64)b;
	rh += (rl >> 32);
	res.l.high = rh / c;
	res.l.low = (((rh % c) << 32) + (rl & 0xffffffff)) / c;
	return res.ll;
}

static inline uint64 get_tb_ticks(void)
{
	uint64 ticks;
#ifdef SHEEPSHAVER
	const uint32 TBFreq = TimebaseSpeed;
	ticks = muldiv64(GetTicks_usec(), TBFreq, 1000000);
#else
	const uint32 TBFreq = 25 * 1000 * 1000; // 25 MHz
	ticks = muldiv64((uint64)clock(), TBFreq, CLOCKS_PER_SEC);
#endif
	return ticks;
}

template< class TBR >
void powerpc_cpu::execute_mftbr(uint32 opcode)
{
	uint32 tbr = TBR::get(this, opcode);
	uint32 d = 0;
	switch (tbr) {
	case 268: d = (uint32)get_tb_ticks(); break;
	case 269: d = (get_tb_ticks() >> 32); break;
	default: execute_illegal(opcode);
	}
	operand_RD::set(this, opcode, d);
	increment_pc(4);
}

/**
 *		Instruction cache management
 **/

void powerpc_cpu::execute_invalidate_cache_range()
{
	if (cache_range.start != cache_range.end) {
		invalidate_cache_range(cache_range.start, cache_range.end);
		cache_range.start = cache_range.end = 0;
	}
}

template< class RA, class RB >
void powerpc_cpu::execute_icbi(uint32 opcode)
{
	const uint32 ea = RA::get(this, opcode) + RB::get(this, opcode);
	const uint32 block_start = ea - (ea % 32);

	if (block_start == cache_range.end) {
		// Extend region to invalidate
		cache_range.end += 32;
	}
	else {
		// New region to invalidate
		execute_invalidate_cache_range();
		cache_range.start = block_start;
		cache_range.end = cache_range.start + 32;
	}

	increment_pc(4);
}

void powerpc_cpu::execute_isync(uint32 opcode)
{
	execute_invalidate_cache_range();
	increment_pc(4);
}

/**
 *		(Fake) data cache management
 **/

template< class RA, class RB >
void powerpc_cpu::execute_dcbz(uint32 opcode)
{
	uint32 ea = RA::get(this, opcode) + RB::get(this, opcode);
	vm_memset(ea - (ea % 32), 0, 32);
	increment_pc(4);
}

/**
 *		Vector load/store instructions
 **/

template< bool SL >
void powerpc_cpu::execute_vector_load_for_shift(uint32 opcode)
{
	const uint32 ra = operand_RA_or_0::get(this, opcode);
	const uint32 rb = operand_RB::get(this, opcode);
	const uint32 ea = ra + rb;
	powerpc_vr & vD = vr(vD_field::extract(opcode));
	int j = SL ? (ea & 0xf) : (0x10 - (ea & 0xf));
	for (int i = 0; i < 16; i++)
		vD.b[ev_mixed::byte_element(i)] = j++;
	increment_pc(4);
}

template< class VD, class RA, class RB >
void powerpc_cpu::execute_vector_load(uint32 opcode)
{
	uint32 ea = RA::get(this, opcode) + RB::get(this, opcode);
	typename VD::type & vD = VD::ref(this, opcode);
	if (VD::element_size < 8)	// lve*x: other elements undefined; the G4 zeroes them
		vD.w[0] = vD.w[1] = vD.w[2] = vD.w[3] = 0;
	switch (VD::element_size) {
	case 1:
		VD::set_element(vD, (ea & 0x0f), vm_read_memory_1(ea));
		break;
	case 2:
		VD::set_element(vD, ((ea >> 1) & 0x07), vm_read_memory_2(ea & ~1));
		break;
	case 4:
		VD::set_element(vD, ((ea >> 2) & 0x03), vm_read_memory_4(ea & ~3));
		break;
	case 8:
		ea &= ~15;
		vD.w[0] = vm_read_memory_4(ea +  0);
		vD.w[1] = vm_read_memory_4(ea +  4);
		vD.w[2] = vm_read_memory_4(ea +  8);
		vD.w[3] = vm_read_memory_4(ea + 12);
		break;
	}
	increment_pc(4);
}

template< class VS, class RA, class RB >
void powerpc_cpu::execute_vector_store(uint32 opcode)
{
	uint32 ea = RA::get(this, opcode) + RB::get(this, opcode);
	typename VS::type & vS = VS::ref(this, opcode);
	switch (VS::element_size) {
	case 1:
		vm_write_memory_1(ea, VS::get_element(vS, (ea & 0x0f)));
		break;
	case 2:
		vm_write_memory_2(ea & ~1, VS::get_element(vS, ((ea >> 1) & 0x07)));
		break;
	case 4:
		vm_write_memory_4(ea & ~3, VS::get_element(vS, ((ea >> 2) & 0x03)));
		break;
	case 8:
		ea &= ~15;
		vm_write_memory_4(ea +  0, vS.w[0]);
		vm_write_memory_4(ea +  4, vS.w[1]);
		vm_write_memory_4(ea +  8, vS.w[2]);
		vm_write_memory_4(ea + 12, vS.w[3]);
		break;
	}
	increment_pc(4);
}

/**
 *	Vector arithmetic
 *
 *		OP		Operation to perform on element
 *		VD		Output operand vector
 *		VA		Input operand vector
 *		VB		Input operand vector (optional: operand_NONE)
 *		VC		Input operand vector (optional: operand_NONE)
 *		Rc		Predicate to record CR6
 *		C1		If recording CR6, do we check for '1' bits in vD?
 **/

// Non-Java mode (VSCR[NJ] = 1): denormal floats in and out count as zero,
// sign kept (AltiVec PEM; checked against a real G4). Integers: unchanged.
template< class T > static inline T vector_nj(T x) { return x; }
template<> inline float vector_nj<float>(float x)
{
	union { float f; uint32 i; } u; u.f = x;
	if ((u.i & 0x7f800000) == 0 && (u.i & 0x007fffff))
		u.i &= 0x80000000;
	return u.f;
}

// AltiVec NaN rule (G4): a NaN float result is the first NaN of vA, vB, vC,
// made quiet, else the default QNaN 7fc00000; hosts differ, so it is rebuilt.
template< class T > static inline bool vector_nan_in(T, uint32 &) { return false; }
static inline bool vector_nan_in(float x, uint32 &r)
{
	union { float f; uint32 i; } u; u.f = x;
	if (!mathlib_isnan(x))
		return false;
	r = u.i | 0x00400000;
	return true;
}
template< class D, class A, class B, class C >
static inline void vector_nan(D &, A, B, C) { }
template< class A, class B, class C >
static inline void vector_nan(float &d, A a, B b, C c)
{
	if (!mathlib_isnan(d))
		return;
	union { float f; uint32 i; } u; u.i = 0x7fc00000;
	if (!vector_nan_in(a, u.i) && !vector_nan_in(b, u.i))
		vector_nan_in(c, u.i);
	d = u.f;
}

// AltiVec always rounds to nearest; the host mode follows FPSCR[RN] for the
// scalar FPU, so float vector ops switch it only while RN != 0 (rare).
template< class T > struct vector_float { static const bool value = false; };
template<> struct vector_float<float> { static const bool value = true; };

template< class OP, class VD, class VA, class VB, class VC, class Rc, int C1 >
void powerpc_cpu::execute_vector_arith(uint32 opcode)
{
	typename VA::type const & vA = VA::const_ref(this, opcode);
	typename VB::type const & vB = VB::const_ref(this, opcode);
	typename VC::type const & vC = VC::const_ref(this, opcode);
	typename VD::type & vD = VD::ref(this, opcode);
	const int n_elements = 16 / VD::element_size;
	const bool nj = vscr().get_nj() != 0;
	const bool fround = (vector_float<typename VD::element_type>::value ||
						 vector_float<typename VB::element_type>::value) &&
						FPSCR_RN_field::extract(fpscr()) != 0;
	int old_round = 0;
	if (fround) {
		old_round = fegetround();
		fesetround(FE_TONEAREST);
	}

	for (int i = 0; i < n_elements; i++) {
		typename VA::element_type a = VA::get_element(vA, i);
		typename VB::element_type b = VB::get_element(vB, i);
		typename VC::element_type c = VC::get_element(vC, i);
		if (nj) {
			a = vector_nj(a); b = vector_nj(b); c = vector_nj(c);
		}
		typename VD::element_type d = op_apply<typename VD::element_type, OP, VA, VB, VC>::apply(a, b, c);
		if (nj)
			d = vector_nj(d);
		vector_nan(d, a, b, c);
		if (VD::saturate(d))
			vscr().set_sat(1);
		VD::set_element(vD, i, d);
	}
	if (fround)
		fesetround(old_round);

	// Propagate all conditions to CR6
	if (Rc::test(opcode))
		record_cr6(vD, C1);

	increment_pc(4);
}

/**
 *	Vector mixed arithmetic
 *
 *		OP		Operation to perform on element
 *		VD		Output operand vector
 *		VA		Input operand vector
 *		VB		Input operand vector (optional: operand_NONE)
 *		VC		Input operand vector (optional: operand_NONE)
 **/

template< class OP, class VD, class VA, class VB, class VC >
void powerpc_cpu::execute_vector_arith_mixed(uint32 opcode)
{
	typename VA::type const & vA = VA::const_ref(this, opcode);
	typename VB::type const & vB = VB::const_ref(this, opcode);
	typename VC::type const & vC = VC::const_ref(this, opcode);
	typename VD::type & vD = VD::ref(this, opcode);
	const int n_elements = 16 / VD::element_size;
	const int n_sub_elements = 4 / VA::element_size;

	for (int i = 0; i < n_elements; i++) {
		const typename VC::element_type c = VC::get_element(vC, i);
		typename VD::element_type d = c;
		for (int j = 0; j < n_sub_elements; j++) {
			const typename VA::element_type a = VA::get_element(vA, i * n_sub_elements + j);
			const typename VB::element_type b = VB::get_element(vB, i * n_sub_elements + j);
			d += op_apply<typename VD::element_type, OP, VA, VB, null_vector_operand>::apply(a, b, c);
		}
		if (VD::saturate(d))
			vscr().set_sat(1);
		VD::set_element(vD, i, d);
	}

	increment_pc(4);
}

/**
 *	Vector odd/even arithmetic
 *
 *		ODD		Flag: are we computing every odd element?
 *		OP		Operation to perform on element
 *		VD		Output operand vector
 *		VA		Input operand vector
 *		VB		Input operand vector (optional: operand_NONE)
 *		VC		Input operand vector (optional: operand_NONE)
 **/

template< int ODD, class OP, class VD, class VA, class VB, class VC >
void powerpc_cpu::execute_vector_arith_odd(uint32 opcode)
{
	typename VA::type const & vA = VA::const_ref(this, opcode);
	typename VB::type const & vB = VB::const_ref(this, opcode);
	typename VC::type const & vC = VC::const_ref(this, opcode);
	typename VD::type & vD = VD::ref(this, opcode);
	const int n_elements = 16 / VD::element_size;

	for (int i = 0; i < n_elements; i++) {
		const typename VA::element_type a = VA::get_element(vA, (i * 2) + ODD);
		const typename VB::element_type b = VB::get_element(vB, (i * 2) + ODD);
		const typename VC::element_type c = VC::get_element(vC, (i * 2) + ODD);
		typename VD::element_type d = op_apply<typename VD::element_type, OP, VA, VB, VC>::apply(a, b, c);
		if (VD::saturate(d))
			vscr().set_sat(1);
		VD::set_element(vD, i, d);
	}

	increment_pc(4);
}

/**
 *	Vector merge instructions
 *
 *		OP		Operation to perform on element
 *		VD		Output operand vector
 *		VA		Input operand vector
 *		VB		Input operand vector (optional: operand_NONE)
 *		VC		Input operand vector (optional: operand_NONE)
 *		LO		Flag: use lower part of element
 **/

template< class VD, class VA, class VB, int LO >
void powerpc_cpu::execute_vector_merge(uint32 opcode)
{
	typename VA::type const & vA = VA::const_ref(this, opcode);
	typename VB::type const & vB = VB::const_ref(this, opcode);
	typename VD::type & vD = VD::ref(this, opcode);
	const int n_elements = 16 / VD::element_size;

	// Compute into a temporary: vD often aliases vA or vB in real AltiVec
	// code, and hardware reads all sources before writing vD.
	powerpc_vr tmp;
	for (int i = 0; i < n_elements; i += 2) {
		VD::set_element(tmp, i    , VA::get_element(vA, (i / 2) + LO * (n_elements / 2)));
		VD::set_element(tmp, i + 1, VB::get_element(vB, (i / 2) + LO * (n_elements / 2)));
	}
	vD = tmp;

	increment_pc(4);
}

/**
 *	Vector pack/unpack instructions
 *
 *		OP		Operation to perform on element
 *		VD		Output operand vector
 *		VA		Input operand vector
 *		VB		Input operand vector (optional: operand_NONE)
 *		VC		Input operand vector (optional: operand_NONE)
 *		LO		Flag: use lower part of element
 **/

template< class VD, class VA, class VB >
void powerpc_cpu::execute_vector_pack(uint32 opcode)
{
	typename VA::type const & vA = VA::const_ref(this, opcode);
	typename VB::type const & vB = VB::const_ref(this, opcode);
	typename VD::type & vD = VD::ref(this, opcode);
	const int n_elements = 16 / VD::element_size;
	const int n_pivot = n_elements / 2;

	// Temp dest: pack narrows vA/vB into vD; an in-place vD (==vA or ==vB)
	// would otherwise overwrite source bytes still needed by later elements.
	powerpc_vr tmp;
	for (int i = 0; i < n_elements; i++) {
		typename VD::element_type d;
		if (i < n_pivot)
			d = VA::get_element(vA, i);
		else
			d = VB::get_element(vB, i - n_pivot);
		if (VD::saturate(d))
			vscr().set_sat(1);
		VD::set_element(tmp, i, d);
	}
	vD = tmp;

	increment_pc(4);
}

template< int LO, class VD, class VA >
void powerpc_cpu::execute_vector_unpack(uint32 opcode)
{
	typename VA::type const & vA = VA::const_ref(this, opcode);
	typename VD::type & vD = VD::ref(this, opcode);
	const int n_elements = 16 / VD::element_size;

	// Temp dest: unpack widens vA into vD; an in-place vD (==vA) would
	// overwrite source elements still needed by later iterations.
	powerpc_vr tmp;
	for (int i = 0; i < n_elements; i++)
		VD::set_element(tmp, i, VA::get_element(vA, i + LO * n_elements));
	vD = tmp;

	increment_pc(4);
}

void powerpc_cpu::execute_vector_pack_pixel(uint32 opcode)
{
	powerpc_vr const & vA = vr(vA_field::extract(opcode));
	powerpc_vr const & vB = vr(vB_field::extract(opcode));
	powerpc_vr & vD = vr(vD_field::extract(opcode));

	// Temp dest: guard against in-place vD (==vA or ==vB).
	powerpc_vr tmp;
	for (int i = 0; i < 4; i++) {
		const uint32 a = vA.w[i];
		tmp.h[ev_mixed::half_element(i)] = ((a >> 9) & 0xfc00) | ((a >> 6) & 0x03e0) | ((a >> 3) & 0x001f);
		const uint32 b = vB.w[i];
		tmp.h[ev_mixed::half_element(i + 4)] = ((b >> 9) & 0xfc00) | ((b >> 6) & 0x03e0) | ((b >> 3) & 0x001f);
	}
	vD = tmp;

	increment_pc(4);
}

template< int LO >
void powerpc_cpu::execute_vector_unpack_pixel(uint32 opcode)
{
	powerpc_vr const & vB = vr(vB_field::extract(opcode));
	powerpc_vr & vD = vr(vD_field::extract(opcode));

	// Temp dest: guard against in-place vD (==vB).
	powerpc_vr tmp;
	for (int i = 0; i < 4; i++) {
		const uint32 h = vB.h[ev_mixed::half_element(i + LO * 4)];
		tmp.w[i] = (((h & 0x8000) ? 0xff000000 : 0) |
				   ((h & 0x7c00) << 6) |
				   ((h & 0x03e0) << 3) |
				   (h & 0x001f));
	}

	vD = tmp;
	increment_pc(4);
}

/**
 *	Vector shift instructions
 *
 *		SD		Shift direction: left (-1), right (+1)
 *		OP		Operation to perform on element
 *		VD		Output operand vector
 *		VA		Input operand vector
 *		VB		Input operand vector (optional: operand_NONE)
 *		VC		Input operand vector (optional: operand_NONE)
 *		SH		Shift count operand
 **/

template< int SD >
void powerpc_cpu::execute_vector_shift(uint32 opcode)
{
	powerpc_vr const & vA = vr(vA_field::extract(opcode));
	powerpc_vr const & vB = vr(vB_field::extract(opcode));
	powerpc_vr & vD = vr(vD_field::extract(opcode));

	// The contents of the low-order three bits of all byte
	// elements in vB must be identical to vB[125-127]; otherwise
	// the value placed into vD is undefined.
	const int sh = vB.b[ev_mixed::byte_element(15)] & 7;
	if (sh == 0) {
		for (int i = 0; i < 4; i++)
			vD.w[i] = vA.w[i];
	}
	else {
		uint32 prev_bits = 0;
		if (SD < 0) {
			for (int i = 3; i >= 0; i--) {
				uint32 next_bits = vA.w[i] >> (32 - sh);
				vD.w[i] = ((vA.w[i] << sh) | prev_bits);
				prev_bits = next_bits;
			}
		}
		else if (SD > 0) {
			for (int i = 0; i < 4; i++) {
				uint32 next_bits = vA.w[i] << (32 - sh);
				vD.w[i] = ((vA.w[i] >> sh) | prev_bits);
				prev_bits = next_bits;
			}
		}
	}

	increment_pc(4);
}

template< int SD, class VD, class VA, class VB, class SH >
void powerpc_cpu::execute_vector_shift_octet(uint32 opcode)
{
	typename VA::type const & vA = VA::const_ref(this, opcode);
	typename VB::type const & vB = VB::const_ref(this, opcode);
	typename VD::type & vD = VD::ref(this, opcode);

	// Temp dest: vsldoi with vD == vB (incl. the rotate idiom vsldoi vX,vX,vX,n)
	// and an in-place vsro (vD == vA) would read bytes already written.
	const int sh = SH::get(this, opcode);
	powerpc_vr tmp;
	if (SD < 0) {
		for (int i = 0; i < 16; i++) {
			if (i + sh < 16)
				VD::set_element(tmp, i, VA::get_element(vA, i + sh));
			else
				VD::set_element(tmp, i, VB::get_element(vB, i - (16 - sh)));
		}
	}
	else if (SD > 0) {
		for (int i = 0; i < 16; i++) {
			if (i < sh)
				VD::set_element(tmp, i, VB::get_element(vB, 16 - (i - sh)));
			else
				VD::set_element(tmp, i, VA::get_element(vA, i - sh));
		}
	}
	vD = tmp;

	increment_pc(4);
}

/**
 *	Vector splat instructions
 *
 *		OP		Operation to perform on element
 *		VD		Output operand vector
 *		VA		Input operand vector
 *		VB		Input operand vector (optional: operand_NONE)
 *		IM		Immediate value to replicate
 **/

template< class OP, class VD, class VB, bool IM >
void powerpc_cpu::execute_vector_splat(uint32 opcode)
{
	typename VD::type & vD = VD::ref(this, opcode);
	const int n_elements = 16 / VD::element_size;

	uint32 value;
	if (IM)
		value = OP::apply(vUIMM_field::extract(opcode));
	else {
		typename VB::type const & vB = VB::const_ref(this, opcode);
		const int n = vUIMM_field::extract(opcode) & (n_elements - 1);
		value = OP::apply(VB::get_element(vB, n));
	}

	for (int i = 0; i < n_elements; i++)
		VD::set_element(vD, i, value);

	increment_pc(4);
}

/**
 *	Vector sum instructions
 *
 *		SZ		Size of destination vector elements
 *		VD		Output operand vector
 *		VA		Input operand vector
 *		VB		Input operand vector (optional: operand_NONE)
 **/

template< int SZ, class VD, class VA, class VB >
void powerpc_cpu::execute_vector_sum(uint32 opcode)
{
	typename VA::type const & vA = VA::const_ref(this, opcode);
	typename VB::type const & vB = VB::const_ref(this, opcode);
	typename VD::type & vD = VD::ref(this, opcode);
	typename VD::element_type d;
	
	switch (SZ) {
	case 1: // vsum
		d = VB::get_element(vB, 3);
		for (int j = 0; j < 4; j++)
			d += VA::get_element(vA, j);
		if (VD::saturate(d))
			vscr().set_sat(1);
		VD::set_element(vD, 0, 0);
		VD::set_element(vD, 1, 0);
		VD::set_element(vD, 2, 0);
		VD::set_element(vD, 3, d);
		break;

	case 2: // vsum2
		for (int i = 0; i < 4; i += 2) {
			d = VB::get_element(vB, i + 1);
			for (int j = 0; j < 2; j++)
				d += VA::get_element(vA, i + j);
			if (VD::saturate(d))
				vscr().set_sat(1);
			VD::set_element(vD, i + 0, 0);
			VD::set_element(vD, i + 1, d);
		}
		break;

	case 4: // vsum4
		for (int i = 0; i < 4; i += 1) {
			d = VB::get_element(vB, i);
			const int n_elements = 4 / VA::element_size;
			for (int j = 0; j < n_elements; j++)
				d += VA::get_element(vA, i * n_elements + j);
			if (VD::saturate(d))
				vscr().set_sat(1);
			VD::set_element(vD, i, d);
		}
		break;
	}

	increment_pc(4);
}

/**
 *		Misc vector instructions
 **/

void powerpc_cpu::execute_vector_permute(uint32 opcode)
{
	powerpc_vr const & vA = vr(vA_field::extract(opcode));
	powerpc_vr const & vB = vr(vB_field::extract(opcode));
	powerpc_vr const & vC = vr(vC_field::extract(opcode));
	powerpc_vr & vD = vr(vD_field::extract(opcode));

	// Temp dest: any byte of vD may come from any byte of vA or vB, so an
	// in-place vD (==vA or ==vB) would read bytes already written.
	powerpc_vr tmp;
	for (int i = 0; i < 16; i++) {
		const int ei = ev_mixed::byte_element(i);
		const int n  = vC.b[ei] & 0x1f;
		const int en = ev_mixed::byte_element(n & 0xf);
		tmp.b[ei] = (n & 0x10) ? vB.b[en] : vA.b[en];
	}
	vD = tmp;

	increment_pc(4);
}

void powerpc_cpu::execute_mfvscr(uint32 opcode)
{
	const int vD = vD_field::extract(opcode);
	vr(vD).w[0] = 0;
	vr(vD).w[1] = 0;
	vr(vD).w[2] = 0;
	vr(vD).w[3] = vscr().get();
	increment_pc(4);
}

void powerpc_cpu::execute_mtvscr(uint32 opcode)
{
	const int vB = vB_field::extract(opcode);
	vscr().set(vr(vB).w[3] & 0x00010001);	// only NJ and SAT exist
	increment_pc(4);
}

/**
 *		Explicit template instantiations
 **/

#include "ppc-execute-impl.cpp"
