/* hote_web.h - le module à brancher dans un émulateur (ShapeShiftShaver, Ptolemy-Ports).
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 alollini (Espace Lollini), avec Claude.
 *
 * Un fichier commun (hw_commun.c) et un par système : hw_curl.c (Linux, libcurl prise au
 * lancement par dlopen : rien à lier), hw_windows.c (WinHTTP, -lwinhttp), hw_mac.m
 * (NSURLSession, -framework Foundation). Comment le brancher : LISEZMOI.txt. */
#ifndef HOTE_WEB_H
#define HOTE_WEB_H
#include <stddef.h>
#include <stdint.h>
#include "contrat.h"
#ifdef __cplusplus
extern "C" {
#endif

/* --- Pour l'émulateur ------------------------------------------------------------- */

typedef struct {
    /* Adresse du Mac -> pointeur. *n : octets voulus, puis ceux qui se suivent vraiment à
     * partir de là (une page peut suffire, le module redemande la suite). ecrire : le Mac
     * verra ces octets changer. NULL : hors de sa mémoire vive. */
    unsigned char *(*adresse)(void *ctx, uint32_t a, uint32_t *n, int ecrire);
    void (*attend)(void *ctx);      /* repos d'un tick au plus ; NULL : ATTEND rend la main aussitôt */
    void *ctx;
} HwMac;

void     hw_brancher(const HwMac *mac);     /* une fois ; ne charge rien */
/* La fonction du contrat, sur le fil de l'émulateur. Le premier VERSION prépare l'hôte. */
int32_t  hw_appel(uint32_t op, uint32_t a, uint32_t b, uint32_t c, uint32_t d);
void     hw_fermer(void);                   /* en quittant : annule tout, n'attend pas le réseau */

/* Pour un profil : ni adresses ni entêtes, seulement des nombres */
typedef struct { uint32_t demandes, echecs, ouvertes; uint64_t octets; } HwCompte;
void     hw_compte(HwCompte *c);

/* --- Entre hw_commun.c et le fichier du système ------------------------------------ */

typedef struct {
    int32_t no;
    const char *methode;            /* « GET », « HEAD » ou « POST » */
    char  *url;                     /* ASCII, vérifiée, sans « #... » */
    char **ligne; int nl;           /* « Nom: valeur », vérifiées */
    unsigned char *corps; size_t n;
} HwEnvoi;
void hw_rendre(HwEnvoi *e);         /* efface (la clé API y passe) et libère */

/* Donnés par le système */
int         hw_sys_ouvrir(void);            /* 1 : prêt */
const char *hw_sys_nom(void);               /* « WinHTTP », ASCII */
int         hw_sys_lancer(HwEnvoi *e);      /* 0 : partie, et e est à lui ; sinon HW_E_..., e reste à l'appelant */
void        hw_sys_annuler(int32_t no);     /* des nouvelles peuvent encore arriver : elles seront ignorées */
void        hw_sys_fermer(void);

/* Nouvelles du réseau, depuis n'importe quel fil. Une demande n'est connue que par son
 * numéro : une nouvelle en retard, après FERME, ne trouve personne et ne fait rien. */
void hw_note_etape(int32_t no, int etape);
/* bloc : lignes « Nom: valeur » finies par CR LF, sans la ligne de statut. defait : 1, le
 * système défait lui-même la compression ; 2, et il a pu ôter Content-Encoding en laissant
 * la longueur du texte compressé. -1 : plus personne, arrêter */
int  hw_note_reponse(int32_t no, int statut, int defait, const char *bloc, size_t n);
int  hw_note_octets(int32_t no, const void *p, size_t n);       /* -1 : arrêter */
void hw_note_fin(int32_t no, int code, const char *message);    /* 0, ou HW_E_... */

#ifdef __cplusplus
}
#endif
#endif
