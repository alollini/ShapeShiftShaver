/* hw_commun.c - le contrat 'SSSh' (contrat.h), partie commune à tous les hôtes.
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 alollini (Espace Lollini), avec Claude.
 *
 * Deux côtés dont on se méfie : le programme Mac (adresses, longueurs, texte de la
 * demande) et le réseau (tailles, entêtes). Tout est vérifié ici, une seule fois ; les
 * fichiers des systèmes n'ont que le réseau à faire. Le fil de l'émulateur lit et le
 * réseau écrit : un verrou, tenu le temps d'une copie. */
#ifdef _WIN32
#if !defined(_WIN32_WINNT) || _WIN32_WINNT < 0x0600
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0600                  /* Vista : SRWLOCK, GetTickCount64 */
#endif
#include <windows.h>
#else
#if !defined(_POSIX_C_SOURCE) && !defined(__APPLE__)
#define _POSIX_C_SOURCE 200809L
#endif
#include <pthread.h>
#include <time.h>
#endif
#include <stdlib.h>
#include <string.h>
#include "hote_web.h"

#ifdef _WIN32
static SRWLOCK verrou = SRWLOCK_INIT;
#define PRENDRE() AcquireSRWLockExclusive(&verrou)
#define LACHER()  ReleaseSRWLockExclusive(&verrou)
static uint64_t maintenant(void) { return GetTickCount64(); }
#else
static pthread_mutex_t verrou = PTHREAD_MUTEX_INITIALIZER;
#define PRENDRE() pthread_mutex_lock(&verrou)
#define LACHER()  pthread_mutex_unlock(&verrou)
static uint64_t maintenant(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000; }
#endif

#define URL_MAX     8192
#define ENTETES_MAX 32768                    /* de la demande */
#define REPONSE_ENTETES_MAX 65536
#define ABANDON     120000                   /* ms : un programme qui a planté ne ferme rien */

typedef struct {
    int32_t  no;                             /* 0 : case libre */
    int      etat;                           /* 0 en cours, 1 finie, < 0 échec */
    int      etape, statut;
    int      sans_corps;                     /* HEAD, 204, 304 : la longueur annoncée n'arrivera pas */
    int64_t  annonce, au_moins;              /* au_moins : reçu en dessous, la réponse est coupée */
    char    *entetes; size_t entetes_n;
    unsigned char *recu; size_t lu, recu_n, recu_cap;
    uint64_t total;
    uint64_t vie, vue;                       /* dernier signe du réseau ; dernière question du Mac */
    char     message[160];
} Case;

static Case  cases[HW_DEMANDES];
static HwMac mac;
static int   pret;                           /* 1 : l'hôte sait faire ; -1 : essayé, non */
static HwCompte compte;

/* --- Mémoire du Mac ---------------------------------------------------------------- */

static int mac_valide(uint32_t a, size_t n, int ecrire)
{
    if (!mac.adresse || (n && a > 0xFFFFFFFFu - (n - 1))) return 0;
    while (n) {
        uint32_t k = (uint32_t)n;
        if (!mac.adresse(mac.ctx, a, &k, ecrire) || !k) return 0;
        if (k >= n) break;
        a += k; n -= k;
    }
    return 1;
}

/* n octets, dans un sens ou dans l'autre ; -1 : hors de la mémoire du Mac, rien n'est copié */
static int mac_copier(uint32_t a, void *hote, size_t n, int ecrire)
{
    unsigned char *q = (unsigned char *)hote;
    if (!mac_valide(a, n, ecrire)) return -1;
    while (n) {
        uint32_t k = (uint32_t)n;
        unsigned char *p = mac.adresse(mac.ctx, a, &k, ecrire);
        if (!p || !k) return -1;
        if (k > n) k = (uint32_t)n;
        if (ecrire) memcpy(p, q, k); else memcpy(q, p, k);
        a += k; q += k; n -= k;
    }
    return 0;
}

/* Chaîne C du Mac, copiée ; NULL : *e dit pourquoi */
static char *mac_chaine(uint32_t a, size_t max, int *e)
{
    char *o = (char *)malloc(max + 1);
    size_t n = 0;
    if (!o) { *e = HW_E_MEMOIRE; return NULL; }
    while (n < max && mac.adresse && a >= 1) {
        uint32_t k = (uint32_t)(max - n);
        const unsigned char *p = mac.adresse(mac.ctx, a, &k, 0), *z;
        if (!p || !k) break;
        if (k > max - n) k = (uint32_t)(max - n);
        z = (const unsigned char *)memchr(p, 0, k);
        memcpy(o + n, p, z ? (size_t)(z - p) : k);
        if (z) { o[n + (size_t)(z - p)] = 0; return o; }
        if (a > 0xFFFFFFFFu - k) break;
        n += k; a += k;
    }
    *e = n >= max ? HW_E_DEMANDE : HW_E_ADRESSE;
    free(o);
    return NULL;
}

/* --- La demande --------------------------------------------------------------------- */

static int egal(const char *a, size_t n, const char *b)          /* sans tenir compte des majuscules ; b en minuscules */
{
    size_t k;
    for (k = 0; k < n && b[k]; k++) { char c = a[k]; if (c >= 'A' && c <= 'Z') c = (char)(c + 32); if (c != b[k]) return 0; }
    return k == n && !b[k];
}

static int parmi(const char *a, size_t n, const char *const *l) { for (; *l; l++) if (egal(a, n, *l)) return 1; return 0; }

/* « 192.168.1.20 » : 1, et ses quatre nombres ; 0 : un nom ; -1 : un nombre déguisé
 * (« 0x7f.1 », « 2130706433 ») que le système lirait comme une adresse */
static int adresse_ip(const char *h, size_t n, int q[4])
{
    size_t k, d;
    int i = 0, v = 0, c = 0;
    for (d = n; d && h[d - 1] != '.'; d--) ;
    if (d == n || h[d] < '0' || h[d] > '9') return 0;            /* la dernière partie n'est pas un nombre */
    for (k = 0; k <= n; k++) {
        if (k < n && h[k] >= '0' && h[k] <= '9') { if (c++ && !v) return -1; v = v * 10 + h[k] - '0'; if (v > 255) return -1; }
        else if ((k == n || h[k] == '.') && c && i < 4) { q[i++] = v; v = c = 0; }
        else return -1;
    }
    return i == 4 ? 1 : -1;
}

/* L'adresse Web, telle que le programme la donne, sera lue par trois bibliothèques
 * différentes : on n'en laisse passer que la forme sur laquelle toutes s'accordent. */
static int url_bonne(char *u, int *chiffre)
{
    const char *h, *f, *p;
    size_t n;
    int q[4], r;
    for (p = u; *p; p++) if (*p <= ' ' || *p >= 0x7F || strchr("\"<>\\^`{|}", *p)) return 0;
    if (!strncmp(u, "https://", 8)) { *chiffre = 1; h = u + 8; }
    else if (!strncmp(u, "http://", 7)) { *chiffre = 0; h = u + 7; }
    else return 0;
    u[strcspn(u, "#")] = 0;
    f = h + strcspn(h, "/");
    if (*h == '[') {                                              /* IPv6 */
        for (p = h + 1; p < f && ((*p >= '0' && *p <= '9') || ((*p | 32) >= 'a' && (*p | 32) <= 'f') || *p == ':' || *p == '.'); p++) ;
        if (p == f || *p != ']' || p - h < 3) return 0;
        n = (size_t)(p + 1 - h);
        if (!strncmp(h, "[::", 3)) return 0;                      /* [::1], [::], [::ffff:127.0.0.1] : cet ordinateur */
    } else {
        for (p = h; p < f && ((*p >= '0' && *p <= '9') || ((*p | 32) >= 'a' && (*p | 32) <= 'z') || *p == '-' || *p == '.' || *p == '_'); p++) ;
        n = (size_t)(p - h);
        if (n && p[-1] == '.') n--;                                /* « localhost. » = « localhost » */
        if (!n || n > 253 || *h == '.' || *h == '-') return 0;
        r = adresse_ip(h, n, q);
        if (r < 0) return 0;
#ifndef HW_ESSAIS
        /* « localhost » est l'ordinateur hôte, pas le Mac : ce qu'il ne montre qu'à
         * lui-même (imprimantes, bases, serveurs d'essai) n'est pas pour une page */
        if ((r == 1 && (q[0] == 127 || q[0] == 0)) || egal(h, n, "localhost") || (n > 10 && egal(h + n - 10, 10, ".localhost"))) return 0;
#endif
    }
    h = p + (*h == '[');
    if (*h == ':') {                                              /* pas de « nom:motdepasse@ » : le @ n'a pas passé */
        long v = 0;
        for (h++; h < f && *h >= '0' && *h <= '9' && v < 100000; h++) v = v * 10 + *h - '0';
        if (v < 1 || v > 65535) return 0;
    }
    return h == f;
}

/* Entêtes que l'hôte écrit lui-même : ceux du Mac sont laissés de côté */
static const char *const SIENS[] = { "host", "connection", "keep-alive", "proxy-connection", "proxy-authorization", "te", "trailer",
    "transfer-encoding", "upgrade", "content-length", "accept-encoding", "expect", NULL };

static int lignes_lire(HwEnvoi *e, char *t)
{
    char *p = t, *f;
    int n = 1;
    for (; *p; p++) if (*p == '\n') n++;
    e->ligne = (char **)calloc((size_t)n, sizeof *e->ligne);
    if (!e->ligne) return HW_E_MEMOIRE;
    for (p = t; *p; p = f) {
        size_t l, k;
        char *q;
        f = p + strcspn(p, "\n");
        l = (size_t)(f - p);
        if (*f) f++;
        if (l && p[l - 1] == '\r') l--;
        if (!l) { if (*f) return HW_E_DEMANDE; break; }           /* une ligne vide finit les entêtes : rien après */
        for (k = 0; k < l && ((p[k] >= '0' && p[k] <= '9') || ((p[k] | 32) >= 'a' && (p[k] | 32) <= 'z') || (p[k] && strchr("!#$%&'*+-.^_`|~", p[k]))); k++) ;
        if (!k || k == l || p[k] != ':') return HW_E_DEMANDE;
        for (n = (int)k; n < (int)l; n++) if (((unsigned char)p[n] < ' ' && p[n] != '\t') || p[n] == 0x7F) return HW_E_DEMANDE;
        if (parmi(p, k, SIENS)) continue;
        if (!(q = (char *)malloc(l + 1))) return HW_E_MEMOIRE;
        memcpy(q, p, l); q[l] = 0;
        e->ligne[e->nl++] = q;
    }
    return 0;
}

static void effacer(void *p, size_t n) { volatile unsigned char *q = (volatile unsigned char *)p; while (n--) *q++ = 0; }

void hw_rendre(HwEnvoi *e)
{
    int k;
    if (!e) return;
    for (k = 0; k < e->nl; k++) { effacer(e->ligne[k], strlen(e->ligne[k])); free(e->ligne[k]); }
    free(e->ligne); free(e->url); free(e->corps); free(e);
}

static HwEnvoi *demande_lire(uint32_t a, uint32_t b, uint32_t c, uint32_t n, int *r)
{
    static const char *const M[] = { "GET", "HEAD", "POST", NULL };
    HwEnvoi *e = (HwEnvoi *)calloc(1, sizeof *e);
    char *t = NULL, *u;
    int k, ch;
    *r = HW_E_MEMOIRE;
    if (!e || !(t = mac_chaine(a, URL_MAX, r))) goto non;
    *r = HW_E_DEMANDE;
    if (!(u = strchr(t, ' '))) goto non;
    *u++ = 0;
    for (k = 0; M[k] && strcmp(M[k], t); k++) ;
    if (!M[k] || !url_bonne(u, &ch)) goto non;
    e->methode = M[k];
    memmove(t, u, strlen(u) + 1);
    e->url = t; t = NULL;
    if (b) {
        if (!(t = mac_chaine(b, ENTETES_MAX, r))) goto non;
        *r = lignes_lire(e, t);
        effacer(t, strlen(t));
        if (*r) goto non;
    }
    if (c && n) {
        *r = HW_E_DEMANDE;
        if (n > HW_CORPS_MAX || k != 2) goto non;
        *r = HW_E_MEMOIRE;
        if (!(e->corps = (unsigned char *)malloc(n))) goto non;
        e->n = n;
        *r = HW_E_ADRESSE;
        if (mac_copier(c, e->corps, n, 0)) goto non;
    }
    free(t);
    *r = 0;
    return e;
non:
    free(t); hw_rendre(e);
    return NULL;
}

/* --- Les cases ----------------------------------------------------------------------- */

static Case *trouver(int32_t no)
{
    int k;
    if (no > 0) for (k = 0; k < HW_DEMANDES; k++) if (cases[k].no == no) return &cases[k];
    return NULL;
}

static void vider(Case *c) { free(c->entetes); free(c->recu); memset(c, 0, sizeof *c); }

static void message(Case *c, const char *m)                      /* ASCII, une ligne */
{
    size_t k;
    for (k = 0; m && m[k] && k + 1 < sizeof c->message; k++) c->message[k] = m[k] == '\n' || m[k] == '\r' || m[k] == '\t' ? ' ' : m[k] < ' ' || m[k] >= 0x7F ? '?' : m[k];
    while (k && c->message[k - 1] == ' ') k--;
    c->message[k] = 0;
}

static void echouer(Case *c, int code, const char *m)
{
    c->etat = code; compte.echecs++;
    message(c, m);
}

static int32_t ouvrir(uint32_t a, uint32_t b, uint32_t d, uint32_t n)
{
    static uint32_t suite;
    HwEnvoi *e;
    Case *c = NULL;
    int32_t no, vieux = 0;
    int k, r;
    if (!(e = demande_lire(a, b, d, n, &r))) return r;
    PRENDRE();
    for (k = 0; k < HW_DEMANDES && cases[k].no; k++) ;
    if (k == HW_DEMANDES) {                                       /* plein : la plus oubliée, si son programme n'est plus là */
        int i;
        for (k = 0, i = 1; i < HW_DEMANDES; i++) if (cases[i].vue < cases[k].vue) k = i;
        if (maintenant() - cases[k].vue < ABANDON) { LACHER(); hw_rendre(e); return HW_E_PLEIN; }
        if (!cases[k].etat) vieux = cases[k].no;
        vider(&cases[k]);
    }
    c = &cases[k];
    do no = (int32_t)(++suite & 0x7FFFFFFF); while (!no || trouver(no));
    c->no = no; c->etape = HW_LIAISON; c->annonce = -1;
    c->sans_corps = e->methode[0] == 'H';
    c->vie = c->vue = maintenant();
    compte.demandes++;
    LACHER();
    if (vieux) hw_sys_annuler(vieux);
    e->no = no;
    r = hw_sys_lancer(e);
    if (r) {
        PRENDRE(); if ((c = trouver(no)) != NULL) vider(c); LACHER();
        hw_rendre(e);
        return r;
    }
    return no;
}

static int32_t etat(int32_t no, uint32_t fiche)
{
    Case *c;
    int32_t f[4], r;
    int k, annuler = 0;
    unsigned char o[16];
    PRENDRE();
    if (!(c = trouver(no))) { LACHER(); return HW_E_INCONNU; }
    c->vue = maintenant();
    if (!c->etat && c->vue - c->vie > (c->etape == HW_ATTENTE ? HW_DELAI_REPONSE : HW_DELAI) * 1000ULL) {
        echouer(c, HW_E_SILENCE, c->etape == HW_LIAISON ? "no connection after 30 s" : "nothing received for too long");
        annuler = 1;
    }
    f[0] = c->statut;
    f[1] = (int32_t)(c->recu_n - c->lu);
    f[2] = c->annonce > 0x7FFFFFFF ? -1 : (int32_t)c->annonce;
    f[3] = c->etape;
    r = c->etat;
    LACHER();
    if (annuler) hw_sys_annuler(no);
    if (fiche) {
        for (k = 0; k < 16; k++) o[k] = (unsigned char)((uint32_t)f[k / 4] >> (24 - 8 * (k & 3)));     /* gros-boutiste, comme le Mac */
        if (mac_copier(fiche, o, sizeof o, 1)) return HW_E_ADRESSE;
    }
    return r;
}

static int32_t entetes(int32_t no, uint32_t a, uint32_t max)
{
    Case *c;
    size_t n;
    int32_t r;
    PRENDRE();
    if (!(c = trouver(no))) { LACHER(); return HW_E_INCONNU; }
    n = c->entetes_n;
    if (a) {
        if (n > max) { n = max; while (n && c->entetes[n - 1] != '\n') n--; }
        if (n && mac_copier(a, c->entetes, n, 1)) { LACHER(); return HW_E_ADRESSE; }
    }
    r = (int32_t)n;
    LACHER();
    return r;
}

static int32_t lire(int32_t no, uint32_t a, uint32_t max)
{
    Case *c;
    size_t n;
    PRENDRE();
    if (!(c = trouver(no))) { LACHER(); return HW_E_INCONNU; }
    n = c->recu_n - c->lu;
    if (n > max) n = max;
    if (n && mac_copier(a, c->recu + c->lu, n, 1)) { LACHER(); return HW_E_ADRESSE; }
    c->lu += n;
    if (c->lu == c->recu_n) {
        c->lu = c->recu_n = 0;
        if (c->etat && c->recu) { free(c->recu); c->recu = NULL; c->recu_cap = 0; }
    }
    LACHER();
    return (int32_t)n;
}

static int32_t fermer(int32_t no)
{
    int32_t a[HW_DEMANDES];
    int k, n = 0, vues = 0;
    PRENDRE();
    for (k = 0; k < HW_DEMANDES; k++) if (cases[k].no && (!no || cases[k].no == no)) {
        if (!cases[k].etat) a[n++] = cases[k].no;
        vider(&cases[k]); vues++;
    }
    LACHER();
    for (k = 0; k < n; k++) hw_sys_annuler(a[k]);
    return no && !vues ? HW_E_INCONNU : 0;
}

static int32_t dire(int32_t no, uint32_t a, uint32_t max)
{
    char t[sizeof cases[0].message];
    const char *s;
    size_t n;
    Case *c;
    t[0] = 0;
    if (!no) {
        s = hw_sys_nom();
        for (n = 0; s && s[n] && n + 1 < sizeof t; n++) t[n] = s[n] < ' ' || s[n] >= 0x7F ? '?' : s[n];
        t[n] = 0;
    } else {
        PRENDRE();
        if (!(c = trouver(no))) { LACHER(); return HW_E_INCONNU; }
        strcpy(t, c->message);
        LACHER();
    }
    if (!max) return 0;
    n = strlen(t);
    if (n > max - 1) { n = max - 1; t[n] = 0; }
    return mac_copier(a, t, n + 1, 1) ? HW_E_ADRESSE : (int32_t)n;
}

/* --- Portes ---------------------------------------------------------------------------- */

void hw_brancher(const HwMac *m) { mac = *m; pret = 0; }

int32_t hw_appel(uint32_t op, uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    if (op == HW_ATTEND) { if (mac.attend) mac.attend(mac.ctx); return 0; }
    if (op > HW_ATTEND) return HW_E_INCONNU;
    if (!pret) pret = mac.adresse && hw_sys_ouvrir() ? 1 : -1;
    if (pret < 0) return HW_E_SANS_WEB;
    switch (op) {
    case HW_VERSION: return HW_INTERFACE;
    case HW_OUVRE:   return ouvrir(a, b, c, d);
    case HW_ETAT:    return etat((int32_t)a, b);
    case HW_ENTETES: return entetes((int32_t)a, b, c);
    case HW_LIT:     return lire((int32_t)a, b, c);
    case HW_FERME:   return fermer((int32_t)a);
    case HW_MESSAGE: return dire((int32_t)a, b, c);
    }
    return HW_E_INCONNU;
}

void hw_fermer(void)
{
    if (pret != 1) return;
    fermer(0);
    hw_sys_fermer();
    pret = 0;
}

void hw_compte(HwCompte *o)
{
    int k;
    PRENDRE();
    *o = compte; o->ouvertes = 0;
    for (k = 0; k < HW_DEMANDES; k++) if (cases[k].no) o->ouvertes++;
    LACHER();
}

/* --- Nouvelles du réseau ----------------------------------------------------------------- */

void hw_note_etape(int32_t no, int e)
{
    Case *c;
    PRENDRE();
    if ((c = trouver(no)) != NULL && !c->etat) { c->vie = maintenant(); if (e > c->etape) c->etape = e; }
    LACHER();
}

/* L'hôte a défait la compression et les morceaux : les entêtes qui en parlaient, et la
 * longueur du texte compressé, tromperaient l'application. Ils sont ôtés. */
int hw_note_reponse(int32_t no, int statut, int defait, const char *bloc, size_t n)
{
    static const char *const LIAISON[] = { "transfer-encoding", "connection", "keep-alive", "proxy-connection", "trailer", "upgrade", NULL };
    const char *p, *f, *fin = bloc + n;
    size_t k = 0, cap = n < REPONSE_ENTETES_MAX / 2 - 1 ? n * 2 + 2 : REPONSE_ENTETES_MAX;      /* un CR ajouté par ligne au plus */
    char *o = (char *)malloc(cap);
    int64_t annonce = -1;
    int tour, compresse = 0, r = -1;
    Case *c;
    for (tour = 0; tour < 2; tour++)
        for (p = bloc; o && p < fin; p = f) {
            size_t l, nom, i;
            for (f = p; f < fin && *f != '\n'; f++) ;
            l = (size_t)(f - p);
            if (f < fin) f++;
            if (l && p[l - 1] == '\r') l--;
            for (nom = 0; nom < l && p[nom] != ':'; nom++) ;
            if (!nom || nom == l || *p == ' ' || *p == '\t') continue;
            for (i = nom + 1; i < l && (p[i] == ' ' || p[i] == '\t'); i++) ;
            if (!tour) { if (defait && egal(p, nom, "content-encoding") && i < l && !egal(p + i, l - i, "identity")) compresse = 1; continue; }
            if (parmi(p, nom, LIAISON) || (compresse && (egal(p, nom, "content-encoding") || egal(p, nom, "content-length")))) continue;
            if (egal(p, nom, "content-length")) for (annonce = 0; i < l && p[i] >= '0' && p[i] <= '9' && annonce < ((int64_t)1 << 50); i++) annonce = annonce * 10 + p[i] - '0';
            if (k + l + 2 > cap) break;
            for (i = 0; i < l; i++) o[k++] = (unsigned char)p[i] < ' ' ? ' ' : p[i];
            o[k++] = '\r'; o[k++] = '\n';
        }
    PRENDRE();
    if ((c = trouver(no)) != NULL && !c->etat) {
        if (!o) echouer(c, HW_E_MEMOIRE, "not enough memory on the host");
        else {
            free(c->entetes);
            c->entetes = o; c->entetes_n = k; o = NULL;
            c->statut = statut; c->annonce = annonce; c->etape = HW_RECEPTION; c->vie = maintenant();
            if (statut == 204 || statut == 304) c->sans_corps = 1;
            if (!c->sans_corps && annonce > 0) c->au_moins = defait == 2 ? annonce - annonce / 64 - 1024 : annonce;
            r = 0;
        }
    }
    LACHER();
    free(o);
    return r;
}

static int place(Case *c, size_t n)
{
    size_t cap;
    unsigned char *q;
    if (c->lu && (c->lu == c->recu_n || c->lu > c->recu_n / 2)) { memmove(c->recu, c->recu + c->lu, c->recu_n - c->lu); c->recu_n -= c->lu; c->lu = 0; }
    if (c->recu_n + n <= c->recu_cap) return 1;
    for (cap = c->recu_cap ? c->recu_cap : 65536; cap < c->recu_n + n; cap *= 2) ;
    if (!(q = (unsigned char *)realloc(c->recu, cap))) return 0;
    c->recu = q; c->recu_cap = cap;
    return 1;
}

int hw_note_octets(int32_t no, const void *p, size_t n)
{
    Case *c;
    int r = -1;
    PRENDRE();
    if ((c = trouver(no)) != NULL && !c->etat) {
        c->vie = maintenant(); c->etape = HW_RECEPTION;
        if (!n) r = 0;
        else if (c->total + n > HW_REPONSE_MAX) echouer(c, HW_E_TROP, "reply larger than 64 MB");
        else if (!place(c, n)) echouer(c, HW_E_MEMOIRE, "not enough memory on the host");
        else { memcpy(c->recu + c->recu_n, p, n); c->recu_n += n; c->total += n; compte.octets += n; r = 0; }
    }
    LACHER();
    return r;
}

void hw_note_fin(int32_t no, int code, const char *m)
{
    Case *c;
    PRENDRE();
    if ((c = trouver(no)) != NULL && !c->etat) {
        c->vie = maintenant();
        if ((!code || code == HW_E_AUTRE) && (int64_t)c->total < c->au_moins) {      /* tous les systèmes ne le disent pas */
            code = HW_E_COUPEE;
            if (!m || !*m) m = "connection closed before the announced length";
        }
        if (code) echouer(c, code, m); else c->etat = 1;
    }
    LACHER();
}
