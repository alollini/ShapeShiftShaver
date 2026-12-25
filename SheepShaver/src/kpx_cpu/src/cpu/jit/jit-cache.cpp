/*
 *  jit-cache.cpp - Translation cache management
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

#include "sysdeps.h"

#if ENABLE_DYNGEN

#include "vm_alloc.h"
#include "cpu/jit/jit-cache.hpp"

#define DEBUG 0
#include "debug.h"

#if defined(__aarch64__)
/*
 *  arm64 code memory (PocketShaver's backend, W^X layer rewritten for a
 *  plain macOS app). Apple silicon: the cache is MAP_JIT and a thread may
 *  write it only between pthread_jit_write_protect_np(0) and (1); the
 *  emitters write a plain RW copy (wx_write_delta) and each finished block
 *  or patched branch is published: copy, protect again, flush the
 *  instruction cache. Linux arm64: RWX memory, publishing = icache flush.
 */
#include <sys/mman.h>
#include "cpu/jit/jit-wx.hpp"
#if defined(__APPLE__)
#include <pthread.h>
#include <libkern/OSCacheControl.h>
#endif

void *jit_wx_map(uint32 size)
{
#if defined(__APPLE__)
	void *p = mmap(NULL, size, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANON | MAP_JIT, -1, 0);
#else
	void *p = mmap(NULL, size, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
#endif
	return p == MAP_FAILED ? NULL : p;
}

void jit_wx_unmap(void *base, uint32 size)
{
	if (base)
		munmap(base, size);
}

bool jit_wx_publish(void *dst, const void *src, uint32 len)
{
#if defined(__APPLE__)
	if (dst != src) {
		pthread_jit_write_protect_np(0);	// this thread: cache writable, not executable
		memcpy(dst, src, len);
		pthread_jit_write_protect_np(1);
	}
	sys_icache_invalidate(dst, len);
#else
	if (dst != src)
		memcpy(dst, src, len);
	__builtin___clear_cache((char *)dst, (char *)dst + len);
#endif
	return true;
}

bool jit_wx_available(void)
{
	static int cached = -1;
	if (cached < 0) {
		void *p = jit_wx_map(16 * 1024);
		cached = (p != NULL);
		jit_wx_unmap(p, 16 * 1024);
	}
	return cached != 0;
}

bool jit_wx_selftest(void)
{
	return jit_wx_available();
}

// One translation cache per process: its executable and writable views
static uint8 *g_wx_exec_base, *g_wx_write_base;
static uint32 g_wx_span;

void jit_wx_register_shadow(void *exec_base, void *write_base, uint32 size)
{
	g_wx_exec_base = (uint8 *)exec_base;
	g_wx_write_base = (uint8 *)write_base;
	g_wx_span = size;
}

uint8 *jit_wx_writable(void *exec_addr)
{
	uint8 *p = (uint8 *)exec_addr;
	if (g_wx_write_base && p >= g_wx_exec_base && p < g_wx_exec_base + g_wx_span)
		return g_wx_write_base + (p - g_wx_exec_base);
	return p;
}

void jit_wx_publish_range(uintptr start, uintptr stop)
{
	if (stop > start)
		jit_wx_publish((void *)start, jit_wx_writable((void *)start), (uint32)(stop - start));
}

extern "C" void kpx_jit_unimplemented_op(const char *name)
{
	fprintf(stderr, "FATAL: arm64 JIT reached an unimplemented op: %s\n", name);
	abort();
}
#endif

// Default cache size in KB
#if defined(__alpha__)
const int JIT_CACHE_SIZE = 2 * 1024;
#elif defined(__powerpc__) || defined(__ppc__)
const int JIT_CACHE_SIZE = 4 * 1024;
#elif defined(__aarch64__)
// 64 MB: every block stays within reach of a B instruction (+/-128 MB)
const int JIT_CACHE_SIZE = 64 * 1024;
#else
// 128 MB (8 upstream, 32 in 0.1.7): a full cache drops every block and all
// of it is compiled again. Mac OS 9 + big programs + the 68k emulator (one
// copy of a handler per 68k opcode used) can fill 32 MB in a long session.
// Pages only take RAM once code is written in them; initialize() falls back
// to smaller sizes if the address space below 4 GB has no room.
const int JIT_CACHE_SIZE = 128 * 1024;
#endif
const int JIT_CACHE_SIZE_MIN = 8 * 1024;
const int JIT_CACHE_SIZE_GUARD = 4096;

// Where compiled code lives: the Windows fault handler takes the faults
// there first (sigsegv.cpp, 0.1.64), profiles say who made one (r80)
uintptr kpx_jit_code_lo, kpx_jit_code_hi;

basic_jit_cache::basic_jit_cache()
	: cache_size(0), tcode_start(NULL), code_start(NULL), code_p(NULL), code_end(NULL), data(NULL)
{
#if defined(__aarch64__)
	wx_write_delta = 0;
	wx_scratch = NULL;
#endif
}

basic_jit_cache::~basic_jit_cache()
{
	kill_translation_cache();

	// Release data pool
	data_chunk_t *p = data;
	while (p) {
		data_chunk_t *d = p;
		p = p->next;
		D(bug("basic_jit_cache: Release data pool %p (%d KB)\n", d, d->size / 1024));
#if defined(__aarch64__)
		munmap(d, d->size);
#else
		vm_release(d, d->size);
#endif
	}
}

bool
basic_jit_cache::init_translation_cache(uint32 size)
{
	size *= 1024;

	// Round up translation cache size to 16 KB boundaries
	const uint32 roundup = 16 * 1024;
	cache_size = (size + JIT_CACHE_SIZE_GUARD + roundup - 1) & -roundup;
	assert(cache_size > 0);

#if defined(__aarch64__)
	// pc-relative code: no low-address requirement
	tcode_start = (uint8 *)jit_wx_map(cache_size);
	if (tcode_start == NULL)
		return false;
#if defined(__APPLE__)
	// Plain RW copy the emitters write to (see jit_wx_publish)
	wx_scratch = (uint8 *)mmap(NULL, cache_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
	if (wx_scratch == (uint8 *)MAP_FAILED) {
		jit_wx_unmap(tcode_start, cache_size);
		tcode_start = NULL;
		wx_scratch = NULL;
		return false;
	}
	wx_write_delta = wx_scratch - tcode_start;
	jit_wx_register_shadow(tcode_start, wx_scratch, cache_size);
#endif
#else
	tcode_start = (uint8 *)vm_acquire(cache_size, VM_MAP_PRIVATE | VM_MAP_32BIT);
	if (tcode_start == VM_MAP_FAILED) {
		tcode_start = NULL;
		return false;
	}

	if (vm_protect(tcode_start, cache_size,
				   VM_PAGE_READ | VM_PAGE_WRITE | VM_PAGE_EXECUTE) < 0) {
		vm_release(tcode_start, cache_size);
		tcode_start = NULL;
		return false;
	}
#endif
	kpx_jit_code_lo = (uintptr)tcode_start;
	kpx_jit_code_hi = (uintptr)tcode_start + cache_size;
	
	D(bug("basic_jit_cache: Translation cache: %d KB at %p\n", cache_size / 1024, tcode_start));
	code_start = tcode_start;
	code_p = code_start;
	code_end = code_p + size;
	return true;
}

void
basic_jit_cache::kill_translation_cache()
{
	if (tcode_start) {
		D(bug("basic_jit_cache: Release translation cache\n"));
#if defined(__aarch64__)
		jit_wx_unmap(tcode_start, cache_size);
		if (wx_scratch) {
			jit_wx_register_shadow(NULL, NULL, 0);
			munmap(wx_scratch, cache_size);
			wx_scratch = NULL;
			wx_write_delta = 0;
		}
#else
		vm_release(tcode_start, cache_size);
#endif
		cache_size = 0;
		tcode_start = NULL;
	}
}

bool
basic_jit_cache::initialize(void)
{
	if (cache_size == 0) {
		// Largest size that can be mapped (low address space can be tight)
		for (int kb = JIT_CACHE_SIZE; kb >= JIT_CACHE_SIZE_MIN && !tcode_start; kb /= 2)
			set_cache_size(kb);
	}
	return tcode_start && cache_size;
}

void
basic_jit_cache::set_cache_size(uint32 size)
{
	kill_translation_cache();
	if (size)
		init_translation_cache(size);
}

uint8 *
basic_jit_cache::copy_data(const uint8 *block, uint32 size)
{
	const int ALIGN = 16;
	uint8 *ptr;

	if (data && (data->offs + size) < data->size)
		ptr = (uint8 *)data + data->offs;
	else {
		// No free space left, allocate a new chunk
		uint32 to_alloc = sizeof(*data) + size + ALIGN;
		uint32 page_size = vm_get_page_size();
		to_alloc = (to_alloc + page_size - 1) & -page_size;

		D(bug("basic_jit_cache: Allocate data pool (%d KB)\n", to_alloc / 1024));
#if defined(__aarch64__)
		// arm64 code loads 64-bit addresses: any address will do
		ptr = (uint8 *)mmap(NULL, to_alloc, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
		if (ptr == (uint8 *)MAP_FAILED)
			ptr = (uint8 *)VM_MAP_FAILED;
#else
		ptr = (uint8 *)vm_acquire(to_alloc, VM_MAP_PRIVATE | VM_MAP_32BIT);
#endif
		if (ptr == VM_MAP_FAILED) {
			fprintf(stderr, "FATAL: Could not allocate data pool!\n");
			abort();
		}

		data_chunk_t *dcp = (data_chunk_t *)ptr;
		dcp->size = to_alloc;
		dcp->offs = (sizeof(*data) + ALIGN - 1) & -ALIGN;
		dcp->next = data;
		data = dcp;

		ptr += dcp->offs;
	}

	memcpy(ptr, block, size);
	data->offs += (size + ALIGN - 1) & -ALIGN;
	D(bug("basic_jit_cache: DATA %p, %d bytes [data=%p, offs=%u]\n", ptr, size, data, data->offs));
	return ptr;
}

#endif //ENABLE_DYNGEN
