/* essai.c - essais du module hote_web, par sa seule porte (hw_appel), comme un programme Mac.
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 alollini (Espace Lollini), avec Claude.
 *
 * La mémoire du Mac est un bloc de 8 Mo à une adresse inventée. Les essais passent deux
 * fois : octets d'affilée (ShapeShiftShaver), puis pages de 4 Ko mélangées (Ptolemy).
 * Compile et tourne sous Linux, Windows (Wine) et macOS : voir essai.sh.
 *   essai port_http port_tls_inconnu port_tls_perime port_tls_vieux [https://site ...] */
#ifdef _WIN32
#include <windows.h>
#define dormir(ms) Sleep(ms)
#else
#define _POSIX_C_SOURCE 200809L
#include <time.h>
static void dormir(int ms) { struct timespec t; t.tv_sec = ms / 1000; t.tv_nsec = ms % 1000 * 1000000L; nanosleep(&t, NULL); }
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../hote_web.h"
/* Ces deux-là imitent, avec des écarts connus qui ne sont pas jugés ici :
 *   - Wine 9 dit 12157 (chiffrement) pour un certificat refusé, ne passe pas une réponse
 *     103, et finit en retard les demandes annulées ;
 *   - GNUstep 1.31 n'a qu'un code d'erreur (-1), ne garde qu'un Set-Cookie, coupe une
 *     redirection refusée, passe la réponse 103 pour la vraie, perd le corps d'une
 *     réponse sans longueur, et veut des CR.
 * Sous Linux et sur un vrai Mac, tout est jugé. */
#ifdef _WIN32
#define WINE 1
#else
#define WINE 0
#endif
#ifdef GNUSTEP
#define GS 1
#else
#define GS 0
#endif
#define CERTIFICAT_REFUSE(r) ((r) == HW_E_CERTIFICAT || (WINE && (r) == HW_E_CHIFFRE) || (GS && (r) == HW_E_AUTRE))

#define BASE   0x00300000u
#define TAILLE (8u << 20)
#define PAGE   4096u
static unsigned char *ram;
static int melange;                          /* 1 : pages mélangées */
static int echecs, reussis, reposes;

static unsigned char *adresse(void *ctx, uint32_t a, uint32_t *n, int ecrire)
{
    uint32_t o = a - BASE, p, reste;
    (void)ctx; (void)ecrire;
    if (a < BASE || o >= TAILLE) return NULL;
    reste = TAILLE - o;
    if (melange) {
        p = o / PAGE; reste = PAGE - o % PAGE;
        p = (p * 1031u + 7u) % (TAILLE / PAGE);                   /* 1031 est premier avec 2048 : une vraie permutation */
        o = p * PAGE + o % PAGE;
    }
    if (*n > reste) *n = reste;
    return ram + o;
}
static void repos(void *ctx) { (void)ctx; reposes++; }

/* Côté Mac : poser et relire des octets, par la même traduction */
static uint32_t haut;
static uint32_t poser(const void *p, size_t n)
{
    uint32_t a = haut, k, i;
    const unsigned char *q = (const unsigned char *)p;
    haut += (uint32_t)((n + 19) & ~(size_t)3);
    for (i = 0; i < n; i += k) { unsigned char *d; k = (uint32_t)n - i; d = adresse(NULL, a + i, &k, 1); memcpy(d, q + i, k); }
    return a;
}
static void relire(uint32_t a, void *o, size_t n)
{
    uint32_t k, i;
    for (i = 0; i < n; i += k) { unsigned char *d; k = (uint32_t)n - i; d = adresse(NULL, a + i, &k, 0); memcpy((unsigned char *)o + i, d, k); }
}
static uint32_t chaine(const char *s) { return poser(s, strlen(s) + 1); }
static uint32_t mot(uint32_t a) { unsigned char b[4]; relire(a, b, 4); return (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3]; }

typedef struct { int32_t r; int statut, annonce, etape; char *corps; size_t n; char entetes[70000]; char message[200]; int etapes; } Rep;
static Rep derniere;

static void ok(int v, const char *quoi)
{
    if (v) { reussis++; return; }
    echecs++;
    printf("ECHEC : %s\n   derniere demande : %d, HTTP %d, %u octets sur %d, etapes %x, %s\n", quoi, (int)derniere.r, derniere.statut, (unsigned)derniere.n, derniere.annonce, derniere.etapes, derniere.message);
}

static uint32_t hote;                        /* numéro de port http */
static int32_t ouvrir(const char *methode, const char *chemin, const char *entetes, const void *corps, size_t n)
{
    char t[1000];
    if (strstr(chemin, "://")) sprintf(t, "%s %s", methode, chemin); else sprintf(t, "%s http://127.0.0.1:%u%s", methode, (unsigned)hote, chemin);
    haut = BASE;
    return hw_appel(HW_OUVRE, chaine(t), entetes ? chaine(entetes) : 0, corps ? poser(corps, n) : 0, (uint32_t)n);
}

/* Mène une demande à son terme, comme la boucle d'un programme Mac */
static Rep *mener(int32_t no)
{
#define p derniere
    uint32_t fiche = BASE + (4u << 20), tampon = fiche + 64;
    int k = 0;
    free(p.corps); memset(&p, 0, sizeof p);
    p.r = no;
    p.corps = (char *)calloc(1, 1);
    if (no <= 0) return &p;
    for (;;) {
        int32_t l;
        p.r = hw_appel(HW_ETAT, (uint32_t)no, fiche, 0, 0);
        p.statut = (int)mot(fiche); p.annonce = (int)mot(fiche + 8); p.etape = (int)mot(fiche + 12);
        p.etapes |= 1 << p.etape;
        while ((l = hw_appel(HW_LIT, (uint32_t)no, tampon, 100000, 0)) > 0) {
            p.corps = (char *)realloc(p.corps, p.n + (size_t)l + 1);
            relire(tampon, p.corps + p.n, (size_t)l); p.n += (size_t)l; p.corps[p.n] = 0;
        }
        if (l < 0) { p.r = l; break; }
        if (p.r) break;
        if (++k > 3000) { p.r = -99; break; }
        dormir(5);
    }
    k = hw_appel(HW_ENTETES, (uint32_t)no, tampon, 69999, 0);
    if (k > 0) relire(tampon, p.entetes, (size_t)k);
    k = hw_appel(HW_MESSAGE, (uint32_t)no, tampon, sizeof p.message, 0);
    if (k >= 0) relire(tampon, p.message, (size_t)k + 1);
    hw_appel(HW_FERME, (uint32_t)no, 0, 0, 0);
    return &p;
#undef p
}
static Rep *aller(const char *chemin) { return mener(ouvrir("GET", chemin, NULL, NULL, 0)); }
static char *decoder(char *s)                /* « %5B », « %5D », « %25 » : macOS récrit ces signes, le sens est le même */
{
    char *o = s, *p = s;
    for (; *p; p++) if (!strncmp(p, "%5B", 3) || !strncmp(p, "%5D", 3) || !strncmp(p, "%25", 3)) { *o++ = p[1] == '2' ? '%' : p[2] == 'B' ? '[' : ']'; p += 2; } else *o++ = *p;
    *o = 0;
    return s;
}
static int refuse(const char *demande, const char *entetes)
{
    int32_t r;
    haut = BASE;
    r = hw_appel(HW_OUVRE, chaine(demande), entetes ? chaine(entetes) : 0, 0, 0);
    if (r > 0) hw_appel(HW_FERME, (uint32_t)r, 0, 0, 0);
    if (r != HW_E_DEMANDE) printf("  accepté (%d) : %s\n", (int)r, demande);
    return r == HW_E_DEMANDE;
}

#ifdef HW_ESSAIS
static void serie(char **ports)
{
    Rep *p;
    int32_t n[HW_DEMANDES + 1], r;
    char t[300];
    int k, a, b;
    unsigned char *gros;
    HwCompte c0, c1;

    hw_compte(&c0);
    ok(hw_appel(HW_VERSION, 0, 0, 0, 0) == HW_INTERFACE, "VERSION");
    r = hw_appel(HW_MESSAGE, 0, BASE, 100, 0); relire(BASE, t, 100);
    ok(r > 3 && (size_t)r == strlen(t), "MESSAGE(0) : qui chiffre");
    if (!melange) printf("hote : %s\n", t);
    r = hw_appel(HW_MESSAGE, 0, BASE, 5, 0); relire(BASE, t, 5); ok(r == 4 && !t[4], "MESSAGE coupé, toujours fini par 0");
    k = reposes; ok(!hw_appel(HW_ATTEND, 0, 0, 0, 0) && reposes == k + 1, "ATTEND");
    ok(hw_appel(99, 0, 0, 0, 0) == HW_E_INCONNU && hw_appel(HW_ETAT, 12345, 0, 0, 0) == HW_E_INCONNU && hw_appel(HW_LIT, 12345, BASE, 10, 0) == HW_E_INCONNU &&
       hw_appel(HW_FERME, 12345, 0, 0, 0) == HW_E_INCONNU, "opération ou numéro inconnus");

    p = aller("/bonjour");
    ok(p->r == 1 && p->statut == 200 && p->n == 7 && !strcmp(p->corps, "bonjour") && p->annonce == 7 && p->etape == HW_RECEPTION, "réponse simple");
    ok(strstr(p->entetes, "ontent-") && strstr(p->entetes, ": text/plain; charset=utf-8\r\n") && !strstr(p->entetes, "HTTP/") && p->entetes[strlen(p->entetes) - 1] == '\n', "entêtes en lignes CR LF, sans la ligne de statut");
    p = mener(ouvrir("HEAD", "/bonjour", NULL, NULL, 0)); ok(p->r == 1 && p->statut == 200 && p->n == 0, "HEAD");
    p = aller("/ecrit?a[]=1&b=100%&c=%41%zz'~!$()*,;=@:/?");
    ok(p->r == 1 && !strcmp(decoder(p->corps), "/ecrit?a[]=1&b=100%&c=%41%zz'~!$()*,;=@:/?"), "adresse mal écrite, comme il y en a dans les pages");
    p = aller("/gzip");
    ok(p->r == 1 && p->n == 85000 && !memcmp(p->corps, "Un texte repete. Un", 19), "gzip défait par l'hôte");
    ok(!strstr(p->entetes, "ncoding") && strstr(p->entetes, "X-Test: oui\r\n") && (p->annonce == -1 || p->annonce == 85000), "gzip : plus d'entête de compression ni de fausse longueur");
    ok(GS || (strstr(p->entetes, ": a=1") && strstr(p->entetes, ": b=2") && strstr(p->entetes, "\r\nSet-Cookie: b=2")), "deux Set-Cookie, deux lignes");
    p = aller("/morceaux"); ok(p->r == 1 && !strcmp(p->corps, "morceau 0;morceau 1;morceau 2;morceau 3;morceau 4;") && p->annonce == -1, "réponse en morceaux");
    ok(!strstr(p->entetes, "hunked") && !strstr(p->entetes, "trop tard"), "entêtes de liaison et de fin ôtés");
    p = aller("/redirige"); ok(GS || (p->r == 1 && p->statut == 302 && strstr(p->entetes, "ocation: /bonjour\r\n") && !strcmp(p->corps, "ailleurs")), "redirection rendue telle quelle");
    p = aller("/absent"); ok(p->r == 1 && p->statut == 404 && !strcmp(p->corps, "rien ici"), "404 avec son texte");
    p = aller("/interdit"); ok(p->r == 1 && p->statut == 401, "401 rendu, rien n'est demandé à l'hôte");
    p = aller("/negocier"); ok(p->r == 1 && p->statut == 401, "401 Negotiate : l'identité de l'hôte n'est pas proposée");
    p = aller("/sans-longueur"); ok(GS || (p->r == 1 && p->n == 5000 && p->annonce == -1), "fin par fermeture");
    p = aller("/cent"); ok(WINE || GS || (p->r == 1 && p->statut == 200 && !strcmp(p->corps, "apres 103") && !strstr(p->entetes, "a.css")), "réponse 103 passée");
    p = aller("/lent"); ok(p->r == 1 && !strcmp(p->corps, "abcdeabcdeabcde") && p->annonce == 15, "réponse lente");
    p = aller("/patient"); ok(p->r == 1 && !strcmp(p->corps, "enfin") && (p->etapes & 1 << HW_ATTENTE), "le premier octet peut tarder plus que les suivants");
    p = aller("/gros"); for (a = 1, k = 0; k < (int)p->n; k++) if ((unsigned char)p->corps[k] != ((k * 7 + (k >> 8)) & 255)) a = 0;
    ok(p->r == 1 && p->n == 700000 && a, "700 Ko, octet pour octet");
    p = aller("/sale"); ok(GS || (p->r == 1 && !strcmp(p->corps, "sale") && strstr(p->entetes, "X-Sans-CR: 1\r\n") && !strchr(p->entetes, 1)), "entêtes sans CR ou avec un caractère de contrôle : remis au propre");
    p = aller("/bavard"); ok(p->r == 1 && !strcmp(p->corps, "ouf") && strlen(p->entetes) <= 65536 && p->entetes[strlen(p->entetes) - 1] == '\n', "beaucoup d'entêtes : bornés, pas de ligne coupée");

    gros = (unsigned char *)malloc(300000); for (k = 0; k < 300000; k++) gros[k] = (unsigned char)(k * 31 + (k >> 7));
    p = mener(ouvrir("POST", "/echo", "Content-Type: application/json\r\n", gros, 300000));
    ok(p->r == 1 && !strcmp(p->corps, "POST 300000 0c2f259d3b50327db4e19fbbf541c75f19b75a81 application/json"), "POST de 300 Ko, octet pour octet");
    free(gros);
    p = mener(ouvrir("POST", "/echo", NULL, NULL, 0)); ok(p->r == 1 && !strncmp(p->corps, "POST 0 da39a3ee", 15), "POST vide");
    p = mener(ouvrir("GET", "/entetes", "User-Agent: Plume/1.0d24 (essai)\r\nx-api-key: secret-42\r\nCookie: a=1; b=2\r\nHost: mechant.example\r\nContent-Length: 9\r\nAccept-Encoding: rien\r\nConnection: close\r\nReferer: http://x/\r\n\r\n", NULL, 0));
    ok(p->r == 1 && strstr(p->corps, "User-Agent: Plume/1.0d24 (essai)\n") && strstr(p->corps, "secret-42") && strstr(p->corps, "Cookie: a=1; b=2\n") && strstr(p->corps, "http://x/"), "entêtes du Mac transmis, User-Agent compris");
    ok(!strstr(p->corps, "mechant") && !strstr(p->corps, ": rien") && !strstr(p->corps, "ontent-Length: 9"), "ceux que l'hôte écrit lui-même : laissés de côté");

    p = aller("/coupe"); ok(p->r == HW_E_COUPEE && p->n == 400 && p->statut == 200 && p->annonce == 1000 && p->message[0], "coupée : le code, et ce qui est arrivé reste lisible");
    p = aller("/ferme"); ok(p->r == HW_E_COUPEE && p->n == 0, "fermée sans réponse");
    p = aller("/muet"); ok(p->r == HW_E_SILENCE && (p->etapes & 1 << HW_ATTENTE), "muet : silence");
    p = aller("/bloque"); ok(p->r == HW_E_SILENCE && p->n == 300, "bloqué en route : silence, le début est lisible");
    p = aller("http://127.0.0.1:1/"); ok(p->r == HW_E_LIAISON, "personne au bout : connexion refusée");
    p = aller("http://nexiste-pas.invalid/"); ok(p->r == HW_E_NOM, "nom inconnu");
    p = aller("/enorme"); ok(p->r == HW_E_TROP, "réponse sans fin : arrêtée");
    p = aller("/bombe"); ok(p->r == HW_E_TROP, "bombe gzip : arrêtée");
    sprintf(t, "https://127.0.0.1:%s/bonjour", ports[1]); p = aller(t); ok(CERTIFICAT_REFUSE(p->r) && !p->statut && !p->n, "certificat signé par personne : refusé");
    if (!melange) printf("  (%s)\n", p->message);
    sprintf(t, "https://127.0.0.1:%s/bonjour", ports[2]); p = aller(t); ok(CERTIFICAT_REFUSE(p->r) && !p->statut, "certificat périmé : refusé");
    sprintf(t, "https://127.0.0.1:%s/bonjour", ports[3]); p = aller(t); ok(p->r == HW_E_CHIFFRE && !p->statut, "TLS 1.1 : refusé");
    sprintf(t, "https://127.0.0.1:%s/bonjour", ports[0]); p = aller(t); ok((p->r == HW_E_CHIFFRE || p->r == HW_E_COUPEE) && !p->statut, "https vers un serveur http : refusé");

    /* demandes tordues */
    ok(refuse("GET ftp://a.fr/", NULL) & refuse("GET file:///etc/passwd", NULL) & refuse("GET javascript:x", NULL) & refuse("GET https://", NULL) & refuse("GET https:///x", NULL) &
       refuse("GET https://nom:passe@a.fr/", NULL) & refuse("GET https://a.fr:0/", NULL) & refuse("GET https://a.fr:70000/", NULL) & refuse("GET https://a.fr:80x/", NULL) &
       refuse("GET https://a.fr\\@b.fr/", NULL) & refuse("GET https://a.fr/a b", NULL) & refuse("GET https://a.fr/\r\nHost: b.fr", NULL) & refuse("GET https://\xC3\xA9.fr/", NULL) &
       refuse("GET https://a.fr?x", NULL) & refuse("GET http://0x7f.0.0.1/", NULL) & refuse("GET http://2130706433/", NULL) & refuse("GET http://127.1/", NULL) &
       refuse("GET http://0177.0.0.01/", NULL) & refuse("GET http://1.2.3.999/", NULL) & refuse("GET http://[::1]/", NULL) & refuse("GET http://[::ffff:127.0.0.1]/", NULL) &
       refuse("PUT https://a.fr/", NULL) & refuse("get https://a.fr/", NULL) & refuse("GET", NULL) & refuse("", NULL) & refuse("GET  https://a.fr/", NULL), "adresses refusées");
    ok(refuse("GET https://a.fr/", "Sans deux points\r\n") & refuse("GET https://a.fr/", ": vide\r\n") & refuse("GET https://a.fr/", "A B: c\r\n") & refuse("GET https://a.fr/", "A: b\001c\r\n") &
       refuse("GET https://a.fr/", "A: b\rX: c\r\n") & refuse("GET https://a.fr/", "A: b\r\n\r\nB: c\r\n"), "entêtes refusés");
    haut = BASE;
    ok(hw_appel(HW_OUVRE, 0, 0, 0, 0) == HW_E_ADRESSE && hw_appel(HW_OUVRE, 0xFFFFFFF0u, 0, 0, 0) == HW_E_ADRESSE && hw_appel(HW_OUVRE, BASE + TAILLE, 0, 0, 0) == HW_E_ADRESSE, "demande hors de la mémoire du Mac");
    memset(ram, 'x', TAILLE); ok(hw_appel(HW_OUVRE, BASE + TAILLE - 100, 0, 0, 0) == HW_E_ADRESSE, "chaîne qui sort de la mémoire");
    ok(hw_appel(HW_OUVRE, BASE, 0, 0, 0) == HW_E_DEMANDE, "chaîne sans fin");
    sprintf(t, "POST http://127.0.0.1:%u/echo", (unsigned)hote);
    a = (int)chaine(t);
    ok(hw_appel(HW_OUVRE, (uint32_t)a, 0, BASE + TAILLE - 10, 20) == HW_E_ADRESSE && hw_appel(HW_OUVRE, (uint32_t)a, 0, BASE, 0xFFFFFFF0u) == HW_E_DEMANDE &&
       hw_appel(HW_OUVRE, (uint32_t)a, 0, 0xFFFFFFF0u, 100) == HW_E_ADRESSE && hw_appel(HW_OUVRE, (uint32_t)a, BASE + TAILLE, 0, 0) == HW_E_ADRESSE, "corps et entêtes hors de la mémoire");
    r = ouvrir("GET", "/bonjour", NULL, NULL, 0); dormir(150);
    ok(hw_appel(HW_ETAT, (uint32_t)r, BASE + TAILLE - 8, 0, 0) == HW_E_ADRESSE && hw_appel(HW_LIT, (uint32_t)r, BASE + TAILLE - 3, 100, 0) == HW_E_ADRESSE &&
       hw_appel(HW_ENTETES, (uint32_t)r, 0x10, 100, 0) == HW_E_ADRESSE, "fiche, octets, entêtes : jamais écrits hors de la mémoire");
    ok(hw_appel(HW_ENTETES, (uint32_t)r, 0, 0, 0) > 20 && hw_appel(HW_ENTETES, (uint32_t)r, BASE, 30, 0) < 30, "entêtes : longueur, puis lignes entières");
    p = mener(r); ok(p->r == 1 && !strcmp(p->corps, "bonjour"), "et rien n'est perdu après ces refus");

    /* huit à la fois */
    for (k = 0; k < HW_DEMANDES; k++) n[k] = ouvrir("GET", "/lent", NULL, NULL, 0);
    ok(n[HW_DEMANDES - 1] > 0 && ouvrir("GET", "/lent", NULL, NULL, 0) == HW_E_PLEIN, "la neuvième attend son tour");
    ok(!hw_appel(HW_FERME, (uint32_t)n[0], 0, 0, 0) && hw_appel(HW_ETAT, (uint32_t)n[0], 0, 0, 0) == HW_E_INCONNU, "FERME annule");
    n[0] = ouvrir("GET", "/bonjour", NULL, NULL, 0); ok(n[0] > 0, "place rendue");
    for (k = 0, a = 1; k < HW_DEMANDES; k++) { p = mener(n[k]); if (p->r != 1 || strcmp(p->corps, k ? "abcdeabcdeabcde" : "bonjour")) a = 0; }
    ok(a, "huit réponses à la fois, chacune la sienne");
    for (k = 0; k < 4; k++) ouvrir("GET", "/lent", NULL, NULL, 0);
    hw_appel(HW_FERME, 0, 0, 0, 0); hw_compte(&c1); ok(c1.ouvertes == 0, "FERME(0) : toutes");

    /* liaisons gardées ouvertes */
    a = atoi(aller("/liaisons")->corps);
    for (k = 0; k < 10; k++) aller("/bonjour");
    b = atoi(aller("/liaisons")->corps); ok(WINE || b - a <= 1, "dix demandes de suite : la même liaison");

    /* annulées à tout moment */
    for (k = 0; k < 250; k++) {
        static const char *const Q[] = { "/gros", "/lent", "/gzip", "/bonjour", "/morceaux", "/coupe", "/enorme" };
        n[0] = ouvrir("GET", Q[k % 7], NULL, NULL, 0); n[1] = ouvrir("GET", Q[(k * 3 + 1) % 7], NULL, NULL, 0);
        if (k % 5) dormir(k % 9);
        hw_appel(HW_ETAT, (uint32_t)n[0], BASE, 0, 0); hw_appel(HW_LIT, (uint32_t)n[1], BASE, 5000, 0);
        if (n[0] < 0 || n[1] < 0) { ok(0, "annulations : refus"); break; }
        hw_appel(HW_FERME, (uint32_t)n[k & 1], 0, 0, 0); hw_appel(HW_FERME, (uint32_t)n[!(k & 1)], 0, 0, 0);
    }
    for (k = 0; k < (WINE ? 10 : 1); k++) { p = aller("/bonjour"); if (p->r == 1) break; }
    ok(p->r == 1 && !strcmp(p->corps, "bonjour"), "après 500 annulations, tout marche encore");
    hw_compte(&c1);
    ok(c1.ouvertes == 0 && c1.demandes > c0.demandes + 500 && c1.octets > c0.octets, "compte pour le profil");
}
#endif

int main(int nb, char **v)
{
    static HwMac m;
    int k;
    if (nb < 5) return 2;
    setvbuf(stdout, NULL, _IONBF, 0);
    ram = (unsigned char *)malloc(TAILLE);
    hote = (uint32_t)atoi(v[1]);
    ok(hw_appel(HW_VERSION, 0, 0, 0, 0) == HW_E_SANS_WEB, "rien n'est branché : pas de web");
    hw_fermer();
    m.adresse = adresse; m.attend = repos;
    hw_brancher(&m);
#ifndef HW_ESSAIS
    ok(refuse("GET http://127.0.0.1/", NULL) & refuse("GET http://localhost/", NULL) & refuse("GET http://LocalHost.:80/x", NULL) & refuse("GET https://a.localhost/", NULL) &
       refuse("GET http://127.9.9.9:631/", NULL) & refuse("GET http://0.0.0.0/", NULL) & refuse("GET http://127.0.0.1./", NULL), "l'ordinateur hôte lui-même : hors de portée");
#else
    for (melange = 0; melange < 2; melange++) serie(v + 1);
    melange = 0;
#endif
    for (k = 5; k < nb; k++) {
        Rep *p = aller(v[k]);
        printf("%s : %d, HTTP %d, %u octets %s\n", v[k], (int)p->r, p->statut, (unsigned)p->n, p->message);
        ok(p->r == 1 && p->statut >= 200 && p->statut < 400, v[k]);
    }
    hw_fermer();
    printf(echecs ? "%d ECHEC(S), %d reussis\n" : "hote_web : tout est bon (%d echec, %d essais)\n", echecs, reussis);
    free(ram);
    return echecs != 0;
}
