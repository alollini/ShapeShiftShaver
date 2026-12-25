/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Ptolemy-Ports: g4.c for the interpreter (epicycle/interp.c, altivec.c) and the translator, where both are built with PP_G4
 * (Makefile): the same G4 both ways, as ShapeShiftShaver's. After ppc.h. */
#pragma once
#include <string.h>
int pp_g4_fp(uint32_t in, const uint64_t x[3], uint32_t *fpscr, uint64_t *result);
uint32_t pp_g4_estimate(unsigned xo, uint32_t b, int java);
/* The G4 of 2001 to 2006: 7450 to 7448. */
static inline int pp_is_g4(const CPU *c) { return c->spr[287] >> 16 >= 0x8000 && c->spr[287] >> 16 <= 0x8004; }
/* One instruction of 59 or 63, what FPSCR owes settled before; 0: not one of g4.c's. */
static inline int pp_fp(CPU *c, uint32_t in) {
    uint64_t x[3], r;
    if ((in >> 26 != 59 && in >> 26 != 63) || !pp_is_g4(c))
        return 0;
    memcpy(x, &c->fpr[in >> 16 & 31], 8), memcpy(x + 1, &c->fpr[in >> 11 & 31], 8), memcpy(x + 2, &c->fpr[in >> 6 & 31], 8);
    int done = pp_g4_fp(in, x, &c->fpscr, &r);
    if (done == 1)
        memcpy(&c->fpr[in >> 21 & 31], &r, 8);
    if (done && in & 1)
        cr_set_field(c, 1, c->fpscr >> 28);
    return done != 0;
}
/* vrefp, vrsqrtefp, vexptefp, vlogefp. */
static inline int pp_estimate(CPU *c, uint32_t in) {
    unsigned xo = in & 2047;
    uint8_t v[16];
    if ((xo != 0x10A && xo != 0x14A && xo != 0x18A && xo != 0x1CA) || !pp_is_g4(c))
        return 0;
    memcpy(v, c->vr[in >> 11 & 31], 16);
    for (int i = 0; i < 16; i += 4)
        wbe32(c->vr[in >> 21 & 31] + i, pp_g4_estimate(xo, be32(v + i), !(c->vscr >> 16 & 1)));
    return 1;
}
