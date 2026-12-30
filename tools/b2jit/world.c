/* nu_monde.c (lab): GaiaBench's small world on the bare 68040 of Basilisk II; Monde.bin at 0x200000 (size at 0x1ffffc), text at 0x400000, memory from 0x800000 */
#include "monde.h"
#define MOT(a) (*(volatile unsigned *)(a))
static unsigned char *haut = (unsigned char *)0x800000;
void *pf_alloc(unsigned long n) { void *p = haut; haut += (n + 31) & ~15UL; return p; }
void pf_free(void *p) { (void)p; }
double h_secondes(void) { return 0; }
double h_secondes2(void) { return 0; }
void *memcpy(void *d, const void *s, __SIZE_TYPE__ n) { char *a = d; const char *b = s; while (n--) *a++ = *b++; return d; }
void *memset(void *d, int c, __SIZE_TYPE__ n) { char *a = d; while (n--) *a++ = c; return d; }
static void car(char c) { *((char *)0x400000 + MOT(0x3FFFFC)) = c; MOT(0x3FFFFC)++; }
static void hex(unsigned x) { int i; for (i = 28; i >= 0; i -= 4) car("0123456789abcdef"[x >> i & 15]); car(' '); }
static int avance(int x) { (void)x; return 0; }
__asm__("    .section .text.debut,\"ax\"\n    .globl _start\n_start:\n    move.l #0x7f0000,%sp\n    fmove.l #0,%fpcr\n    jsr principal\n    move.l #1,0x3FFFF8\n1:  .short 0x7100\n    bra 1b\n");
void principal(void) {
    Ciel c; MondeBilan b; int i;
    MOT(0x3FFFFC) = 0;
    for (i = 0; i < 4; i++) { haut = (unsigned char *)0x800000; monde_creer(&c, (const u8 *)0x200000, (long)MOT(0x1FFFFC), 1, avance, &b); hex(b.e_etoiles); hex(b.e_carte); car(b.e_etoiles == monde_attendu(1, 0) && b.e_carte == monde_attendu(1, 1) ? 'R' : 'W'); car('\n'); }
}
