/*
 *  ppc-blockinfo.hpp - PowerPC basic block information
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

#ifndef PPC_BLOCKINFO_H
#define PPC_BLOCKINFO_H

#include "cpu/jit/jit-config.hpp"
#include "nvmemfun.hpp"
#include "basic-blockinfo.hpp"

class powerpc_cpu;

struct powerpc_block_info
	: public basic_block_info
{
	typedef nv_mem_fun1_t< void, powerpc_cpu, uint32 > execute_fn;

	struct decode_info
	{
		execute_fn		execute;
		uint32			opcode;
	};

#if PPC_DECODE_CACHE
	decode_info *		di;
#endif
#if PPC_ENABLE_JIT
	uint8 *				entry_point;
#if DYNGEN_DIRECT_BLOCK_CHAINING
	struct link_info {
		uint8 *			jmp_resolve_addr;				// Address of default code to resolve target addr
		uint8 *			jmp_addr;						// Address of target native branch offset to patch
		uint32			jmp_pc;							// Target jump addresses in emulated address space
	};
	static const uint32	INVALID_PC = 0xffffffff;		// An invalid PC address to mark jmp_pc[] as stale
	link_info			li[MAX_TARGETS];
#endif
#endif
	uintptr				min_pc, max_pc;

	void init(uintptr start_pc);
	bool intersect(uintptr start, uintptr end);
	bool jumps_to(uintptr pc) const;
	uintptr span() const;
	void invalidate();
};

inline void
powerpc_block_info::init(uintptr start_pc)
{
	basic_block_info::init(start_pc);
#if PPC_DECODE_CACHE
	di = NULL;
#endif
#if PPC_ENABLE_JIT
#if DYNGEN_DIRECT_BLOCK_CHAINING
	for (int i = 0; i < MAX_TARGETS; i++)
		li[i].jmp_pc = INVALID_PC;
#endif
#endif
}

// True if the block may jump straight into the block that starts at pc
// (direct chaining, patched at its first use): see block_cache::clear_pages.
inline bool
powerpc_block_info::jumps_to(uintptr pc) const
{
#if PPC_ENABLE_JIT && DYNGEN_DIRECT_BLOCK_CHAINING
	for (int i = 0; i < MAX_TARGETS; i++)
		if (li[i].jmp_pc == pc)
			return true;
#endif
	return false;
}

// Block size in bytes (min_pc/max_pc are first and last instruction).
inline uintptr
powerpc_block_info::span() const
{
	return (min_pc < max_pc ? max_pc - min_pc : min_pc - max_pc) + 4;
}

// True overlap of the block with [start, end). Testing only the two block
// ends missed a range strictly inside the block (code patched in the middle
// of a routine, then flushed with icbi or MakeDataExecutable): the old code
// kept running. Order-independent on purpose, cheap.
inline bool
powerpc_block_info::intersect(uintptr start, uintptr end)
{
	const uintptr lo = min_pc < max_pc ? min_pc : max_pc;
	const uintptr hi = min_pc < max_pc ? max_pc : min_pc;
	return lo < end && start < hi + 4;
}

#endif /* PPC_BLOCKINFO_H */
