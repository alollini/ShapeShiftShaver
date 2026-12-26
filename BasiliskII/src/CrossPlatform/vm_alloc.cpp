/*
 *  vm_alloc.cpp - Wrapper to various virtual memory allocation schemes
 *                 (supports mmap, vm_allocate or fallbacks to malloc)
 *
 *  Basilisk II (C) 1997-2008 Christian Bauer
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

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#ifdef HAVE_FCNTL_H
#include <fcntl.h>
#endif

#ifdef HAVE_WIN32_VM
#define WIN32_LEAN_AND_MEAN /* avoid including junk */
#include <windows.h>
#endif

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <assert.h>
#include "vm_alloc.h"

#if defined(__APPLE__) && defined(__MACH__)
#include <sys/utsname.h>
#endif

#ifdef HAVE_MACH_VM
#ifndef HAVE_MACH_TASK_SELF
#ifdef HAVE_TASK_SELF
#define mach_task_self task_self
#else
#error "No task_self(), you lose."
#endif
#endif
#endif

#ifdef HAVE_WIN32_VM
/* Windows is either ILP32 or LLP64 */
typedef UINT_PTR vm_uintptr_t;
#else
/* Other systems are sane as they are either ILP32 or LP64 */
typedef unsigned long vm_uintptr_t;
#endif

/* We want MAP_32BIT, if available, for SheepShaver and BasiliskII
   because the emulated target is 32-bit and this helps to allocate
   memory so that branches could be resolved more easily (32-bit
   displacement to code in .text), on AMD64 for example.  */
#if defined(__hpux)
#define MAP_32BIT MAP_ADDR32
#endif
#ifndef MAP_32BIT
#define MAP_32BIT 0
#endif
#if defined(__FreeBSD__) || defined(__NetBSD__)
#define FORCE_MAP_32BIT MAP_FIXED
#else
#define FORCE_MAP_32BIT MAP_32BIT
#endif
#ifndef MAP_ANON
#define MAP_ANON 0
#endif
#ifndef MAP_ANONYMOUS
#define MAP_ANONYMOUS 0
#endif
#ifdef MEM_BULK
#define MAP_EXTRA_FLAGS 0
#else
#define MAP_EXTRA_FLAGS (MAP_32BIT)
#endif
#ifdef HAVE_MMAP_VM
#if (defined(__linux__) && defined(__i386__)) || defined(__sun__) || defined(__FreeBSD__) || defined(__NetBSD__) || HAVE_LINKER_SCRIPT
/* Force a reasonable address below 0x80000000 on x86 so that we
   don't get addresses above when the program is run on AMD64.
   NOTE: this is empirically determined on Linux/x86.  */
#define MAP_BASE	0x10000000
#else
#define MAP_BASE	0x00000000
#endif
static char * next_address = (char *)MAP_BASE;
#ifdef HAVE_MMAP_ANON
#define map_flags	(MAP_ANON | MAP_EXTRA_FLAGS)
#define zero_fd		-1
#else
#ifdef HAVE_MMAP_ANONYMOUS
#define map_flags	(MAP_ANONYMOUS | MAP_EXTRA_FLAGS)
#define zero_fd		-1
#else
#define map_flags	(MAP_EXTRA_FLAGS)
static int zero_fd	= -1;
#endif
#endif
#endif

#if SSS_COMMON_ENGINE
/* The second view (vm_alloc.h). Linux: the same pages mapped twice, which
   takes a shared mapping (mremap with an old size of 0); macOS: mach_vm_remap;
   Windows: a "section" with two views.  */
uintptr_t vm_mirror;
enum { MIRROR_NONE, MIRROR_RW };
#ifdef HAVE_MACH_VM
#include <mach/mach_vm.h>
static bool mirror_fill(vm_uintptr_t at, size_t size, int what, bool fixed = true)
{
	mach_vm_address_t a = at;
	if (mach_vm_allocate(mach_task_self(), &a, size, fixed ? VM_FLAGS_FIXED | VM_FLAGS_OVERWRITE : VM_FLAGS_FIXED) != KERN_SUCCESS)
		return false;
	return mach_vm_protect(mach_task_self(), a, size, FALSE, what == MIRROR_RW ? VM_PROT_READ | VM_PROT_WRITE : VM_PROT_NONE) == KERN_SUCCESS;
}
#elif defined(HAVE_WIN32_VM)
/* The 4 GB are held by reservations, cut where a view goes; all by 64 KB */
static struct mirror_area_t { vm_uintptr_t addr; size_t size; HANDLE section; } mirror_area[32];

static bool mirror_hold(vm_uintptr_t at, vm_uintptr_t end)
{
	return at >= end || VirtualAlloc((LPVOID)at, end - at, MEM_RESERVE, PAGE_NOACCESS) != NULL;
}

static bool mirror_cut(vm_uintptr_t at, size_t size)
{
	const vm_uintptr_t end = at + size;
	for (vm_uintptr_t a = at, to; a < end; a = to) {
		MEMORY_BASIC_INFORMATION mi;
		if (!VirtualQuery((LPCVOID)a, &mi, sizeof(mi)) || mi.State != MEM_RESERVE)
			return false;
		const vm_uintptr_t from = (vm_uintptr_t)mi.AllocationBase;
		to = (vm_uintptr_t)mi.BaseAddress + mi.RegionSize;
		if (!VirtualFree(mi.AllocationBase, 0, MEM_RELEASE) || !mirror_hold(from, at) || !mirror_hold(end, to))
			return false;
	}
	return true;
}

static bool mirror_fill(vm_uintptr_t at, size_t size, int what, bool fixed = true)
{
	if (!fixed)
		return mirror_hold(at, at + size);
	if (what == MIRROR_RW)
		return mirror_cut(at, size) && VirtualAlloc((LPVOID)at, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE) != NULL;
	return UnmapViewOfFile((LPCVOID)at) && mirror_hold(at, at + ((size + 0xffff) & ~(size_t)0xffff));
}
#else
static bool mirror_fill(vm_uintptr_t at, size_t size, int what, bool fixed = true)
{
	void *p = mmap((void *)at, size, what == MIRROR_RW ? PROT_READ | PROT_WRITE : PROT_NONE,
				   MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | (fixed ? MAP_FIXED : 0), -1, 0);
	if (p != MAP_FAILED && p != (void *)at)
		munmap(p, size);
	return p == (void *)at;
}
#endif

bool vm_mirror_init(void)
{
	vm_uintptr_t base = 0x1000000000;
	for (; !mirror_fill(base, ((size_t)1 << 32) + 0x20000, MIRROR_NONE, false); base += (vm_uintptr_t)1 << 33)
		if (base >> 40)						/* (128 KB more: what runs past the end) */
			return false;
	/* The engine's exceptions come here, a place without memory in our Macs (common_engine.c) */
	if (!mirror_fill(base + 0xfff00000, 0x10000, MIRROR_RW))
		return false;
	vm_mirror = base;
	return true;
}

static int mirror_map(vm_uintptr_t mac, void *addr, size_t size)
{
#ifdef HAVE_WIN32_VM
	vm_uintptr_t at = (vm_uintptr_t)addr;
	const vm_uintptr_t low = at & 0xffff;
	if ((mac & 0xffff) != low)
		return -1;
	at -= low, mac -= low, size = (size + low + 0xffff) & ~(size_t)0xffff;
	for (const mirror_area_t &m : mirror_area)
		if (m.section && at >= m.addr && at + size <= m.addr + m.size)
			return mirror_cut(vm_mirror + mac, size)
				&& MapViewOfFileEx(m.section, FILE_MAP_WRITE, 0, (DWORD)(at - m.addr), size, (LPVOID)(vm_mirror + mac)) ? 0 : -1;
	return -1;
#else
	size = (size + 4095) & ~(size_t)4095;
#ifdef HAVE_MACH_VM
	mach_vm_address_t a = vm_mirror + mac;
	vm_prot_t cur, max;
	return mach_vm_remap(mach_task_self(), &a, size, 0, VM_FLAGS_FIXED | VM_FLAGS_OVERWRITE, mach_task_self(),
						 (mach_vm_address_t)addr, FALSE, &cur, &max, VM_INHERIT_DEFAULT) == KERN_SUCCESS ? 0 : -1;
#else
	return mremap(addr, 0, size, MREMAP_MAYMOVE | MREMAP_FIXED, (void *)(vm_mirror + mac)) == MAP_FAILED ? -1 : 0;
#endif
#endif
}

int vm_mirror_at(uintptr_t mac, void *addr, size_t size)
{
	if (mirror_map(mac, addr, size) != 0)
		return -1;
	volatile char *a = (char *)addr, *b = (char *)(vm_mirror + mac);	/* the same memory, really? */
	const char was = *a;
	*a = was ^ 0x5a;
	const bool same = *b == (char)(was ^ 0x5a);
	*b = was;
	return same && *a == was ? 0 : -1;
}

bool vm_mirror_blank(uintptr_t mac)
{
#ifdef HAVE_WIN32_VM
	const size_t size = 0x10000;
#else
	const size_t size = 4096;
#endif
	const vm_uintptr_t at = vm_mirror + (mac & ~(uintptr_t)(size - 1));
	return mirror_fill(at, size, MIRROR_RW) && vm_protect((void *)at, size, VM_PAGE_READ) == 0;
}

static inline bool mirrored(void *addr)
{
	return vm_mirror && ((vm_uintptr_t)addr >> 32) == 0;
}
#endif

/* Translate generic VM map flags to host values.  */

#ifdef HAVE_MMAP_VM
static int translate_map_flags(int vm_flags)
{
	int flags = 0;
#if SSS_COMMON_ENGINE
	if (vm_mirror)
		vm_flags ^= VM_MAP_PRIVATE | VM_MAP_SHARED;		/* (private: every caller's) */
#endif
	if (vm_flags & VM_MAP_SHARED)
		flags |= MAP_SHARED;
	if (vm_flags & VM_MAP_PRIVATE)
		flags |= MAP_PRIVATE;
	if (vm_flags & VM_MAP_FIXED)
		flags |= MAP_FIXED;
	if (vm_flags & VM_MAP_32BIT)
		flags |= FORCE_MAP_32BIT;
	return flags;
}
#endif

/* Align ADDR and SIZE to 64K boundaries.  */

#ifdef HAVE_WIN32_VM
static inline LPVOID align_addr_segment(LPVOID addr)
{
	return LPVOID(vm_uintptr_t(addr) & ~vm_uintptr_t(0xFFFF));
}

static inline DWORD align_size_segment(LPVOID addr, DWORD size)
{
	return size + ((vm_uintptr_t)addr - (vm_uintptr_t)align_addr_segment(addr));
}
#endif

#ifdef HAVE_WIN32_VM
/* SIZE bytes at A exactly, or NULL */
static LPVOID win32_acquire_at(vm_uintptr_t a, size_t size, int alloc_type)
{
#if SSS_COMMON_ENGINE
	if (vm_mirror) {
		mirror_area_t *m = mirror_area;
		while (m->section)
			if (++m == mirror_area + sizeof(mirror_area) / sizeof(mirror_area[0]))
				return NULL;
		size = (size + 0xffff) & ~(size_t)0xffff;
		HANDLE section = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, (DWORD)size, NULL);
		if (!section)
			return NULL;
		LPVOID p = MapViewOfFileEx(section, FILE_MAP_WRITE, 0, 0, size, (LPVOID)a);
		if (!p) {
			CloseHandle(section);
			return NULL;
		}
		m->addr = a, m->size = size, m->section = section;
		return p;
	}
#endif
	return VirtualAlloc((LPVOID)a, size, alloc_type, PAGE_EXECUTE_READWRITE);
}
#endif

#if defined(HAVE_WIN32_VM) && !defined(MEM_BULK)
/* 64-bit Windows: the first free place from A up to LIMIT, in 64 KB units
   (Windows' allocation granularity). VirtualAlloc(NULL) takes any hole.
   SheepShaver (0.1.64): Mac address = host address, so every area Mac OS sees,
   and the JIT's code, goes below 2 GB (MAP_32BIT does it on Linux).
   Basilisk II (r79): Mac address = distance from the Mac's RAM, so what lies
   below the RAM is out of reach: the screen was there now and then, a black
   window.  */
static LPVOID win32_acquire_from(vm_uintptr_t a, vm_uintptr_t limit, size_t size, int alloc_type)
{
	size = (size + 0xffff) & ~(size_t)0xffff;
	MEMORY_BASIC_INFORMATION mi;
	while (a + size <= limit && VirtualQuery((LPCVOID)a, &mi, sizeof(mi))) {
		vm_uintptr_t end = (vm_uintptr_t)mi.BaseAddress + mi.RegionSize;
		if (mi.State == MEM_FREE && a + size <= end) {
			LPVOID p = win32_acquire_at(a, size, alloc_type);
			if (p)
				return p;
			end = a + 0x100000;		// Wine calls "free" what Linux holds: 1 MB further
		}
		a = (end + 0xffff) & ~(vm_uintptr_t)0xffff;		// next region, 64 KB aligned
	}
	return NULL;
}
#endif

#if defined(__HAIKU__) && defined(__LP64__)
#define HAVE_HAIKU_LOW_AREAS 1
#include <OS.h>
/* Haiku puts a mapping anywhere in its 47-bit space, whatever the hint. What
   Mac OS sees and the JIT's code go below 2 GB (MAP_32BIT does it on Linux):
   the first free place, asked for exactly (an occupied one is refused).  */
static void *haiku_acquire_low(size_t size)
{
	static addr_t next = 0x10000000;
	size = (size + B_PAGE_SIZE - 1) & ~(size_t)(B_PAGE_SIZE - 1);
	for (addr_t a = next; a + size <= 0x7fff0000; a += 0x100000) {
		void *p = (void *)a;
		if (create_area("Mac memory", &p, B_EXACT_ADDRESS, size, B_NO_LOCK, B_READ_AREA | B_WRITE_AREA) >= 0) {
			next = a + size;
			return p;
		}
	}
	errno = ENOMEM;
	return NULL;
}
#endif

/* Translate generic VM prot flags to host values.  */

#ifdef HAVE_WIN32_VM
static int translate_prot_flags(int prot_flags)
{
	int prot = PAGE_READWRITE;
	if (prot_flags == (VM_PAGE_EXECUTE | VM_PAGE_READ | VM_PAGE_WRITE))
		prot = PAGE_EXECUTE_READWRITE;
	else if (prot_flags == (VM_PAGE_EXECUTE | VM_PAGE_READ))
		prot = PAGE_EXECUTE_READ;
	else if (prot_flags == (VM_PAGE_READ | VM_PAGE_WRITE))
		prot = PAGE_READWRITE;
	else if (prot_flags == VM_PAGE_READ)
		prot = PAGE_READONLY;
	else if (prot_flags == 0)
		prot = PAGE_NOACCESS;
	return prot;
}
#endif

/* Translate Mach return codes to POSIX errno values. */
#ifdef HAVE_MACH_VM
static int vm_error(kern_return_t ret_code)
{
	switch (ret_code) {
		case KERN_SUCCESS:
			return 0;
		case KERN_INVALID_ADDRESS:
		case KERN_NO_SPACE:
			return ENOMEM;
		case KERN_PROTECTION_FAILURE:
			return EACCES;
		default:
			return EINVAL;
	}
}
#endif

#ifdef MEM_BULK
vm_uintptr_t VMBaseDiff;
static const int ALLOC_UNIT = 0x10000;
static vm_uintptr_t mapAddr;
static void *vm_acquire_internal(size_t size, int options);
static int vm_acquire_fixed_internal(void *addr, size_t size, int options);
#endif

/* Initialize the VM system. Returns 0 if successful, -1 for errors.  */

int vm_init(void)
{
#ifdef HAVE_MMAP_VM
#ifndef zero_fd
	zero_fd = open("/dev/zero", O_RDWR);
	if (zero_fd < 0)
		return -1;
#endif
#endif

// On 10.4 and earlier, reset CrashReporter's task signal handler to
// avoid having it show up for signals that get handled.
#if defined(__APPLE__) && defined(__MACH__)
	struct utsname info;

	if (!uname(&info) && atoi(info.release) <= 8) {
		task_set_exception_ports(mach_task_self(),
			EXC_MASK_BAD_ACCESS | EXC_MASK_ARITHMETIC,
			MACH_PORT_NULL,
			EXCEPTION_STATE_IDENTITY,
			MACHINE_THREAD_STATE);
	}
#endif

#ifdef MEM_BULK
	// Mac addresses 0 to the end of the 68k DR emulator's cache (0x69000000 +
	// 512 KB), so the DR runs on Windows too (0.1.49; was 0x60000000)
	VMBaseDiff = (vm_uintptr_t)vm_acquire_internal(0x69080000, VM_MAP_DEFAULT);
	mapAddr = 0;
#endif
	return 0;
}

/* Deallocate all internal data used to wrap virtual memory allocators.  */

void vm_exit(void)
{
#ifdef HAVE_MMAP_VM
#ifndef zero_fd
	if (zero_fd != -1) {
		close(zero_fd);
		zero_fd = -1;
	}
#endif
#endif
}

static void *reserved_buf;
static const size_t RESERVED_SIZE = 80 * 1024 * 1024; // for 6K Retina

void *vm_acquire_reserved(size_t size) {
	assert(reserved_buf && size <= RESERVED_SIZE);
	return reserved_buf;
}

int vm_init_reserved(void *hostAddress) {
    int result = vm_acquire_fixed(hostAddress, RESERVED_SIZE);
    if (result >= 0)
        reserved_buf = hostAddress;
    return result;
}

/* Allocate zero-filled memory of SIZE bytes. The mapping is private
   and default protection bits are read / write. The return value
   is the actual mapping address chosen or VM_MAP_FAILED for errors.  */

static void *vm_acquire_internal(size_t size, int options)
{
	void * addr;
	
	errno = 0;

	// VM_MAP_FIXED are to be used with vm_acquire_fixed() only
	if (options & VM_MAP_FIXED)
		return VM_MAP_FAILED;

#ifndef HAVE_VM_WRITE_WATCH
	if (options & VM_MAP_WRITE_WATCH)
		return VM_MAP_FAILED;
#endif

#if defined(HAVE_MACH_VM)
	// vm_allocate() returns a zero-filled memory region
	kern_return_t ret_code = vm_allocate(mach_task_self(), (vm_address_t *)&addr, reserved_buf ? size : size + RESERVED_SIZE, TRUE);
	if (ret_code != KERN_SUCCESS) {
		errno = vm_error(ret_code);
		return VM_MAP_FAILED;
	}
	if (!reserved_buf)
		reserved_buf = (char *)addr + size;
#elif defined(HAVE_HAIKU_LOW_AREAS)
	if ((addr = haiku_acquire_low(size)) == NULL)
		return VM_MAP_FAILED;
#elif defined(HAVE_MMAP_VM)
	int fd = zero_fd;
	int the_map_flags = translate_map_flags(options) | map_flags;
#ifdef __aarch64__
	if ((addr = mmap((caddr_t)next_address, reserved_buf ? size : size + RESERVED_SIZE, VM_PAGE_DEFAULT, the_map_flags, fd, 0)) == (void *)MAP_FAILED)
		return VM_MAP_FAILED;
	if (!reserved_buf)
		reserved_buf = (char *)addr + size;
#else
	if ((addr = mmap((caddr_t)next_address, size, VM_PAGE_DEFAULT, the_map_flags, fd, 0)) == (void *)MAP_FAILED)
		return VM_MAP_FAILED;
#endif
#if USE_JIT
	// Sanity checks for 64-bit platforms
	if (sizeof(void *) == 8 && (options & VM_MAP_32BIT) && !((char *)addr <= (char *)0xffffffff))
		return VM_MAP_FAILED;
#endif
	next_address = (char *)addr + size;
#elif defined(HAVE_WIN32_VM)
	int alloc_type = MEM_RESERVE | MEM_COMMIT;
	if (options & VM_MAP_WRITE_WATCH)
	  alloc_type |= MEM_WRITE_WATCH;

#if defined(SSS_NOZERO)
	addr = win32_acquire_from(0x10000000, 0x7fff0000, size, alloc_type);
#elif defined(MEM_BULK)
	addr = VirtualAlloc(NULL, size, alloc_type, PAGE_EXECUTE_READWRITE);
#else
	static vm_uintptr_t first = 0;		// the Mac's RAM: all the rest above it, within 4 GB
	if (first && sizeof(void *) == 8)
		addr = win32_acquire_from(first, first + 0xffffffff, size, alloc_type);
	else
		addr = VirtualAlloc(NULL, size, alloc_type, PAGE_EXECUTE_READWRITE);
	if (!first)
		first = (vm_uintptr_t)addr;
#endif
	if (addr == NULL)
		return VM_MAP_FAILED;
#else
	if ((addr = calloc(size, 1)) == 0)
		return VM_MAP_FAILED;
	
	// Omit changes for protections because they are not supported in this mode
	return addr;
#endif

	// Explicitly protect the newly mapped region here because on some systems,
	// say MacOS X, mmap() doesn't honour the requested protection flags.
	if (vm_protect(addr, size, VM_PAGE_DEFAULT) != 0)
		return VM_MAP_FAILED;
#if SSS_COMMON_ENGINE
#ifdef HAVE_MACH_VM
	if (reserved_buf == (char *)addr + size)			/* just taken with it */
		size += RESERVED_SIZE;
#endif
	if (mirrored(addr) && vm_mirror_at((vm_uintptr_t)addr, addr, size) != 0)
		return VM_MAP_FAILED;
#endif
	
	//fprintf(stderr, "vm_acquire_internal: %lx\n", (vm_uintptr_t)addr);
	return addr;
}

/* Allocate zero-filled memory at exactly ADDR (which must be page-aligned).
   Returns 0 if successful, -1 on errors.  */

static int vm_acquire_fixed_internal(void * addr, size_t size, int options)
{
	errno = 0;
	
	// Fixed mappings are required to be private
	if (options & VM_MAP_SHARED)
		return -1;

#ifndef HAVE_VM_WRITE_WATCH
	if (options & VM_MAP_WRITE_WATCH)
		return -1;
#endif

#if defined(HAVE_MACH_VM)
	// vm_allocate() returns a zero-filled memory region
	kern_return_t ret_code = vm_allocate(mach_task_self(), (vm_address_t *)&addr, size, 0);
	if (ret_code != KERN_SUCCESS) {
		errno = vm_error(ret_code);
		return -1;
	}
#elif defined(HAVE_MMAP_VM)
	int fd = zero_fd;
	int the_map_flags = translate_map_flags(options) | map_flags | MAP_FIXED;

	if (mmap((caddr_t)addr, size, VM_PAGE_DEFAULT, the_map_flags, fd, 0) == (void *)MAP_FAILED)
		return -1;
#elif defined(HAVE_WIN32_VM)
	// Windows cannot allocate Low Memory
	if (addr == NULL)
		return -1;

	int alloc_type = MEM_RESERVE | MEM_COMMIT;
	if (options & VM_MAP_WRITE_WATCH)
	  alloc_type |= MEM_WRITE_WATCH;

	// Allocate a possibly offset region to align on 64K boundaries
	LPVOID req_addr = align_addr_segment(addr);
	DWORD  req_size = align_size_segment(addr, size);
	LPVOID ret_addr = win32_acquire_at((vm_uintptr_t)req_addr, req_size, alloc_type);
	if (ret_addr != req_addr)
		return -1;
#else
	// Unsupported
	return -1;
#endif

	// Explicitly protect the newly mapped region here because on some systems,
	// say MacOS X, mmap() doesn't honour the requested protection flags.
	if (vm_protect(addr, size, VM_PAGE_DEFAULT) != 0)
		return -1;
#if SSS_COMMON_ENGINE
	if (mirrored(addr))
		return vm_mirror_at((vm_uintptr_t)addr, addr, size);
#endif

	return 0;
}

void *vm_acquire(size_t size, int options) {
#ifdef MEM_BULK
	//fprintf(stderr, "vm_acquire:       addr=%08lx size=%08lx\n", mapAddr, size);
	void *addr = (void *)(mapAddr + VMBaseDiff);
	mapAddr += (size + ALLOC_UNIT - 1) / ALLOC_UNIT * ALLOC_UNIT;
	if (vm_protect(addr, size, VM_PAGE_DEFAULT) != 0)
		return VM_MAP_FAILED;
	return addr;
#else
	return vm_acquire_internal(size, options);
#endif
}

int vm_acquire_fixed(void *addr, size_t size, int options) {
#ifdef MEM_BULK
	vm_uintptr_t addr_mac = (vm_uintptr_t)addr - VMBaseDiff;
	//fprintf(stderr, "vm_acquire_fixed: addr=%08lx size=%08lx\n", addr_mac, size);
	assert(addr_mac >= mapAddr);
	mapAddr = addr_mac + (size + ALLOC_UNIT - 1) / ALLOC_UNIT * ALLOC_UNIT;
	if (vm_protect(addr, size, VM_PAGE_DEFAULT) != 0)
		return -1;
	return 0; // success
#else
	return vm_acquire_fixed_internal(addr, size, options);
#endif
}

/* Deallocate any mapping for the region starting at ADDR and extending
   LEN bytes. Returns 0 if successful, -1 on errors.  */

int vm_release(void * addr, size_t size)
{
	// Safety check: don't try to release memory that was not allocated
	if (addr == VM_MAP_FAILED)
		return 0;

#if SSS_COMMON_ENGINE
	if (mirrored(addr))
		mirror_fill(vm_mirror + (vm_uintptr_t)addr, size, MIRROR_NONE);
#endif
#ifdef HAVE_MACH_VM
	if (vm_deallocate(mach_task_self(), (vm_address_t)addr, size) != KERN_SUCCESS)
		return -1;
#else
#ifdef HAVE_MMAP_VM
	if (munmap((caddr_t)addr, size) != 0)
		return -1;
#else
#ifdef HAVE_WIN32_VM
#if SSS_COMMON_ENGINE
	for (mirror_area_t &m : mirror_area)
		if (m.section && m.addr == (vm_uintptr_t)align_addr_segment(addr)) {
			CloseHandle(m.section);
			m.section = NULL;
			return UnmapViewOfFile((LPCVOID)m.addr) ? 0 : -1;
		}
#endif
	if (VirtualFree(align_addr_segment(addr), 0, MEM_RELEASE) == 0)
		return -1;
#else
	free(addr);
#endif
#endif
#endif
	
	return 0;
}

/* Change the memory protection of the region starting at ADDR and
   extending LEN bytes to PROT. Returns 0 if successful, -1 for errors.  */

int vm_protect(void * addr, size_t size, int prot)
{
#ifdef HAVE_MACH_VM
	int ret_code = vm_protect(mach_task_self(), (vm_address_t)addr, size, 0, prot);
#if SSS_COMMON_ENGINE
	if (ret_code == KERN_SUCCESS && mirrored(addr))
		vm_protect(mach_task_self(), (vm_address_t)(vm_mirror + (vm_uintptr_t)addr), size, 0, prot);
#endif
	return ret_code == KERN_SUCCESS ? 0 : -1;
#else
#ifdef HAVE_MMAP_VM
	int ret_code = mprotect((caddr_t)addr, size, prot);
#if SSS_COMMON_ENGINE
	if (ret_code == 0 && mirrored(addr))
		mprotect((caddr_t)(vm_mirror + (vm_uintptr_t)addr), size, prot);
#endif
	return ret_code == 0 ? 0 : -1;
#else
#ifdef HAVE_WIN32_VM
	DWORD old_prot;
	int ret_code = VirtualProtect(addr, size, translate_prot_flags(prot), &old_prot);
#if SSS_COMMON_ENGINE
	if (ret_code != 0 && mirrored(addr))
		VirtualProtect((LPVOID)(vm_mirror + (vm_uintptr_t)addr), size, translate_prot_flags(prot), &old_prot);
#endif
	return ret_code != 0 ? 0 : -1;
#else
	// Unsupported
	return -1;
#endif
#endif
#endif
}

/* Return the addresses of the pages that got modified in the
   specified range [ ADDR, ADDR + SIZE [ since the last reset of the watch
   bits. Returns 0 if successful, -1 for errors.  */

int vm_get_write_watch(void * addr, size_t size,
					   void ** pages, unsigned int * n_pages,
					   int options)
{
#ifdef HAVE_VM_WRITE_WATCH
#ifdef HAVE_WIN32_VM
	DWORD flags = 0;
	if (options & VM_WRITE_WATCH_RESET)
		flags |= WRITE_WATCH_FLAG_RESET;

	ULONG page_size;
	ULONG_PTR count = *n_pages;
	int ret_code = GetWriteWatch(flags, addr, size, pages, &count, &page_size);
	if (ret_code != 0)
		return -1;

	*n_pages = count;
	return 0;
#endif
#endif
	// Unsupported
	return -1;
}

/* Reset the write-tracking state for the specified range [ ADDR, ADDR
   + SIZE [. Returns 0 if successful, -1 for errors.  */

int vm_reset_write_watch(void * addr, size_t size)
{
#ifdef HAVE_VM_WRITE_WATCH
#ifdef HAVE_WIN32_VM
	int ret_code = ResetWriteWatch(addr, size);
	return ret_code == 0 ? 0 : -1;
#endif
#endif
	// Unsupported
	return -1;
}

/* Returns the size of a page.  */

int vm_get_page_size(void)
{
#ifdef HAVE_WIN32_VM
	static vm_uintptr_t page_size = 0;
	if (page_size == 0) {
		SYSTEM_INFO si;
		GetSystemInfo(&si);
		page_size = si.dwAllocationGranularity;
	}
	return page_size;
#else
	return getpagesize();
#endif
}

#ifdef CONFIGURE_TEST_VM_WRITE_WATCH
int main(void)
{
	int i, j;

	vm_init();

	vm_uintptr_t page_size = vm_get_page_size();
	
	char *area;
	const int n_pages = 7;
	const int area_size = n_pages * page_size;
	const int map_options = VM_MAP_DEFAULT | VM_MAP_WRITE_WATCH;
	if ((area = (char *)vm_acquire(area_size, map_options)) == VM_MAP_FAILED)
		return 1;

	unsigned int n_modified_pages_expected = 0;
	static const int touch_page[n_pages] = { 0, 1, 1, 0, 1, 0, 1 };
	for (i = 0; i < n_pages; i++) {
		if (touch_page[i]) {
			area[i * page_size] = 1;
			++n_modified_pages_expected;
		}
	}

	char *modified_pages[n_pages];
	unsigned int n_modified_pages = n_pages;
	if (vm_get_write_watch(area, area_size, (void **)modified_pages, &n_modified_pages) < 0)
		return 2;
	if (n_modified_pages != n_modified_pages_expected)
		return 3;
	for (i = 0, j = 0; i < n_pages; i++) {
		char v = area[i * page_size];
		if ((touch_page[i] && !v) || (!touch_page[i] && v))
			return 4;
		if (!touch_page[i])
			continue;
		if (modified_pages[j] != (area + i * page_size))
			return 5;
		++j;
	}

	vm_release(area, area_size);
	return 0;
}
#endif

#ifdef CONFIGURE_TEST_VM_MAP
#include <stdlib.h>
#include <signal.h>

static void fault_handler(int sig)
{
	exit(1);
}

/* Tests covered here:
   - TEST_VM_PROT_* program slices actually succeeds when a crash occurs
   - TEST_VM_MAP_ANON* program slices succeeds when it could be compiled
*/
int main(void)
{
	vm_init();

	signal(SIGSEGV, fault_handler);
#ifdef SIGBUS
	signal(SIGBUS,  fault_handler);
#endif
	
#define page_align(address) ((char *)((vm_uintptr_t)(address) & -page_size))
	vm_uintptr_t page_size = vm_get_page_size();
	
	const int area_size = 6 * page_size;
	volatile char * area = (volatile char *) vm_acquire(area_size);
	volatile char * fault_address = area + (page_size * 7) / 2;

#if defined(TEST_VM_MMAP_ANON) || defined(TEST_VM_MMAP_ANONYMOUS)
	if (area == VM_MAP_FAILED)
		return 1;

	if (vm_release((char *)area, area_size) < 0)
		return 1;
	
	return 0;
#endif

#if defined(TEST_VM_PROT_NONE_READ) || defined(TEST_VM_PROT_NONE_WRITE)
	if (area == VM_MAP_FAILED)
		return 0;
	
	if (vm_protect(page_align(fault_address), page_size, VM_PAGE_NOACCESS) < 0)
		return 0;
#endif

#if defined(TEST_VM_PROT_RDWR_WRITE)
	if (area == VM_MAP_FAILED)
		return 1;
	
	if (vm_protect(page_align(fault_address), page_size, VM_PAGE_READ) < 0)
		return 1;
	
	if (vm_protect(page_align(fault_address), page_size, VM_PAGE_READ | VM_PAGE_WRITE) < 0)
		return 1;
#endif

#if defined(TEST_VM_PROT_READ_WRITE)
	if (vm_protect(page_align(fault_address), page_size, VM_PAGE_READ) < 0)
		return 0;
#endif

#if defined(TEST_VM_PROT_NONE_READ)
	// this should cause a core dump
	char foo = *fault_address;
	return 0;
#endif

#if defined(TEST_VM_PROT_NONE_WRITE) || defined(TEST_VM_PROT_READ_WRITE)
	// this should cause a core dump
	*fault_address = 'z';
	return 0;
#endif

#if defined(TEST_VM_PROT_RDWR_WRITE)
	// this should not cause a core dump
	*fault_address = 'z';
	return 0;
#endif
}
#endif
