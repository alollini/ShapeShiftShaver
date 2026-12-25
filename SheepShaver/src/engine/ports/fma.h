/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Ptolemy-Ports: the PowerPC's multiply-add on processors without FMA3: Intel's before 2013 (Mac Pro 2013, Mac mini 2012, all
 * older ones), and its small ones until 2021. PsychoSync's translator hands each one to the interpreter there: 70 times
 * slower. Here they are computed as exactly, rounded once, by other means. Then, for every processor, what FPSCR says of
 * results. Included by translator.c alone.
 *
 * Routines called from translated code: xmm0 * xmm2 + xmm1 in xmm0. They may change xmm1 to xmm5, rax and rdx; the exact ones
 * change nothing but their result and rdx. In translated code, rounding is to nearest unless it says otherwise (ldmxcsr). */

#include <cpuid.h>
#include <stdlib.h>

/* pp_fma_bits (fma-bits.c): double, any rounding mode, any number, and MXCSR's inexact flag. It keeps every register.
 * Called from translated code: */
#define ASM_FN(name) __attribute__((naked, used)) static void name(void)
#define MINUS_B "pcmpeqd %xmm3, %xmm3\n\tpsllq $63, %xmm3\n\tpxor %xmm3, %xmm1\n\t"
#define FMA_EXACT /* xmm0 * xmm2 + xmm1 */                                                                                  \
    "pushq %rax\n\tpushq %rcx\n\tpushq %rsi\n\tpushq %rdi\n\tsubq $8, %rsp\n\tstmxcsr (%rsp)\n\t"                             \
    "movq %xmm0, %rdi\n\tmovq %xmm2, %rsi\n\tmovq %xmm1, %rdx\n\tmovq %rsp, %rcx\n\tcall pp_fma_bits\n\t"                       \
    "movq %rax, %xmm0\n\tldmxcsr (%rsp)\n\taddq $8, %rsp\n\tpopq %rdi\n\tpopq %rsi\n\tpopq %rcx\n\tpopq %rax\n\tret"
ASM_FN(fmadd_exact) { __asm__(FMA_EXACT); }
ASM_FN(fmsub_exact) { __asm__(MINUS_B FMA_EXACT); }

/* Double, to nearest, when more than 8 bits are lost at the top, as in the last steps of a square root. Then a*c rounded,
 * plus b, is exact; and what that rounding has lost is a small whole number: the last 64 bits of the product of the digits,
 * less those of p. One rounding is left, the right one. Microsoft's way of calling: it keeps xmm6 to xmm15. */
uint64_t fma_whole(uint64_t a, uint64_t c, uint64_t b, uint32_t *mxcsr) __asm__("pp_fma_bits") __attribute__((sysv_abi));
typedef union {
    double d;
    uint64_t u;
} Bits;
__attribute__((ms_abi, used, noinline)) static double fma_lost(double a, double b, double c) __asm__("pp_fma_lost");
__attribute__((ms_abi, used, noinline)) static double fma_lost(double a, double b, double c) {
    Bits x = {a}, y = {c}, p = {a * c}, unit;
    uint64_t ex = x.u >> 52 & 0x7FF, ey = y.u >> 52 & 0x7FF, one = UINT64_C(1) << 52;
#define WHOLE(v) (((v).u & (one - 1)) | one)
    if (!ex || !ey || ex + ey < 1128) { /* too small for this */
        uint32_t mxcsr = 0x1F80;
        return ((Bits){.u = fma_whole(x.u, y.u, ((Bits){b}).u, &mxcsr)}).d;
    }
    int64_t low = (int64_t)(WHOLE(x) * WHOLE(y) - (WHOLE(p) << ((p.u >> 52 & 0x7FF) - ex - ey + 1075)));
    unit.u = (ex + ey - 1127) << 52 | (p.u & UINT64_C(1) << 63);
    return (p.d + b) + (double)low * unit.d;
}
/* Double, to nearest: the old floating-point unit has 11 more bits. Its sum, rounded a second time, is the right one unless
 * those bits are one half, 1024, give or take 1: once in 700, then the exact way. Why: with no bit lost at the top, product
 * and sum are each half a unit off at most. With some lost, the sum is exact and only the product is off, by half of its own
 * unit at most; the sum and the halves are multiples of that unit as long as 10 bits at most are lost (b less than 2^9 times
 * the result). With more, the way above. */
/* The old unit stops for 300 ns at an infinity, a "not a number", or a result too small or too large. An ordinary product and
 * sum tell first; those go the exact way. */
#define FMA_DOUBLE                                                                                                          \
    "movapd %xmm0, %xmm3\n\tmulsd %xmm2, %xmm3\n\taddsd %xmm1, %xmm3\n\tmovq %xmm3, %rax\n\taddq %rax, %rax\n\t"               \
    "leaq -1(%rax), %rdx\n\tshrq $53, %rax\n\tsubl $1, %eax\n\tcmpl $2046, %eax\n\tjae 3f\n\t4: "                           \
    "subq $40, %rsp\n\tmovsd %xmm0, (%rsp)\n\tmovsd %xmm2, 8(%rsp)\n\tmovsd %xmm1, 16(%rsp)\n\t"                              \
    "fldl (%rsp)\n\tfmull 8(%rsp)\n\tfaddl 16(%rsp)\n\tfstl 24(%rsp)\n\tfstpt (%rsp)\n\t"                                     \
    "movl (%rsp), %edx\n\taddl $-1023, %edx\n\tandl $2047, %edx\n\tcmpl $2, %edx\n\t"                                         \
    "movsd 24(%rsp), %xmm3\n\tmovzwl 30(%rsp), %eax\n\tmovzwl 22(%rsp), %edx\n\tleaq 40(%rsp), %rsp\n\tjbe 1f\n\t"             \
    "andl $0x7FF0, %eax\n\tandl $0x7FF0, %edx\n\taddl $0x80, %eax\n\tcmpl %edx, %eax\n\tjb 2f\n\t"                           \
    "movapd %xmm3, %xmm0\n\tret\n\t"                                                                                       \
    "2: pushq %rcx\n\tpushq %r8\n\tpushq %r9\n\tpushq %r10\n\tpushq %r11\n\tsubq $32, %rsp\n\tcall pp_fma_lost\n\t"          \
    "addq $32, %rsp\n\tpopq %r11\n\tpopq %r10\n\tpopq %r9\n\tpopq %r8\n\tpopq %rcx\n\tret\n\t"                              \
    "3: cmpq $-1, %rdx\n\tje 4b\n\t1: " FMA_EXACT
ASM_FN(fmadd_double) { __asm__(FMA_DOUBLE); }
ASM_FN(fmsub_double) { __asm__(MINUS_B FMA_DOUBLE); }

/* Single, any rounding mode: in double the product is exact, and a sum that is not in the middle of two singles rounds as
 * the exact one does. In the middle, what the sum has lost decides: it moves that much. */
#define FMA_SINGLE                                                                                                          \
    "cvtss2sd %xmm0, %xmm0\n\tcvtss2sd %xmm2, %xmm2\n\tcvtss2sd %xmm1, %xmm1\n\tmulsd %xmm2, %xmm0\n\t"                       \
    "movapd %xmm0, %xmm3\n\taddsd %xmm1, %xmm0\n\tmovd %xmm0, %edx\n\tandl $0x1FFFFFFF, %edx\n\t"                             \
    "cmpl $0x10000000, %edx\n\tje 1f\n\t2: cvtsd2ss %xmm0, %xmm0\n\tret\n\t"                                                 \
    "1: movapd %xmm0, %xmm4\n\tsubsd %xmm3, %xmm4\n\tmovapd %xmm0, %xmm5\n\tsubsd %xmm4, %xmm5\n\tsubsd %xmm5, %xmm3\n\t"       \
    "subsd %xmm4, %xmm1\n\taddsd %xmm1, %xmm3\n\txorpd %xmm5, %xmm5\n\tucomisd %xmm5, %xmm3\n\tje 2b\n\t"                     \
    "xorpd %xmm0, %xmm3\n\tmovmskpd %xmm3, %edx\n\tandl $1, %edx\n\tnegl %edx\n\tleal 1(%rdx,%rdx), %edx\n\t"                 \
    "movslq %edx, %rdx\n\tmovq %rdx, %xmm3\n\tpaddq %xmm3, %xmm0\n\tjmp 2b"
ASM_FN(fmadd_single) { __asm__(FMA_SINGLE); }
ASM_FN(fmsub_single) { __asm__("pcmpeqd %xmm3, %xmm3\n\tpslld $31, %xmm3\n\tpxor %xmm3, %xmm1\n\t" FMA_SINGLE); }

/* AltiVec's four singles, the same way, four doubles at a time. The exact one takes xmm3 * xmm2 + xmm1 to xmm3: every sum
 * that has lost something ends in a 1 (rounding "to odd"), and rounds then as the exact one, also below 2^-126. */
__attribute__((used, aligned(32))) static const uint64_t fma_low29[4] __asm__("pp_fma_low29") = {
        0x1FFFFFFF, 0x1FFFFFFF, 0x1FFFFFFF, 0x1FFFFFFF};
#define ONE64 UINT64_C(0x3FF0000000000000)
__attribute__((used, aligned(32))) static const uint64_t fma_one[4] __asm__("pp_fma_one") = {ONE64, ONE64, ONE64, ONE64};
__attribute__((used, aligned(32))) static const uint64_t fma_half[4] __asm__("pp_fma_half") = {
        ONE64 | 0x10000000, ONE64 | 0x10000000, ONE64 | 0x10000000, ONE64 | 0x10000000};
#define FMA_FOUR_EXACT                                                                                                      \
    "subq $56, %rsp\n\tmovups %xmm0, (%rsp)\n\tmovups %xmm1, 16(%rsp)\n\tmovups %xmm2, 32(%rsp)\n\t"                          \
    "vcvtps2pd %xmm3, %ymm0\n\tvcvtps2pd %xmm2, %ymm2\n\tvcvtps2pd %xmm1, %ymm1\n\tvmulpd %ymm2, %ymm0, %ymm0\n\t"            \
    "vaddpd %ymm1, %ymm0, %ymm3\n\tvsubpd %ymm0, %ymm3, %ymm4\n\tvsubpd %ymm4, %ymm3, %ymm5\n\t"                              \
    "vsubpd %ymm5, %ymm0, %ymm5\n\tvsubpd %ymm4, %ymm1, %ymm4\n\tvaddpd %ymm4, %ymm5, %ymm4\n\t" /* what is lost */          \
    "vxorpd %ymm0, %ymm0, %ymm0\n\tvcmppd $12, %ymm0, %ymm4, %ymm0\n\tvxorpd %ymm3, %ymm4, %ymm5\n\t"                         \
    "vpsrad $31, %xmm5, %xmm1\n\tvpshufd $0xF5, %xmm1, %xmm1\n\tvpand %xmm0, %xmm1, %xmm1\n\tvpaddq %xmm1, %xmm3, %xmm1\n\t"    \
    "vpsrlq $63, %xmm0, %xmm2\n\tvpor %xmm2, %xmm1, %xmm1\n\tvextractf128 $1, %ymm5, %xmm5\n\t"                               \
    "vextractf128 $1, %ymm0, %xmm0\n\tvextractf128 $1, %ymm3, %xmm3\n\tvpsrad $31, %xmm5, %xmm5\n\t"                          \
    "vpshufd $0xF5, %xmm5, %xmm5\n\tvpand %xmm0, %xmm5, %xmm5\n\tvpaddq %xmm5, %xmm3, %xmm3\n\tvpsrlq $63, %xmm0, %xmm0\n\t"    \
    "vpor %xmm0, %xmm3, %xmm3\n\tvcvtpd2psx %xmm1, %xmm1\n\tvcvtpd2psx %xmm3, %xmm3\n\tvmovlhps %xmm3, %xmm1, %xmm3\n\t"        \
    "vzeroupper\n\tmovups (%rsp), %xmm0\n\tmovups 16(%rsp), %xmm1\n\tmovups 32(%rsp), %xmm2\n\taddq $56, %rsp\n\tret"
ASM_FN(fmadd_four_exact) { __asm__(FMA_FOUR_EXACT); }
#define FMA_FOUR                                                                                                            \
    "vcvtps2pd %xmm0, %ymm3\n\tvcvtps2pd %xmm2, %ymm4\n\tvmulpd %ymm4, %ymm3, %ymm3\n\tvcvtps2pd %xmm1, %ymm4\n\t"            \
    "vaddpd %ymm4, %ymm3, %ymm3\n\tvandpd pp_fma_low29(%rip), %ymm3, %ymm4\n\tvorpd pp_fma_one(%rip), %ymm4, %ymm4\n\t"       \
    "vcmpeqpd pp_fma_half(%rip), %ymm4, %ymm4\n\tvtestpd %ymm4, %ymm4\n\tjnz 1f\n\t"                                         \
    "vcvtpd2psy %ymm3, %xmm0\n\tvzeroupper\n\tret\n\t"                                                                      \
    "1: movaps %xmm0, %xmm3\n\tcall 2f\n\tmovaps %xmm3, %xmm0\n\tret\n\t2: " FMA_FOUR_EXACT
ASM_FN(fmadd_four) { __asm__(FMA_FOUR); }
#define MINUS_B4 "pcmpeqd %xmm4, %xmm4\n\tpslld $31, %xmm4\n\tpxor %xmm4, %xmm1\n\t"
ASM_FN(fmsub_four) { __asm__(MINUS_B4 FMA_FOUR); }
ASM_FN(fmsub_four_exact) { /* b comes back as it was */
    __asm__(MINUS_B4 "call 3f\n\t" MINUS_B4 "ret\n\t3: " FMA_FOUR_EXACT);
}

/* The same without AVX: one after the other, in C. */
__attribute__((ms_abi, used, noinline)) static void fma_lanes(float *a, const float *b, const float *c) __asm__("pp_fma_lanes");
__attribute__((ms_abi, used, noinline)) static void fma_lanes(float *a, const float *b, const float *c) {
    for (int i = 0; i < 4; i++) {
        double p = (double)a[i] * c[i], y = b[i];
        Bits s = {p + y};
        double t = s.d - p, lost = (p - (s.d - t)) + (y - t);
        if ((lost > 0 || lost < 0) && !(s.u & 1)) /* not for an infinity: there it is not a number */
            s.u += (lost > 0) == (s.d > 0) ? 1 : UINT64_MAX;
        a[i] = (float)s.d;
    }
}
#define FMA_LANES(a) /* a * xmm2 + xmm1, in a */                                                                             \
    "pushq %rcx\n\tpushq %r8\n\tpushq %r9\n\tpushq %r10\n\tpushq %r11\n\tsubq $96, %rsp\n\t"                                 \
    "movups " a ", 32(%rsp)\n\tmovups %xmm1, 48(%rsp)\n\tmovups %xmm2, 64(%rsp)\n\tmovups %xmm0, 80(%rsp)\n\t"                  \
    "leaq 32(%rsp), %rcx\n\tleaq 48(%rsp), %rdx\n\tleaq 64(%rsp), %r8\n\tcall pp_fma_lanes\n\t"                              \
    "movups 80(%rsp), %xmm0\n\tmovups 64(%rsp), %xmm2\n\tmovups 48(%rsp), %xmm1\n\tmovups 32(%rsp), " a "\n\t"                  \
    "addq $96, %rsp\n\tpopq %r11\n\tpopq %r10\n\tpopq %r9\n\tpopq %r8\n\tpopq %rcx\n\t"
ASM_FN(fmadd_lanes) { __asm__(FMA_LANES("%xmm0") "ret"); }
ASM_FN(fmsub_lanes) { __asm__(MINUS_B4 FMA_LANES("%xmm0") "ret"); }
ASM_FN(fmadd_lanes_exact) { __asm__(FMA_LANES("%xmm3") "ret"); }
ASM_FN(fmsub_lanes_exact) { __asm__(MINUS_B4 FMA_LANES("%xmm3") MINUS_B4 "ret"); }

/* The translator asks for an FMA3 instruction: it gets one, or a call. After x64_ldmxcsr_sib it wants the rounding mode and
 * the flags, elsewhere it wants the result. */
static int fma_soft, fma_avx = 1, fma_flags;
static void emit_fma(X64Buf *b, void (*fn)(void), int a, int c, int add) {
    int first = a == X64_XMM3 ? X64_XMM3 : X64_XMM0;
    if (a != first || (c != X64_XMM2 && add == X64_XMM2))
        __builtin_trap(); /* seen when a new version is merged */
    if (c != X64_XMM2)
        x64_movdqa_xx(b, X64_XMM2, c);
    if (add != X64_XMM1)
        x64_movdqa_xx(b, X64_XMM1, add);
    x64_mov_ri64(b, X64_RDX, (uint64_t)(uintptr_t)fn);
    x64_emit8(b, 0xFF); /* call *%rdx */
    x64_emit8(b, 0xD2);
}
#define FMA_OP(name, soft)                                                                                                   \
    static inline void pp_##name(X64Buf *b, int a, int c, int add) {                                                        \
        if (fma_soft)                                                                                                       \
            emit_fma(b, soft, a, c, add);                                                                                   \
        else                                                                                                                \
            x64_##name(b, a, c, add);                                                                                       \
    }
FMA_OP(vfmadd213sd_xxx, fma_flags ? fmadd_exact : fmadd_double)
FMA_OP(vfmsub213sd_xxx, fma_flags ? fmsub_exact : fmsub_double)
FMA_OP(vfmadd213ss_xxx, fmadd_single)
FMA_OP(vfmsub213ss_xxx, fmsub_single)
FMA_OP(vfmadd213ps_xxx, fma_avx ? (a == X64_XMM3 ? fmadd_four_exact : fmadd_four)
                                : (a == X64_XMM3 ? fmadd_lanes_exact : fmadd_lanes))
FMA_OP(vfmsub213ps_xxx, fma_avx ? (a == X64_XMM3 ? fmsub_four_exact : fmsub_four)
                                : (a == X64_XMM3 ? fmsub_lanes_exact : fmsub_lanes))
/* Where it finds FMA3 the translator also uses AVX's instructions with three operands. */
#define AVX_OP(name)                                                                                                         \
    static inline void pp_v##name(X64Buf *b, int d, int x, int y) {                                                         \
        if (fma_avx) {                                                                                                      \
            x64_v##name##_xxx(b, d, x, y);                                                                                  \
        } else {                                                                                                            \
            x64_movdqa_xx(b, d, x);                                                                                         \
            x64_##name##_xx(b, d, y);                                                                                       \
        }                                                                                                                   \
    }
AVX_OP(addsd)
AVX_OP(subsd)
AVX_OP(mulsd)
AVX_OP(divsd)
AVX_OP(movsd)
AVX_OP(pand)
AVX_OP(por)
AVX_OP(pxor)
static inline void pp_call_c(X64Buf *b, int r) { /* with vzeroupper before it, or without */
    int fma3 = b->has_fma3;
    b->has_fma3 &= fma_avx;
    x64_call_r64(b, r);
    b->has_fma3 = fma3;
}
#define x64_vaddsd_xxx pp_vaddsd
#define x64_vsubsd_xxx pp_vsubsd
#define x64_vmulsd_xxx pp_vmulsd
#define x64_vdivsd_xxx pp_vdivsd
#define x64_vmovsd_xxx pp_vmovsd
#define x64_vpand_xxx pp_vpand
#define x64_vpor_xxx pp_vpor
#define x64_vpxor_xxx pp_vpxor
#define x64_vmovdqa_xx(b, d, x) (fma_avx ? x64_vmovdqa_xx(b, d, x) : x64_movdqa_xx(b, d, x))
#define x64_call_r64 pp_call_c
#define x64_vfmadd213sd_xxx pp_vfmadd213sd_xxx
#define x64_vfmsub213sd_xxx pp_vfmsub213sd_xxx
#define x64_vfmadd213ss_xxx pp_vfmadd213ss_xxx
#define x64_vfmsub213ss_xxx pp_vfmsub213ss_xxx
#define x64_vfmadd213ps_xxx pp_vfmadd213ps_xxx
#define x64_vfmsub213ps_xxx pp_vfmsub213ps_xxx
#define x64_ldmxcsr_sib(b, base, idx, scale, disp) (fma_flags = 1, x64_ldmxcsr_sib(b, base, idx, scale, disp))
#define x64_stmxcsr_m(b, base, disp) (fma_flags = 0, x64_stmxcsr_m(b, base, disp))
#define x64_ldmxcsr_m(b, base, disp) (fma_flags = 0, x64_ldmxcsr_m(b, base, disp)) /* to nearest again */
/* The first inexact result after a program has cleared its flags. Apple's mathematical functions clear them at every call,
 * and MXCSR read just after an operation has changed it stops the processor for 50 cycles: half the time of a logarithm.
 * To nearest and in double, whole numbers or two subtractions tell as much. For the translator's slow path: eax holds RN
 * and ZF says whether it is 0; the jump returned goes over MXCSR, with the result in xmm0 and the flag, 0x20, in jit_tmp. */
ASM_FN(sum_exact) { /* xmm0 = xmm2 + xmm1 lost nothing if each term is found again without the other. The flag in edx */
    __asm__("movapd %xmm0, %xmm3\n\tsubsd %xmm2, %xmm3\n\tcmpeqsd %xmm1, %xmm3\n\t"
            "movapd %xmm0, %xmm4\n\tsubsd %xmm1, %xmm4\n\tcmpeqsd %xmm2, %xmm4\n\t"
            "andpd %xmm4, %xmm3\n\tmovmskpd %xmm3, %edx\n\tnotl %edx\n\tandl $1, %edx\n\tshll $5, %edx\n\tret");
}
void fma_bits_fn(void) __asm__("pp_fma_bits"), product_bits_fn(void) __asm__("pp_product_bits"), settle_fn(void) __asm__("pp_settle");
static void emit_call(X64Buf *b, void (*fn)(void)) { /* Linux' way of handing over, on Windows too; r11 is used */
    x64_mov_ri64(b, X64_R11, (uint64_t)(uintptr_t)fn);
    x64_emit8(b, 0x41); /* call *%r11 */
    x64_emit8(b, 0xFF);
    x64_emit8(b, 0xD3);
}
static size_t emit_first_inexact(X64Buf *b, int xo5, int xa, int xb, int xc, int32_t sign64, int32_t jit_tmp) {
    size_t other = x64_jcc_rel32(b, X64_CC_NZ);
    int sum = xo5 == 20 || xo5 == 21, quotient = xo5 == 18, product = xo5 == 25;
    x64_movdqa_xx(b, X64_XMM0, xa);
    if (sum || !(quotient || product)) {
        x64_movdqa_xx(b, X64_XMM1, xb);
        if (xo5 == 20 || xo5 == 28 || xo5 == 30) /* minus b */
            x64_xorpd_xm(b, X64_XMM1, X64_R12, sign64);
    }
    if (sum) {
        x64_movdqa_xx(b, X64_XMM2, xa);
        x64_addsd_xx(b, X64_XMM0, X64_XMM1);
    } else if (product)
        x64_mulsd_xx(b, X64_XMM0, xc);
    else if (quotient) /* exact if quotient times divisor is */
        x64_divsd_xx(b, X64_XMM0, xb);
    else {
        x64_mov_mi32(b, X64_RBP, jit_tmp, 0x1F80);
        x64_lea_rm64(b, X64_RCX, X64_RBP, jit_tmp);
        x64_movq_rx(b, X64_RDX, X64_XMM1);
    }
    if (!sum) {
        x64_movq_rx(b, X64_RDI, quotient ? X64_XMM0 : xa);
        x64_movq_rx(b, X64_RSI, quotient ? xb : xc);
    }
    emit_call(b, sum ? sum_exact : product || quotient ? product_bits_fn : fma_bits_fn);
    if (sum || product || quotient)
        x64_mov_mr32(b, X64_RBP, jit_tmp, sum ? X64_RDX : X64_RAX);
    else
        x64_movq_xr(b, X64_XMM0, X64_RAX);
    if (!sum)
        x64_xor_rr32(b, X64_RAX, X64_RAX); /* RN */
    size_t done = x64_jmp_rel32(b);
    x64_patch_rel32(b, other, b->p);
    return done;
}
/* FPSCR read: what it says of the last operation. By MXCSR that was twice the operation again and 200 cycles; those same
 * functions read it at every call too. In the translator's routine for this, before its own way. */
static void emit_settle(X64Buf *b, int32_t fpscr, int32_t kind, int32_t x) {
    x64_lea_rm64(b, X64_RDI, X64_RBP, fpscr);
    x64_lea_rm64(b, X64_RSI, X64_RBP, kind);
    x64_lea_rm64(b, X64_RDX, X64_RBP, x);
    emit_call(b, settle_fn);
    x64_test_rr32(b, X64_RAX, X64_RAX);
    size_t other = x64_jcc_rel32(b, X64_CC_NZ);
    x64_ret(b);
    x64_patch_rel32(b, other, b->p);
}
#define PP_SETTLE(b) emit_settle(b, CPU_OFF(fpscr), CPU_OFF(fs_kind), CPU_OFF(fs_x))
#define PP_FIRST_INEXACT(b, xo5, xa, xb, xc)                                                                                 \
    emit_first_inexact(b, xo5, xa, xb, xc, SHARED_OFF(vmx) + (int32_t)offsetof(X64VmxConsts, sign64), CPU_OFF(jit_tmp))
/* Called when the translator prepares its memory. Its first routine (fp_eval_fn) wants the flags. For the tests, on any
 * processor: PP_SOFT_FMA=1 without FMA3, PP_SOFT_FMA=2 without AVX either. */
static void find_fma(X64Buf *b) {
    unsigned eax = 0, ebx = 0, ecx = 0, edx = 0;
    __get_cpuid(1, &eax, &ebx, &ecx, &edx);
    const char *test = getenv("PP_SOFT_FMA");
    fma_soft = !b->has_fma3 || test;
    fma_avx = (ecx >> 27 & 3) == 3 && !(test && *test == '2'); /* the processor has it, and the system saves it */
    b->has_fma3 = 1;
    fma_flags = 1;
}
