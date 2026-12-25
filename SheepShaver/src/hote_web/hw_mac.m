/* hw_mac.m - le contrat 'SSSh' sous macOS (10.13 et plus) : NSURLSession.
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 alollini (Espace Lollini), avec Claude.
 * Lier avec -framework Foundation. Avec ou sans ARC.
 *
 * Une application compilée pour macOS n'a pas le droit au http:// sans chiffrement si son
 * Info.plist ne le dit pas : NSAppTransportSecurity > NSAllowsArbitraryLoads = vrai (les
 * certificats restent vérifiés). Sans cela, FrogFind et les vieux sites sont refusés. */
#import <Foundation/Foundation.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hote_web.h"

#if __has_feature(objc_arc)
#define GARDER(x) (x)
#define RENDRE(x) ((void)0)
#else
#define GARDER(x) [(x) retain]
#define RENDRE(x) [(x) release]
#endif

@interface HwDelegue : NSObject <NSURLSessionDataDelegate>
@end

static NSURLSession *seance;
static NSMutableDictionary *taches;          /* numéro -> tâche en route ; sous @synchronized (taches) */

static int32_t numero(NSURLSessionTask *t) { return (int32_t)[t.taskDescription intValue]; }

static void ligne(NSMutableData *o, NSString *nom, NSString *valeur)
{
    NSData *d = [[NSString stringWithFormat:@"%@: %@\r\n", nom, valeur] dataUsingEncoding:NSUTF8StringEncoding];
    if (d) [o appendData:d];
}

/* macOS réunit les entêtes répétés en un seul, séparés par des virgules. Pour Set-Cookie,
 * dont les dates ont aussi des virgules, c'est à lui de les séparer : une ligne par cookie. */
static void cookies(NSMutableData *o, NSDictionary *entetes, NSURL *url)
{
    for (NSHTTPCookie *c in [NSHTTPCookie cookiesWithResponseHeaderFields:entetes forURL:url]) {
        NSMutableString *v = [NSMutableString stringWithFormat:@"%@=%@", c.name, c.value];
        if (c.path) [v appendFormat:@"; path=%@", c.path];
        if ([c.domain hasPrefix:@"."]) [v appendFormat:@"; domain=%@", [c.domain substringFromIndex:1]];
        if (c.expiresDate) [v appendFormat:@"; max-age=%ld", (long)[c.expiresDate timeIntervalSinceNow]];
        if (c.isSecure) [v appendString:@"; secure"];
        if (c.isHTTPOnly) [v appendString:@"; httponly"];
        ligne(o, @"Set-Cookie", v);
    }
}

@implementation HwDelegue

- (void)URLSession:(NSURLSession *)s dataTask:(NSURLSessionDataTask *)t didReceiveResponse:(NSURLResponse *)r
 completionHandler:(void (^)(NSURLSessionResponseDisposition))suite
{
    NSHTTPURLResponse *h = (NSHTTPURLResponse *)r;
    NSDictionary *e = h.allHeaderFields;
    NSMutableData *o = [NSMutableData data];
    for (NSString *nom in e) {
        if ([nom caseInsensitiveCompare:@"Set-Cookie"] == NSOrderedSame) cookies(o, e, t.originalRequest.URL);
        else ligne(o, nom, [e objectForKey:nom]);
    }
    /* longueur « inconnue » pour macOS malgré Content-Length : celle du texte compressé */
    suite(hw_note_reponse(numero(t), (int)h.statusCode, h.expectedContentLength < 0 ? 2 : 1, (const char *)o.bytes, o.length)
          ? NSURLSessionResponseCancel : NSURLSessionResponseAllow);
}

- (void)URLSession:(NSURLSession *)s dataTask:(NSURLSessionDataTask *)t didReceiveData:(NSData *)d
{
    int32_t no = numero(t);
    [d enumerateByteRangesUsingBlock:^(const void *p, NSRange r, BOOL *stop) {
        if (hw_note_octets(no, p, r.length)) { *stop = YES; [t cancel]; }
    }];
}

- (void)URLSession:(NSURLSession *)s task:(NSURLSessionTask *)t didSendBodyData:(int64_t)n totalBytesSent:(int64_t)envoye
totalBytesExpectedToSend:(int64_t)tout
{
    hw_note_etape(numero(t), envoye < tout ? HW_ENVOI : HW_ATTENTE);
}

/* Redirection : rendue telle quelle, c'est l'application qui suit */
- (void)URLSession:(NSURLSession *)s task:(NSURLSessionTask *)t willPerformHTTPRedirection:(NSHTTPURLResponse *)r
        newRequest:(NSURLRequest *)q completionHandler:(void (^)(NSURLRequest *))suite
{
    suite(nil);
}

/* Le certificat du site : jugé par macOS. Un mot de passe demandé (401) : jamais ceux du
 * trousseau ; l'application reçoit le 401. */
- (void)URLSession:(NSURLSession *)s task:(NSURLSessionTask *)t didReceiveChallenge:(NSURLAuthenticationChallenge *)c
 completionHandler:(void (^)(NSURLSessionAuthChallengeDisposition, NSURLCredential *))suite
{
    BOOL certificat = [c.protectionSpace.authenticationMethod isEqualToString:NSURLAuthenticationMethodServerTrust];
    suite(certificat ? NSURLSessionAuthChallengePerformDefaultHandling : NSURLSessionAuthChallengeRejectProtectionSpace, nil);
}

- (void)URLSession:(NSURLSession *)s task:(NSURLSessionTask *)t didCompleteWithError:(NSError *)e
{
    int32_t no = numero(t);
    int c = 0;
    NSData *m = nil;
    char texte[160];
    texte[0] = 0;
    if (e) {
        NSUInteger n;
        switch ([e.domain isEqualToString:NSURLErrorDomain] ? e.code : 0) {
        case NSURLErrorCannotFindHost: case NSURLErrorDNSLookupFailed: c = HW_E_NOM; break;
        case NSURLErrorCannotConnectToHost: case NSURLErrorNotConnectedToInternet: c = HW_E_LIAISON; break;
        case NSURLErrorAppTransportSecurityRequiresSecureConnection: c = HW_E_LIAISON; break;
        case NSURLErrorTimedOut: c = HW_E_SILENCE; break;
        case NSURLErrorNetworkConnectionLost: case NSURLErrorBadServerResponse: case NSURLErrorZeroByteResource: c = HW_E_COUPEE; break;
        case NSURLErrorSecureConnectionFailed: case NSURLErrorClientCertificateRejected: case NSURLErrorClientCertificateRequired: c = HW_E_CHIFFRE; break;
        case NSURLErrorServerCertificateHasBadDate: case NSURLErrorServerCertificateUntrusted:
        case NSURLErrorServerCertificateHasUnknownRoot: case NSURLErrorServerCertificateNotYetValid: c = HW_E_CERTIFICAT; break;
        default: c = HW_E_AUTRE;
        }
        m = [[NSString stringWithFormat:@"%@ %ld: %@", e.domain, (long)e.code, e.localizedDescription] dataUsingEncoding:NSASCIIStringEncoding allowLossyConversion:YES];
        n = m.length < sizeof texte - 1 ? m.length : sizeof texte - 1;
        memcpy(texte, m.bytes, n); texte[n] = 0;
    }
    hw_note_fin(no, c, texte);
    @synchronized (taches) { [taches removeObjectForKey:[NSNumber numberWithInt:no]]; }
}

@end

/* --- Pour hw_commun.c ------------------------------------------------------------------- */

int hw_sys_ouvrir(void)
{
    if (seance) return 1;
    @autoreleasepool {
        NSURLSessionConfiguration *c = [NSURLSessionConfiguration ephemeralSessionConfiguration];     /* rien sur le disque */
        HwDelegue *d = [[HwDelegue alloc] init];
        c.HTTPCookieStorage = nil; c.HTTPShouldSetCookies = NO; c.HTTPCookieAcceptPolicy = NSHTTPCookieAcceptPolicyNever;
        c.URLCache = nil; c.requestCachePolicy = NSURLRequestReloadIgnoringLocalCacheData;
        c.URLCredentialStorage = nil;
        c.HTTPMaximumConnectionsPerHost = HW_DEMANDES;
#ifdef __APPLE__                                                  /* TLS 1.2 au moins ; macOS accepterait 1.0 */
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        if (@available(macOS 10.15, *)) c.TLSMinimumSupportedProtocolVersion = tls_protocol_version_TLSv12;
        else c.TLSMinimumSupportedProtocol = kTLSProtocol12;
#pragma clang diagnostic pop
#endif
        if (!taches) taches = [[NSMutableDictionary alloc] init];
        seance = GARDER([NSURLSession sessionWithConfiguration:c delegate:d delegateQueue:nil]);
        RENDRE(d);                                                /* la séance garde son délégué */
    }
    return seance != nil;
}

const char *hw_sys_nom(void)
{
    static char t[60];
    if (!t[0]) @autoreleasepool {
        NSOperatingSystemVersion v = [NSProcessInfo processInfo].operatingSystemVersion;
        snprintf(t, sizeof t, "NSURLSession, macOS %ld.%ld", (long)v.majorVersion, (long)v.minorVersion);
    }
    return t;
}

/* « ?a[]=1 », « 100% » : permis dans les pages, refusés par NSURL avant macOS 14 */
static NSURL *adresse(const char *u)
{
    NSURL *r = [NSURL URLWithString:[NSString stringWithUTF8String:u]];
    const char *c = strstr(u, "://");
    NSMutableString *s;
    if (r || !c || !(c = strchr(c + 3, '/'))) return r;
    s = [NSMutableString stringWithFormat:@"%.*s", (int)(c - u), u];
    for (; *c; c++) {
        BOOL code = *c == '[' || *c == ']' || (*c == '%' && !(isxdigit((unsigned char)c[1]) && isxdigit((unsigned char)c[2])));
        [s appendFormat:code ? @"%%%02X" : @"%c", *c];
    }
    return [NSURL URLWithString:s];
}

int hw_sys_lancer(HwEnvoi *e)
{
    int r = 0;
    int32_t no = e->no;
    @autoreleasepool {
        NSURL *u = adresse(e->url);
        NSMutableURLRequest *q = u ? [NSMutableURLRequest requestWithURL:u] : nil;
        if (!q) r = HW_E_DEMANDE;
        else {
            NSURLSessionDataTask *t;
            int k;
            q.HTTPMethod = [NSString stringWithUTF8String:e->methode];
            q.HTTPShouldHandleCookies = NO;
            /* macOS ne dit pas quand la liaison est faite : sans corps à envoyer, il
             * juge lui-même le silence, en 60 s ; sinon hw_commun.c, puis lui */
            q.timeoutInterval = e->n ? HW_DELAI_REPONSE + 5 : 2 * HW_DELAI;
            for (k = 0; k < e->nl; k++) {                         /* « Nom: valeur » : vérifiée par hw_commun.c */
                const char *l = e->ligne[k], *v = strchr(l, ':');
                NSString *nom = [[NSString alloc] initWithBytes:l length:(NSUInteger)(v - l) encoding:NSASCIIStringEncoding], *val;
                for (v++; *v == ' ' || *v == '\t'; v++) ;
                val = [[NSString alloc] initWithBytes:v length:strlen(v) encoding:NSUTF8StringEncoding];
                if (!val) val = [[NSString alloc] initWithBytes:v length:strlen(v) encoding:NSISOLatin1StringEncoding];
                [q setValue:val forHTTPHeaderField:nom];
                RENDRE(nom); RENDRE(val);
            }
            if (e->methode[0] == 'P') q.HTTPBody = e->n ? [NSData dataWithBytes:e->corps length:e->n] : [NSData data];
            t = [seance dataTaskWithRequest:q];
            if (!t) r = HW_E_MEMOIRE;
            else {
                t.taskDescription = [NSString stringWithFormat:@"%d", (int)no];
                @synchronized (taches) { [taches setObject:t forKey:[NSNumber numberWithInt:no]]; }
                if (!e->n) hw_note_etape(no, HW_ATTENTE);
                [t resume];
            }
        }
    }
    if (!r) hw_rendre(e);
    return r;
}

void hw_sys_annuler(int32_t no)
{
    @autoreleasepool {
        NSURLSessionTask *t;
        @synchronized (taches) { t = [taches objectForKey:[NSNumber numberWithInt:no]]; [t cancel]; }
    }
}

void hw_sys_fermer(void)
{
    @autoreleasepool {
        [seance invalidateAndCancel];
        RENDRE(seance);
        seance = nil;
    }
}
