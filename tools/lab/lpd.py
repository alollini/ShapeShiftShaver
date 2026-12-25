#!/usr/bin/env python3
"""lpd.py PORT LOG [first_answer_delay_s]: a strict LPR printer (RFC 1179) for
the lab, r80. Each byte is what the protocol says it is, one job at a time; the
log has every step with its time, "DUPLICATE COMMAND" for a step sent twice.
Real printers forgive some of it, and hide why a job is lost."""
import socket, sys, time, threading
port = int(sys.argv[1]); log = open(sys.argv[2], 'w', buffering=1); delay = float(sys.argv[3]) if len(sys.argv) > 3 else 0
s = socket.socket(); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
s.bind(('127.0.0.1', port)); s.listen(5); T0 = time.time(); n = 0
def say(k, t): log.write('%7.2f  #%d  %s\n' % (time.time() - T0, k, t))
class C:
    def __init__(s, c): s.c = c; s.b = b''
    def more(s):
        d = s.c.recv(65536)
        if not d: raise EOFError
        s.b += d
    def line(s):
        while b'\n' not in s.b: s.more()
        i = s.b.index(b'\n') + 1; r, s.b = s.b[:i], s.b[i:]; return r
    def take(s, n):
        while len(s.b) < n: s.more()
        r, s.b = s.b[:n], s.b[n:]; return r
def serve(c, k):
    global delay
    x = C(c); c.settimeout(900); say(k, 'connected')
    try:
        while True:
            l = x.line(); say(k, 'command %r' % l)
            if l[0] == 2:
                if delay: time.sleep(delay); delay = 0
                c.sendall(b'\0'); say(k, 'ack')
                while True:
                    l = x.line(); say(k, 'sub %r' % l)
                    if l[0] in (2, 3) and not l[1:2].isdigit():
                        say(k, 'DUPLICATE COMMAND'); c.sendall(b'\0'); continue
                    if l[0] in (2, 3):
                        size = int(l[1:].split()[0]); c.sendall(b'\0')
                        t = time.time(); d = x.take(size); say(k, '%d bytes in %.2f s, %r' % (size, time.time() - t, d[:30]))
                        z = x.take(1); say(k, 'end byte %r, ack' % z); c.sendall(b'\0')
                    else: c.sendall(b'\0')
            elif l[0] in (3, 4):
                c.sendall(b'Printer ready\n'); c.close(); say(k, 'status given'); return
            else: c.sendall(b'\0')
    except EOFError: say(k, 'closed by the Mac')
    except Exception as e: say(k, 'error %r' % e)
    c.close()
while True:
    c, a = s.accept(); n += 1
    threading.Thread(target=serve, args=(c, n), daemon=True).start()
