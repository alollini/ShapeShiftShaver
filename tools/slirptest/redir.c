/* tools/slirptest/run.sh: who may connect to a redirected port (0.1.54).
   slirp redirects host port P to the guest's port 548 (Mac OS File Sharing,
   setting "redir tcp:P::548"). A connection from this computer (127.0.0.1)
   must reach the guest (slirp sends it a SYN); one from an address outside
   the private ranges must be refused before the guest hears of it (event
   "refused ... not on the local network"). Such a source address is taken
   from this computer's own interfaces (run.sh adds 192.0.2.77 to lo when it
   runs as root and the machine has none); without one, that half is SKIPPED.
   Then "redirfromanywhere" (slirp_redir_anywhere = 1) must let it through. */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <ifaddrs.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <stdarg.h>

typedef unsigned char uint8;
int slirp_init(void);
int slirp_select_fill(int *pnfds, fd_set *r, fd_set *w, fd_set *x);
void slirp_select_poll(fd_set *r, fd_set *w, fd_set *x);
int slirp_redir(int is_udp, int host_port, struct in_addr guest_addr, int guest_port);
extern int slirp_redir_anywhere;
const char *PrefsFindStringC(const char *name, int index) { (void)name; (void)index; return NULL; }
int slirp_can_output(void) { return 1; }
void slirp_input(const uint8 *pkt, int len);
extern void (*slirp_event_hook)(const char *fmt, ...);
static char events[2000];
static void ev(const char *fmt, ...)
{
	char t[200]; va_list ap; va_start(ap, fmt); vsnprintf(t, sizeof(t), fmt, ap); va_end(ap);
	printf("  event: %s\n", t);
	strncat(events, t, sizeof(events) - strlen(events) - 2); strcat(events, "\n");
}

static int syns;	/* SYNs slirp sent to the guest's port 548 */
void slirp_output(const uint8 *pkt, int len)
{
	if (len < 54 || pkt[12] != 0x08 || pkt[13] != 0x00 || pkt[23] != 6) return;
	const uint8 *tcp = pkt + 14 + (pkt[14] & 15) * 4;
	if ((tcp[13] & 0x12) == 0x02 && tcp[2] == 548 >> 8 && tcp[3] == (548 & 0xff)) syns++;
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

static int is_private(uint32_t h)
{
	return (h >> 24) == 127 || (h >> 24) == 10 || (h >> 20) == 0xac1 ||
	       (h >> 16) == 0xc0a8 || (h >> 16) == 0xa9fe;
}

/* A connection to port from source address src (network order); kept open */
static int connect_from(uint32_t src, uint32_t dst, int port)
{
	int s = socket(AF_INET, SOCK_STREAM, 0);
	struct sockaddr_in a = {0}; a.sin_family = AF_INET; a.sin_addr.s_addr = src;
	if (bind(s, (struct sockaddr *)&a, sizeof(a)) < 0) { perror("bind"); close(s); return -1; }
	a.sin_addr.s_addr = dst; a.sin_port = htons(port);
	if (connect(s, (struct sockaddr *)&a, sizeof(a)) < 0) { perror("connect"); close(s); return -1; }
	return s;
}

int main(void)
{
	slirp_event_hook = ev;
	if (slirp_init() < 0) { printf("FAIL: slirp_init\n"); return 1; }
	/* a free port: bind 0, read it, close, redirect it */
	int t = socket(AF_INET, SOCK_STREAM, 0);
	struct sockaddr_in a = {0}; a.sin_family = AF_INET; socklen_t al = sizeof(a);
	bind(t, (struct sockaddr *)&a, sizeof(a)); getsockname(t, (struct sockaddr *)&a, &al); close(t);
	const int port = ntohs(a.sin_port);
	struct in_addr guest; inet_pton(AF_INET, "10.0.2.15", &guest);
	if (slirp_redir(0, port, guest, 548) < 0) { printf("FAIL: slirp_redir %d\n", port); return 1; }
	int r = 0;

	int c = connect_from(htonl(INADDR_LOOPBACK), htonl(INADDR_LOOPBACK), port);
	poll_for(0.5);
	if (c >= 0 && syns == 1 && !strstr(events, "refused"))
		printf("PASS: from 127.0.0.1: the guest got the connection\n");
	else { printf("FAIL: from 127.0.0.1: %d SYN to the guest\n", syns); r = 1; }

	uint32_t out = 0;	/* an address of this computer outside the private ranges */
	struct ifaddrs *ifa, *i;
	if (getifaddrs(&ifa) == 0) {
		for (i = ifa; i; i = i->ifa_next)
			if (i->ifa_addr && i->ifa_addr->sa_family == AF_INET) {
				uint32_t h = ntohl(((struct sockaddr_in *)i->ifa_addr)->sin_addr.s_addr);
				if (!is_private(h) && h) { out = htonl(h); break; }
			}
		freeifaddrs(ifa);
	}
	if (!out) {
		printf("SKIP: no address outside the private ranges on this computer\n");
		return r;
	}
	char o[20]; inet_ntop(AF_INET, &out, o, sizeof(o));
	events[0] = 0;
	int d = connect_from(out, out, port);
	poll_for(0.5);
	char want[100]; snprintf(want, sizeof(want), "refused a connection from %s to port %d", o, port);
	if (d >= 0 && syns == 1 && strstr(events, want))
		printf("PASS: from %s: refused, the guest heard nothing\n", o);
	else { printf("FAIL: from %s: %d SYN to the guest, events:\n%s", o, syns, events); r = 1; }

	slirp_redir_anywhere = 1;	/* setting "redirfromanywhere" */
	events[0] = 0;
	int e = connect_from(out, out, port);
	poll_for(0.5);
	if (e >= 0 && syns == 2 && !strstr(events, "refused"))
		printf("PASS: from %s with redirfromanywhere: the guest got the connection\n", o);
	else { printf("FAIL: from %s with redirfromanywhere: %d SYN in all\n", o, syns); r = 1; }
	return r;
}
