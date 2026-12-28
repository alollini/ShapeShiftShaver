/*
 *  block-cache.hpp - Basic block cache management
 *
 *  Kheperix (C) 2003-2005 Gwenole Beauchesne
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
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

#ifndef BLOCK_CACHE_H
#define BLOCK_CACHE_H

#include <string.h>
#include "block-alloc.hpp"

template< class block_info, template<class T> class block_allocator = slow_allocator >
class block_cache
{
private:
	static const uint32 HASH_BITS = 15;
	static const uint32 HASH_SIZE = 1 << HASH_BITS;
	static const uint32 HASH_MASK = HASH_SIZE - 1;

	struct entry
		: public block_info
	{
		entry *					next_same_cl;
		entry **				prev_same_cl_p;
		entry *					next;
		entry **				prev_p;
	};

	block_allocator<entry>		allocator;
	entry *						cache_tags[HASH_SIZE];
	// Largest block seen, in bytes. Static on purpose: the x86-64 JIT ops are
	// precompiled machine code with fixed offsets into the CPU object, so its
	// layout must stay exactly as upstream (one CPU per process).
	static uintptr				max_span;
	// JIT: 4 KB guest pages holding instructions of compiled blocks (a block
	// of RAM code: its start page and maybe the next; see clear_pages), and
	// pages where a RAM block starts that runs on into the next page. Static
	// for the same reason as max_span.
	static const uint32 GUEST_PAGE_MASK = (1 << 20) - 1;
	static uint8				page_used[GUEST_PAGE_MASK + 1];
	static uint8				page_runs_on[GUEST_PAGE_MASK + 1];
	entry *						active;
	entry *						dormant;

	uint32 cacheline(uintptr addr) const {
		return (addr >> 2) & HASH_MASK;
	}

public:

	block_cache();
	~block_cache();

	block_info *new_blockinfo();
	void delete_blockinfo(block_info *bi);

	void initialize();
	void clear();
	void clear_range(uintptr start, uintptr end);
	void clear_pages(uintptr start, uintptr end);
	void mark_page(uintptr pc) { page_used[(pc >> 12) & GUEST_PAGE_MASK] = 1; }
	void mark_runs_on(uintptr pc) { page_runs_on[(pc >> 12) & GUEST_PAGE_MASK] = 1; }
	bool pages_used(uintptr start, uintptr end) const;
	block_info *fast_find(uintptr pc);
	uintptr tags_offset() const { return (uintptr)cache_tags - (uintptr)this; }	// fast_find in generated code (arm64, r86)
	block_info *find(uintptr pc);

private:
	void drop(entry *q);
	void drop_runover(uintptr prev, uintptr start, uintptr end);
public:

	void remove_from_cl_list(block_info *bi);
	void remove_from_list(block_info *bi);
	void remove_from_lists(block_info *bi);

	void add_to_cl_list(block_info *bi);
	void raise_in_cl_list(block_info *bi);

	void add_to_active_list(block_info *bi);
	void add_to_dormant_list(block_info *bi);
};

template< class block_info, template<class T> class block_allocator >
uintptr block_cache< block_info, block_allocator >::max_span = 0;

template< class block_info, template<class T> class block_allocator >
uint8 block_cache< block_info, block_allocator >::page_used[GUEST_PAGE_MASK + 1];

template< class block_info, template<class T> class block_allocator >
uint8 block_cache< block_info, block_allocator >::page_runs_on[GUEST_PAGE_MASK + 1];

template< class block_info, template<class T> class block_allocator >
block_cache< block_info, block_allocator >::block_cache()
	: active(NULL), dormant(NULL)
{
	initialize();
}

template< class block_info, template<class T> class block_allocator >
block_cache< block_info, block_allocator >::~block_cache()
{
	clear();
}

template< class block_info, template<class T> class block_allocator >
void block_cache< block_info, block_allocator >::initialize()
{
	max_span = 0;
	for (int i = 0; i < HASH_SIZE; i++)
		cache_tags[i] = NULL;
}

template< class block_info, template<class T> class block_allocator >
void block_cache< block_info, block_allocator >::clear()
{
	entry *p;

	p = active;
	while (p) {
		entry *d = p;
		p = p->next;
		delete_blockinfo(d);
	}
	active = NULL;

	p = dormant;
	while (p) {
		entry *d = p;
		p = p->next;
		delete_blockinfo(d);
	}
	dormant = NULL;
	memset(page_used, 0, sizeof(page_used));
	memset(page_runs_on, 0, sizeof(page_runs_on));
}

template< class block_info, template<class T> class block_allocator >
void block_cache< block_info, block_allocator >::clear_range(uintptr start, uintptr end)
{
	if (!active)
		return;

	if (end <= start)
		return;

	// Buckets are indexed by a block's START address, and a block that starts
	// before 'start' can still contain the range (patch in mid-routine). Such
	// a block starts at most max_span bytes earlier: scan those buckets too.
	// If the window covers every bucket, walking the active list is cheaper.
	entry *p, *q;
	const uintptr from = start > max_span ? start - max_span : 0;
	if (((end - from) >> 2) < HASH_SIZE) {
		for (uintptr a = from & ~(uintptr)3; a < end; a += 4) {
			p = cache_tags[cacheline(a)];
			while (p) {
				q = p;
				p = p->next_same_cl;
				if (q->intersect(start, end)) {
					q->invalidate();
					remove_from_cl_list(q);
					remove_from_list(q);
					delete_blockinfo(q);
				}
			}
		}
	}
	else {
		p = active;
		while (p) {
			q = p;
			p = p->next;
			if (q->intersect(start, end)) {
				q->invalidate();
				remove_from_cl_list(q);
				remove_from_list(q);
				delete_blockinfo(q);
			}
		}
	}
}

// JIT, page-aligned range of RAM code. A RAM block lies in the page where it
// starts, or runs on into the next one (ppc-translate.cpp, jit_follow_ok).
// A direct jump between blocks goes to the jumping block's start page (li[0])
// or to the page of its conditional branch (li[1], fall-through), which may be
// the next one. So the blocks to drop are the ones that start in these pages,
// then, page by page backwards, the ones that run into the range and those
// that jump straight into a dropped one (drop_runover). Pages without code
// cost one test (an icbi storm on data pages, 0.1.9: 3,400 per second, each
// walked every block of the cache: up to 65 % of the time).
template< class block_info, template<class T> class block_allocator >
inline void block_cache< block_info, block_allocator >::drop(entry *q)
{
	q->invalidate();
	remove_from_cl_list(q);
	remove_from_list(q);
	delete_blockinfo(q);
}

template< class block_info, template<class T> class block_allocator >
void block_cache< block_info, block_allocator >::clear_pages(uintptr start, uintptr end)
{
	if ((end - start) >> 12 > 4096) {			// over 16 MB: one walk of the list
		entry *p = active, *q;
		while (p) {
			q = p;
			p = p->next;
			if (q->pc - start < end - start)
				drop(q);
		}
		for (uintptr page = start; page < end; page += 4096)
			page_used[(page >> 12) & GUEST_PAGE_MASK] = page_runs_on[(page >> 12) & GUEST_PAGE_MASK] = 0;
	}
	else for (uintptr page = start; page < end; page += 4096) {
		uint8 &used = page_used[(page >> 12) & GUEST_PAGE_MASK];
		if (!used)
			continue;
		used = 0;
		page_runs_on[(page >> 12) & GUEST_PAGE_MASK] = 0;
		for (uintptr a = page; a < page + 4096; a += 4) {
			entry *p = cache_tags[cacheline(a)], *q;
			while (p) {
				q = p;
				p = p->next_same_cl;
				if (q->pc == a)
					drop(q);
			}
		}
	}
	drop_runover(start - 4096, start, end);
}

// Page 'prev' (just before the range): drop its blocks that run into
// [start, end), then, repeatedly, its blocks that jump straight into a
// dropped one (their patched jump would land in freed code). Then the same
// for the page before, and so on while blocks go: a block there may run on
// into 'prev' and chain its fall-through to a block just dropped. 0.1.11 to
// 0.1.32 looked at 'prev' only; with Mac OS's 68k DR emulator rewriting its
// translations, such a jump two pages back ran the dropped block's code,
// whose links then used its block_info, already given to another block:
// "Mac OS jumped to ffffffff" within seconds (lab, Dec 9).
template< class block_info, template<class T> class block_allocator >
void block_cache< block_info, block_allocator >::drop_runover(uintptr prev, uintptr start, uintptr end)
{
	static entry *blocks[1024];					// at most one block per instruction
	static uintptr gone[2][1024];				// dropped in the page after, in this one
	int nafter = 0;
	for (int round = 0; ; round++, prev -= 4096) {
		uint8 &runs_on = page_runs_on[(prev >> 12) & GUEST_PAGE_MASK];
		if (!runs_on)							// no block here runs into the next page:
			return;								// none can reach the dropped ones
		const uintptr *after = gone[round & 1];
		uintptr *here = gone[(round & 1) ^ 1];
		int n = 0, nhere = 0;
		for (uintptr a = prev; a < prev + 4096; a += 4)
			for (entry *p = cache_tags[cacheline(a)]; p; p = p->next_same_cl)
				if (p->pc == a && n < 1024)
					blocks[n++] = p;
		for (bool more = true; more; ) {
			more = false;
			for (int i = 0; i < n; i++) {
				if (!blocks[i])
					continue;
				bool hit = round == 0 && blocks[i]->intersect(start, end);
				for (int k = 0; !hit && k < nafter; k++)
					hit = blocks[i]->jumps_to(after[k]);
				for (int k = 0; !hit && k < nhere; k++)
					hit = blocks[i]->jumps_to(here[k]);
				if (hit) {
					if (nhere < 1024)
						here[nhere++] = blocks[i]->pc;
					drop(blocks[i]);
					blocks[i] = NULL;
					more = true;
				}
			}
		}
		runs_on = 0;							// still set if a block left runs on
		for (int i = 0; i < n; i++)
			if (blocks[i] && blocks[i]->intersect(prev + 4096, prev + 8192))
				runs_on = 1;
		if (!nhere)								// none dropped here: none to follow back
			return;
		nafter = nhere;
	}
}

template< class block_info, template<class T> class block_allocator >
bool block_cache< block_info, block_allocator >::pages_used(uintptr start, uintptr end) const
{
	if ((end - start) >> 12 > 4096)
		return true;
	for (uintptr page = start & ~(uintptr)4095; page < end; page += 4096)
		if (page_used[(page >> 12) & GUEST_PAGE_MASK])
			return true;
	return false;
}

template< class block_info, template<class T> class block_allocator >
inline block_info *block_cache< block_info, block_allocator >::new_blockinfo()
{
	entry * bce = allocator.acquire();
	return bce;
}

template< class block_info, template<class T> class block_allocator >
inline void block_cache< block_info, block_allocator >::delete_blockinfo(block_info *bi)
{
	entry * bce = (entry *)bi;
	allocator.release(bce);
}

template< class block_info, template<class T> class block_allocator >
inline block_info *block_cache< block_info, block_allocator >::fast_find(uintptr pc)
{
	// Hit: return immediately (that covers more than 95% of the cases)
	entry * bce = cache_tags[cacheline(pc)];
	if (bce && bce->pc == pc)
		return bce;

	return NULL;
}

template< class block_info, template<class T> class block_allocator >
block_info *block_cache< block_info, block_allocator >::find(uintptr pc)
{
	// Hit: return immediately
	entry * bce = cache_tags[cacheline(pc)];
	if (bce && bce->pc == pc)
		return bce;

	// Miss: perform full list search and move block to front if found
	while (bce) {
		bce = bce->next_same_cl;
		if (bce && bce->pc == pc) {
			raise_in_cl_list(bce);
			return bce;
		}
	}

	// Found none, will have to create a new block
	return NULL;
}

template< class block_info, template<class T> class block_allocator >
void block_cache< block_info, block_allocator >::remove_from_cl_list(block_info *bi)
{
	entry * bce = (entry *)bi;
	if (bce->prev_same_cl_p)
		*bce->prev_same_cl_p = bce->next_same_cl;
	if (bce->next_same_cl)
		bce->next_same_cl->prev_same_cl_p = bce->prev_same_cl_p;
}

template< class block_info, template<class T> class block_allocator >
void block_cache< block_info, block_allocator >::add_to_cl_list(block_info *bi)
{
	entry * bce = (entry *)bi;
	const uint32 cl = cacheline(bi->pc);
	if (bi->span() > max_span)
		max_span = bi->span();
	if (cache_tags[cl])
		cache_tags[cl]->prev_same_cl_p = &bce->next_same_cl;
	bce->next_same_cl = cache_tags[cl];
	
	cache_tags[cl] = bce;
	bce->prev_same_cl_p = &cache_tags[cl];
}

template< class block_info, template<class T> class block_allocator >
inline void block_cache< block_info, block_allocator >::raise_in_cl_list(block_info *bi)
{
	remove_from_cl_list(bi);
	add_to_cl_list(bi);
}

template< class block_info, template<class T> class block_allocator >
void block_cache< block_info, block_allocator >::remove_from_list(block_info *bi)
{
	entry * bce = (entry *)bi;
	if (bce->prev_p)
		*bce->prev_p = bce->next;
	if (bce->next)
		bce->next->prev_p = bce->prev_p;
}

template< class block_info, template<class T> class block_allocator >
void block_cache< block_info, block_allocator >::add_to_active_list(block_info *bi)
{
	entry * bce = (entry *)bi;
	
	if (active)
		active->prev_p = &bce->next;
	bce->next = active;
	
	active = bce;
	bce->prev_p = &active;
}

template< class block_info, template<class T> class block_allocator >
void block_cache< block_info, block_allocator >::add_to_dormant_list(block_info *bi)
{
	entry * bce = (entry *)bi;
	
	if (dormant)
		dormant->prev_p = &bce->next;
	bce->next = dormant;
	
	dormant = bce;
	bce->prev_p = &dormant;
}

template< class block_info, template<class T> class block_allocator >
inline void block_cache< block_info, block_allocator >::remove_from_lists(block_info *bi)
{
	remove_from_cl_list(bi);
	remove_from_list(bi);
}

#endif /* BLOCK_CACHE_H */
