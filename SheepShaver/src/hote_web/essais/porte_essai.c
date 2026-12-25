/* porte_essai.c - sous Linux, la porte 'SSSh' entre une application et le vrai module.
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 alollini (Espace Lollini), avec Claude.
 *
 * L'application compilée pour Linux donne des pointeurs de 64 bits ; le contrat n'a que des
 * adresses de 32 bits. Les octets passent donc par une mémoire de Mac inventée, et la
 * fiche en est relue en gros-boutiste, comme le ferait un G4. Un seul programme contient
 * ainsi l'application, son réseau (requete.c ou nav_net.c) et le module de l'hôte. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../hote_web.h"

#define BASE 0x00200000u
static unsigned char ram[40 << 20];
static uint32_t haut;
int porte_appels, porte_plein;               /* porte_plein : refus à simuler (HW_E_PLEIN) */

static unsigned char *adresse(void *x, uint32_t a, uint32_t *n, int ecrire)
{
    (void)x; (void)ecrire;
    if (a < BASE || a - BASE >= sizeof ram) return NULL;
    if (*n > sizeof ram - (a - BASE)) *n = (uint32_t)(sizeof ram - (a - BASE));
    return ram + (a - BASE);
}
static uint32_t poser(const void *p, size_t n)
{
    uint32_t a = haut;
    if (!p) return 0;
    if (n > sizeof ram - (haut - BASE) - 16) { fprintf(stderr, "porte_essai : trop gros\n"); exit(9); }
    memcpy(ram + (a - BASE), p, n); haut += (uint32_t)((n + 19) & ~(size_t)3);
    return a;
}

long porte_essai(long op, long a, long b, long c, long d)
{
    static int pret;
    uint32_t t;
    int k;
    long r;
    if (!pret) { static HwMac m; m.adresse = adresse; hw_brancher(&m); pret = 1; }
    porte_appels++;
    haut = BASE;
    switch (op) {
    case HW_OUVRE:
        if (porte_plein > 0) { porte_plein--; return HW_E_PLEIN; }
        { uint32_t q = poser((const char *)a, strlen((const char *)a) + 1), e = b ? poser((const char *)b, strlen((const char *)b) + 1) : 0, w = poser((const void *)c, (size_t)d);
          return hw_appel(HW_OUVRE, q, e, w, (uint32_t)d); }
    case HW_ETAT:
        r = hw_appel(HW_ETAT, (uint32_t)a, BASE, 0, 0);
        for (k = 0; k < 4 && b; k++) ((long *)b)[k] = (int32_t)((uint32_t)ram[k * 4] << 24 | (uint32_t)ram[k * 4 + 1] << 16 | (uint32_t)ram[k * 4 + 2] << 8 | ram[k * 4 + 3]);
        return r;
    case HW_ENTETES: case HW_LIT: case HW_MESSAGE:
        t = b ? BASE : 0;
        if ((size_t)c > sizeof ram) c = sizeof ram;
        r = hw_appel((uint32_t)op, (uint32_t)a, t, (uint32_t)c, 0);
        if (b && r >= 0) memcpy((void *)b, ram, (size_t)r + (op == HW_MESSAGE));
        return r;
    }
    return hw_appel((uint32_t)op, (uint32_t)a, (uint32_t)b, (uint32_t)c, (uint32_t)d);
}
