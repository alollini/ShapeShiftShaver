/*
 *  emul_op.cpp - 68k opcodes for ROM patches
 *
 *  SheepShaver (C) 1997-2008 Christian Bauer and Marc Hellwig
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

#include <stdio.h>

#include "sysdeps.h"
#include "main.h"
#include "version.h"
#include "prefs.h"
#include "cpu_emulation.h"
#include "xlowmem.h"
#include "xpram.h"
#include "timer.h"
#include "adb.h"
#include "sony.h"
#include "disk.h"
#include "sys.h"
#include "cdrom.h"
#include "scsi.h"
#include "video.h"
#include "audio.h"
#include "ether.h"
#include "serial.h"
#include "clip.h"
#include "extfs.h"
#include "macos_util.h"
#include "rom_patches.h"
#include "rsrc_patches.h"
#include "name_registry.h"
#include "user_strings.h"
#include "emul_op.h"
#include "thunks.h"

#define DEBUG 0
#include "debug.h"

extern bool tick_inhibit;

void PlayStartupSound();

// TVector of MakeExecutable
static uint32 MakeExecutableTvec;

// 60 Hz ticks (see main.h); a lost tick is a Mac OS clock tick (Ticks) that never comes
volatile uint32 TickStats[6];
volatile uint32 TicksOwed;
// Longest time between two ticks Mac OS took, after start-up (0.1.57): Mac OS
// in a long interrupt, or the emulator thread stopped by the host. GaiaVoyage
// saw one frame of 638 ms during which TickCount moved only 67 ms (M4, 0.1.56).
// Pauses we make ourselves (settings window, message boxes) are left out.
uint64 tick_gap_max_us, tick_gap_end_us;
uint32 tick_gaps_long;						// longer than 200 ms
static uint64 tick_taken_us;
void HostPauseEnded(void)					// ... and end here (r80: the first tick after one counted it whole)
{
	extern bool tm_after_pause;				// timer.cpp
	tick_taken_us = 0;
	tm_after_pause = true;
}


/*
 *  Execute EMUL_OP opcode (called by 68k emulator)
 */

// idle_wait, seen as idle by the profiler (kpx_cpu/sheepshaver_glue.cpp)
// r75: time slept and napped, for the profile's TCP turns (ether.cpp): how
// much of Mac OS's turn in a copy it spent asleep here
uint64 idle_slept_us = 0, idle_napped_us = 0;
#if EMULATED_PPC
extern volatile int prof_where;				// 1: SheepShaver routine, 2: idle
static void prof_idle_wait(void) { const uint64 t = GetTicks_usec(); prof_where = 2; idle_wait(); prof_where = 1; idle_slept_us += GetTicks_usec() - t; }
static void prof_idle_nap(uint32 us) { const uint64 t = GetTicks_usec(); prof_where = 2; idle_wait_us(us); prof_where = 1; idle_napped_us += GetTicks_usec() - t; }
#else
static void prof_idle_wait(void) { const uint64 t = GetTicks_usec(); idle_wait(); idle_slept_us += GetTicks_usec() - t; }
static void prof_idle_nap(uint32 us) { const uint64 t = GetTicks_usec(); idle_wait_us(us); idle_napped_us += GetTicks_usec() - t; }
#endif

// Idle (pref "idlewait", "Allow Emulated CPU to Idle"): Mac OS calls
// SynchIdleTime when no program wants the processor; we sleep there until
// the next interrupt (often the next 1/60 s tick) to spare the host CPU.
// But a program that keeps working and only yields between steps lost up to
// 1/60 s at every step (Omnis 7 label pages, 0.1.6: a third of the job
// asleep; "idlewait false" was much faster). So sleep only once the Mac has
// done nothing but idle for 50 ms in a row (idle calls less than 2 ms
// apart); any real work in between starts the count again. Mac OS clocks
// follow the host clock either way: 1 s stays 1 s, sleeping or not.
// The 2 ms count from the END of the previous SynchIdleTime (IDLE_TIME_END,
// NewWorld ROMs, rom_patches.cpp): its own wait (_A0DD) and the interrupt
// taken just after our sleep are not work. 0.1.8 counted from our return:
// once _A0DD waited a tick, every gap looked like work and the Mac never slept
// again (0.1.9, M4: 4 minutes at 100 % while idle).
//
// Naps (0.1.57, setting "idlenaps", default true): those 50 ms of fast idle
// calls after each piece of work cost the host a lot, because Mac OS does a
// little work a few times a second even at rest (menu bar clock, Finder,
// Open Transport): Alex's M4, desktop at rest, 3 such pieces a second, each
// followed by 50 ms at full speed = emulator thread 16 % of a core (Mac Pro
// 0.1.14 while Mac OS polled: 80-90 %). Now only the first 2 ms after work
// are fully awake (a program that yields between its steps gets the
// processor back at once, which was the point); then short naps that any
// interrupt ends (a tick, a key, the mouse, a packet, a timer, sound) and
// that grow with the time Mac OS has already spent idle (0.1 ms, 0.2, 0.4,
// 0.8, then 1 ms each); after 50 ms idle, sleep until the next interrupt as
// before. A nap can only delay work that no interrupt announces (a program
// timing a short wait with Microseconds), and by 1 ms at most.
static uint64 idle_done_us;					// previous SynchIdleTime ended
static uint64 idle_since_us;				// start of the current idle stretch
static const uint64 IDLE_BUSY_US = 2000;	// more time than this between calls: work
static const uint64 IDLE_SETTLE_US = 50000;	// idle this long before sleeping
static const uint64 IDLE_AWAKE_US = 2000;	// fully awake this long after work (naps on)
static const uint64 IDLE_NAP_MIN_US = 100;	// shortest nap
static const uint64 IDLE_NAP_MAX_US = 1000;	// longest nap
static int idle_naps_on = -1;				// setting "idlenaps", read at the first idle call
// An event that stays first in the queue while Mac OS keeps idling is not
// wanted now (masked by the program): after 100 ms it no longer keeps us awake
static uint32 idle_ev_ptr, idle_ev_when;	// first queued event seen, its time stamp
static uint64 idle_ev_since;
static const uint64 IDLE_STALE_EVENT_US = 100000;

// Counters for the profiler (kpx_cpu/sheepshaver_glue.cpp); idle_gaps: work
// between two idle calls longer than IDLE_BUSY_US (each restarts the 50 ms
// wait before sleeping), idle_gap_us their total length (each capped at 1 s)
uint32 idle_calls, idle_sleeps, idle_ends, idle_stale, idle_gaps, idle_naps;
uint64 idle_gap_us;

static bool idle_event_waiting(uint64 now)
{
	const uint32 head = ReadMacInt32(0x14c);	// EventQueue.qHead
	if (head == 0) {
		idle_ev_ptr = 0;
		return false;
	}
	if (head - RAMBase >= RAMSize)				// not a queue element: be safe
		return true;
	const uint32 when = ReadMacInt32(head + 12);	// evtQWhen
	if (head != idle_ev_ptr || when != idle_ev_when) {
		idle_ev_ptr = head;
		idle_ev_when = when;
		idle_ev_since = now;
	}
	if (now - idle_ev_since < IDLE_STALE_EVENT_US)
		return true;
	idle_stale++;
	return false;
}

static void idle_time(void)
{
	const uint64 now = GetTicks_usec();
	if (++idle_calls == 1)
		boot_mark(BM_IDLE);					// Mac OS's first idle moment: start-up over (0.1.55)
	BatteryIdle();
	if (now - idle_done_us > IDLE_BUSY_US) {
		idle_since_us = now;				// the Mac worked since the last call
		idle_gaps++;
		idle_gap_us += now - idle_done_us < 1000000 ? now - idle_done_us : 1000000;
	}
	if (idle_naps_on < 0)
		idle_naps_on = PrefsFindBool("idlenaps");
	if (!idle_event_waiting(now)) {
		const uint64 idle_for = now - idle_since_us;
		if (idle_for >= IDLE_SETTLE_US) {
			idle_sleeps++;
			prof_idle_wait();				// idle for a while, nothing to do: sleep
		} else if (idle_naps_on && idle_for >= IDLE_AWAKE_US) {
			uint64 nap = idle_for - IDLE_AWAKE_US;	// as long as the idle time past the awake part
			if (nap < IDLE_NAP_MIN_US)
				nap = IDLE_NAP_MIN_US;
			else if (nap > IDLE_NAP_MAX_US)
				nap = IDLE_NAP_MAX_US;
			idle_naps++;
			prof_idle_nap((uint32)nap);		// ends at any interrupt
		}
	}
	idle_done_us = GetTicks_usec();
}

static void idle_time_end(void)
{
	idle_ends++;
	idle_done_us = GetTicks_usec();
}

void EmulOp(M68kRegisters *r, uint32 pc, int selector)
{
	D(bug("EmulOp %04x at %08x\n", selector, pc));
	switch (selector) {
		case OP_BREAK:				// Breakpoint
			printf("*** Breakpoint\n");
			Dump68kRegs(r);
			break;

		case OP_XPRAM1: {			// Read/write from/to XPRam
			uint32 len = r->d[3];
			uint8 *adr = Mac2HostAddr(r->a[3]);
			D(bug("XPRAMReadWrite d3: %08lx, a3: %p\n", len, adr));
			int ofs = len & 0xffff;
			len >>= 16;
			if (len & 0x8000) {
				len &= 0x7fff;
				for (uint32 i=0; i<len; i++)
					XPRAM[((ofs + i) & 0xff) + 0x1300] = *adr++;
			} else {
				for (uint32 i=0; i<len; i++)
					*adr++ = XPRAM[((ofs + i) & 0xff) + 0x1300];
			}
			break;
		}

		case OP_XPRAM2:				// Read from XPRam
			r->d[1] = XPRAM[(r->d[1] & 0xff) + 0x1300];
			break;

		case OP_XPRAM3:				// Write to XPRam
			XPRAM[(r->d[1] & 0xff) + 0x1300] = r->d[2];
			break;

		case OP_NVRAM1: {			// Read from NVRAM
			int ofs = r->d[0];
			r->d[0] = XPRAM[ofs & 0x1fff];
			bool localtalk = !(XPRAM[0x13e0] || XPRAM[0x13e1]);	// LocalTalk enabled?
			switch (ofs) {
				case 0x13e0:			// Disable LocalTalk (use EtherTalk instead)
					if (localtalk)
						r->d[0] = 0x00;
					break;
				case 0x13e1:
					if (localtalk)
						r->d[0] = 0x01;
					break;
				case 0x13e2:
					if (localtalk)
						r->d[0] = 0x00;
					break;
				case 0x13e3:
					if (localtalk)
						r->d[0] = 0x0a;
					break;
			}
			break;
		}

		case OP_NVRAM2:				// Write to NVRAM
			XPRAM[r->d[0] & 0x1fff] = r->d[1];
			break;

		case OP_NVRAM3:				// Read/write from/to NVRAM
			if (r->d[3]) {
				r->d[0] = XPRAM[(r->d[4] + 0x1300) & 0x1fff];
			} else {
				XPRAM[(r->d[4] + 0x1300) & 0x1fff] = r->d[5];
				r->d[0] = 0;
			}
			break;

		case OP_FIX_MEMTOP:			// Fixes MemTop in BootGlobs during startup
			D(bug("Fix MemTop\n"));
			WriteMacInt32(BootGlobsAddr - 20, RAMBase + RAMSize);	// MemTop
			r->a[6] = RAMBase + RAMSize;
			break;

		case OP_FIX_MEMSIZE: {		// Fixes physical/logical RAM size during startup
			D(bug("Fix MemSize\n"));
			uint32 diff = ReadMacInt32(0x1ef8) - ReadMacInt32(0x1ef4);
			WriteMacInt32(0x1ef8, RAMSize);			// Physical RAM size
			WriteMacInt32(0x1ef4, RAMSize - diff);	// Logical RAM size
			break;
		}

		case OP_FIX_BOOTSTACK:		// Fixes boot stack pointer in boot 3 resource
			D(bug("Fix BootStack\n"));
			r->a[1] = r->a[7] = RAMBase + RAMSize * 3 / 4;
			break;

		case OP_SONY_OPEN:			// Floppy driver functions
			r->d[0] = SonyOpen(r->a[0], r->a[1]);
			break;
		case OP_SONY_PRIME:
			r->d[0] = SonyPrime(r->a[0], r->a[1]);
			break;
		case OP_SONY_CONTROL:
			r->d[0] = SonyControl(r->a[0], r->a[1]);
			break;
		case OP_SONY_STATUS:
			r->d[0] = SonyStatus(r->a[0], r->a[1]);
			break;

		case OP_DISK_OPEN:			// Disk driver functions
			r->d[0] = DiskOpen(r->a[0], r->a[1]);
			break;
		case OP_DISK_PRIME:
			r->d[0] = DiskPrime(r->a[0], r->a[1]);
			break;
		case OP_DISK_CONTROL:
			r->d[0] = DiskControl(r->a[0], r->a[1]);
			break;
		case OP_DISK_STATUS:
			r->d[0] = DiskStatus(r->a[0], r->a[1]);
			break;

		case OP_CDROM_OPEN:			// CD-ROM driver functions
			r->d[0] = CDROMOpen(r->a[0], r->a[1]);
			break;
		case OP_CDROM_PRIME:
			r->d[0] = CDROMPrime(r->a[0], r->a[1]);
			break;
		case OP_CDROM_CONTROL:
			r->d[0] = CDROMControl(r->a[0], r->a[1]);
			break;
		case OP_CDROM_STATUS:
			r->d[0] = CDROMStatus(r->a[0], r->a[1]);
			break;

		case OP_AUDIO_DISPATCH:		// Audio component functions
			r->d[0] = AudioDispatch(r->a[3], r->a[4]);
			break;

		case OP_SOUNDIN_OPEN:		// Sound input driver functions
			r->d[0] = SoundInOpen(r->a[0], r->a[1]);
			break;
		case OP_SOUNDIN_PRIME:
			r->d[0] = SoundInPrime(r->a[0], r->a[1]);
			break;
		case OP_SOUNDIN_CONTROL:
			r->d[0] = SoundInControl(r->a[0], r->a[1]);
			break;
		case OP_SOUNDIN_STATUS:
			r->d[0] = SoundInStatus(r->a[0], r->a[1]);
			break;
		case OP_SOUNDIN_CLOSE:
			r->d[0] = SoundInClose(r->a[0], r->a[1]);
			break;

		case OP_ADBOP:				// ADBOp() replacement
			ADBOp(r->d[0], Mac2HostAddr(ReadMacInt32(r->a[0])));
			break;

		case OP_INSTIME:			// InsTime() replacement
			r->d[0] = InsTime(r->a[0], r->d[1]);
			break;
		case OP_RMVTIME:			// RmvTime() replacement
			r->d[0] = RmvTime(r->a[0]);
			break;
		case OP_PRIMETIME:			// PrimeTime() replacement
			r->d[0] = PrimeTime(r->a[0], r->d[0]);
			break;

		case OP_MICROSECONDS:		// Microseconds() replacement
			Microseconds(r->a[0], r->d[0]);
			break;

		case OP_ZERO_SCRAP:			// ZeroScrap() patch
			ZeroScrap();
			break;

		case OP_PUT_SCRAP:			// PutScrap() patch
			PutScrap(ReadMacInt32(r->a[7] + 8), Mac2HostAddr(ReadMacInt32(r->a[7] + 4)), ReadMacInt32(r->a[7] + 12));
			break;

		case OP_GET_SCRAP:			// GetScrap() patch
			GetScrap((void **)Mac2HostAddr(ReadMacInt32(r->a[7] + 4)), ReadMacInt32(r->a[7] + 8), ReadMacInt32(r->a[7] + 12));
			break;

		case OP_DEBUG_STR: {		// DebugStr(): on the terminal
			// (r77: it was a message box, for those only whose settings window
			// does not open at start; the program goes on, there is no debugger)
			const uint8 *pstr = Mac2HostAddr(ReadMacInt32(r->a[7] + 4));
			fprintf(stderr, "DebugStr: %.*s\n", (int)pstr[0], (const char *)pstr + 1);
			break;
		}

		case OP_INSTALL_DRIVERS: {	// Patch to install our own drivers during startup
			// Install drivers
			InstallDrivers();

			// Patch MakeExecutable()
			MakeExecutableTvec = FindLibSymbol("\023PrivateInterfaceLib", "\016MakeExecutable");
			D(bug("MakeExecutable TVECT at %08x\n", MakeExecutableTvec));
			WriteMacInt32(MakeExecutableTvec, NativeFunction(NATIVE_MAKE_EXECUTABLE));
#if !EMULATED_PPC
			WriteMacInt32(MakeExecutableTvec + 4, (uint32)TOC);
#endif

			// Patch DebugStr()
			static const uint8 proc_template[] = {
				M68K_EMUL_OP_DEBUG_STR >> 8, M68K_EMUL_OP_DEBUG_STR & 0xFF,
				0x4e, 0x74,			// rtd	#4
				0x00, 0x04
			};
			BUILD_SHEEPSHAVER_PROCEDURE(proc);
			WriteMacInt32(0x1dfc, proc);
			break;
		}

		case OP_NAME_REGISTRY:		// Patch Name Registry and initialize CallUniversalProc
			r->d[0] = (uint32)-1;
			PatchNameRegistry();
			InitCallUniversalProc();
			break;

		case OP_RESET:				// Early in MacOS reset
			D(bug("*** RESET ***\n"));
			tick_inhibit = true;
			CDROMRemount(); // for System 7.x
			TimerReset();
			MacOSUtilReset();
			EtherResetCachedAllocation();
			ether_reset();
			EtherWakeReset();
			AudioReset();
			{
				extern void RaveResetForReboot(void);	// r72: the 3D engine's host side let go
				RaveResetForReboot();					// (nothing when the setting raveaccel is off)
			}
#ifdef USE_SDL_AUDIO
			PlayStartupSound();
#endif
			// Prepare Mac OS's 68k DR emulator (setting jit68k): state "present,
			// cache ready" (EmulatorData+0x7a0), cache base and size, its code
			// copied from the ROM. The ROM patch after this EMUL_OP switches it on.
			if (DREmulatorReady) {
				WriteMacInt32(KernelDataAddr + 0x17a0, 3);
				WriteMacInt32(KernelDataAddr + 0x17c0, DR_CACHE_BASE);
				WriteMacInt32(KernelDataAddr + 0x17c4, DR_CACHE_SIZE);
				WriteMacInt32(KernelDataAddr + 0x1b04, DR_CACHE_BASE);
				WriteMacInt32(KernelDataAddr + 0x1b00, DR_EMULATOR_BASE);
				Mac2Mac_memcpy(DR_EMULATOR_BASE, ROMBase + 0x370000, DR_EMULATOR_SIZE);	// Mac addresses (was a host memcpy)
				MakeExecutable(0, DR_EMULATOR_BASE, DR_EMULATOR_SIZE);
			}
			tick_inhibit = false;
			break;

		case OP_IRQ:			// Level 1 interrupt
			WriteMacInt16(ReadMacInt32(KernelDataAddr + 0x67c), 0);	// Clear interrupt
			r->d[0] = 0;
			if (HasMacStarted()) {
				// Network first (0.1.21): arrived packets no longer wait for the
				// 60 Hz work below, which draws the screen (0.3-0.8 ms per frame)
				if (InterruptFlags & INTFLAG_ETHER) {
					ClearInterruptFlag(INTFLAG_ETHER);
					ExecuteNative(NATIVE_ETHER_IRQ);
				}
				if (InterruptFlags & INTFLAG_VIA) {
					TickStats[3]++;
					ClearInterruptFlag(INTFLAG_VIA);
					EtherWakeTick();				// r88: copies do not wait for the clock (ether.cpp)
					if (idle_calls) {				// after start-up
						const uint64 t = GetTicks_usec();
						if (tick_taken_us && !prof_settings_open && !prof_box_open) {
							const uint64 g = t - tick_taken_us;
							if (g > tick_gap_max_us) {
								tick_gap_max_us = g;
								tick_gap_end_us = t;
							}
							if (g >= 200000)
								tick_gaps_long++;
						}
						tick_taken_us = t;
					}
					// Ticks Mac OS lost since its last one: its clock gets them back
					// here, before its own "addq.l #1,Ticks" (0.1.56). GaiaVoyage's
					// probe saw TickCount 1.5-2.5 % behind Microseconds without it.
					if (TicksOwed) {
						const uint32 owed = __atomic_exchange_n(&TicksOwed, 0, __ATOMIC_ACQ_REL);
						WriteMacInt32(0x16a, ReadMacInt32(0x16a) + owed);
						TickStats[5] += owed;
					}
#if !PRECISE_TIMING
					TimerInterrupt();
#endif
					ExecuteNative(NATIVE_VIDEO_VBL);

					static int tick_counter = 0;
					if (++tick_counter >= 60) {
						tick_counter = 0;
						SonyInterrupt();
						DiskInterrupt();
						CDROMInterrupt();
						ExtFSInterrupt();	// shared folder changed on the host side (0.1.52)
						// disk images replaced by another program (0.1.20)
						static int replaced_check = 0;
						if (++replaced_check >= 5) {
							replaced_check = 0;
							SysCheckReplacedDisks();
						}
					}

					r->d[0] = 1;		// Flag: 68k interrupt routine executes VBLTasks etc.
				}
				if (InterruptFlags & INTFLAG_SERIAL) {
					ClearInterruptFlag(INTFLAG_SERIAL);
					SerialInterrupt();
				}
				if (InterruptFlags & INTFLAG_TIMER) {
					ClearInterruptFlag(INTFLAG_TIMER);
					TimerInterrupt();
				}
				if (InterruptFlags & INTFLAG_AUDIO) {
					ClearInterruptFlag(INTFLAG_AUDIO);
					AudioInterrupt();
				}
				if (InterruptFlags & INTFLAG_ADB) {
					ClearInterruptFlag(INTFLAG_ADB);
					ADBInterrupt();
				}
			} else
				r->d[0] = 1;
			break;

		case OP_SCSI_DISPATCH: {	// SCSIDispatch() replacement
			uint32 ret = ReadMacInt32(r->a[7]);
			uint16 sel = ReadMacInt16(r->a[7] + 4);
			r->a[7] += 6;
//			D(bug("SCSIDispatch(%d)\n", sel));
			int stack;
			switch (sel) {
				case 0:		// SCSIReset
					WriteMacInt16(r->a[7], SCSIReset());
					stack = 0;
					break;
				case 1:		// SCSIGet
					WriteMacInt16(r->a[7], SCSIGet());
					stack = 0;
					break;
				case 2:		// SCSISelect
				case 11:	// SCSISelAtn
					WriteMacInt16(r->a[7] + 2, SCSISelect(ReadMacInt8(r->a[7] + 1)));
					stack = 2;
					break;
				case 3:		// SCSICmd
					WriteMacInt16(r->a[7] + 6, SCSICmd(ReadMacInt16(r->a[7]), Mac2HostAddr(ReadMacInt32(r->a[7] + 2))));
					stack = 6;
					break;
				case 4:		// SCSIComplete
					WriteMacInt16(r->a[7] + 12, SCSIComplete(ReadMacInt32(r->a[7]), ReadMacInt32(r->a[7] + 4), ReadMacInt32(r->a[7] + 8)));
					stack = 12;
					break;
				case 5:		// SCSIRead
				case 8:		// SCSIRBlind
					WriteMacInt16(r->a[7] + 4, SCSIRead(ReadMacInt32(r->a[7])));
					stack = 4;
					break;
				case 6:		// SCSIWrite
				case 9:		// SCSIWBlind
					WriteMacInt16(r->a[7] + 4, SCSIWrite(ReadMacInt32(r->a[7])));
					stack = 4;
					break;
				case 10:	// SCSIStat
					WriteMacInt16(r->a[7], SCSIStat());
					stack = 0;
					break;
				case 12:	// SCSIMsgIn
					WriteMacInt16(r->a[7] + 4, 0);
					stack = 4;
					break;
				case 13:	// SCSIMsgOut
					WriteMacInt16(r->a[7] + 2, 0);
					stack = 2;
					break;
				case 14:	// SCSIMgrBusy
					WriteMacInt16(r->a[7], SCSIMgrBusy());
					stack = 0;
					break;
				default:
					printf("FATAL: SCSIDispatch: illegal selector\n");
					stack = 0;
					//!! SysError(12)
			}
			r->a[0] = ret;
			r->a[7] += stack;
			break;
		}

		case OP_SCSI_ATOMIC:		// SCSIAtomic() replacement
			D(bug("SCSIAtomic\n"));
			r->d[0] = (uint32)-7887;
			break;

		case OP_CHECK_SYSV: {		// Check we are not using MacOS < 8.1 with a NewWorld ROM
			r->a[1] = r->d[1];
			r->a[0] = ReadMacInt32(r->d[1]);
			uint32 sysv = ReadMacInt16(r->a[0]);
			D(bug("Detected MacOS version %d.%d.%d\n", (sysv >> 8) & 0xf, (sysv >> 4) & 0xf, sysv & 0xf));
			if (ROMType == ROMTYPE_NEWWORLD && sysv < 0x0801)
				r->d[1] = 0;
			break;
		}

		case OP_NTRB_17_PATCH:
			r->a[2] = ReadMacInt32(r->a[7]);
			r->a[7] += 4;
			if (ReadMacInt16(r->a[2] + 6) == 17)
				PatchNativeResourceManager();
			break;

		case OP_NTRB_17_PATCH2:
			r->a[7] += 8;
			PatchNativeResourceManager();
			break;

		case OP_NTRB_17_PATCH3:
			r->a[2] = ReadMacInt32(r->a[7]);
			r->a[7] += 4;
		 	D(bug("%d %d\n", ReadMacInt16(r->a[2]), ReadMacInt16(r->a[2] + 6)));
			if (ReadMacInt16(r->a[2]) == 11 && ReadMacInt16(r->a[2] + 6) == 17)
				PatchNativeResourceManager();
			break;

		case OP_NTRB_17_PATCH4:
			r->d[0] = ReadMacInt16(r->a[7]);
			r->a[7] += 2;
		 	D(bug("%d %d\n", ReadMacInt16(r->a[2]), ReadMacInt16(r->a[2] + 6)));
			if (ReadMacInt16(r->a[2]) == 11 && ReadMacInt16(r->a[2] + 6) == 17)
				PatchNativeResourceManager();
			break;

		case OP_CHECKLOAD: {		// vCheckLoad() patch
			uint32 type = ReadMacInt32(r->a[7]);
			r->a[7] += 4;
			int16 id = ReadMacInt16(r->a[2]);
			if (r->a[0] == 0)
				break;
			uint32 adr = ReadMacInt32(r->a[0]);
			if (adr == 0)
				break;
			uint16 *p = (uint16 *)Mac2HostAddr(adr);
			uint32 size = ReadMacInt32(adr - 8) & 0xffffff;
			CheckLoad(type, id, p, size);
			break;
		}

		case OP_EXTFS_COMM:			// External file system routines
			WriteMacInt16(r->a[7] + 14, ExtFSComm(ReadMacInt16(r->a[7] + 12), ReadMacInt32(r->a[7] + 8), ReadMacInt32(r->a[7] + 4)));
			break;

		case OP_EXTFS_HFS:
			WriteMacInt16(r->a[7] + 20, ExtFSHFS(ReadMacInt32(r->a[7] + 16), ReadMacInt16(r->a[7] + 14), ReadMacInt32(r->a[7] + 10), ReadMacInt32(r->a[7] + 6), ReadMacInt16(r->a[7] + 4)));
			break;

		case OP_IDLE_TIME:
			idle_time();
			r->a[0] = ReadMacInt32(0x2b6);
			break;

		case OP_IDLE_TIME_2:
			idle_time();
			r->d[0] = (uint32)-2;
			break;

		case OP_IDLE_TIME_END:
			idle_time_end();
			break;

		case OP_RESTART:			// Mac OS has shut down and restarts (0.1.20)
			VideoKeepSize();
			// Start a fresh ShapeShiftShaver, as "shut down, then open it again"
			// does: everything reset, settings read again, disks closed and
			// flushed in between. Off: Mac OS restarts inside this emulator.
			if (PrefsFindBool("restartrelaunch")) {
				SetQuitReason("Mac OS restarted (ShapeShiftShaver opens again: setting restartrelaunch)");
				RelaunchRequested = true;
				QuitEmulator();
			}
			break;

		case OP_FMSCAN_RANGE:		// the File Manager's disk-cache scans, done here (0.1.55,
		case OP_FMSCAN_FILE:		// rsrc_patches.cpp FileManagerScan)
		case OP_FMSCAN_DIRTY:
		case OP_FMSCAN_PLACE:		// 0.1.56: a file's own sorted list of cached blocks
		case OP_FMSCAN_FIND:
			FileManagerScan(r, selector - OP_FMSCAN_RANGE);
			break;

		case OP_SYSTEM_CRASH:		// Mac OS's kernel stops Mac OS for good (0.1.29)
			MacOSKernelCrash();		// sheepshaver_glue.cpp: says so, then quits
			break;

		default: {
			// Only from ShapeShiftShaver's own places (sheepshaver_glue.cpp
			// sheep_op_place_ok), so its code there was overwritten: say so
			// before quitting (was silent: "quit by itself")
			char msg[256];
			snprintf(msg, sizeof(msg), "ShapeShiftShaver routine number %u (EMUL_OP) does not exist "
					 "(68k pc %08x): its own code in Mac memory was overwritten, Mac OS cannot go on.",
					 (unsigned)selector, pc);
			SetQuitReason(msg);
			ErrorAlert(msg);
			QuitEmulator();
			break;
		}
	}
}
