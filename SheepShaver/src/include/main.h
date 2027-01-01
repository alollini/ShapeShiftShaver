/*
 *  main.h - Emulation core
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

#ifndef MAIN_H
#define MAIN_H

// Global variables
extern void *TOC;				// TOC pointer
extern void *R13;				// r13 register
extern uint32 KernelDataAddr;	// Address of Kernel Data
extern uint32 BootGlobsAddr;	// Address of BootGlobs structure at top of Mac RAM
extern uint32 PVR;				// Theoretical PVR
extern int64 CPUClockSpeed;		// Processor clock speed (Hz)
extern int64 BusClockSpeed;		// Bus clock speed (Hz)
extern int64 TimebaseSpeed;		// Timebase clock speed (Hz)
extern char* vde_sock;					// vde switch variable

#ifdef __BEOS__
extern system_info SysInfo;		// System information
#endif

// 68k register structure (for Execute68k())
struct M68kRegisters {
	uint32 d[8];
	uint32 a[8];
};


// Functions
extern bool InitAll(const char *vmdir);
extern void ExitAll(void);
extern void Dump68kRegs(M68kRegisters *r);					// Dump 68k registers
extern void MakeExecutable(int dummy, uint32 start, uint32 length);	// Make code executable
extern void PatchAfterStartup(void);						// Patches after system startup
extern bool HostBatteryLook(void);							// a laptop's battery, read again for the Mac (r91); false: none
extern void InstallBattery(void);							// ... and its place in Mac OS
extern void BatteryIdle(void);							// ... drawn again at a change (r95)
extern uint32 MacBatteryState(void);						// ... what Mac OS is told now (0: no battery)
extern void QuitEmulator(void);								// Quit emulator (must only be called from main thread)
enum { QUIT_SHUT_DOWN = 0, QUIT_FAULT = 1, QUIT_OUTSIDE = 97 };	// exit codes (r91): main.cpp
extern void SetQuitReason(const char *why, int code = QUIT_FAULT);	// why it ends, for the profile (0.1.22; first one counts)
extern int QuitCode(void);
extern const char *QuitReasonText(void);
// Start-up time marks (0.1.55): seconds since the program started, -1 = not
// reached; the profile prints them (where a start-up's seconds go)
enum { BM_MAIN, BM_PREFS, BM_ROM, BM_INIT, BM_EMUL, BM_DRIVERS, BM_IDLE, BM_COUNT };
extern void boot_mark(int which);			// first call per mark counts
extern double boot_mark_s(int which);
extern void boot_user(bool open);			// a settings window open at start: your time
extern double boot_user_s(void);			// its seconds in all
extern double boot_now_s(void);			// seconds since the program started (-1: not yet)
extern double AtalkLtlkS, AtalkUpS;		// rsrc_patches.cpp: AppleTalk's start (LocalTalk loaded, up)
extern volatile bool prof_settings_open;	// macOS Settings window open: Mac OS paused (0.1.25)
extern volatile bool prof_box_open;		// one of our message boxes open: Mac OS paused too (0.1.47)
extern void HostPauseEnded(void);		// profile: that pause is no lateness of Mac OS's (r80, emul_op.cpp)
extern void prof_box_begin(const char *text);	// sheepshaver_glue.cpp: a box opens (its first line is kept)
extern void prof_box_end(void);
extern void SortDebugFiles(void);		// sheepshaver_glue.cpp: profiles and probe results into the shared folder's "debug" (0.1.56)
extern void PrefsAfterLoad(void);		// prefs_items.cpp: one-time changes of defaults, after PrefsInit (0.1.48)
extern volatile uint32 TickStats[6];	// 60 Hz ticks: triggered, lost in an interrupt, lost waiting, served (0.1.21), late after an interrupt (0.1.44),
										// given back to Mac OS's clock (0.1.56)
extern volatile uint32 TicksOwed;		// ticks Mac OS lost and has not got back yet (0.1.56)
// A tick Mac OS will not get (the previous one still waits, or Mac OS stayed in an
// interrupt): its clock (Ticks, TickCount) gets it back at the next tick it takes,
// so TickCount keeps real time. At most 5 s are owed (a longer stop stays lost).
static inline void owe_tick(void) { if (TicksOwed < 300) __atomic_fetch_add(&TicksOwed, 1, __ATOMIC_RELAXED); }
extern bool DREmulatorReady;		// memory for Mac OS's 68k DR emulator is in place (setting jit68k, 0.1.21)
extern bool DRRequested;			// setting jit68k as this session started (Settings can change it later)
extern bool RelaunchRequested;		// Mac OS restarts: QuitEmulator() starts a fresh ShapeShiftShaver (0.1.20)
extern void MacOSKernelCrash(void);	// Mac OS's kernel stopped Mac OS (its SystemCrash): say so, quit (0.1.29)
extern void Address0State(char *state, size_t sn, char *cmd, size_t cn);	// memory at address 0 here (0.1.30)
extern void ErrorAlert(const char *text);					// Display error alert
extern void WarningAlert(const char *text);					// Display warning alert
extern bool ChoiceAlert(const char *text, const char *pos, const char *neg);	// Display choice alert

// Mutexes (non-recursive)
struct B2_mutex;
extern B2_mutex *B2_create_mutex(void);
extern void B2_lock_mutex(B2_mutex *mutex);
extern void B2_unlock_mutex(B2_mutex *mutex);
extern void B2_delete_mutex(B2_mutex *mutex);

// Interrupt flags
enum {
	INTFLAG_VIA = 1,	// 60.15Hz VBL
	INTFLAG_SERIAL = 2,	// Serial driver
	INTFLAG_ETHER = 4,	// Ethernet driver
	INTFLAG_AUDIO = 16,	// Audio block read
	INTFLAG_TIMER = 32,	// Time Manager
	INTFLAG_ADB = 64	// ADB
};

extern volatile uint32 InterruptFlags;						// Currently pending interrupts
extern void SetInterruptFlag(uint32);
extern void ClearInterruptFlag(uint32);
extern void TriggerInterrupt(void);							// Trigger SIGUSR1 interrupt in emulator thread
extern void DisableInterrupt(void);							// Disable SIGUSR1 interrupt (can be nested)
extern void EnableInterrupt(void);							// Enable SIGUSR1 interrupt (can be nested)

// Array length
#if __cplusplus >= 201103L || (_MSC_VER >= 1900 && defined __cplusplus)
template <typename T, size_t size>
constexpr size_t lengthof(T (& a)[size])
{
	return size;
}
#else
#define lengthof(a) (sizeof(a) / sizeof(a[0]))
#endif

#endif
