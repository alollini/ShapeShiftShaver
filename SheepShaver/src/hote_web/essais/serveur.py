# serveur.py - le serveur piégé des essais de hote_web : chaque chemin est un cas.
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 alollini (Espace Lollini), avec Claude.
#   python3 -I serveur.py dossier_des_certificats
# Écrit « PRET http https_inconnu https_perime https_vieux » (numéros de port) puis sert jusqu'à être tué.
import gzip, hashlib, os, socket, ssl, sys, threading, time, warnings, zlib
warnings.simplefilter("ignore")          # TLS 1.1 : exprès
liaisons = 0
verrou = threading.Lock()

def lire(c, reste):
    while b"\r\n\r\n" not in reste:
        k = c.recv(65536)
        if not k: return None
        reste += k
        if reste[:1] == b"\x16": c.sendall(b"HTTP/1.1 400 Bad Request\r\nConnection: close\r\n\r\n"); return None      # https chez un serveur http
    tete, reste = reste.split(b"\r\n\r\n", 1)
    l = tete.split(b"\r\n")
    meth, chemin, _ = l[0].decode().split(" ", 2)
    h = [tuple(x.decode("latin-1").split(":", 1)) for x in l[1:]]
    h = [(a, b.strip()) for a, b in h]
    n = int(next((b for a, b in h if a.lower() == "content-length"), "0"))
    while len(reste) < n:
        k = c.recv(65536)
        if not k: return None
        reste += k
    return meth, chemin, h, reste[:n], reste[n:]

def rep(c, corps, statut="200 OK", plus=(), longueur=True, tete=False):
    o = "HTTP/1.1 %s\r\nContent-Type: text/plain; charset=utf-8\r\n" % statut
    if longueur: o += "Content-Length: %d\r\n" % len(corps)
    for x in plus: o += x + "\r\n"
    c.sendall(o.encode("latin-1") + b"\r\n" + (b"" if tete else corps))

def servir(c):
    global liaisons
    with verrou: liaisons += 1
    reste = b""
    c.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    try:
        while True:
            r = lire(c, reste)
            if r is None: return
            meth, chemin, h, corps, reste = r
            tete = meth == "HEAD"
            gz = "gzip" in "".join(b for a, b in h if a.lower() == "accept-encoding")
            if chemin == "/bonjour": rep(c, b"bonjour", tete=tete)
            elif chemin == "/liaisons": rep(c, str(liaisons).encode())
            elif chemin.startswith("/ecrit?"): rep(c, chemin.encode("latin-1"))
            elif chemin == "/entetes": rep(c, "".join("%s: %s\n" % x for x in h).encode("latin-1"))
            elif chemin == "/echo": rep(c, ("%s %d %s %s" % (meth, len(corps), hashlib.sha1(corps).hexdigest(), dict((a.lower(), b) for a, b in h).get("content-type"))).encode())
            elif chemin == "/gzip":                                          # Wine et Windows 7 ne savent pas défaire gzip : ils ne le demandent pas
                b = b"Un texte repete. " * 5000
                if gz: b = gzip.compress(b)
                rep(c, b, plus=(["Content-Encoding: gzip"] if gz else []) + ["X-Test: oui", "Set-Cookie: a=1; path=/", "Set-Cookie: b=2; path=/; HttpOnly"])
            elif chemin == "/morceaux":
                c.sendall(b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n")
                for i in range(5): m = b"morceau %d;" % i; c.sendall(b"%x\r\n%s\r\n" % (len(m), m))
                c.sendall(b"0\r\nX-Apres: trop tard\r\n\r\n")
            elif chemin == "/redirige": rep(c, b"ailleurs", "302 Found", ["Location: /bonjour"])
            elif chemin == "/absent": rep(c, b"rien ici", "404 Not Found")
            elif chemin == "/interdit": rep(c, b"nom ?", "401 Unauthorized", ['WWW-Authenticate: Basic realm="x"'])
            elif chemin == "/negocier": rep(c, b"qui ?", "401 Unauthorized", ["WWW-Authenticate: Negotiate", "WWW-Authenticate: NTLM"])
            elif chemin == "/lent":
                c.sendall(b"HTTP/1.1 200 OK\r\nContent-Length: 15\r\n\r\n")
                for _ in range(3): time.sleep(.3); c.sendall(b"abcde")
            elif chemin == "/patient": time.sleep(2.6); rep(c, b"enfin")      # plus long que HW_DELAI des essais, moins que HW_DELAI_REPONSE
            elif chemin == "/coupe": c.sendall(b"HTTP/1.1 200 OK\r\nContent-Length: 1000\r\n\r\n" + b"x" * 400); time.sleep(.2); return
            elif chemin == "/ferme": return
            elif chemin == "/muet": time.sleep(20); return
            elif chemin == "/bloque": c.sendall(b"HTTP/1.1 200 OK\r\nContent-Length: 1000\r\n\r\n" + b"y" * 300); time.sleep(20); return
            elif chemin == "/sans-longueur": c.sendall(b"HTTP/1.1 200 OK\r\nConnection: close\r\n\r\n" + b"z" * 5000); return
            elif chemin == "/cent": c.sendall(b"HTTP/1.1 103 Early Hints\r\nLink: </a.css>\r\n\r\n"); rep(c, b"apres 103")
            elif chemin == "/enorme":
                c.sendall(b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n")
                b = b"\0" * 65536
                while True: c.sendall(b"10000\r\n" + b + b"\r\n")
            elif chemin == "/bombe" and not gz: rep(c, b"\0" * 20000000)
            elif chemin == "/bombe":                                          # 200 Mo de zéros en 200 Ko
                z = zlib.compressobj(9, zlib.DEFLATED, 31); b = b"\0" * 1048576
                d = b"".join(z.compress(b) for _ in range(200)) + z.flush()
                rep(c, d, plus=["Content-Encoding: gzip"])
            elif chemin == "/bavard": rep(c, b"ouf", plus=["X-%05d: %s" % (i, "v" * 90) for i in range(1500 if "trop" in str(h) else 700)])
            elif chemin == "/gros": rep(c, bytes((i * 7 + (i >> 8)) & 255 for i in range(700000)))
            elif chemin == "/sale": c.sendall(b"HTTP/1.1 200 OK\nX-Sans-CR: 1\nX-Ctrl: a\x01b\nContent-Length: 4\n\nsale")
            else: rep(c, b"?", "404 Not Found")
            if ("Connection", "close") in h: return
    except OSError: pass
    finally:
        try: c.close()
        except OSError: pass

def ecouter(ctx=None):
    s = socket.socket(); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1); s.bind(("127.0.0.1", 0)); s.listen(64)
    def un(c):
        try:
            if ctx: c = ctx.wrap_socket(c, server_side=True)
        except (OSError, ssl.SSLError): c.close(); return
        servir(c)
    def boucle():
        while True: c, _ = s.accept(); threading.Thread(target=un, args=(c,), daemon=True).start()
    threading.Thread(target=boucle, daemon=True).start()
    return s.getsockname()[1]

def tls(d, nom, vieux=False):
    x = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    x.load_cert_chain(os.path.join(d, nom + ".pem"), os.path.join(d, nom + ".cle"))
    if vieux:
        x.set_ciphers("ALL:@SECLEVEL=0")
        x.minimum_version = ssl.TLSVersion.TLSv1; x.maximum_version = ssl.TLSVersion.TLSv1_1
    return x

if __name__ == "__main__":
    d = sys.argv[1]
    print("PRET", ecouter(), ecouter(tls(d, "inconnu")), ecouter(tls(d, "perime")), ecouter(tls(d, "inconnu", True)), flush=True)
    while True: time.sleep(60)
