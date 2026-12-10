/* tools/slirptest/run.sh: a ping from the guest gets a real answer (0.1.38).
   The guest (10.0.2.15) pings 10.0.2.5, which slirp sends to the host's
   loopback through an ICMP socket: the answer must come back to the guest
   with the same id, sequence and data, from 10.0.2.5. Then 10.0.2.2 (slirp
   itself answers, as before). Where the system allows no ICMP socket at all
   (Linux with net.ipv4.ping_group_range closed, not root) slirp keeps the old
   UDP imitation: reported as SKIP, not a failure. */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/select.h>
#include <netinet/in.h>
#include <arpa/inet.h>

typedef unsigned char uint8;
int slirp_init(void);
int slirp_select_fill(int *pnfds, fd_set *r, fd_set *w, fd_set *x);
void slirp_select_poll(fd_set *r, fd_set *w, fd_set *x);
void slirp_input(const uint8 *pkt, int len);
void slirp_ping_stats(unsigned *sent, unsigned *answered, unsigned *expired,
		      unsigned *imitated, unsigned *kind);
const char *PrefsFindStringC(const char *name, int index) { (void)name; (void)index; return NULL; }
int slirp_can_output(void) { return 1; }

static uint8 got[1600]; static int got_len;

static uint16_t csum(const void *p, int n, uint32_t s)
{
	const uint8 *b = p;
	for (int i = 0; i + 1 < n; i += 2) s += (b[i] << 8) | b[i + 1];
	if (n & 1) s += b[n - 1] << 8;
	while (s >> 16) s = (s & 0xffff) + (s >> 16);
	return ~s & 0xffff;
}

void slirp_output(const uint8 *pkt, int len)
{
	if (len < 14 + 20 + 8 || pkt[12] != 0x08 || pkt[13] != 0x00 || pkt[23] != 1) return;
	memcpy(got, pkt, len); got_len = len;		/* an ICMP message for the guest */
}

static const char data[] = "ShapeShiftShaver ping test 0123456789";

static void guest_ping(const char *dst, uint16_t id, uint16_t seq)
{
	uint8 f[200]; memset(f, 0, sizeof(f));
	static const uint8 slirp_mac[6] = {0x52, 0x54, 0x00, 0x12, 0x35, 0x00}, me[6] = {0x02, 0, 0, 0, 0, 1};
	memcpy(f, slirp_mac, 6); memcpy(f + 6, me, 6); f[12] = 8; f[13] = 0;
	uint8 *ip = f + 14, *ic = ip + 20;
	int dl = sizeof(data), tl = 20 + 8 + dl;
	ip[0] = 0x45; ip[2] = tl >> 8; ip[3] = tl; ip[8] = 64; ip[9] = 1;
	inet_pton(AF_INET, "10.0.2.15", ip + 12); inet_pton(AF_INET, dst, ip + 16);
	uint16_t c = csum(ip, 20, 0); ip[10] = c >> 8; ip[11] = c;
	ic[0] = 8; ic[4] = id >> 8; ic[5] = id; ic[6] = seq >> 8; ic[7] = seq;
	memcpy(ic + 8, data, dl);
	c = csum(ic, 8 + dl, 0); ic[2] = c >> 8; ic[3] = c;
	got_len = 0;
	slirp_input(f, 14 + tl);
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
		if (got_len || (t1.tv_sec - t0.tv_sec) + (t1.tv_nsec - t0.tv_nsec) / 1e9 >= secs) break;
	}
}

/* 1: the guest got a correct echo reply from dst */
static int check(const char *dst, uint16_t id, uint16_t seq)
{
	if (!got_len) { printf("  %s: no answer\n", dst); return 0; }
	const uint8 *ip = got + 14, *ic = ip + (ip[0] & 15) * 4;
	char src[20], to[20]; inet_ntop(AF_INET, ip + 12, src, sizeof(src)); inet_ntop(AF_INET, ip + 16, to, sizeof(to));
	int ok = ic[0] == 0 && ((ic[4] << 8) | ic[5]) == id && ((ic[6] << 8) | ic[7]) == seq
		&& !strcmp(src, dst) && !strcmp(to, "10.0.2.15")
		&& got_len >= (int)(ic - got) + 8 + (int)sizeof(data) && !memcmp(ic + 8, data, sizeof(data))
		&& csum(ic, got_len - (int)(ic - got), 0) == 0;
	printf("  %s: type %d id %04x seq %u from %s to %s: %s\n", dst, ic[0], (ic[4] << 8) | ic[5],
	       (ic[6] << 8) | ic[7], src, to, ok ? "ok" : "WRONG");
	return ok;
}

int main(void)
{
	unsigned sent, answered, expired, imitated, kind;
	slirp_init();
	guest_ping("10.0.2.5", 0x5353, 1);		/* through an ICMP socket to 127.0.0.1 */
	poll_for(3);
	int ok1 = check("10.0.2.5", 0x5353, 1);
	slirp_ping_stats(&sent, &answered, &expired, &imitated, &kind);
	guest_ping("10.0.2.5", 0x5353, 2);		/* a second one, same id */
	poll_for(3);
	int ok2 = check("10.0.2.5", 0x5353, 2);
	guest_ping("10.0.2.2", 0x7777, 9);		/* slirp itself */
	poll_for(1);
	int ok3 = check("10.0.2.2", 0x7777, 9);
	slirp_ping_stats(&sent, &answered, &expired, &imitated, &kind);
	printf("ICMP socket: %s; sent %u, answered %u, unanswered %u, imitated %u\n",
	       kind == 1 ? "datagram" : kind == 2 ? "raw or BSD" : "none", sent, answered, expired, imitated);
	if (!kind) {
		printf("SKIP: no ICMP socket allowed here (slirp keeps the old UDP imitation)\n");
		return ok3 ? 0 : 1;
	}
	return ok1 && ok2 && ok3 && answered == 2 ? 0 : 1;
}
