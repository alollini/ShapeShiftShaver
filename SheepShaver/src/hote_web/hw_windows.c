/* hw_windows.c - le contrat 'SSSh' sous Windows : WinHTTP, avec les certificats du système.
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 alollini (Espace Lollini), avec Claude. Lier avec -lwinhttp.
 *
 * WinHTTP en mode asynchrone : il a ses propres fils et rappelle nouvelle() à chaque
 * étape. Pas le mode synchrone : fermer une demande en route, ce que fait FERME, y est
 * interdit par Microsoft (course entre fils). */
#if !defined(_WIN32_WINNT) || _WIN32_WINNT < 0x0600
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#include <windows.h>
#include <winhttp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hote_web.h"

/* Absents des vieux winhttp.h ; refusés par les vieux Windows, sans dommage */
#ifndef WINHTTP_OPTION_DECOMPRESSION
#define WINHTTP_OPTION_DECOMPRESSION 118
#endif
#ifndef WINHTTP_OPTION_ENABLE_HTTP_PROTOCOL
#define WINHTTP_OPTION_ENABLE_HTTP_PROTOCOL 133
#endif
#ifndef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2
#define WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 0x00000800
#endif
#ifndef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
#define WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3 0x00002000
#endif
#ifndef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
#define WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY 4
#endif

typedef struct Dem {
    struct Dem *suiv;
    volatile LONG tenue;                     /* rendue quand plus personne ne la tient */
    int32_t no;
    HwEnvoi *e;
    HINTERNET liaison;
    HINTERNET volatile demande;              /* NULL : déjà fermée */
    volatile LONG dedans;                    /* 1 : un appel est en cours ; 2 : il a déjà fini */
    int   defait;                            /* Windows défait gzip */
    DWORD dispo, lus, certif;                /* dispo : octets annoncés prêts, 0 : à demander */
    unsigned char t[32768];
} Dem;

static HINTERNET seance;
static CRITICAL_SECTION vl;                  /* la liste : une demande y reste jusqu'à HANDLE_CLOSING */
static Dem *liste;

static void tenir(Dem *d) { InterlockedIncrement(&d->tenue); }
static void lacher(Dem *d)
{
    if (InterlockedDecrement(&d->tenue)) return;
    if (d->liaison) WinHttpCloseHandle(d->liaison);
    hw_rendre(d->e);
    free(d);
}

/* Par son numéro, et tenue ; oter : sort de la liste. WinHTTP ne connaît que ce numéro :
 * une nouvelle en retard ne peut pas tomber sur la demande suivante. */
static Dem *trouver(int32_t no, int oter)
{
    Dem **p, *d;
    EnterCriticalSection(&vl);
    for (p = &liste; (d = *p) != NULL && d->no != no; p = &d->suiv) ;
    if (d) { tenir(d); if (oter) *p = d->suiv; }
    LeaveCriticalSection(&vl);
    return d;
}

/* Une seule fois, par qui que ce soit ; HANDLE_CLOSING suit et rend la prise de la liste */
static void clore(Dem *d)
{
    HINTERNET h = (HINTERNET)InterlockedExchangePointer((PVOID volatile *)&d->demande, NULL);
    if (h) WinHttpCloseHandle(h);
}

static void echec(Dem *d, DWORD e)
{
    char m[120];
    int c;
    switch (e) {
    case ERROR_WINHTTP_OPERATION_CANCELLED: c = HW_E_AUTRE; break;
    case ERROR_WINHTTP_NAME_NOT_RESOLVED: c = HW_E_NOM; break;
    case ERROR_WINHTTP_CANNOT_CONNECT: c = HW_E_LIAISON; break;
    case ERROR_WINHTTP_TIMEOUT: c = HW_E_SILENCE; break;
    case ERROR_WINHTTP_SECURE_FAILURE:       /* un défaut du certificat, sinon le chiffrement lui-même */
        c = d->certif & ~(DWORD)WINHTTP_CALLBACK_STATUS_FLAG_SECURITY_CHANNEL_ERROR ? HW_E_CERTIFICAT : HW_E_CHIFFRE; break;
    case ERROR_WINHTTP_SECURE_CERT_DATE_INVALID: case ERROR_WINHTTP_SECURE_CERT_CN_INVALID: case ERROR_WINHTTP_SECURE_INVALID_CA:
    case ERROR_WINHTTP_SECURE_CERT_REV_FAILED: case ERROR_WINHTTP_SECURE_INVALID_CERT: case ERROR_WINHTTP_SECURE_CERT_REVOKED:
    case ERROR_WINHTTP_SECURE_CERT_WRONG_USAGE: c = HW_E_CERTIFICAT; break;
    case ERROR_WINHTTP_SECURE_CHANNEL_ERROR: case ERROR_WINHTTP_CLIENT_AUTH_CERT_NEEDED: c = HW_E_CHIFFRE; break;
    case ERROR_WINHTTP_CONNECTION_ERROR: case ERROR_WINHTTP_INVALID_SERVER_RESPONSE: case ERROR_HANDLE_EOF: c = HW_E_COUPEE; break;
    case ERROR_NOT_ENOUGH_MEMORY: c = HW_E_MEMOIRE; break;
    default: c = HW_E_AUTRE;
    }
    _snprintf(m, sizeof m - 1, d->certif ? "WinHTTP error %lu, certificate flags 0x%lx" : "WinHTTP error %lu", (unsigned long)e, (unsigned long)d->certif);
    m[sizeof m - 1] = 0;
    hw_note_fin(d->no, c, m);
    clore(d);
}

/* Un appel a fini : 1 s'il en faut un autre */
static int avancer(Dem *d)
{
    if (!d->lus) { hw_note_fin(d->no, 0, NULL); clore(d); return 0; }
    if (!d->dispo) { d->dispo = d->lus; return 1; }               /* des octets sont prêts : les lire */
    d->dispo -= d->lus < d->dispo ? d->lus : d->dispo;
    if (hw_note_octets(d->no, d->t, d->lus)) { clore(d); return 0; }
    return 1;
}

/* Lit jusqu'au bout : combien d'octets sont prêts, puis les lire (ReadData seul attendrait
 * que t soit plein). Un appel peut finir tout de suite et rappeler nouvelle() avant même
 * de rendre la main : sans cette boucle, une grande image empilerait mille appels. */
static void lire(Dem *d)
{
    tenir(d);
    do {
        HINTERNET h = d->demande;
        BOOL bon;
        if (!h) break;
        InterlockedExchange(&d->dedans, 1);
        bon = d->dispo ? WinHttpReadData(h, d->t, d->dispo < sizeof d->t ? d->dispo : sizeof d->t, NULL) : WinHttpQueryDataAvailable(h, NULL);
        if (!bon) { echec(d, GetLastError()); break; }
        if (InterlockedExchange(&d->dedans, 0) != 2) break;       /* la suite viendra par nouvelle() */
    } while (avancer(d));
    lacher(d);
}

static void appel_fini(Dem *d, DWORD n)
{
    d->lus = n;
    if (InterlockedCompareExchange(&d->dedans, 2, 1) == 1) return;    /* lire() s'en occupe */
    if (avancer(d)) lire(d);
}

static void reponse(Dem *d, HINTERNET h)
{
    DWORD statut = 0, n = sizeof statut;
    WCHAR *w = NULL;
    char *b = NULL, *p;
    int k = 0;
    if (!WinHttpQueryHeaders(h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &statut, &n, WINHTTP_NO_HEADER_INDEX)) { echec(d, GetLastError()); return; }
    if (statut >= 100 && statut < 200) { if (!WinHttpReceiveResponse(h, NULL)) echec(d, GetLastError()); return; }      /* 103 : la vraie réponse suit */
    n = 0;
    WinHttpQueryHeaders(h, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX, NULL, &n, WINHTTP_NO_HEADER_INDEX);
    if (n && n < 1 << 21 && (w = (WCHAR *)malloc(n + 2)) && (b = (char *)malloc(n * 2 + 2)) &&
        WinHttpQueryHeaders(h, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX, w, &n, WINHTTP_NO_HEADER_INDEX))
        k = WideCharToMultiByte(CP_ACP, 0, w, (int)(n / sizeof(WCHAR)), b, (int)(n * 2), NULL, NULL);
    p = k > 0 ? (char *)memchr(b, '\n', (size_t)k) : NULL;        /* après « HTTP/1.1 200 OK » */
    n = p ? (DWORD)(b + k - (p + 1)) : 0;
    if (hw_note_reponse(d->no, (int)statut, d->defait ? 2 : 0, p ? p + 1 : "", n)) clore(d); else lire(d);
    free(w); free(b);
}

static void CALLBACK nouvelle(HINTERNET h, DWORD_PTR ctx, DWORD quoi, LPVOID info, DWORD taille)
{
    Dem *d = ctx ? trouver((int32_t)ctx, quoi == WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING) : NULL;
    if (!d) return;
    switch (quoi) {
    case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING: lacher(d); break;    /* la dernière nouvelle : la liste ne la tient plus */
    case WINHTTP_CALLBACK_STATUS_SENDING_REQUEST: hw_note_etape(d->no, HW_ENVOI); break;
    case WINHTTP_CALLBACK_STATUS_REQUEST_SENT: hw_note_etape(d->no, HW_ATTENTE); break;
    case WINHTTP_CALLBACK_STATUS_SECURE_FAILURE: if (info && taille >= sizeof(DWORD)) d->certif = *(DWORD *)info; break;
    case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
        hw_note_etape(d->no, HW_ATTENTE);
        if (!WinHttpReceiveResponse(h, NULL)) echec(d, GetLastError());
        break;
    case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE: reponse(d, h); break;
    case WINHTTP_CALLBACK_STATUS_DATA_AVAILABLE: appel_fini(d, info ? *(DWORD *)info : 0); break;
    case WINHTTP_CALLBACK_STATUS_READ_COMPLETE: appel_fini(d, taille); break;
    case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR: echec(d, info ? ((WINHTTP_ASYNC_RESULT *)info)->dwError : 0); break;
    }
    lacher(d);
}

/* --- Pour hw_commun.c ------------------------------------------------------------------- */

static WCHAR *large(const char *s)                                /* ASCII, ou les octets tels quels */
{
    int n = MultiByteToWideChar(CP_ACP, 0, s, -1, NULL, 0);
    WCHAR *w = n > 0 ? (WCHAR *)malloc((size_t)n * sizeof *w) : NULL;
    if (w) MultiByteToWideChar(CP_ACP, 0, s, -1, w, n);
    return w;
}

int hw_sys_ouvrir(void)
{
    DWORD v;
    if (seance) return 1;
    InitializeCriticalSection(&vl);
    seance = WinHttpOpen(NULL, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC);
    if (!seance) seance = WinHttpOpen(NULL, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC);     /* avant Windows 8.1 */
    if (!seance) return 0;
    v = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
    if (!WinHttpSetOption(seance, WINHTTP_OPTION_SECURE_PROTOCOLS, &v, sizeof v)) {      /* TLS 1.3 : Windows 11 */
        v = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
        WinHttpSetOption(seance, WINHTTP_OPTION_SECURE_PROTOCOLS, &v, sizeof v);
    }
    /* le silence est jugé par hw_commun.c ; ces délais-ci passent après */
    WinHttpSetTimeouts(seance, HW_DELAI * 1000 + 5000, HW_DELAI * 1000 + 5000, HW_DELAI_REPONSE * 1000 + 5000, HW_DELAI_REPONSE * 1000 + 5000);
    v = HW_DELAI_REPONSE * 1000 + 5000; WinHttpSetOption(seance, WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT, &v, sizeof v);
    v = 1; WinHttpSetOption(seance, WINHTTP_OPTION_ENABLE_HTTP_PROTOCOL, &v, sizeof v);  /* HTTP/2 : Windows 10 */
    if (WinHttpSetStatusCallback(seance, nouvelle, WINHTTP_CALLBACK_FLAG_ALL_NOTIFICATIONS, 0) == WINHTTP_INVALID_STATUS_CALLBACK) {
        WinHttpCloseHandle(seance); seance = NULL;
    }
    return seance != NULL;
}

const char *hw_sys_nom(void) { return "WinHTTP"; }

int hw_sys_lancer(HwEnvoi *e)
{
    Dem *d = (Dem *)calloc(1, sizeof *d);
    URL_COMPONENTS u;
    WCHAR *url = large(e->url), *m = large(e->methode), hote[256];
    HINTERNET h = NULL;
    DWORD v;
    int k, r = HW_E_MEMOIRE;
    if (!d || !url || !m) goto non;
    memset(&u, 0, sizeof u);
    u.dwStructSize = sizeof u; u.lpszHostName = hote; u.dwHostNameLength = 256; u.dwUrlPathLength = (DWORD)-1;      /* chemin et « ?... » : dans url */
    r = HW_E_DEMANDE;
    if (!WinHttpCrackUrl(url, 0, 0, &u)) goto non;
    r = HW_E_MEMOIRE;
    if (!(d->liaison = WinHttpConnect(seance, hote, u.nPort, 0))) goto non;
    h = WinHttpOpenRequest(d->liaison, m, u.dwUrlPathLength ? u.lpszUrlPath : L"/", NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                           (u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0) | WINHTTP_FLAG_ESCAPE_DISABLE | WINHTTP_FLAG_ESCAPE_DISABLE_QUERY);
    if (!h) goto non;
    v = WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_AUTHENTICATION;       /* jamais l'identité Windows à un site */
    if (!WinHttpSetOption(h, WINHTTP_OPTION_DISABLE_FEATURE, &v, sizeof v)) goto non;
    v = WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH; WinHttpSetOption(h, WINHTTP_OPTION_AUTOLOGON_POLICY, &v, sizeof v);
    v = 3; d->defait = WinHttpSetOption(h, WINHTTP_OPTION_DECOMPRESSION, &v, sizeof v);              /* gzip et deflate : Windows 8.1 */
    for (k = 0; k < e->nl; k++) {
        WCHAR *l = large(e->ligne[k]);
        BOOL bon = l && WinHttpAddRequestHeaders(h, l, (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
        if (l) SecureZeroMemory(l, wcslen(l) * sizeof *l);
        free(l);
        if (!bon) goto non;
    }
    { DWORD_PTR ctx = (DWORD_PTR)e->no; if (!WinHttpSetOption(h, WINHTTP_OPTION_CONTEXT_VALUE, &ctx, sizeof ctx)) goto non; }
    d->no = e->no; d->e = e; d->demande = h;
    d->tenue = 2;                                                 /* la liste, et nous le temps de l'envoi */
    EnterCriticalSection(&vl); d->suiv = liste; liste = d; LeaveCriticalSection(&vl);
    if (!WinHttpSendRequest(h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, e->n ? e->corps : WINHTTP_NO_REQUEST_DATA, (DWORD)e->n, (DWORD)e->n, (DWORD_PTR)d->no)) echec(d, GetLastError());
    lacher(d);
    free(url); free(m);
    return 0;                                                     /* un refus de SendRequest est déjà noté : ETAT le dira */
non:
    if (h) { WinHttpSetStatusCallback(h, NULL, WINHTTP_CALLBACK_FLAG_ALL_NOTIFICATIONS, 0); WinHttpCloseHandle(h); }
    if (d) { if (d->liaison) WinHttpCloseHandle(d->liaison); free(d); }
    free(url); free(m);
    return r;
}

void hw_sys_annuler(int32_t no)
{
    Dem *d = trouver(no, 0);
    if (d) { clore(d); lacher(d); }
}

void hw_sys_fermer(void) { if (seance) { WinHttpSetStatusCallback(seance, NULL, WINHTTP_CALLBACK_FLAG_ALL_NOTIFICATIONS, 0); WinHttpCloseHandle(seance); seance = NULL; } }
