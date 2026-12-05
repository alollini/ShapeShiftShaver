/*
 *  pkt_ring.h - one-way queue of whole network packets between two threads
 *
 *  ShapeShiftShaver (C) 2026 alollini, based on Basilisk II / SheepShaver
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 */

#ifndef PKT_RING_H
#define PKT_RING_H

#include <stdint.h>
#include <string.h>

// One writer thread, one reader thread, no lock and no waiting: a packet is
// copied in whole or refused (queue full) and read back whole, in order.
// Used between slirp and Mac OS since 0.1.17: the pipes used before were byte
// streams (a read of 1514 bytes could merge short packets, losing all but the
// first, e.g. ACKs) and their blocking writes could stop both threads.
struct pkt_ring {
	enum { SLOTS = 128, SIZE = 1516 };		// SLOTS: a power of 2
	uint32_t head, tail;					// packets taken, packets put (wrap)
	uint16_t len[SLOTS];
	uint8_t data[SLOTS][SIZE];
};

// writer side
static inline bool pkt_ring_full(const pkt_ring &r)
{
	return r.tail - __atomic_load_n(&r.head, __ATOMIC_ACQUIRE) >= (uint32_t)pkt_ring::SLOTS;
}

static inline bool pkt_ring_put(pkt_ring &r, const void *p, int n)
{
	const uint32_t t = r.tail;
	if (n <= 0 || n > pkt_ring::SIZE || t - __atomic_load_n(&r.head, __ATOMIC_ACQUIRE) >= (uint32_t)pkt_ring::SLOTS)
		return false;
	const uint32_t i = t & (pkt_ring::SLOTS - 1);
	memcpy(r.data[i], p, n);
	r.len[i] = (uint16_t)n;
	__atomic_store_n(&r.tail, t + 1, __ATOMIC_RELEASE);	// visible after the copy
	return true;
}

// reader side: length of the packet copied to p (p has SIZE bytes), -1 if empty
static inline int pkt_ring_get(pkt_ring &r, void *p)
{
	const uint32_t h = r.head;
	if (h == __atomic_load_n(&r.tail, __ATOMIC_ACQUIRE))
		return -1;
	const uint32_t i = h & (pkt_ring::SLOTS - 1);
	const int n = r.len[i];
	memcpy(p, r.data[i], n);
	__atomic_store_n(&r.head, h + 1, __ATOMIC_RELEASE);	// slot reusable after the copy
	return n;
}

#endif
