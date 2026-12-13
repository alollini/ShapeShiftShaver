/* tools/slirptest/run.sh: slirp's input from the guest, hardened in 0.1.56.
   Built with AddressSanitizer when the compiler has it (run.sh).
   - DHCP: a normal DISCOVER still gets an OFFER (bootp.c now reads only the
     options the packet holds), and a short one is answered or ignored
     without reading past the packet.
   - IP fragments: a 6,000-byte UDP datagram in five fragments, in order and
     in reverse order, reaches a UDP server on the host whole. Reassembly
     grows the first fragment's buffer: up to 0.1.55 ip_reass kept a pointer
     into the old buffer (libslirp's CVE-2019-14378 / CVE-2020-1983).
   - Malformed UDP (no room for its header, a length below 8) and a TCP SYN
     whose options run past the header: dropped or handled, no crash. */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

typedef unsigned char uint8;
int slirp_init(void);
int slirp_select_fill(int *pnfds, fd_set *r, fd_set *w, fd_set *x);
void slirp_select_poll(fd_set *r, fd_set *w, fd_set *x);
void slirp_input(const uint8 *pkt, int len);
const char *PrefsFindStringC(const char *name, int index) { (void)name; (void)index; return NULL; }
int slirp_can_output(void) { return 1; }

static uint8 got[1600]; static int got_len, dhcp_type;

void slirp_output(const uint8 *pkt, int len)
{
	/* a DHCP answer: UDP from port 67, options after the 236-byte BOOTP part */
	if (len >= 14 + 20 + 8 + 236 + 7 && pkt[23] == 17 && pkt[14 + 20] == 0 && pkt[14 + 21] == 67) {
		const uint8 *o = pkt + 14 + 20 + 8 + 236 + 4, *end = pkt + len;
		while (o + 2 <= end && *o != 255) {
			if (*o == 0) { o++; continue; }
			if (*o == 53 && o[1] >= 1 && o + 2 < end) dhcp_type = o[2];
			o += 2 + o[1];
		}
	}
	if (len <= (int)sizeof(got)) { memcpy(got, pkt, len); got_len = len; }
}

static uint16_t csum(const void *p, int n, uint32_t s)
{
	const uint8 *b = p;
	for (int i = 0; i + 1 < n; i += 2) s += (b[i] << 8) | b[i + 1];
	if (n & 1) s += b[n - 1] << 8;
	while (s >> 16) s = (s & 0xffff) + (s >> 16);
	return ~s & 0xffff;
}

static void poll_for(double secs)
{
	struct timespec t0, t1; clock_gettime(CLOCK_MONOTONIC, &t0);
	for (;;) {
		fd_set r, w, x; FD_ZERO(&r); FD_ZERO(&w); FD_ZERO(&x);
		int n = -1; slirp_select_fill(&n, &r, &w, &x);
		struct timeval tv = {0, 2000};
		select(n + 1, &r, &w, &x, &tv);
		slirp_select_poll(&r, &w, &x);
		clock_gettime(CLOCK_MONOTONIC, &t1);
		if ((t1.tv_sec - t0.tv_sec) + (t1.tv_nsec - t0.tv_nsec) / 1e9 >= secs) break;
	}
}

/* an Ethernet frame with an IP header (proto, id, fragment field) and len bytes of payload */
static void guest_ip(const char *src, const char *dst, int proto, int id, int frag, const uint8 *pl, int len, int ip_len_field)
{
	static uint8 f[16000]; memset(f, 0, 14 + 20);
	static const uint8 slirp_mac[6] = {0x52, 0x54, 0x00, 0x12, 0x35, 0x00}, me[6] = {0x02, 0, 0, 0, 0, 1};
	memcpy(f, slirp_mac, 6); memcpy(f + 6, me, 6); f[12] = 8; f[13] = 0;
	uint8 *ip = f + 14;
	int tl = ip_len_field ? ip_len_field : 20 + len;
	ip[0] = 0x45; ip[2] = tl >> 8; ip[3] = tl; ip[4] = id >> 8; ip[5] = id;
	ip[6] = frag >> 8; ip[7] = frag; ip[8] = 64; ip[9] = proto;
	inet_pton(AF_INET, src, ip + 12); inet_pton(AF_INET, dst, ip + 16);
	uint16_t c = csum(ip, 20, 0); ip[10] = c >> 8; ip[11] = c;
	memcpy(ip + 20, pl, len);
	slirp_input(f, 14 + 20 + len);
}

static int dhcp_test(int opts_len)
{
	uint8 p[8 + 236 + 312]; memset(p, 0, sizeof(p));
	int ulen = 8 + 236 + opts_len;
	p[0] = 0; p[1] = 68; p[2] = 0; p[3] = 67; p[4] = ulen >> 8; p[5] = ulen;	/* no UDP checksum */
	uint8 *b = p + 8;
	b[0] = 1; b[1] = 1; b[2] = 6; b[4] = 0x12; b[5] = 0x34; b[6] = 0x56; b[7] = 0x78;
	b[28] = 0x02; b[33] = 1;						/* chaddr: the guest's MAC */
	uint8 *o = b + 236;
	static const uint8 opts[] = { 99, 130, 83, 99, 53, 1, 1, 255 };
	memcpy(o, opts, opts_len < (int)sizeof(opts) ? opts_len : (int)sizeof(opts));
	got_len = 0; dhcp_type = 0;
	guest_ip("0.0.0.0", "255.255.255.255", 17, 1, 0, p, ulen, 0);
	poll_for(0.2);
	return dhcp_type;
}

int main(void)
{
	int ok = 1;
	slirp_init();

	/* DHCP */
	int t = dhcp_test(8);
	printf("DHCP DISCOVER: answer type %d (%s)\n", t, t == 2 ? "OFFER, ok" : "WRONG");
	ok &= t == 2;
	t = dhcp_test(5);			/* cut inside option 53 */
	printf("DHCP cut short: answer type %d (answered or ignored, no read past it: ok)\n", t);

	/* a UDP server on the host's loopback (10.0.2.2 for the guest) */
	int s = socket(AF_INET, SOCK_DGRAM, 0);
	struct sockaddr_in a; memset(&a, 0, sizeof(a)); a.sin_family = AF_INET;
	a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	bind(s, (struct sockaddr *)&a, sizeof(a));
	socklen_t al = sizeof(a); getsockname(s, (struct sockaddr *)&a, &al);
	int port = ntohs(a.sin_port);

	enum { N = 6000 };
	static uint8 dgram[8 + N];
	for (int i = 0; i < N; i++) dgram[8 + i] = (uint8)(i * 7 + (i >> 8));
	dgram[0] = 0x30; dgram[1] = 0x39; dgram[2] = port >> 8; dgram[3] = port;
	dgram[4] = (8 + N) >> 8; dgram[5] = (8 + N) & 255; dgram[6] = dgram[7] = 0;	/* no checksum */
	for (int order = 0; order < 3; order++) {
		/* order 2: two big fragments (a guest may send frames larger than
		   Ethernet's): the first one's buffer is already a large one, which
		   reassembly then grows again (the case of CVE-2019-14378) */
		const int per = order == 2 ? 3008 : 1480, total = 8 + N, n = (total + per - 1) / per;
		for (int k = 0; k < n; k++) {
			int i = order == 1 ? n - 1 - k : k, off = i * per, len = total - off < per ? total - off : per;
			guest_ip("10.0.2.15", "10.0.2.2", 17, 100 + order, (off / 8) | (i < n - 1 ? 0x2000 : 0), dgram + off, len, 0);
			poll_for(0.01);
		}
		poll_for(0.3);
		uint8 buf[N + 100];
		fd_set r; FD_ZERO(&r); FD_SET(s, &r);
		struct timeval tv = {1, 0};
		int got_n = select(s + 1, &r, NULL, NULL, &tv) > 0 ? (int)recv(s, buf, sizeof(buf), 0) : -1;
		int same = got_n == N && !memcmp(buf, dgram + 8, N);
		printf("UDP datagram of %d bytes in %d fragments, %s: received %d bytes, %s\n", N, n,
		       order == 1 ? "reverse order" : order == 2 ? "large ones" : "in order", got_n, same ? "the same, ok" : "WRONG");
		ok &= same;
	}

	/* malformed: an IP packet with room for 4 bytes of UDP header only; a UDP length of 7 */
	uint8 bad[16]; memset(bad, 0, sizeof(bad));
	bad[2] = port >> 8; bad[3] = port;
	guest_ip("10.0.2.15", "10.0.2.2", 17, 200, 0, bad, 4, 0);
	bad[4] = 0; bad[5] = 7;
	guest_ip("10.0.2.15", "10.0.2.2", 17, 201, 0, bad, 8, 0);
	poll_for(0.1);
	printf("malformed UDP: dropped, no crash: ok\n");

	/* a TCP SYN whose last option claims 40 bytes */
	uint8 syn[32]; memset(syn, 0, sizeof(syn));
	syn[0] = 0x30; syn[1] = 0x3a; syn[2] = 0; syn[3] = 9;		/* to port 9 (discard: likely closed) */
	syn[7] = 1; syn[12] = 8 << 4; syn[13] = 0x02; syn[14] = 0x20;	/* 32-byte header, SYN, window */
	syn[20] = 1; syn[21] = 1; syn[22] = 2; syn[23] = 4; syn[24] = 0x05; syn[25] = 0xb4;	/* NOP NOP MSS 1460 */
	syn[26] = 3; syn[27] = 40;						/* runs past the header */
	{	/* TCP checksum: pseudo header (addresses, protocol, length) + segment */
		uint8 ps[12 + 32]; memset(ps, 0, 12);
		inet_pton(AF_INET, "10.0.2.15", ps); inet_pton(AF_INET, "10.0.2.2", ps + 4);
		ps[9] = 6; ps[11] = 32; memcpy(ps + 12, syn, 32);
		uint16_t c = csum(ps, sizeof(ps), 0); syn[16] = c >> 8; syn[17] = c;
	}
	guest_ip("10.0.2.15", "10.0.2.2", 6, 202, 0, syn, 32, 0);
	poll_for(0.2);
	printf("TCP SYN with an option past the header: handled, no crash: ok\n");

	close(s);
	return ok ? 0 : 1;
}
