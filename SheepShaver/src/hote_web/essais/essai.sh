#!/bin/sh
# essai.sh - compile le module hote_web et ses essais, lance le serveur piégé, essaie.
# SPDX-License-Identifier: MIT
#   sh essai.sh [linux|fils|windows|mac|gnustep|alea] [https://site ...]
#   linux : libcurl du système, contrôle mémoire (défaut) ; fils : contrôle des accès entre
#   fils ; windows : MinGW et Wine ; mac : NSURLSession (sur un Mac, sans émulateur) ;
#   gnustep : hw_mac.m sans Mac (GNUstep avec libobjc2 et libdispatch, GNUstep.sh lu avant)
#   alea : hw_commun.c seul, appels et réponses au hasard ([tours] [graine])
# Il faut python3 et openssl. Les sites en plus passent par le vrai réseau.
set -e
cd "$(dirname "$0")"
Q=${1:-linux}; [ $# -gt 0 ] && shift
T=$(mktemp -d); S=
trap '[ -n "$S" ] && kill $S 2>/dev/null; rm -rf "$T"' EXIT INT TERM
D="-DHW_ESSAIS -DHW_DELAI=2 -DHW_DELAI_REPONSE=4 -DHW_REPONSE_MAX=8000000UL"      # délais et tailles raccourcis
AV="-Wall -Wextra"
if [ $Q = alea ]; then
    gcc -std=c99 -g -O1 -fsanitize=address,undefined $AV -DHW_REPONSE_MAX=300000UL -o $T/alea alea.c ../hw_commun.c -lpthread
    $T/alea "$@"; exit
fi
case $Q in
linux)   C="gcc -std=c11 -D_DEFAULT_SOURCE -g -O1 -fsanitize=address,undefined $AV"; F="../hw_commun.c ../hw_curl.c"; L="-ldl -lpthread"
         [ -f /usr/include/curl/curl.h ] || [ -f /usr/include/$(gcc -dumpmachine)/curl/curl.h ] && C="$C -DHW_VERIFIER_CURL -Wno-deprecated-declarations" ;;
fils)    C="gcc -std=c99 -g -O1 -fsanitize=thread $AV"; F="../hw_commun.c ../hw_curl.c"; L="-ldl -lpthread" ;;
windows) C="x86_64-w64-mingw32-gcc -std=c99 -O2 $AV"; F="../hw_commun.c ../hw_windows.c"; L="-lwinhttp -static"; X=.exe; LANCE="${WINE:-wine}" ;;
mac)     C="cc -g -O1 -fsanitize=address,undefined $AV"; F="../hw_commun.c ../hw_mac.m"; L="-framework Foundation" ;;
gnustep) C="clang $(gnustep-config --objc-flags) -O1 $AV -Wno-unused-parameter -Wno-deprecated-declarations -include gnustep.h"
         F="../hw_commun.c ../hw_mac.m"; L="$(gnustep-config --base-libs) -ldispatch" ;;
*)       echo "linux, fils, windows, mac, gnustep ou alea"; exit 2 ;;
esac
for n in inconnu perime; do
    openssl req -x509 -newkey rsa:2048 -nodes -keyout $T/$n.cle -out $T/$n.pem -subj "/CN=127.0.0.1" -addext "subjectAltName=IP:127.0.0.1" \
        $([ $n = perime ] && echo "-not_before 20200101000000Z -not_after 20210101000000Z" || echo "-days 30") >/dev/null 2>&1 ||
    openssl req -x509 -newkey rsa:2048 -nodes -keyout $T/$n.cle -out $T/$n.pem -subj "/CN=127.0.0.1" -days 30 >/dev/null 2>&1
done
$C -o $T/sans$X essai.c $F $L                                       # tel que livré : l'hôte lui-même est hors de portée
$C $D -o $T/avec$X essai.c $F $L
python3 -I serveur.py $T > $T/ports & S=$!
for i in 1 2 3 4 5 6 7 8 9 10; do grep -q PRET $T/ports && break; sleep .3; done
P=$(sed 's/PRET //' $T/ports)
$LANCE $T/sans$X $P "$@"
$LANCE $T/avec$X $P
