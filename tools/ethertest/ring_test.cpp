// ring_test.cpp - slirp <-> Mac OS packet hand-over, old pipe way vs the
// pkt_ring queues of 0.1.17, with two threads as in ShapeShiftShaver: the
// writer is the slirp thread, the reader is the emulator taking packets in
// bursts after an interrupt delay (EtherIRQ). Run: tools/ethertest/run.sh
#include <pthread.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/select.h>
#include <stdio.h>
#include <stdlib.h>
#include "../../BasiliskII/src/Unix/pkt_ring.h"

static uint32_t N;							// packets per run
static uint32_t pace;							// writer: pause 1 ms after this many packets (0: none)
static void pace_pause(uint32_t s) { if (pace && s % pace == pace - 1) usleep(1000); }

// packet = [seq 4][len 2][pattern]; sizes like real traffic: half full
// frames (1514), a quarter pure ACKs (54), the rest in between
static int pkt_size(uint32_t seq)
{
	uint32_t r = seq * 2654435761u;
	r ^= r >> 13;
	return r % 4 < 2 ? 1514 : r % 4 == 2 ? 54 : 60 + r % 1400;
}
static void fill(uint8_t *p, uint32_t seq, int n)
{
	memcpy(p, &seq, 4);
	p[4] = n; p[5] = n >> 8;
	for (int i = 6; i < n; i++)
		p[i] = (uint8_t)(seq + i);
}
static bool whole(const uint8_t *p, int n, uint32_t *seq)
{
	if (n < 6 || (p[4] | p[5] << 8) != n)
		return false;
	memcpy(seq, p, 4);
	for (int i = 6; i < n; i++)
		if (p[i] != (uint8_t)(*seq + i))
			return false;
	return true;
}
static void nonblock(int f) { fcntl(f, F_SETFL, fcntl(f, F_GETFL, 0) | O_NONBLOCK); }
static bool wait_fd(int f, int usec)
{
	fd_set r; FD_ZERO(&r); FD_SET(f, &r);
	struct timeval tv = { 0, usec };
	return select(f + 1, &r, NULL, NULL, &tv) > 0;
}
static void irq_delay(void) { usleep(rand() % 400); }	// interrupt latency

// --- old way (upstream): raw packets into a pipe, reads of up to 1514 bytes
static int old_pipe[2];
static void *old_writer(void *)
{
	uint8_t p[1514];
	for (uint32_t s = 0; s < N; s++) {
		const int n = pkt_size(s);
		fill(p, s, n);
		if (write(old_pipe[1], p, n) != n)
			break;
		pace_pause(s);
	}
	close(old_pipe[1]);
	return NULL;
}

// --- new way: pkt_ring + one wake-up byte per packet, slirp_can_output's
// hold-back when full and Mac OS's "go on" byte (ether_unix.cpp)
static pkt_ring q;
static int bell[2], back[2], out_waits;
static int writer_done;
static uint32_t waits;
static void *new_writer(void *)
{
	uint8_t p[1514];
	for (uint32_t s = 0; s < N; s++) {
		const int n = pkt_size(s);
		fill(p, s, n);
		while (pkt_ring_full(q)) {				// slirp keeps it in its own queue
			if (!__atomic_exchange_n(&out_waits, 1, __ATOMIC_ACQ_REL))
				waits++;
			if (wait_fd(back[0], 5000)) {		// the slirp thread's select (<= 5 ms)
				char b[64];
				while (read(back[0], b, sizeof(b)) > 0) {}
			}
		}
		pkt_ring_put(q, p, n);
		const char b = 0;
		if (write(bell[1], &b, 1) < 0) {}
		pace_pause(s);
	}
	__atomic_store_n(&writer_done, 1, __ATOMIC_RELEASE);
	return NULL;
}

static int run(void)
{
	uint8_t buf[1516];
	uint32_t seq, good = 0, expect;

	if (pipe(old_pipe) < 0)
		return 1;
	nonblock(old_pipe[0]);
	pthread_t t;
	pthread_create(&t, NULL, old_writer, NULL);
	for (bool eof = false; !eof;) {
		if (!wait_fd(old_pipe[0], 1000))
			continue;
		irq_delay();
		for (;;) {
			const int n = read(old_pipe[0], buf, 1514);
			if (n == 0)
				eof = true;
			if (n <= 0)
				break;
			// Mac OS keeps the first packet of a read (its IP length tells
			// where it ends; the rest counts as padding), loses the rest
			const int len = n >= 6 ? (buf[4] | buf[5] << 8) : 0;
			if (len >= 6 && len <= n && whole(buf, len, &seq))
				good++;
		}
	}
	pthread_join(t, NULL);
	printf("  old pipe:  %u of %u packets arrived whole (%u lost or merged into others)\n", good, N, N - good);

	if (pipe(bell) < 0 || pipe(back) < 0)
		return 1;
	nonblock(bell[0]); nonblock(bell[1]); nonblock(back[0]); nonblock(back[1]);
	pthread_create(&t, NULL, new_writer, NULL);
	good = 0; expect = 0; waits = 0; writer_done = 0;
	uint32_t bad = 0;
	while (good + bad < N) {
		if (!wait_fd(bell[0], 1000) && !__atomic_load_n(&writer_done, __ATOMIC_ACQUIRE))
			continue;
		irq_delay();
		char b[256];
		while (read(bell[0], b, sizeof(b)) > 0) {}
		int n;
		while ((n = pkt_ring_get(q, buf)) > 0) {
			if (whole(buf, n, &seq) && seq == expect)
				good++;
			else
				bad++;
			expect++;
		}
		if (__atomic_exchange_n(&out_waits, 0, __ATOMIC_ACQ_REL)) {
			const char c = 0;
			if (write(back[1], &c, 1) < 0) {}
		}
	}
	pthread_join(t, NULL);
	printf("  new queue: %u of %u packets arrived whole and in order (%u bad); the writer\n"
		   "             held packets back %u times (queue full), none dropped\n", good, N, bad, waits);
	close(bell[0]); close(bell[1]); close(back[0]); close(back[1]); close(old_pipe[0]);
	return good == N && bad == 0 ? 0 : 1;
}

int main(void)
{
	srand(1);
	N = 200000;
	printf("Writer flat out (packets always waiting, like a fast transfer):\n");
	int r = run();
	N = 20000;
	pace = 4;
	printf("Writer pausing 1 ms every 4 packets (lighter traffic):\n");
	r |= run();
	return r;
}
