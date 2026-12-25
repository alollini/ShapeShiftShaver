/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Ptolemy-Ports: what translated code does not do itself. First, arithmetic: numbers that are not ordinary (infinite, not a
 * number, too small), results with an exception enabled, the G4's estimates. The interpreter took 200 to 700 ns for each, and a
 * program whose sums have overflowed does nothing else (Xbench's two decimal tests); g4.c takes 20 to 40 ns. Included by
 * translator.c. */
#include <emmintrin.h>
#include "g4.h"
void pp_g4_fres(void), pp_g4_frsqrte(void), pp_g4_lanes(void); /* for emit_call (fma.h): their own way of handing over */
/* vaddfp, vsubfp. Intel's rules, but for the sign of a new "not a number", and AltiVec's "tiny is zero" when it is on. */
static __m128i pp_swap(__m128i v) {
    v = _mm_or_si128(_mm_slli_epi16(v, 8), _mm_srli_epi16(v, 8));
    return _mm_or_si128(_mm_slli_epi32(v, 16), _mm_srli_epi32(v, 16));
}
static __m128 pp_tiny(__m128 v, int zero) {
    const __m128i e = _mm_set1_epi32(0x7F800000), s = _mm_set1_epi32((int)0x80000000);
    __m128i x = _mm_castps_si128(v), t = _mm_cmpeq_epi32(_mm_and_si128(x, e), _mm_setzero_si128());
    return zero ? _mm_castsi128_ps(_mm_andnot_si128(_mm_andnot_si128(s, t), x)) : v;
}
static int pp_vector(CPU *c, uint32_t in) {
    unsigned xo = in & 2047;
    if (xo != 0x00A && xo != 0x04A)
        return 0;
    int zero = c->vscr >> 16 & 1;
    __m128 a = pp_tiny(_mm_castsi128_ps(pp_swap(_mm_loadu_si128((void *)c->vr[in >> 16 & 31]))), zero),
           b = pp_tiny(_mm_castsi128_ps(pp_swap(_mm_loadu_si128((void *)c->vr[in >> 11 & 31]))), zero);
    __m128 r = a, number = _mm_cmpord_ps(a, b);
    if (xo == 0x00A) /* not _mm_add_ps: the compiler may exchange its terms, and of two "not a number" the first counts */
        __asm__("addps %1, %0" : "+x"(r) : "x"(b));
    else
        r = _mm_sub_ps(a, b);
    r = pp_tiny(r, zero);
    __m128 fresh = _mm_andnot_ps(_mm_cmpord_ps(r, r), number); /* infinity less infinity */
    r = _mm_andnot_ps(_mm_and_ps(fresh, _mm_set1_ps(-0.f)), r);
    _mm_storeu_si128((void *)c->vr[in >> 21 & 31], pp_swap(_mm_castps_si128(r)));
    return 1;
}

/* "Has this screen an accelerator?" (IOAccelFindAccelerator, Mac OS X). The window server keeps the answer only when it is yes;
 * without one it asks again before each picture, and each time the kernel writes all it knows of the card as XML and the server
 * reads it: 1 ms, two thirds of a small update. While PP's card only shows pictures (machine.c) the answer is known: the same
 * "no" as the function's own, at once. The function is known by its first instructions; nothing in the guest changes. */
int pp_no_accelerator;
static uint32_t pp_known; /* where it is */
static int pp_is_known(const uint8_t *p) {
    static const uint32_t code[] = {0x7C0802A6, 0xBF41FFE8, 0x429F0005, 0x7C7D1B78, 0x7C9C2378, 0x38600000, 0x7FE802A6, 0x7CBB2B78,
                                    0x90010008, 0x38000000, 0x9421FF90, 0x90040000, 0x90050000, 0x38810038, 0x9001003C};
    for (unsigned i = 0; i < sizeof code / 4; i++)
        if (code[i] != (uint32_t)(p[4 * i] << 24 | p[4 * i + 1] << 16 | p[4 * i + 2] << 8 | p[4 * i + 3]))
            return 0;
    return 1;
}
/* The translator, at each instruction: 1, it is this function: leave it to pp_step. */
static int pp_leave(uint32_t pc, uint32_t in, const uint8_t *page) {
    if (in != 0x7C0802A6 || !pp_no_accelerator || !page || (pc & 0xFFF) > 0x1000 - 60 || !pp_is_known(page + (pc & 0xFFF)))
        return 0;
    pp_known = pc;
    return 1;
}
/* What the translator leaves to the interpreter, one instruction. The common engine's calls to the host come here too: every word
 * of operation 6 (PowerPC has none), with CPU.pc already at the next instruction and every register in its place. The host may
 * start jit_run again inside: it ends when CPU.halted is set, which the host then clears. */
int (*pt_jit_call)(CPU *c, uint32_t instruction);
/* The system empties a page (dcbz on its first line, without translation) to give it to a program: the code it held goes now. A
 * real G4 keeps 32 KB of code, and has long forgotten it; we keep all, until the system says "this is code" (icbi). Tiger says it
 * of what it reads from a disk, not of an empty page that a program fills by itself: one that does not say it either, and gets
 * the page of a program that has just ended at the same address, ran the other's code, once in 250 (the lab's own loader). */
static void pp_emptied(uint32_t page);
static int pp_step(CPU *c) {
    uint8_t code[60];
    uint32_t w;
    if (pt_jit_call && !c->irq && !ppc_peek_insn32(c, c->pc, &w) && w >> 26 == 6) {
        c->pc += 4;
        return pt_jit_call(c, w);
    }
    if (!(c->msr & (MSR_DR | MSR_PR)) && c->sys == 2 && !ppc_peek_insn32(c, c->pc, &w) && (w & 0xFC0007FE) == 0x7C0007EC)
        pp_emptied(((w >> 16 & 31 ? c->gpr[w >> 16 & 31] : 0) + c->gpr[w >> 11 & 31]) >> 12);
    if (c->pc != pp_known || !pp_known)
        return interp_step(c);
    for (unsigned i = 0; i < 60; i += 4)
        if (ppc_peek_insn32(c, c->pc + i, &w))
            return interp_step(c);
        else
            code[i] = (uint8_t)(w >> 24), code[i + 1] = (uint8_t)(w >> 16), code[i + 2] = (uint8_t)(w >> 8), code[i + 3] = (uint8_t)w;
    if (!pp_is_known(code) || c->irq) /* an interrupt first, as the interpreter does */
        return interp_step(c);
    if (ppc_st(c, c->gpr[4], 4, 0) || ppc_st(c, c->gpr[5], 4, 0)) /* a page to bring in: the same again after it */
        return 0;
    c->gpr[3] = 0xE00002BC; /* kIOReturnError */
    c->pc = c->lr & ~3u;
    return 0;
}
