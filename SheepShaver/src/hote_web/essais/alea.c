/* alea.c - hw_commun.c seul, face à n'importe quoi : un programme Mac qui se trompe, un
 * serveur qui ment. Le « système » est ici un générateur de nouvelles au hasard.
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 alollini (Espace Lollini), avec Claude.
 *   sh essai.sh alea [tours] [graine] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../hote_web.h"

#define BASE 0x1000u
#define N    200000u
static unsigned char bloc[N + 64], *ram = bloc + 32;       /* 32 octets témoins de chaque côté */
static uint32_t g;
static uint32_t h(uint32_t n) { g ^= g << 13; g ^= g >> 17; g ^= g << 5; return n ? g % n : g; }
static int32_t vivantes[64]; static int nv;
static long lances, refus;

static unsigned char *adresse(void *c, uint32_t a, uint32_t *n, int e)
{
    uint32_t r;
    (void)c; (void)e;
    if (a < BASE || a - BASE >= N) return NULL;
    r = N - (a - BASE); if (h(3) == 0 && r > 100) r = 1 + h(100);      /* morceaux */
    if (*n > r) *n = r;
    return ram + (a - BASE);
}
int hw_sys_ouvrir(void) { return 1; }
const char *hw_sys_nom(void) { return h(2) ? "essai \x01\xFF" : ""; }
void hw_sys_fermer(void) { }
void hw_sys_annuler(int32_t no) { (void)no; }
int hw_sys_lancer(HwEnvoi *e)
{
    int k;
    const char *p;
    lances++;
    /* ce qui part vers le réseau est toujours propre */
    if (strncmp(e->url, "http://", 7) && strncmp(e->url, "https://", 8)) abort();
    for (p = e->url; *p; p++) if (*p <= ' ' || *p >= 0x7F) abort();
    for (k = 0; k < e->nl; k++) { if (!strchr(e->ligne[k], ':') || *e->ligne[k] == ':') abort(); for (p = e->ligne[k]; *p; p++) if (*p == '\r' || *p == '\n') abort(); }
    if (h(9) == 0) return HW_E_MEMOIRE;
    if (nv < 64) vivantes[nv++] = e->no;
    hw_rendre(e);
    return 0;
}

static const char *const BOUTS[] = { "GET ", "POST ", "HEAD ", "http://", "https://", "a.fr", "127.0.0.1", "[::1]", "[2001:db8::1]", ":80", ":99999", "/", "/x?y=%20", "#z", "@", "\\",
    " ", "\r\n", "\n", "\r", ": ", ":", "Host", "Cookie: a=b", "Content-Length: 5", "Content-Length: 99999999999999999999", "Content-Encoding: gzip", "Transfer-Encoding: chunked", "\t", "\x7F", "\xC3\xA9", "A", "0x7f", "localhost", ".", "HTTP/1.1 200 OK\r\n" };
static size_t texte(unsigned char *o, size_t max)
{
    size_t n = 0;
    int k = (int)h(14);
    while (k--) {
        const char *b = BOUTS[h(sizeof BOUTS / sizeof BOUTS[0])];
        size_t l = strlen(b);
        if (h(12) == 0) { l = h(300); if (n + l >= max) break; memset(o + n, h(2) ? 'a' : (int)h(256), l); }
        else { if (n + l >= max) break; memcpy(o + n, b, l); }
        n += l;
    }
    return n;
}
static uint32_t ou(void) { return h(12) == 0 ? h(0) : h(9) == 0 ? BASE + N - h(40) : BASE + h(N); }
static int32_t no(void) { return nv && h(8) ? vivantes[h((uint32_t)nv)] : (int32_t)h(0); }

int main(int c, char **v)
{
    static HwMac m;
    static unsigned char t[70000];
    long tours = c > 1 ? atol(v[1]) : 400000, k;
    int i;
    g = c > 2 ? (uint32_t)atol(v[2]) | 1 : 2463534242u;
    memset(bloc, 0xA5, sizeof bloc);
    m.adresse = adresse; hw_brancher(&m);
    if (hw_appel(HW_VERSION, 0, 0, 0, 0) != HW_INTERFACE) return 1;
    for (k = 0; k < tours; k++) {
        int32_t r = 0;
        size_t n;
        switch (h(14)) {
        case 0: case 1: {
            uint32_t a = BASE + 100, b = BASE + 20000;
            n = texte(ram + 100, 9000);
            if (h(3)) { static const char *const D[] = { "GET https://a.fr/", "POST http://b.fr:8080/x", "HEAD https://c.fr/?a=b" }; strcpy((char *)ram + 100, D[h(3)]); n = strlen((char *)ram + 100); }
            if (h(20)) ram[100 + n] = 0;
            n = texte(ram + 20000, 40000); if (h(20)) ram[20000 + n] = 0;
            r = hw_appel(HW_OUVRE, h(15) ? a : ou(), h(3) ? b : h(2) ? 0 : ou(), h(2) ? 0 : ou(), h(4) ? h(5000) : h(0));
            if (r <= 0) refus++;
            break; }
        case 2: r = hw_appel(HW_ETAT, (uint32_t)no(), h(9) ? ou() : 0, 0, 0); break;
        case 3: case 4: { uint32_t max = h(3) ? h(5000) : h(0); r = hw_appel(HW_LIT, (uint32_t)no(), ou(), max, 0); if (r > 0 && (uint32_t)r > max) abort(); break; }
        case 5: { uint32_t max = h(3) ? h(300) : h(0); r = hw_appel(HW_ENTETES, (uint32_t)no(), h(3) ? ou() : 0, max, 0); break; }
        case 6: r = hw_appel(HW_MESSAGE, h(4) ? (uint32_t)no() : 0, ou(), h(3) ? h(200) : h(0), 0); break;
        case 7: if (h(4) == 0) { i = nv ? (int)h((uint32_t)nv) : 0; r = hw_appel(HW_FERME, nv ? (uint32_t)vivantes[i] : 7, 0, 0, 0); if (nv) vivantes[i] = vivantes[--nv]; } break;
        case 8: r = hw_appel(h(0), h(0), h(0), h(0), h(0)); if (r > 0 && nv < 64) nv += 0; break;
        case 9: n = texte(t, sizeof t); hw_note_reponse(no(), (int)h(700), (int)h(3), (char *)t, n); break;
        case 10: case 11: n = h(20) ? h(9000) : h(sizeof t); memset(t, (int)h(256), n); hw_note_octets(no(), t, n); break;
        case 12: hw_note_etape(no(), (int)h(7)); break;
        case 13: if (h(5) == 0) hw_note_fin(no(), h(2) ? 0 : -(int)h(20), h(2) ? "fin \xE9\n" : NULL); break;
        }
        for (i = 0; i < 32; i++) if (bloc[i] != 0xA5 || bloc[N + 32 + i] != 0xA5) { printf("ECHEC : ecriture hors de la memoire du Mac, tour %ld\n", k); return 1; }
        if (h(3000) == 0) { hw_appel(HW_FERME, 0, 0, 0, 0); nv = 0; }
    }
    hw_fermer();
    printf("au hasard : %ld appels, %ld demandes parties, %ld refusees, rien de casse\n", tours, lances, refus);
    return 0;
}
