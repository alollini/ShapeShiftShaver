/* tools/slirptest/run.sh: slirp tells the guest about a dead host connection.
   The guest opens TCP to 10.0.2.2:PORT (= host loopback); the host server
   then resets the connection (mode "reset") or vanishes behind a firewall
   rule (mode "drop": needs root + iptables). We report the flags slirp sends
   to the guest: RST (new) or FIN (old). Mode "refused": no server at all,
   the guest must be told (RST). Mode "slow" (0.1.39): the server answers
   the connection only after about 3 s (its queue is full for 2 s, so the
   host's first tries are dropped), like a printer waking up: slirp must
   wait (old: it gave up after 0.75 s and reset the guest). Mode "retry"
   (0.1.40): the same, the server's queue full for 21 s: slirp must start a
   fresh try every 10 s ("trying again" events) and connect once it answers.
   Mode "silent" (manual, root + iptables, ~95 s): the server never answers:
   fresh tries every 10 s until slirp's own limit (75 s; ~90 s here
   with 0.1.40-0.1.42's 5 ms ticks) drops the attempt; the guest is not told, as on a real network with
   a silent host (its own TCP gives up, or its next SYN starts again).
   slirp's network events (0.1.22, for the profiles) are printed as they
   come; each mode checks the ones it needs. */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <time.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <stdarg.h>

typedef unsigned char uint8;
int slirp_init(void);
int slirp_select_fill(int *pnfds, fd_set *r, fd_set *w, fd_set *x);
void slirp_select_poll(fd_set *r, fd_set *w, fd_set *x);
void slirp_input(const uint8 *pkt, int len);
const char *PrefsFindStringC(const char *name, int index) { (void)name; (void)index; return NULL; }
int slirp_can_output(void) { return 1; }
extern void (*slirp_event_hook)(const char *fmt, ...);
static char events[2000];
static void ev(const char *fmt, ...)
{
	char t[200]; va_list ap; va_start(ap, fmt); vsnprintf(t, sizeof(t), fmt, ap); va_end(ap);
	printf("  event: %s\n", t);
	strncat(events, t, sizeof(events) - strlen(events) - 2); strcat(events, "\n");
}

static uint8 last[1600]; static int got_syn_ack, got_rst, got_fin, nbytes;
static uint32_t srv_seq;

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
	if (len < 54 || pkt[12] != 0x08 || pkt[13] != 0x00 || pkt[23] != 6) return;
	const uint8 *tcp = pkt + 14 + (pkt[14] & 15) * 4;
	uint8 fl = tcp[13];
	if ((fl & 0x12) == 0x12) { got_syn_ack = 1; srv_seq = (tcp[4] << 24) | (tcp[5] << 16) | (tcp[6] << 8) | tcp[7]; }
	if (fl & 0x04) got_rst = 1;
	if (fl & 0x01) got_fin = 1;
	memcpy(last, pkt, len);
	printf("  slirp -> guest: flags %s%s%s%s len %d\n", fl & 2 ? "SYN " : "", fl & 16 ? "ACK " : "", fl & 4 ? "RST " : "", fl & 1 ? "FIN " : "", len);
}

static uint32_t g_seq = 1000;
static void guest_send(uint16_t dport, uint8 flags, const char *data, int dlen)
{
	uint8 f[1600]; memset(f, 0, sizeof(f));
	static const uint8 slirp_mac[6] = {0x52, 0x54, 0x00, 0x12, 0x35, 0x00}, me[6] = {0x02, 0, 0, 0, 0, 1};
	memcpy(f, slirp_mac, 6); memcpy(f + 6, me, 6); f[12] = 8; f[13] = 0;
	uint8 *ip = f + 14, *t = ip + 20;
	int tl = 20 + 20 + dlen;
	ip[0] = 0x45; ip[2] = tl >> 8; ip[3] = tl; ip[8] = 64; ip[9] = 6;
	inet_pton(AF_INET, "10.0.2.15", ip + 12); inet_pton(AF_INET, "10.0.2.2", ip + 16);
	uint16_t c = csum(ip, 20, 0); ip[10] = c >> 8; ip[11] = c;
	t[0] = 0x30; t[1] = 0x39; t[2] = dport >> 8; t[3] = dport;
	t[4] = g_seq >> 24; t[5] = g_seq >> 16; t[6] = g_seq >> 8; t[7] = g_seq;
	uint32_t ack = srv_seq + 1;
	if (flags & 0x10) { t[8] = ack >> 24; t[9] = ack >> 16; t[10] = ack >> 8; t[11] = ack; }
	t[12] = 0x50; t[13] = flags; t[14] = 0xff; t[15] = 0xff;
	memcpy(t + 20, data, dlen);
	uint8 ph[12]; memcpy(ph, ip + 12, 8); ph[8] = 0; ph[9] = 6; ph[10] = (20 + dlen) >> 8; ph[11] = 20 + dlen;
	uint32_t s = 0; for (int i = 0; i < 12; i += 2) s += (ph[i] << 8) | ph[i + 1];
	c = csum(t, 20 + dlen, s); t[16] = c >> 8; t[17] = c;
	slirp_input(f, 14 + tl);
	if (flags & 0x02) g_seq++;
	g_seq += dlen;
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
		if (got_rst || got_fin) break;
	}
}

int main(int argc, char **argv)
{
	const char *mode = argc > 1 ? argv[1] : "reset";
	signal(SIGPIPE, SIG_IGN);
	int ls = socket(AF_INET, SOCK_STREAM, 0), one = 1;
	setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
	struct sockaddr_in a = {0}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	const int slow = !strcmp(mode, "slow") || !strcmp(mode, "retry");
	bind(ls, (struct sockaddr *)&a, sizeof(a)); listen(ls, slow ? 0 : 1);
	socklen_t al = sizeof(a); getsockname(ls, (struct sockaddr *)&a, &al);
	uint16_t port = ntohs(a.sin_port);
	pid_t child = fork();
	if (child == 0) {		/* the server */
		if (slow) {	/* its queue full for 2 s (21 s): new tries get no answer */
			sleep(!strcmp(mode, "retry") ? 21 : 2);
			(void)accept(ls, NULL, NULL);
		}
		int c = accept(ls, NULL, NULL);
		char buf[100]; read(c, buf, sizeof(buf));
		if (!strcmp(mode, "reset")) {
			struct linger lg = {1, 0}; setsockopt(c, SOL_SOCKET, SO_LINGER, &lg, sizeof(lg));
			close(c); _exit(0);
		}
		sleep(120); _exit(0);	/* "drop": stays, unreachable behind the rule */
	}
	close(ls);
	if (slow) {	/* fills the server's queue (backlog 0: one waiting) */
		int dummy = socket(AF_INET, SOCK_STREAM, 0);
		if (connect(dummy, (struct sockaddr *)&a, sizeof(a)) != 0) { printf("SKIP: no dummy\n"); return 3; }
	}
	slirp_init();
	slirp_event_hook = ev;
	if (!strcmp(mode, "refused")) {	/* nobody listens there any more */
		kill(child, 9); waitpid(child, NULL, 0);
		usleep(100000);
	}
	if (!strcmp(mode, "silent")) {	/* every packet to the server dropped */
		char cmd[200];
		snprintf(cmd, sizeof(cmd), "iptables -I OUTPUT -o lo -p tcp --dport %u -j DROP", port);
		if (system(cmd)) { printf("SKIP: no iptables\n"); kill(child, 9); return 3; }
		guest_send(port, 0x02, NULL, 0);
		struct timespec s0, s1; clock_gettime(CLOCK_MONOTONIC, &s0);
		for (int i = 0; i < 12000 && !got_syn_ack && !got_rst && !strstr(events, "timed out"); i++) poll_for(0.01);
		clock_gettime(CLOCK_MONOTONIC, &s1);
		snprintf(cmd, sizeof(cmd), "iptables -D OUTPUT -o lo -p tcp --dport %u -j DROP", port);
		system(cmd);
		kill(child, 9); waitpid(child, NULL, 0);
		const double st = (s1.tv_sec - s0.tv_sec) + (s1.tv_nsec - s0.tv_nsec) / 1e9;
		printf("silent server: guest got %s after %.1f s\n", got_syn_ack ? "SYN-ACK" : got_rst ? "RESET" : "nothing", st);
		return !got_syn_ack && st > 70 && strstr(events, "trying again") && strstr(events, "timed out") ? 0 : 1;
	}
	printf("server on port %u, mode %s\n", port, mode);
	guest_send(port, 0x02, NULL, 0);
	if (!strcmp(mode, "refused")) {
		for (int i = 0; i < 300 && !got_rst; i++) poll_for(0.01);
		int ok = got_rst && strstr(events, "connecting to") && strstr(events, "failed");
		printf("guest told: %s; events %s\n", got_rst ? "RESET" : "nothing", ok ? "ok" : "MISSING");
		return ok ? 0 : 1;
	}
	if (slow) {
		struct timespec s0, s1; clock_gettime(CLOCK_MONOTONIC, &s0);
		for (int i = 0; i < 4000 && !got_syn_ack && !got_rst; i++) poll_for(0.01);
		clock_gettime(CLOCK_MONOTONIC, &s1);
		const double st = (s1.tv_sec - s0.tv_sec) + (s1.tv_nsec - s0.tv_nsec) / 1e9;
		kill(child, 9); waitpid(child, NULL, 0);
		printf("%s server: guest got %s after %.1f s\n", mode, got_syn_ack ? "SYN-ACK (connected)" : got_rst ? "RESET (slirp gave up)" : "nothing", st);
		if (!strcmp(mode, "retry")) {
			const int tries = strstr(events, "trying again") != NULL;
			printf("fresh tries while waiting: %s\n", tries ? "yes" : "NONE");
			return got_syn_ack && !got_rst && tries ? 0 : 1;
		}
		return got_syn_ack && !got_rst ? 0 : 1;
	}
	for (int i = 0; i < 500 && !got_syn_ack; i++) poll_for(0.01);
	if (!got_syn_ack) { printf("FAIL: no SYN-ACK\n"); return 2; }
	guest_send(port, 0x10, NULL, 0);
	guest_send(port, 0x18, "hello", 5);
	poll_for(0.2);
	if (!strcmp(mode, "drop")) {
		char cmd[200];
		snprintf(cmd, sizeof(cmd), "iptables -I OUTPUT -o lo -p tcp --dport %u -j DROP", port);
		if (system(cmd)) { printf("SKIP: no iptables\n"); kill(child, 9); return 3; }
		guest_send(port, 0x18, "more data", 9);	/* sent, never acknowledged */
	}
	struct timespec t0, t1; clock_gettime(CLOCK_MONOTONIC, &t0);
	poll_for(!strcmp(mode, "drop") ? 120 : 5);
	clock_gettime(CLOCK_MONOTONIC, &t1);
	double dt = (t1.tv_sec - t0.tv_sec) + (t1.tv_nsec - t0.tv_nsec) / 1e9;
	if (!strcmp(mode, "drop")) {
		char cmd[200];
		snprintf(cmd, sizeof(cmd), "iptables -D OUTPUT -o lo -p tcp --dport %u -j DROP", port);
		system(cmd);
	}
	kill(child, 9); waitpid(child, NULL, 0);
	printf("guest told after %.1f s: %s\n", dt, got_rst ? "RESET" : got_fin ? "FIN (orderly close)" : "nothing");
	const int ev_ok = strstr(events, "connected to") && strstr(events, "lost") && strstr(events, "gets a reset");
	printf("events: %s\n", ev_ok ? "ok" : "MISSING");
	return got_rst && ev_ok ? 0 : 1;
}
