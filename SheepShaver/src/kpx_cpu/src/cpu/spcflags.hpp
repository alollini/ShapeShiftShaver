/*
 *  spcflags.hpp - CPU special flags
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

#ifndef SPCFLAGS_H
#define SPCFLAGS_H

/**
 *		Basic special flags
 **/

enum {
	SPCFLAG_CPU_EXEC_RETURN			= 1 << 0,	// Return from emulation loop
	SPCFLAG_CPU_TRIGGER_INTERRUPT	= 1 << 1,	// Trigger user interrupt
	SPCFLAG_CPU_HANDLE_INTERRUPT	= 1 << 2,	// Call user interrupt handler
	SPCFLAG_CPU_ENTER_MON			= 1 << 3,	// Enter cxmon
	SPCFLAG_JIT_EXEC_RETURN			= 1 << 4,	// Return from compiled code
	SPCFLAG_CPU_CRASH_STOP			= 1 << 5,	// A program ran into data: stop it at this block's end (r69)
};

/*
 *	Set by other threads (clock tick, network, sound: TriggerInterrupt) while
 *	the emulator thread sets and clears its own (EXEC_RETURN, interrupts).
 *	0.1.50: every change is one atomic read-modify-write, and every read a
 *	real load. Before, the spin lock was all there was, and it did nothing on
 *	arm64: a change could be undone by another thread's at the same moment (a
 *	lost or revived EXEC_RETURN ends the wrong loop: "main loop returned").
 *	The lock stays: the x86-64 JIT's precompiled ops take it. Same members,
 *	same size (the precompiled ops use fixed offsets into the registers).
 */
class basic_spcflags
{
	uint32 mask;
	spinlock_t lock;

public:

	basic_spcflags()
		{ init(); }

	void init()
		{ mask = 0; lock = SPIN_LOCK_UNLOCKED; }

	bool empty() const
		{ return (__atomic_load_n(&mask, __ATOMIC_RELAXED) == 0); }

	bool test(uint32 v) const
		{ return (__atomic_load_n(&mask, __ATOMIC_RELAXED) & v); }

	void init(uint32 v)
		{ spin_lock(&lock); __atomic_store_n(&mask, v, __ATOMIC_SEQ_CST); spin_unlock(&lock); }

	uint32 get() const
		{ return __atomic_load_n(&mask, __ATOMIC_RELAXED); }

	void set(uint32 v)
		{ spin_lock(&lock); __atomic_fetch_or(&mask, v, __ATOMIC_SEQ_CST); spin_unlock(&lock); }

	void clear(uint32 v)
		{ spin_lock(&lock); __atomic_fetch_and(&mask, ~v, __ATOMIC_SEQ_CST); spin_unlock(&lock); }
};

#endif /* SPCFLAGS_H */
