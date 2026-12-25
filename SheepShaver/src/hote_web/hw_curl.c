/* hw_curl.c - le contrat 'SSSh' sous Linux : libcurl, avec les certificats du système.
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 alollini (Espace Lollini), avec Claude.
 *
 * libcurl est prise au premier besoin par dlopen, pas liée : l'émulateur démarre même
 * là où elle manque (Plume garde alors Certainly), et c'est toujours celle du système,
 * donc à jour. Il en faut une de janvier 2020 au moins (7.68, curl_multi_poll).
 *
 * Un seul fil fait tout, et lui seul touche à libcurl : les liaisons restent ouvertes
 * d'une demande à l'autre, et HTTP/2 en fait passer plusieurs dans la même. L'émulateur
 * ne lui parle que par une liste d'ordres. */
#if !defined(_POSIX_C_SOURCE) && !defined(__APPLE__)
#define _POSIX_C_SOURCE 200809L
#endif
#include <dlfcn.h>
#include <pthread.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "hote_web.h"

/* Le peu de curl.h qui sert : ces nombres sont figés dans l'ABI de libcurl.so.4.
 * Vérifiés contre le vrai curl.h par les essais (-DHW_VERIFIER_CURL). */
enum { O_WRITEDATA = 10001, O_URL = 10002, O_ERRORBUFFER = 10010, O_POSTFIELDS = 10015, O_HTTPHEADER = 10023, O_HEADERDATA = 10029,
       O_ACCEPT_ENCODING = 10102, O_PRIVATE = 10103, O_WRITEFUNCTION = 20011, O_HEADERFUNCTION = 20079, O_POSTFIELDSIZE_LARGE = 30120,
       O_SSLVERSION = 32, O_NOBODY = 44, O_POST = 47, O_FOLLOWLOCATION = 52, O_SSL_VERIFYPEER = 64, O_CONNECTTIMEOUT = 78,
       O_SSL_VERIFYHOST = 81, O_NOSIGNAL = 99, O_PROTOCOLS = 181, O_SUPPRESS_CONNECT_HEADERS = 265,
       I_PRETRANSFER_TIME = 0x300006, I_SIZE_UPLOAD = 0x600007,
       SSLVERSION_TLS12 = 6, PROTO_HTTP_HTTPS = 3, GLOBAL_TOUT = 3, MSG_FINIE = 1 };
typedef struct { int msg; void *facile; union { void *rien; int code; } d; } CurlMsg;
#ifdef HW_VERIFIER_CURL
#include <curl/curl.h>
#define V(a, b) _Static_assert((long)(a) == (long)(b), #b)
V(O_WRITEDATA, CURLOPT_WRITEDATA); V(O_URL, CURLOPT_URL); V(O_ERRORBUFFER, CURLOPT_ERRORBUFFER); V(O_POSTFIELDS, CURLOPT_POSTFIELDS);
V(O_HTTPHEADER, CURLOPT_HTTPHEADER); V(O_HEADERDATA, CURLOPT_HEADERDATA); V(O_ACCEPT_ENCODING, CURLOPT_ACCEPT_ENCODING);
V(O_PRIVATE, CURLOPT_PRIVATE); V(O_WRITEFUNCTION, CURLOPT_WRITEFUNCTION); V(O_HEADERFUNCTION, CURLOPT_HEADERFUNCTION);
V(O_POSTFIELDSIZE_LARGE, CURLOPT_POSTFIELDSIZE_LARGE); V(O_SSLVERSION, CURLOPT_SSLVERSION); V(O_NOBODY, CURLOPT_NOBODY);
V(O_POST, CURLOPT_POST); V(O_FOLLOWLOCATION, CURLOPT_FOLLOWLOCATION); V(O_SSL_VERIFYPEER, CURLOPT_SSL_VERIFYPEER);
V(O_CONNECTTIMEOUT, CURLOPT_CONNECTTIMEOUT); V(O_SSL_VERIFYHOST, CURLOPT_SSL_VERIFYHOST); V(O_NOSIGNAL, CURLOPT_NOSIGNAL);
V(O_PROTOCOLS, 181); V(O_SUPPRESS_CONNECT_HEADERS, CURLOPT_SUPPRESS_CONNECT_HEADERS); V(I_PRETRANSFER_TIME, CURLINFO_PRETRANSFER_TIME);
V(I_SIZE_UPLOAD, CURLINFO_SIZE_UPLOAD_T); V(SSLVERSION_TLS12, CURL_SSLVERSION_TLSv1_2); V(PROTO_HTTP_HTTPS, CURLPROTO_HTTP | CURLPROTO_HTTPS);
V(GLOBAL_TOUT, CURL_GLOBAL_ALL); V(MSG_FINIE, CURLMSG_DONE); V(sizeof(CurlMsg), sizeof(CURLMsg)); V(offsetof(CurlMsg, d), offsetof(CURLMsg, data));
#endif

static struct {
    int   (*global_init)(long);
    char *(*version)(void);
    void *(*easy_init)(void);
    int   (*easy_setopt)(void *, int, ...);
    int   (*easy_getinfo)(void *, int, ...);
    void  (*easy_cleanup)(void *);
    const char *(*easy_strerror)(int);
    void *(*slist_append)(void *, const char *);
    void  (*slist_free_all)(void *);
    void *(*multi_init)(void);
    int   (*multi_add_handle)(void *, void *);
    int   (*multi_remove_handle)(void *, void *);
    int   (*multi_perform)(void *, int *);
    int   (*multi_poll)(void *, void *, unsigned, int, int *);
    int   (*multi_wakeup)(void *);
    CurlMsg *(*multi_info_read)(void *, int *);
} C;

typedef struct Dem {
    struct Dem *suiv;
    HwEnvoi *e;
    int32_t no;
    void *facile, *liste;
    char  tete[65536]; size_t n;             /* entêtes de la réponse en cours de lecture */
    int   statut, tete_vue;
    int   relie;                             /* 1 : liaison faite ; 2 : demande envoyée */
    long long envoye;                        /* octets du corps partis, + 1 */
    char  err[256];
} Dem;

static void *multi;
static Dem *actives;                         /* au fil du réseau seulement */
static pthread_mutex_t vo = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  co = PTHREAD_COND_INITIALIZER;
static Dem *nouvelles;                       /* sous vo : demandes à lancer */
static int32_t a_annuler[HW_DEMANDES * 4]; static int na;
static int fil, fin;                         /* 0 : pas de fil ; 1 : il tourne */

/* --- Réponse ------------------------------------------------------------------------ */

static size_t corps(char *p, size_t t, size_t n, void *d) { return hw_note_octets(((Dem *)d)->no, p, t * n) ? 0 : t * n; }

static size_t entete(char *p, size_t t, size_t n, void *v)
{
    Dem *d = (Dem *)v;
    n *= t;
    if (d->tete_vue) return n;                                    /* après le corps : ignorés */
    if (n > 5 && !memcmp(p, "HTTP/", 5)) {                        /* « HTTP/2 200 » ; une réponse 1xx est suivie d'une autre */
        const char *q = (const char *)memchr(p, ' ', n);
        d->n = 0;
        d->statut = q && p + n - q > 3 ? atoi(q) : 0;
    } else if (n <= 2 && (p[0] == '\r' || p[0] == '\n')) {
        if (d->statut >= 100 && d->statut < 200) return n;
        d->tete_vue = 1;
        if (hw_note_reponse(d->no, d->statut, 1, d->tete, d->n)) return 0;
    } else if (d->n + n <= sizeof d->tete) { memcpy(d->tete + d->n, p, n); d->n += n; }
    return n;
}

static int code_de(int c)
{
    switch (c) {
    case 0: return 0;
    case 6: return HW_E_NOM;
    case 5: case 7: return HW_E_LIAISON;
    case 28: return HW_E_SILENCE;
    case 35: case 53: case 54: case 59: case 66: return HW_E_CHIFFRE;
    case 51: case 58: case 60: case 77: case 82: case 83: case 90: case 91: return HW_E_CERTIFICAT;
    case 18: case 52: case 55: case 56: case 92: case 95: return HW_E_COUPEE;
    case 27: return HW_E_MEMOIRE;
    default: return HW_E_AUTRE;
    }
}

/* --- Le fil du réseau ------------------------------------------------------------------ */

static void rendre(Dem *d)
{
    if (d->facile) C.easy_cleanup(d->facile);
    if (d->liste) C.slist_free_all(d->liste);
    hw_rendre(d->e);
    free(d);
}

static void quitter(Dem *d)                                       /* sort de la liste et de libcurl */
{
    Dem **p;
    for (p = &actives; *p && *p != d; p = &(*p)->suiv) ;
    if (*p) *p = d->suiv;
    C.multi_remove_handle(multi, d->facile);
    rendre(d);
}

static void lancer(Dem *d)
{
    HwEnvoi *e = d->e;
    int k, ok = 1;
    void *h = d->facile = C.easy_init(), *l;
    if (!h) ok = 0;
    for (k = 0; ok && k < e->nl; k++) { l = C.slist_append(d->liste, e->ligne[k]); if (l) d->liste = l; else ok = 0; }
    if (ok && (l = C.slist_append(d->liste, "Expect:")) != NULL) d->liste = l;       /* pas de « 100-continue » : un aller-retour de moins */
    if (ok) {
        C.easy_setopt(h, O_NOSIGNAL, 1L);                         /* l'émulateur a ses propres signaux */
        C.easy_setopt(h, O_PROTOCOLS, (long)PROTO_HTTP_HTTPS);
        C.easy_setopt(h, O_FOLLOWLOCATION, 0L);
        C.easy_setopt(h, O_SSL_VERIFYPEER, 1L);
        C.easy_setopt(h, O_SSL_VERIFYHOST, 2L);
        C.easy_setopt(h, O_SSLVERSION, (long)SSLVERSION_TLS12);   /* au moins */
        C.easy_setopt(h, O_ACCEPT_ENCODING, "");                  /* tout ce que cette libcurl sait défaire */
        C.easy_setopt(h, O_SUPPRESS_CONNECT_HEADERS, 1L);
        C.easy_setopt(h, O_CONNECTTIMEOUT, (long)HW_DELAI);
        C.easy_setopt(h, O_ERRORBUFFER, d->err);
        C.easy_setopt(h, O_PRIVATE, d);
        C.easy_setopt(h, O_WRITEFUNCTION, corps);  C.easy_setopt(h, O_WRITEDATA, d);
        C.easy_setopt(h, O_HEADERFUNCTION, entete); C.easy_setopt(h, O_HEADERDATA, d);
        C.easy_setopt(h, O_HTTPHEADER, d->liste);
        if (e->methode[0] == 'H') C.easy_setopt(h, O_NOBODY, 1L);
        if (e->methode[0] == 'P') {
            C.easy_setopt(h, O_POST, 1L);
            C.easy_setopt(h, O_POSTFIELDSIZE_LARGE, (long long)e->n);
            C.easy_setopt(h, O_POSTFIELDS, e->n ? (const char *)e->corps : "");
        }
        if (C.easy_setopt(h, O_URL, e->url) || C.multi_add_handle(multi, h)) ok = 0;
    }
    if (!ok) { hw_note_fin(d->no, HW_E_MEMOIRE, "libcurl refused the request"); rendre(d); return; }
    d->suiv = actives; actives = d;
}

static void etapes(void)
{
    Dem *d;
    for (d = actives; d; d = d->suiv) {
        double t = 0; long long n = 0;
        if (d->tete_vue) continue;
        if (!d->relie) {
            C.easy_getinfo(d->facile, I_PRETRANSFER_TIME, &t);
            if (t <= 0) continue;
            d->relie = 1;
        }
        if (d->relie == 2) continue;
        C.easy_getinfo(d->facile, I_SIZE_UPLOAD, &n);
        if (n >= (long long)d->e->n) { d->relie = 2; hw_note_etape(d->no, HW_ATTENTE); }
        else if (d->envoye != n + 1) { d->envoye = n + 1; hw_note_etape(d->no, HW_ENVOI); }      /* un signe de vie par progrès, pas par tour */
    }
}

static void *reseau(void *rien)
{
    (void)rien;
    for (;;) {
        int32_t a[sizeof a_annuler / sizeof a_annuler[0]];
        Dem *d, *s, *l = NULL;
        CurlMsg *m;
        int k, n, en_cours = 0;
        pthread_mutex_lock(&vo);
        d = nouvelles; nouvelles = NULL;
        n = na; na = 0; memcpy(a, a_annuler, (size_t)n * sizeof a[0]);
        if (fin) { fil = 0; pthread_cond_broadcast(&co); pthread_mutex_unlock(&vo); return NULL; }
        pthread_mutex_unlock(&vo);
        for (; d; d = s) { s = d->suiv; d->suiv = l; l = d; }     /* dans l'ordre où elles sont venues */
        for (d = l; d; d = s) { s = d->suiv; lancer(d); }
        for (k = 0; k < n; k++) for (d = actives; d; d = s) { s = d->suiv; if (d->no == a[k]) quitter(d); }
        C.multi_perform(multi, &en_cours);
        while ((m = C.multi_info_read(multi, &n)) != NULL) {
            int r = m->d.code;
            if (m->msg != MSG_FINIE) continue;
            for (d = actives; d && d->facile != m->facile; d = d->suiv) ;
            if (!d) continue;
            hw_note_fin(d->no, code_de(r), r ? d->err[0] ? d->err : C.easy_strerror(r) : NULL);
            quitter(d);
        }
        etapes();
        C.multi_poll(multi, NULL, 0, actives ? 250 : 60000, NULL);
    }
}

/* --- Pour hw_commun.c ------------------------------------------------------------------- */

int hw_sys_ouvrir(void)
{
    static const char *const NOMS[] = { "libcurl.so.4", "libcurl-gnutls.so.4", "libcurl.so.5", NULL };
    static const struct { const char *nom; void *ou; } F[] = {
        { "curl_global_init", &C.global_init }, { "curl_version", &C.version }, { "curl_easy_init", &C.easy_init },
        { "curl_easy_setopt", &C.easy_setopt }, { "curl_easy_getinfo", &C.easy_getinfo }, { "curl_easy_cleanup", &C.easy_cleanup },
        { "curl_easy_strerror", &C.easy_strerror }, { "curl_slist_append", &C.slist_append }, { "curl_slist_free_all", &C.slist_free_all },
        { "curl_multi_init", &C.multi_init }, { "curl_multi_add_handle", &C.multi_add_handle }, { "curl_multi_remove_handle", &C.multi_remove_handle },
        { "curl_multi_perform", &C.multi_perform }, { "curl_multi_poll", &C.multi_poll }, { "curl_multi_wakeup", &C.multi_wakeup },
        { "curl_multi_info_read", &C.multi_info_read } };
    void *b = NULL;
    size_t k;
    if (multi) return 1;
#ifdef __APPLE__
    b = dlopen("/usr/lib/libcurl.4.dylib", RTLD_NOW | RTLD_LOCAL);     /* secours : le Mac a hw_mac.m */
#endif
    for (k = 0; !b && NOMS[k]; k++) b = dlopen(NOMS[k], RTLD_NOW | RTLD_LOCAL);
    if (!b) return 0;
    for (k = 0; k < sizeof F / sizeof F[0]; k++) {
        void *f = dlsym(b, F[k].nom);
        if (!f) return 0;
        memcpy(F[k].ou, &f, sizeof f);
    }
    if (C.global_init(GLOBAL_TOUT)) return 0;
    multi = C.multi_init();
    return multi != NULL;
}

const char *hw_sys_nom(void)                                      /* « libcurl/8.14.1 OpenSSL/3.5.1 », sans la suite */
{
    static char t[60];
    const char *v = C.version && !t[0] ? C.version() : "", *f = strchr(v, ' ');
    if (f) f = strchr(f + 1, ' ');
    if (*v) { size_t n = f ? (size_t)(f - v) : strlen(v); if (n >= sizeof t) n = sizeof t - 1; memcpy(t, v, n); t[n] = 0; }
    return t;
}

int hw_sys_lancer(HwEnvoi *e)
{
    Dem *d = (Dem *)calloc(1, sizeof *d);
    int r = 0;
    if (!d) return HW_E_MEMOIRE;
    d->e = e; d->no = e->no;
    pthread_mutex_lock(&vo);
    if (!fil) {                                                   /* le fil naît à la première demande, sourd aux signaux */
        pthread_t t; pthread_attr_t a;
        sigset_t tous, avant;
        sigfillset(&tous); pthread_sigmask(SIG_SETMASK, &tous, &avant);
        pthread_attr_init(&a); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED); pthread_attr_setstacksize(&a, 512 * 1024);
        fin = 0;
        fil = !pthread_create(&t, &a, reseau, NULL);
        pthread_attr_destroy(&a);
        pthread_sigmask(SIG_SETMASK, &avant, NULL);
    }
    if (fil) { d->suiv = nouvelles; nouvelles = d; } else r = HW_E_MEMOIRE;
    pthread_mutex_unlock(&vo);
    if (r) { free(d); return r; }
    C.multi_wakeup(multi);
    return 0;
}

void hw_sys_annuler(int32_t no)
{
    pthread_mutex_lock(&vo);
    if (na < (int)(sizeof a_annuler / sizeof a_annuler[0])) a_annuler[na++] = no;
    pthread_mutex_unlock(&vo);
    if (multi) C.multi_wakeup(multi);
}

void hw_sys_fermer(void)                                          /* libcurl peut attendre un serveur de noms : pas nous */
{
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    t.tv_nsec += 300000000; if (t.tv_nsec >= 1000000000) { t.tv_nsec -= 1000000000; t.tv_sec++; }
    pthread_mutex_lock(&vo);
    fin = 1;
    if (fil) { C.multi_wakeup(multi); while (fil && !pthread_cond_timedwait(&co, &vo, &t)) ; }
    pthread_mutex_unlock(&vo);
}
