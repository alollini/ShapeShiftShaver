/* contrat.h - le Web par l'hôte : Gestalt 'SSSh', interface 1.
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 alollini (Espace Lollini), avec Claude.
 *
 * Dans un émulateur, l'ordinateur hôte fait la connexion HTTPS à la place du Mac :
 * rien à calculer pour le G4 émulé, et la sécurité suit les mises à jour de l'hôte
 * (TLS 1.3, certificats). Sur un vrai Mac ce Gestalt n'existe pas : Certainly.
 *
 * Gestalt 'SSSh' rend l'adresse d'une fonction de l'émulateur, appelée comme celle de
 * 'SSSw' :   long f(long op, long a, long b, long c, long d)
 * Négatif : refus ou erreur (codes plus bas). Aucune opération n'attend. Le programme
 * qui s'en sert demande d'abord VERSION : 1 ou plus, tout ce qui suit est là.
 *
 * Ce fichier est lu des deux côtés : par l'émulateur (hw_commun.c) et par les
 * applications (../reseau.c). Il ne dépend de rien. */
#ifndef HW_CONTRAT_H
#define HW_CONTRAT_H

#define HW_GESTALT 0x53535368L      /* 'SSSh' */
#define HW_INTERFACE 1

enum {
    HW_VERSION = 0,     /*                                   -> 1 ; HW_E_SANS_WEB : l'hôte ne sait pas faire */
    HW_OUVRE,           /* (demande, entêtes, corps, n)      -> un numéro, > 0
                         *   demande : « GET https://hote/chemin », chaîne C en ASCII ; GET, HEAD ou POST
                         *   entêtes : lignes « Nom: valeur » finies par CR LF, chaîne C, ou 0
                         *   corps   : n octets, ou 0
                         *   Tout est copié avant le retour. HW_E_PLEIN : 8 demandes sont déjà en route,
                         *   redemander un peu plus tard. */
    HW_ETAT,            /* (numéro, fiche)                   -> 0 en cours, 1 fini, négatif : échec
                         *   fiche : 4 mots de 32 bits, ou 0 : code HTTP (0 : pas encore connu) ; octets prêts
                         *   à lire ; longueur annoncée (-1 : inconnue) ; étape (HW_LIAISON...)
                         *   Fini ou échoué, ce qui est arrivé reste à lire : entêtes, octets, message. */
    HW_ENTETES,         /* (numéro, adresse, max)            -> longueur copiée ; lignes en CR LF, sans la ligne
                         *   « HTTP/1.1 200 OK », jamais une ligne coupée ; adresse 0 : longueur totale */
    HW_LIT,             /* (numéro, adresse, max)            -> octets copiés ; 0 : rien pour l'instant */
    HW_FERME,           /* (numéro)                          -> 0 ; annule et libère ; numéro 0 : toutes, celles
                         *   des autres programmes comprises : une application ferme les siennes une par une */
    HW_MESSAGE,         /* (numéro, adresse, max)            -> longueur ; texte de l'erreur, chaîne C en ASCII
                         *   numéro 0 : qui fait le chiffrement (« libcurl/8.14.1 OpenSSL/3.5 ») */
    HW_ATTEND           /*                                   -> 0 ; repose jusqu'au prochain tick */
};

enum { HW_LIAISON = 1, HW_ENVOI, HW_ATTENTE, HW_RECEPTION };       /* étapes */

enum {
    HW_E_INCONNU    = -1,     /* opération ou numéro inconnu */
    HW_E_SANS_WEB   = -2,     /* cet hôte ne sait pas faire (libcurl absente...) */
    HW_E_ADRESSE    = -3,     /* adresse hors de la mémoire du Mac */
    HW_E_DEMANDE    = -4,     /* demande refusée : méthode, adresse Web ou entête incorrecte */
    HW_E_MEMOIRE    = -5,     /* mémoire de l'hôte */
    HW_E_PLEIN      = -6,     /* trop de demandes à la fois */
    /* échec d'une demande partie */
    HW_E_NOM        = -10,    /* site introuvable */
    HW_E_LIAISON    = -11,    /* connexion impossible ou refusée */
    HW_E_CHIFFRE    = -12,    /* chiffrement impossible (TLS trop ancien...) */
    HW_E_CERTIFICAT = -13,    /* certificat refusé par le système de l'hôte */
    HW_E_SILENCE    = -14,    /* plus rien n'arrive */
    HW_E_COUPEE     = -15,    /* liaison coupée avant la fin */
    HW_E_TROP       = -16,    /* plus de 64 Mo */
    HW_E_AUTRE      = -17
};

#define HW_DEMANDES     8                       /* à la fois, tous programmes compris */
#ifndef HW_REPONSE_MAX                          /* les essais raccourcissent ces limites */
#define HW_REPONSE_MAX  (64UL * 1024 * 1024)    /* octets, décompressés */
#endif
#define HW_CORPS_MAX    (16UL * 1024 * 1024)    /* corps d'un POST */
/* Silence : 30 s pour se relier, envoyer, ou entre deux paquets. Mais 180 s pour le
 * premier octet de la réponse : Claude réfléchit parfois plus d'une minute. Le délai de
 * l'application (150 s dans Plume) passe avant : elle ferme la demande. */
#ifndef HW_DELAI
#define HW_DELAI        30
#define HW_DELAI_REPONSE 180
#endif
#endif
