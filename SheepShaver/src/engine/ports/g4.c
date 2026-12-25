/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Ptolemy-Ports: what a G4 answers where the processors of today answer otherwise, or need long for it: its estimates (fres,
 * frsqrte, vrefp, vrsqrtefp, vlogefp, vexptefp), results with an exception enabled, and numbers that are not ordinary: infinite,
 * not a number, too large, too small. In whole numbers; result and FPSCR. The tables and rules are ShapeShiftShaver's
 * (ppc-operations.hpp, ppc-execute.cpp), read from two real G4s, a 7447A and a 7455, by its probe: all 21,684 cases of it are the
 * same here (ports/lab/banc-commun). special.h brings the translator and the interpreter here. */
#include "bits.h"
#ifdef __clang__ /* as in fma-bits.c */
#pragma clang diagnostic ignored "-Wexcessive-regsave"
#endif
enum { VX = 1 << 29, OX = 1 << 28, UX = 1 << 27, ZX = 1 << 26, XX = 1 << 25, SNAN = 1 << 24, ISI = 1 << 23, IDI = 1 << 22, ZDZ = 1 << 21,
       IMZ = 1 << 20, SQRT = 1 << 9, CVI = 1 << 8, VXALL = 0x1F80700, FR = 1 << 18, FI = 1 << 17, FPRF = 0x1F000, VE = 1 << 7, OE = 1 << 6,
       UE = 1 << 5, ZE = 1 << 4 };
#define QUIET (UINT64_C(1) << 51)
#define MAGNITUDE(v) ((v) & ~SIGN64)
#define IS_NAN(v) (MAGNITUDE(v) > INF64)
#define IS_SNAN(v) (IS_NAN(v) && !((v) & QUIET))
#define IS_INF(v) (MAGNITUDE(v) == INF64)

/* frsqrte: T / 256 * 2^-j, by the exponent's last bit and the first four digits */
static const uint8_t rsqrte[32] = {252, 245, 238, 232, 226, 221, 216, 211, 207, 203, 199, 195, 192, 189, 185, 182,
                                   178, 173, 168, 164, 160, 156, 153, 149, 146, 143, 141, 138, 136, 133, 131, 129};

/* Away from zero? rest: what is cut off, half: the middle, odd: the last digit kept, minus: a negative number. */
static int round_up(unsigned mode, u128 rest, u128 half, int odd, int minus) {
    return mode == 0 ? rest > half || (rest == half && odd) : mode == 1 ? 0 : rest && minus == (mode == 3);
}
/* One instruction, 59 or 63: divide, add, subtract, multiply, the four multiply-adds, frsp, fres, frsqrte, fctiw, fctiwz. x: the
 * registers A, B, C. 0: another instruction, 1: done, 2: done, and the target stays as it is (an invalid operation or a division
 * by zero whose exception is enabled). */
int pp_g4_fp(uint32_t in, const uint64_t x[3], uint32_t *fpscr, uint64_t *result) {
    unsigned op = in >> 1 & 31, xo = in >> 1 & 0x3FF, single = in >> 26 == 59, raised = 0, bits = 0, rn = *fpscr & 3, keep = 0;
    uint64_t a = x[0], b = x[1], c = x[2], r = 0;
    int one = 1, fctiw = !single && (xo == 14 || xo == 15), fres = single && op == 24, frsqrte = !single && op == 26,
        frsp = !single && xo == 12; /* these take B alone */
    if (frsp)
        single = 1;
    else if (!fctiw && !fres && !frsqrte) {
        one = 0;
        if (op != 18 && op != 20 && op != 21 && op != 25 && op < 28)
            return 0;
    }
    if (one)
        a = c = 0, op = 0;
    int product = op == 25 || op >= 28, uses_b = op != 25, minus = op == 20 || op == 28 || op == 30;
    if (!product)
        c = 0; /* the register is not its own */
    uint64_t term = minus ? b ^ SIGN64 : b, sign = product ? (a ^ c) & SIGN64 : op == 18 ? (a ^ b) & SIGN64 : one ? b & SIGN64 : a & SIGN64;
    int inf_ac = IS_INF(a) || IS_INF(c);
    if (product && inf_ac && (!MAGNITUDE(a) || !MAGNITUDE(c)))
        raised = IMZ;
    else if (!one && op != 18 && uses_b && inf_ac && IS_INF(b) && sign != (term & SIGN64))
        raised = ISI;
    else if (op == 18 && IS_INF(a) && IS_INF(b))
        raised = IDI;
    else if (op == 18 && !MAGNITUDE(a) && !MAGNITUDE(b))
        raised = ZDZ;
    else if (frsqrte && sign && MAGNITUDE(b))
        raised = SQRT;
    uint64_t nan = IS_NAN(a) ? a : uses_b && IS_NAN(b) ? b : product && IS_NAN(c) ? c : 0;
    if (nan)
        raised = (IS_SNAN(a) || (uses_b && IS_SNAN(b)) || (product && IS_SNAN(c)) ? SNAN : 0) | (raised & IMZ); /* infinity times
        zero is told beside a quiet NaN too (ShapeShiftShaver and QEMU; not asked of a real G4) */
    if (fctiw) { /* to a whole number of 32 bits */
        int e = -99;
        uint64_t m = MAGNITUDE(b) ? digits(b, &e) : 0, whole = 0, up = 0;
        if (nan || IS_INF(b) || e >= 0)
            whole = ~UINT64_C(0);
        else if (m) {
            int cut = -e; /* the digits after the point */
            u128 v = (u128)m << 64 >> (cut > 127 ? 127 : cut), rest = (uint64_t)v | (cut > 64); /* all of m is small then */
            whole = (uint64_t)(v >> 64);
            up = (uint64_t)round_up(xo == 15 ? 1 : rn, rest, (u128)1 << 63, whole & 1, b >> 63);
            whole += up;
            bits = rest ? FI | (up ? FR : 0) : 0;
            if (rest)
                raised |= XX;
        }
        if (whole > UINT64_C(0x7FFFFFFF) + (b >> 63))
            raised = CVI | (raised & SNAN), bits = 0, whole = nan || b >> 63 ? 0x80000000 : 0x7FFFFFFF;
        else if (b >> 63)
            whole = (uint32_t)(0 - whole);
        r = UINT64_C(0xFFF8000000000000) | whole | (uint64_t)(!whole && b >> 63) << 32;
        keep = FPRF;
    } else if (nan) {
        r = (nan | QUIET) & (single ? ~UINT64_C(0x1FFFFFFF) : ~UINT64_C(0)), bits = 0x11000;
    } else if (raised) {
        r = INF64 | QUIET, bits = 0x11000;
    } else {
        Exact e = {0, 0, sign};
        int moved = 0, sum = 0;
        if (op == 18 || fres || frsqrte) {
            uint64_t of = one ? UINT64_C(0x3FF) << 52 : a;
            int ea, eb;
            if (IS_INF(of) || !MAGNITUDE(b))
                raised = IS_INF(of) ? 0 : ZX, r = sign | INF64;
            else if (IS_INF(b) || !MAGNITUDE(of))
                r = sign;
            else {
                uint64_t d = digits(b, &eb);
                if (fres) /* the first 12 digits of the quotient */
                    e = first_digit(d == UINT64_C(1) << 52 ? 4096 : ~UINT64_C(0) / d, -64 - eb, sign);
                else if (frsqrte) {
                    int E = eb + 52, p = E & 1, t = rsqrte[p << 4 | (d >> 48 & 15)];
                    r = (uint64_t)(1022 - (E - p) / 2) << 52 | (uint64_t)(t & 127) << 45;
                } else {
                    uint64_t n = digits(a, &ea), q, rest;
#ifdef __x86_64__
                    __asm__("divq %4" : "=a"(q), "=d"(rest) : "0"(n << 62), "1"(n >> 2), "r"(d) : "cc");
#else
                    q = (uint64_t)(((u128)n << 62) / d), rest = (uint64_t)(((u128)n << 62) % d);
#endif
                    e = first_digit((u128)q << 64 | !!rest, ea - eb - 126, sign);
                }
            }
        } else if (inf_ac)
            r = sign | INF64;
        else if (uses_b && IS_INF(b))
            r = term;
        else if (!product && MAGNITUDE(a))
            e = multiply_add(a, UINT64_C(0x3FF) << 52, term), sum = 1;
        else if (product && MAGNITUDE(a) && MAGNITUDE(c))
            e = multiply_add(a, c, uses_b ? term : sign), sum = 1;
        else if (uses_b && MAGNITUDE(b)) {
            int eb;
            uint64_t m = digits(b, &eb);
            e = first_digit(m, eb, term & SIGN64);
        } else
            r = frsp ? b : !uses_b ? sign : rn == 3 ? (sign | term) & SIGN64 : sign & term;
        if (e.r) {
            int digits_kept = single ? 24 : 53, least = single ? 1023 - 126 : 1, most = single ? 1023 + 127 : 2046, ex = e.ex, cut = 128 - digits_kept;
            u128 half = (u128)1 << (cut - 1), rest = e.r & (((u128)1 << cut) - 1);
            uint64_t m = (uint64_t)(e.r >> cut);
            int up = round_up(rn, rest, half, m & 1, e.sign != 0);
            if ((m += (uint64_t)up) >> digits_kept)
                m >>= 1, ex++;
            if (ex > most && *fpscr & OE && ex - (single ? 192 : 1536) <= 2046)
                moved = single ? -192 : -1536, raised |= OX;
            else if (e.ex < least && *fpscr & UE && ex + (single ? 192 : 1536) >= 1)
                moved = single ? 192 : 1536, raised |= UX;
            else if (e.ex < least) { /* fewer digits */
                cut += least - e.ex;
                if (cut > 127)
                    rest = cut == 128 ? e.r : 1, half = (u128)1 << 127, m = 0; /* 1: less than half */
                else
                    half = (u128)1 << (cut - 1), rest = e.r & (((u128)1 << cut) - 1), m = (uint64_t)(e.r >> cut);
                up = round_up(rn, rest, half, m & 1, e.sign != 0);
                m += (uint64_t)up;
                if (rest)
                    raised |= UX;
            }
            if (rest)
                raised |= XX, bits |= FI | (up ? FR : 0);
            if (e.ex < least && !moved) {
                int n = m ? __builtin_clzll(m) - 11 : 0;
                r = !m ? e.sign : single ? e.sign | ((m << n) + ((uint64_t)(least + 29 - n - 1) << 52)) : e.sign | m;
            } else if (ex > most && !moved) {
                raised |= OX | XX, bits |= FI;
                r = e.sign | (rn == 0 || (rn == 2 && !e.sign) || (rn == 3 && e.sign) ? INF64 : single ? UINT64_C(0x47EFFFFFE0000000) : INF64 - 1);
            } else
                r = e.sign | (((uint64_t)(ex + moved - 1) << 52) + (m << (53 - digits_kept)));
        } else if (sum) /* nothing is left of a difference */
            r = rn == 3 ? SIGN64 : 0;
        if (op >= 30)
            r ^= SIGN64;
        uint64_t v = MAGNITUDE(r);
        bits |= v == INF64 ? (r >> 63 ? 0x09000 : 0x05000) : !v ? (r >> 63 ? 0x12000 : 0x02000)
              : v >> 52 < (single && !moved ? 1023 - 126 : 1) ? (r >> 63 ? 0x18000 : 0x14000) : (r >> 63 ? 0x08000 : 0x04000);
    }
    uint32_t f = *fpscr;
    int stays = ((raised & VXALL) && f & VE) || (raised & ZX && f & ZE);
    if (stays)
        keep = FPRF, bits = 0;
    f |= raised & ~f ? UINT32_C(1) << 31 | raised : 0;
    f = (f & ~(UINT32_C(3) << 29 | 0x800 | FR | FI | (FPRF & ~keep))) | bits;
    f |= f & VXALL ? VX : 0;
    f |= f >> 25 & f >> 3 & 31 ? UINT32_C(1) << 30 : 0;
    *fpscr = f, *result = r;
    return stays ? 2 : 1;
}

/* AltiVec's four. vrefp: B - S * t, t: nine digits after the first five. vrsqrtefp: (B * 1024 - S * t) / 4, ten digits after four and
 * the exponent's last bit. vlogefp: the exponent and A + the other digits, half as steep in four places. vexptefp: the same way. */
static const uint32_t ref_b[32] = {16775168, 16267264, 15788544, 15337472, 14911488, 14508544, 14127104, 13764608, 13420544, 13093376, 12781568,
                                   12484608, 12200960, 11929600, 11670528, 11422208, 11184128, 10955776, 10737152, 10526208, 10323968, 10129408,
                                   9940480, 9762816, 9585664, 9420288, 9254912, 9100800, 8946688, 8802304, 8657920, 8522752};
static const uint16_t ref_s[32] = {993, 935, 881, 832, 787, 746, 708, 672, 639, 609, 581, 554, 530, 507, 485, 465,
                                   446, 428, 411, 395, 380, 366, 347, 347, 323, 323, 301, 301, 282, 282, 264, 262},
                      sqrt_b[32] = {46333, 44951, 43685, 42520, 41444, 40446, 39516, 38648, 37834, 37070, 36350, 35671, 35028, 34419, 33841, 33291,
                                    65524, 63570, 61780, 60132, 58610, 57198, 55884, 54656, 53506, 52426, 51408, 50446, 49538, 48676, 47858, 47080},
                      sqrt_s[32] = {1384, 1267, 1165, 1077, 999, 930, 869, 814, 764, 720, 680, 643, 609, 579, 550, 523,
                                    1956, 1792, 1648, 1522, 1412, 1316, 1228, 1150, 1082, 1018, 962, 910, 862, 818, 778, 742},
                      log_a[32] = {0, 192, 384, 512, 704, 832, 1024, 1152, 1280, 1408, 1536, 1664, 1792, 1920, 2048, 2176,
                                   2304, 2432, 2560, 2688, 2816, 2944, 3072, 3200, 3328, 3392, 3456, 3584, 3712, 3840, 3904, 3968},
                      exp_a[32] = {0, 64, 128, 192, 256, 384, 512, 640, 768, 896, 1024, 1152, 1280, 1408, 1536, 1664,
                                   1792, 1920, 2048, 2176, 2304, 2432, 2560, 2688, 2816, 2944, 3136, 3264, 3456, 3584, 3776, 3904};
/* m: 24 digits, the first one not 0; ex: the exponent as a single writes it, any. To nearest when digits are lost. */
INSIDE uint32_t to_single(uint32_t sign, int ex, uint32_t m) {
    if (ex > 254)
        return sign | 0x7F800000;
    if (ex > 0)
        return sign | ((uint32_t)ex << 23 | (m & 0x7FFFFF));
    int cut = 1 - ex;
    if (cut > 25)
        return sign;
    uint32_t half = UINT32_C(1) << (cut - 1), rest = m & (2 * half - 1), v = m >> cut;
    return sign | (v + (rest > half || (rest == half && v & 1)));
}
INSIDE uint32_t sqrt_digits(int e, uint32_t m) {
    unsigned k = (unsigned)(e & 1) << 4 | m >> 19;
    return (sqrt_b[k] * UINT32_C(1024) - sqrt_s[k] * (m >> 9 & 1023)) >> 2;
}
INSIDE int sqrt_exponent(int e) { return 126 - ((e - 127) - ((e - 127) & 1)) / 2; }
INSIDE uint32_t estimate(unsigned xo, uint32_t b, int java) {
    uint32_t sign = b & 0x80000000, m = b & 0x7FFFFF, r;
    int e = (int)(b >> 23 & 255);
    if (e == 255 && m)
        return b | 0x400000;
    if (!e && !java)
        m = 0; /* tiny is zero */
    int zero = !e && !m, inf = e == 255;
    if (!e && m) { /* its first digit */
        int n = __builtin_clz(m) - 8;
        m = m << n & 0x7FFFFF, e = 1 - n;
    }
    if (xo == 0x10A) {
        if (zero || inf)
            return sign | (zero ? 0x7F800000 : 0);
        r = m ? to_single(sign, 253 - e, ref_b[m >> 18] - ref_s[m >> 18] * (m >> 9 & 511)) : to_single(sign, 254 - e, 0x800000);
    } else if (xo == 0x14A) {
        if (zero || inf)
            return zero ? sign | 0x7F800000 : sign ? 0x7FC00000 : 0;
        if (sign)
            return 0x7FC00000;
        if (e > 0)
            return to_single(0, sqrt_exponent(e), sqrt_digits(e, m));
        uint64_t p = (uint64_t)sqrt_digits(1, m) * sqrt_digits(126 + e, 0); /* the smallest exponent's, and the scale's */
        int ex = sqrt_exponent(1) + sqrt_exponent(126 + e) - 127, cut = p >> 47 ? 24 : 23;
        uint64_t half = UINT64_C(1) << (cut - 1), rest = p & (2 * half - 1);
        uint32_t v = (uint32_t)(p >> cut);
        v += rest > half || (rest == half && v & 1);
        ex += cut - 23;
        return to_single(0, ex + (int)(v >> 24), v >> 24 ? v >> 1 : v);
    } else if (xo == 0x1CA) {
        if (zero)
            return 0xFF800000;
        if (sign && e > 0)
            return 0x7FC00000; /* but of a tiny negative number a G4 gives the logarithm */
        if (inf)
            return 0x7F800000;
        uint32_t s = m >> 18, t = m & 0x3FFFF, n;
        int v = (e - 127) * 4096 + (int)(log_a[s] + (UINT32_C(0x63000000) >> s & 1 ? t >> 12 : t >> 11)), z; /* 12 digits after the point */
        n = (uint32_t)(v < 0 ? -v : v), z = n ? __builtin_clz(n) : 0;
        r = n ? to_single(v < 0 ? 0x80000000 : 0, 127 + 31 - 12 - z, n << (z - 8)) : 0;
    } else {
        if (zero)
            return 0x3F800000;
        if (e >= 127 + 7 && !(sign && e == 127 + 7)) /* 128 or more; -256 or less */
            return sign ? 0 : 0x7F800000;
        int32_t x = e < 127 - 15 ? 0 : (int32_t)((uint64_t)(m | 0x800000) << 16 >> (127 + 8 + 16 - e)); /* with 15 digits after the point */
        x = sign ? -x : x;
        int whole = x >> 15, f = (x & 0x7FFF) >> 3, s = f >> 7, t = f & 127;
        r = to_single(0, whole + 127, (4096 + (s < 4 ? exp_a[s] + (t >> 1) : exp_a[s] + t + (s == 31 && t >= 64 ? 64 : 0))) << 11);
    }
    return java || r & 0x7F800000 ? r : r & 0x80000000;
}
uint32_t pp_g4_estimate(unsigned xo, uint32_t b, int java) { return estimate(xo, b, java); }

/* For translated code: functions that every register survives (after the others: see fma-bits.c). fres, frsqrte: an ordinary
 * number whose result is an ordinary one too, a single for fres. pp_g4_lanes: a whole vector, as it is in memory. */
#define KEPT __attribute__((sysv_abi, no_caller_saved_registers, target("general-regs-only")))
KEPT uint64_t pp_g4_fres(uint64_t b) {
    uint64_t m = b & DIGITS;
    int e = (int)(b >> 52 & 0x7FF);
    if (!m)
        return (b & SIGN64) | (uint64_t)(2046 - e) << 52;
    return (b & SIGN64) | (uint64_t)(2045 - e) << 52 | (~UINT64_C(0) / (m | UINT64_C(1) << 52) & 2047) << 41;
}
KEPT uint64_t pp_g4_frsqrte(uint64_t b) {
    int E = (int)(b >> 52 & 0x7FF) - 1023, p = E & 1;
    return (uint64_t)(1022 - (E - p) / 2) << 52 | (uint64_t)(rsqrte[p << 4 | (b >> 48 & 15)] & 127) << 45;
}
INSIDE uint64_t two(uint64_t v, uint32_t vscr, unsigned xo) {
    v = __builtin_bswap64(v);
    uint64_t high = estimate(xo, (uint32_t)(v >> 32), !(vscr >> 16 & 1)), low = estimate(xo, (uint32_t)v, !(vscr >> 16 & 1));
    return __builtin_bswap64(high << 32 | low);
}
KEPT u128 pp_g4_lanes(uint64_t first, uint64_t second, uint32_t vscr, unsigned xo) {
    first = two(first, vscr, xo);
    return (u128)two(second, vscr, xo) << 64 | first;
}
