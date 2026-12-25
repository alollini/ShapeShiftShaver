#!/usr/bin/env python3
"""server.py ADDRESS HTTP_PORT HTTPS_PORT: the host's side of WebCheck (lab)."""
import http.server, os, socket, ssl, subprocess, sys, tempfile, threading, time
def total(b):
    s = 0
    for c in b: s = (s * 31 + c) & 0xffffffff
    return s
BIG = bytes((i * i + (i >> 7)) & 255 for i in range(5000000)); BIGSUM = total(BIG)
class H(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'
    def log_message(self, *a): pass
    def out(self, b, more=()):
        self.send_response(200); self.send_header('Content-Length', str(len(b)))
        for x in more: self.send_header(*x)
        self.end_headers(); self.wfile.write(b)
    def do_GET(self):
        if self.path == '/hello': self.out(b'hello from the host, ' + self.headers.get('User-Agent', '?').encode() + b'\0')
        elif self.path == '/big': self.out(BIG, [('X-Sum', '%08x' % BIGSUM)])
        elif self.path == '/cut':
            self.send_response(200); self.send_header('Content-Length', '1000'); self.end_headers()
            self.wfile.write(b'x' * 300); self.wfile.flush(); self.connection.shutdown(socket.SHUT_RDWR); self.close_connection = True
        elif self.path == '/slow': time.sleep(20); self.out(b'late')
        else: self.send_error(404)
    def do_POST(self):
        b = self.rfile.read(int(self.headers.get('Content-Length', 0))); self.out(b'%d %08x\0' % (len(b), total(b)))
a, p, q = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
t = tempfile.mkdtemp()
subprocess.run(['openssl', 'req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-days', '30', '-keyout', t + '/k', '-out', t + '/c', '-subj', '/CN=' + a, '-addext', 'subjectAltName=IP:' + a], check=True, capture_output=True)
s = http.server.ThreadingHTTPServer((a, q), H)
c = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); c.load_cert_chain(t + '/c', t + '/k'); s.socket = c.wrap_socket(s.socket, server_side=True)
threading.Thread(target=s.serve_forever, daemon=True).start()
print('ready', flush=True)
http.server.ThreadingHTTPServer((a, p), H).serve_forever()
