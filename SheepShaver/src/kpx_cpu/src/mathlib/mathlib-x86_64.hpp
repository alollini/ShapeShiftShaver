/*
 *  mathlib-x86_64.hpp - Math library wrapper, x86-64 specific code
 *  Code largely derived from GNU libc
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

#ifndef MATHLIB_X86_64_H
#define MATHLIB_X86_64_H

// Fused multiply-add (0.1.53). The C library's fma() is exact, but on
// processors without FMA3 (Mac Pro 2013, Mac mini 2012: Ivy Bridge) glibc
// computes it in software and changes the FPU environment at each call:
// ~400 cycles per fmadd (FP loops 13x slower than with FMA3; GaiaVoyage on
// the Mac Pro 2013: 100x slower than the G4). Here: the FMA3 instruction when
// the processor has it, else the exact sum computed with integers
// (mathlib.cpp), else the C library. Same results bit for bit, same inexact
// and overflow flags, in every rounding mode (tools/kprobe/test_fma).
#if defined(__GNUC__) && defined(__SIZEOF_INT128__)
extern int mathlib_fma_way;				// 0 not chosen yet, 1 FMA3, 2 integers, 3 C library
extern int mathlib_fma_choose(void);
extern double mathlib_fma_fma3(double x, double y, double z);
extern float mathlib_fmaf_fma3(float x, float y, float z);
extern double mathlib_fma_int(double x, double y, double z);
extern float mathlib_fmaf_rn_int(float x, float y, float z);	// round to nearest only

static inline int mathlib_fma_how(void)
{
	const int w = mathlib_fma_way;
	return w ? w : mathlib_fma_choose();
}
static inline double mathlib_fmadd(double x, double y, double z)
{
	const int w = mathlib_fma_how();
	if (w == 1) return mathlib_fma_fma3(x, y, z);
	if (w == 2) return mathlib_fma_int(x, y, z);
	return fma(x, y, z);
}
static inline float mathlib_fmadd(float x, float y, float z)
{
	if (mathlib_fma_how() == 1) return mathlib_fmaf_fma3(x, y, z);
	return fmaf(x, y, z);
}
#define mathlib_fmadd(x, y, z) (mathlib_fmadd)(x, y, z)
// (-z must not flip the sign of a NaN operand: NaNs propagate unchanged)
static inline double mathlib_fmsub(double x, double y, double z)
{
	return (mathlib_fmadd)(x, y, z != z ? z : -z);
}
static inline float mathlib_fmsub(float x, float y, float z)
{
	return (mathlib_fmadd)(x, y, z != z ? z : -z);
}
#define mathlib_fmsub(x, y, z) (mathlib_fmsub)(x, y, z)
// AltiVec vmaddfp/vnmsubfp: x*y+z rounded once to single, to nearest (the
// caller makes the host round to nearest for vector float operations)
static inline float mathlib_vmaddf(float x, float y, float z)
{
	const int w = mathlib_fma_how();
	if (w == 1) return mathlib_fmaf_fma3(x, y, z);
	if (w == 2) return mathlib_fmaf_rn_int(x, y, z);
	return fmaf(x, y, z);
}
#define MATHLIB_HAVE_VMADDF 1
#endif

// 7.12.9.5  The lrint and llrint functions
#if defined(__GNUC__)
#define mathlib_lrint(x)													\
({ long int __result;														\
   __asm__ __volatile__ ("cvtsd2si %1, %0" : "=r" (__result) : "x" (x));	\
  __result; })
#endif

#endif /* MATHLIB_X86_64_H */
