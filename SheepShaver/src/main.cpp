/*
 *  main.cpp - ROM patches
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

#include "sysdeps.h"

#include <string>
#include <initializer_list>
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "rsrc_patches.h"
#include "main.h"
#include "version.h"
#include "prefs.h"
#include "prefs_editor.h"
#include "cpu_emulation.h"
#include "emul_op.h"
#include "xlowmem.h"
#include "xpram.h"
#include "timer.h"
#include "adb.h"
#include "sony.h"
#include "disk.h"
#include "cdrom.h"
#include "scsi.h"
#include "video.h"
#include "audio.h"
#include "ether.h"
#include "serial.h"
#include "clip.h"
#include "extfs.h"
#include "host_drop.h"
#include "sys.h"
#include "macos_util.h"
#include "rom_patches.h"
#include "user_strings.h"
#include "vm_alloc.h"
#include "sigsegv.h"
#include "thunks.h"
#ifdef USE_SDL
#include "my_sdl.h"
#endif

#define DEBUG 0
#include "debug.h"

#ifdef ENABLE_MON
#include "mon.h"

static uint32 sheepshaver_read_byte(uintptr adr)
{
	return ReadMacInt8(adr);
}

static void sheepshaver_write_byte(uintptr adr, uint32 b)
{
	WriteMacInt8(adr, b);
}
#endif


/*
 *  Why the session ended (0.1.22): the profile's "Session end" line names
 *  it, so a quit nobody asked for can be told from a crash or a force quit
 *  (those leave no reason). The first reason given counts. With it goes the
 *  program's exit code (r91, for a session that starts us, Fusion; the same
 *  as Ptolemy-Ports'): 0 when Mac OS was shut down by its own menu, and only
 *  then; QUIT_OUTSIDE when it was stopped from outside or never started;
 *  another number for a fault.
 */

static char quit_reason[256];
static int quit_code = QUIT_OUTSIDE;

void SetQuitReason(const char *why, int code)
{
	if (quit_reason[0])
		return;
	strncpy(quit_reason, why, sizeof(quit_reason) - 1);
	quit_code = code;
	fprintf(stderr, "Quitting: %s (exit code %d)\n", why, code);
}

int QuitCode(void)
{
	return quit_code;
}

const char *QuitReasonText(void)
{
	return quit_reason;
}


/*
 *  Start-up time marks (0.1.55): when each step of a start ended, from the
 *  start of the program (BM_MAIN). The profile prints them. Monotonic clock;
 *  a mark is kept once (Mac OS restarts relaunch the program: a new start).
 */

static double boot_marks[BM_COUNT];
static bool boot_marks_set[BM_COUNT];

static double boot_clock(void)
{
#ifdef _WIN32
	static LARGE_INTEGER f;
	LARGE_INTEGER c;
	if (!f.QuadPart)
		QueryPerformanceFrequency(&f);
	QueryPerformanceCounter(&c);
	return (double)c.QuadPart / (double)f.QuadPart;
#else
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec + ts.tv_nsec * 1e-9;
#endif
}

void boot_mark(int which)
{
	if (which < 0 || which >= BM_COUNT || boot_marks_set[which])
		return;
	boot_marks[which] = boot_clock();
	boot_marks_set[which] = true;
}

double boot_mark_s(int which)
{
	if (which < 0 || which >= BM_COUNT || !boot_marks_set[which] || !boot_marks_set[BM_MAIN])
		return -1;
	return boot_marks[which] - boot_marks[BM_MAIN];
}

double boot_now_s(void)
{
	return boot_marks_set[BM_MAIN] ? boot_clock() - boot_marks[BM_MAIN] : -1;
}

// Seconds a settings window was open before Mac OS started (the user's
// time, told apart from the program's)
static double boot_user_t0, boot_user_sum;
void boot_user(bool open)
{
	if (open)
		boot_user_t0 = boot_clock();
	else if (boot_user_t0 > 0) {
		boot_user_sum += boot_clock() - boot_user_t0;
		boot_user_t0 = 0;
	}
}

double boot_user_s(void)
{
	return boot_user_sum;
}


/*
 *  Initialize everything, returns false on error
 */

bool InitAll(const char *vmdir)
{
	// Load NVRAM
	XPRAMInit(vmdir);

	// Load XPRAM default values if signature not found
	if (XPRAM[0x130c] != 0x4e || XPRAM[0x130d] != 0x75
	 || XPRAM[0x130e] != 0x4d || XPRAM[0x130f] != 0x63) {
		D(bug("Loading XPRAM default values\n"));
		memset(XPRAM + 0x1300, 0, 0x100);
		XPRAM[0x130c] = 0x4e;	// "NuMc" signature
		XPRAM[0x130d] = 0x75;
		XPRAM[0x130e] = 0x4d;
		XPRAM[0x130f] = 0x63;
		XPRAM[0x1301] = 0x80;	// InternalWaitFlags = DynWait (don't wait for SCSI devices upon bootup)
		XPRAM[0x1310] = 0xa8;	// Standard PRAM values
		XPRAM[0x1311] = 0x00;
		XPRAM[0x1312] = 0x00;
		XPRAM[0x1313] = 0x22;
		XPRAM[0x1314] = 0xcc;
		XPRAM[0x1315] = 0x0a;
		XPRAM[0x1316] = 0xcc;
		XPRAM[0x1317] = 0x0a;
		XPRAM[0x131c] = 0x00;
		XPRAM[0x131d] = 0x02;
		XPRAM[0x131e] = 0x63;
		XPRAM[0x131f] = 0x00;
		XPRAM[0x1308] = 0x13;
		XPRAM[0x1309] = 0x88;
		XPRAM[0x130a] = 0x00;
		XPRAM[0x130b] = 0xcc;
		XPRAM[0x1376] = 0x00;	// OSDefault = MacOS
		XPRAM[0x1377] = 0x01;
		XPRAM[0x138a] = 0x25;	// Use PPC memory manager ("Modern Memory Manager")
	}

	// Set boot volume
	int16 i16 = PrefsFindInt32("bootdrive");
	XPRAM[0x1378] = i16 >> 8;
	XPRAM[0x1379] = i16 & 0xff;
	i16 = PrefsFindInt32("bootdriver");
	XPRAM[0x137a] = i16 >> 8;
	XPRAM[0x137b] = i16 & 0xff;

	// Create BootGlobs at top of Mac memory
	memset(RAMBaseHost + RAMSize - 4096, 0, 4096);
	BootGlobsAddr = RAMBase + RAMSize - 0x1c;
	WriteMacInt32(BootGlobsAddr - 5 * 4, RAMBase + RAMSize);	// MemTop
	WriteMacInt32(BootGlobsAddr + 0 * 4, RAMBase);				// First RAM bank
	WriteMacInt32(BootGlobsAddr + 1 * 4, RAMSize);
	WriteMacInt32(BootGlobsAddr + 2 * 4, (uint32)-1);			// End of bank table

	// Init thunks
	if (!ThunksInit())
		return false;

	// Init drivers
	SonyInit();
	DiskInit();
	CDROMInit();
	SCSIInit();

	// A disk another emulator is using: stop here, with the reason (0.1.20;
	// two Mac OS writing one volume damage it; upstream skipped the disk
	// silently on macOS and opened it twice on Linux)
	if (DiskInUseAlert())
		return false;

	// Profiles and probe results left in the shared folder go into its "debug"
	// folder, before Mac OS sees it (0.1.56)
	SortDebugFiles();

	// Init external file system
	ExtFSInit(); 

	// Init ADB
	ADBInit();

	// Init audio
	AudioInit();

	// Init network
	EtherInit();

	// Init serial ports
	SerialInit();

	// Init Time Manager
	TimerInit();

	// Init clipboard
	ClipInit();

	// Init video
	if (!VideoInit())
		return false;

	// Install ROM patches
	if (!PatchROM()) {
		ErrorAlert(GetString(STR_UNSUPPORTED_ROM_TYPE_ERR));
		return false;
	}

	// Initialize Kernel Data
	Mac_memset(KERNEL_DATA_BASE, 0, sizeof(KernelData));
	if (ROMType == ROMTYPE_NEWWORLD) {
		uint32 of_dev_tree = SheepMem::Reserve(4 * sizeof(uint32));
		Mac_memset(of_dev_tree, 0, 4 * sizeof(uint32));
		uint32 vector_lookup_tbl = SheepMem::Reserve(128);
		uint32 vector_mask_tbl = SheepMem::Reserve(64);
		Mac_memset(KERNEL_DATA_BASE + 0xb80, 0x3d, 0x80);
		Mac_memset(vector_lookup_tbl, 0, 128);
		Mac_memset(vector_mask_tbl, 0, 64);
		WriteMacInt32(KERNEL_DATA_BASE + 0xb80, ROMBase);
		WriteMacInt32(KERNEL_DATA_BASE + 0xb84, of_dev_tree);			// OF device tree base
		WriteMacInt32(KERNEL_DATA_BASE + 0xb90, vector_lookup_tbl);
		WriteMacInt32(KERNEL_DATA_BASE + 0xb94, vector_mask_tbl);
		WriteMacInt32(KERNEL_DATA_BASE + 0xb98, ROMBase);				// OpenPIC base
		WriteMacInt32(KERNEL_DATA_BASE + 0xbb0, 0);						// ADB base
		WriteMacInt32(KERNEL_DATA_BASE + 0xc20, RAMSize);
		WriteMacInt32(KERNEL_DATA_BASE + 0xc24, RAMSize);
		WriteMacInt32(KERNEL_DATA_BASE + 0xc30, RAMSize);
		WriteMacInt32(KERNEL_DATA_BASE + 0xc34, RAMSize);
		WriteMacInt32(KERNEL_DATA_BASE + 0xc38, 0x00010020);
		WriteMacInt32(KERNEL_DATA_BASE + 0xc3c, 0x00200001);
		WriteMacInt32(KERNEL_DATA_BASE + 0xc40, 0x00010000);
		WriteMacInt32(KERNEL_DATA_BASE + 0xc50, RAMBase);
		WriteMacInt32(KERNEL_DATA_BASE + 0xc54, RAMSize);
		WriteMacInt32(KERNEL_DATA_BASE + 0xf60, PVR);
		WriteMacInt32(KERNEL_DATA_BASE + 0xf64, CPUClockSpeed);			// clock-frequency
		WriteMacInt32(KERNEL_DATA_BASE + 0xf68, BusClockSpeed);			// bus-frequency
		WriteMacInt32(KERNEL_DATA_BASE + 0xf6c, TimebaseSpeed);			// timebase-frequency
	} else if (ROMType == ROMTYPE_GOSSAMER) {
		WriteMacInt32(KERNEL_DATA_BASE + 0xc80, RAMSize);
		WriteMacInt32(KERNEL_DATA_BASE + 0xc84, RAMSize);
		WriteMacInt32(KERNEL_DATA_BASE + 0xc90, RAMSize);
		WriteMacInt32(KERNEL_DATA_BASE + 0xc94, RAMSize);
		WriteMacInt32(KERNEL_DATA_BASE + 0xc98, 0x00010020);
		WriteMacInt32(KERNEL_DATA_BASE + 0xc9c, 0x00200001);
		WriteMacInt32(KERNEL_DATA_BASE + 0xca0, 0x00010000);
		WriteMacInt32(KERNEL_DATA_BASE + 0xcb0, RAMBase);
		WriteMacInt32(KERNEL_DATA_BASE + 0xcb4, RAMSize);
		WriteMacInt32(KERNEL_DATA_BASE + 0xf60, PVR);
		WriteMacInt32(KERNEL_DATA_BASE + 0xf64, CPUClockSpeed);			// clock-frequency
		WriteMacInt32(KERNEL_DATA_BASE + 0xf68, BusClockSpeed);			// bus-frequency
		WriteMacInt32(KERNEL_DATA_BASE + 0xf6c, TimebaseSpeed);			// timebase-frequency
	} else {
		WriteMacInt32(KERNEL_DATA_BASE + 0xc80, RAMSize);
		WriteMacInt32(KERNEL_DATA_BASE + 0xc84, RAMSize);
		WriteMacInt32(KERNEL_DATA_BASE + 0xc90, RAMSize);
		WriteMacInt32(KERNEL_DATA_BASE + 0xc94, RAMSize);
		WriteMacInt32(KERNEL_DATA_BASE + 0xc98, 0x00010020);
		WriteMacInt32(KERNEL_DATA_BASE + 0xc9c, 0x00200001);
		WriteMacInt32(KERNEL_DATA_BASE + 0xca0, 0x00010000);
		WriteMacInt32(KERNEL_DATA_BASE + 0xcb0, RAMBase);
		WriteMacInt32(KERNEL_DATA_BASE + 0xcb4, RAMSize);
		WriteMacInt32(KERNEL_DATA_BASE + 0xf80, PVR);
		WriteMacInt32(KERNEL_DATA_BASE + 0xf84, CPUClockSpeed);			// clock-frequency
		WriteMacInt32(KERNEL_DATA_BASE + 0xf88, BusClockSpeed);			// bus-frequency
		WriteMacInt32(KERNEL_DATA_BASE + 0xf8c, TimebaseSpeed);			// timebase-frequency
	}

	// Initialize extra low memory
	D(bug("Initializing Low Memory...\n"));
	Mac_memset(0, 0, 0x3000);
	WriteMacInt32(XLM_SIGNATURE, FOURCC('B','a','a','h'));			// Signature to detect SheepShaver
	WriteMacInt32(XLM_KERNEL_DATA, KernelDataAddr);					// For trap replacement routines
	WriteMacInt32(XLM_PVR, PVR);									// Theoretical PVR
	WriteMacInt32(XLM_BUS_CLOCK, BusClockSpeed);					// For DriverServicesLib patch
	WriteMacInt16(XLM_EXEC_RETURN_OPCODE, M68K_EXEC_RETURN);		// For Execute68k() (RTS from the executed 68k code will jump here and end 68k mode)
	WriteMacInt32(XLM_ZERO_PAGE, SheepMem::ZeroPage());				// Pointer to read-only page with all bits set to 0
#if !EMULATED_PPC
#ifdef SYSTEM_CLOBBERS_R2
	WriteMacInt32(XLM_TOC, (uint32)TOC);							// TOC pointer of emulator
#endif
#ifdef SYSTEM_CLOBBERS_R13
	WriteMacInt32(XLM_R13, (uint32)R13);							// TLS register
#endif
#endif

	WriteMacInt32(XLM_ETHER_AO_GET_HWADDR, NativeFunction(NATIVE_ETHER_AO_GET_HWADDR));	// Low level ethernet driver functions
	WriteMacInt32(XLM_ETHER_AO_ADD_MULTI, NativeFunction(NATIVE_ETHER_AO_ADD_MULTI));
	WriteMacInt32(XLM_ETHER_AO_DEL_MULTI, NativeFunction(NATIVE_ETHER_AO_DEL_MULTI));
	WriteMacInt32(XLM_ETHER_AO_SEND_PACKET, NativeFunction(NATIVE_ETHER_AO_SEND_PACKET));

	WriteMacInt32(XLM_ETHER_INIT, NativeFunction(NATIVE_ETHER_INIT));	// DLPI ethernet driver functions
	WriteMacInt32(XLM_ETHER_TERM, NativeFunction(NATIVE_ETHER_TERM));
	WriteMacInt32(XLM_ETHER_OPEN, NativeFunction(NATIVE_ETHER_OPEN));
	WriteMacInt32(XLM_ETHER_CLOSE, NativeFunction(NATIVE_ETHER_CLOSE));
	WriteMacInt32(XLM_ETHER_WPUT, NativeFunction(NATIVE_ETHER_WPUT));
	WriteMacInt32(XLM_ETHER_RSRV, NativeFunction(NATIVE_ETHER_RSRV));
	WriteMacInt32(XLM_VIDEO_DOIO, NativeFunction(NATIVE_VIDEO_DO_DRIVER_IO));
	D(bug("Low Memory initialized\n"));

#if ENABLE_MON
	// Initialize mon
	mon_init();
	mon_read_byte = sheepshaver_read_byte;
	mon_write_byte = sheepshaver_write_byte;
#endif

	return true;
}

void CDROMOpenDone() {
	// At this point, any initial CD-ROM drives have been added to the drive queue.
	if (ROMType == ROMTYPE_NEWWORLD) {
		// The PRAM boot device setting has no apparent effect,
		// but we can achieve a boot with the specified device by reordering the drive queue ourselves.
		int bootdriver = PrefsFindInt32("bootdriver");
		if (bootdriver) {
			MoveDrivesFromDriverToFront(bootdriver);
		}
	}
}

/*
 *  Deinitialize everything
 */

void ExitAll(void)
{
#if ENABLE_MON
	// Deinitialize mon
	mon_exit();
#endif

	// A disk image another program replaced while in use: save the content
	// Mac OS wrote before anything else goes (0.1.20, sys_unix.cpp)
	SysRescueReplacedDisks();

	// Save NVRAM
	XPRAMExit();

	// Exit clipboard
	ClipExit();

	// Exit Time Manager
	TimerExit();

	// Exit serial
	SerialExit();

	// Exit network
	EtherExit();

	// Exit audio
	AudioExit();

	// Exit video, then ADB: the video code's event thread feeds ADB until
	// VideoExit stops it. ADB went first before 0.1.40 (also upstream): a
	// mouse move during shutdown then locked ADB's deleted mutex (crash on
	// Alex's Intel mini, 10 Dec, after Mac OS had shut down)
	VideoExit();

	// Exit ADB
	ADBExit();

	// Files dropped on the window: the copy under way stops (0.1.52)
	HostDropExit();

	// Exit external file system
	ExtFSExit();

	// Exit drivers
	SCSIExit();
	CDROMExit();
	DiskExit();
	SonyExit();

	// Delete thunks
	ThunksExit();
}


/*
 *  A laptop's battery is the Mac's (r91, Alex, 30 Dec; setting "battery", on):
 *  its level and the mains in Mac OS's own menu bar (Date & Time, Clock Options,
 *  "Show the battery level") and in Energy Saver, as on a PowerBook.
 *
 *  Mac OS asks the Power Manager, trap A09E, a number in D0. The ROM's answers
 *  "no battery"; in front of it, a few lines of 68k code answer four numbers from
 *  Mac memory, which the program refreshes (HostBatteryLook, the NVRAM thread,
 *  every 2 s): Mac OS never waits for the host. Gestalt 'powr' then says that
 *  there is a power manager, and two old traps that PowerBooks have, and that this
 *  ROM leaves out without one, answer "busy" and the time.
 *  A computer without a battery: nothing of all this, Mac OS is as before.
 *  The state comes from SDL; the idea and the lab's file from Ptolemy-Ports
 *  (battery.c). SSS_BATTERY, for the lab: a file that says 63,0,90: 63 %, not on
 *  the mains, 90 minutes left.
 */

static uint32 mac_battery;				// in Mac memory: the state (a BatteryInfo), then four times; 0: no battery

bool HostBatteryLook(void)				// true: this computer has a battery
{
#ifdef USE_SDL
	int seconds = -1, percent = -1, mains = 1;
	bool charging = false;
	static bool none;
	if (none || !PrefsFindBool("battery"))
		return false;
	const char *lab = getenv("SSS_BATTERY");
	if (FILE *f = lab ? fopen(lab, "r") : NULL) {
		if (fscanf(f, "%d,%d,%d", &percent, &mains, &seconds) == 3)
			seconds *= 60;
		charging = mains && percent < 100;
		fclose(f);
	} else {
		const SDL_PowerState s = SDL_GetPowerInfo(&seconds, &percent);
		if (s == SDL_POWERSTATE_NO_BATTERY || (s == SDL_POWERSTATE_UNKNOWN && !mac_battery)) {
			none = !mac_battery;		// (a battery taken out: the last state stays)
			return !none;
		}
		mains = s != SDL_POWERSTATE_ON_BATTERY;
		charging = s == SDL_POWERSTATE_CHARGING;
	}
	if (percent < 0)
		return true;
	if (mac_battery) {
		const uint32 left = seconds > 0 ? seconds : 0, level = percent > 100 ? 255 : percent * 255 / 100;
		for (int i = 0; i < 4; i++)		// expected, least, most, until charged
			WriteMacInt32(mac_battery + 4 + 4 * i, (i == 3) == charging ? left : 0);
		// Installed; on the mains and charging: always both, full or not, for the menu
		// bar shows the mains (its lightning) only of a battery that charges; a warning
		// under 10 %
		WriteMacInt32(mac_battery, 0x80000000 | (mains ? 0x60000000 : 0) | 25 << 16 | level);
	}
	return true;
#else
	return false;
#endif
}

uint32 MacBatteryState(void)			// for the profile: what Mac OS is told, 0: no battery
{
	return mac_battery ? ReadMacInt32(mac_battery) : 0;
}

static uint32 battery_code;			// where the next instruction goes
static uint32 clock_flags;				// in MenusLib's memory; 1: not looked for yet; 0: not found
static uint32 battery_told;
static bool battery_shown;
static void c68(std::initializer_list<uint16> words)
{
	for (uint16 w : words) {
		WriteMacInt16(battery_code, w);
		battery_code += 2;
	}
}
static void c68(std::initializer_list<uint16> words, uint32 operand)
{
	c68(words);
	c68({ uint16(operand >> 16), uint16(operand) });
}

void InstallBattery(void)				// with the drivers: before Mac OS's clock looks
{
	mac_battery = 0;
	clock_flags = 1;
	battery_told = 0;
	battery_shown = false;
	if (!HostBatteryLook())
		return;
	static uint32 block;				// kept for good, the same at each start of the Mac (ReserveProc: r88's lesson)
	if (block == 0)
		block = SheepMem::ReserveProc(144);
	M68kRegisters r;
	r.d[0] = 0x9e;
	Execute68kTrap(0xa346, &r);			// GetOSTrapAddress()
	const uint32 rom = r.a[0];
	r.d[0] = 1;
	Execute68kTrap(0xa09e, &r);			// PMFeatures()
	const uint32 features = r.d[0] | 0x80;		// "can get the battery's time"
	mac_battery = block;
	HostBatteryLook();

	battery_code = block + 20;
	c68({ 0x0c40, 12, 0x6608, 0x2039 }, block);			// cmpi.w #12,d0; bne.s; move.l state,d0: GetScaledBatteryInfo
	c68({ M68K_RTS, 0x0c40, 26, 0x6604, 0x7001 });		// BatteryCount: 1
	c68({ M68K_RTS, 0x0c40, 1, 0x6608, 0x203c }, features);	// PMFeatures
	c68({ M68K_RTS, 0x0c40, 28, 0x6612, 0x43f9 }, block + 4);	// GetBatteryTimes: lea times,a1
	c68({ 0x20d9, 0x20d9, 0x20d9, 0x20d9, 0x7000 });	// four times move.l (a1)+,(a0)+; moveq #0,d0
	c68({ M68K_RTS, M68K_JMP }, rom);					// the rest: the ROM's
	r.d[0] = 0x9e;
	r.a[0] = block + 20;
	Execute68kTrap(0xa247, &r);			// SetOSTrapAddress()

	// The old power chip's two traps in one, that this ROM leaves out: PMgrOp
	// "busy", IdleUpdate (bit 10 of the trap's word, in d1) the time
	r.d[0] = 0x9f;
	Execute68kTrap(0xa746, &r);			// GetToolTrapAddress(Unimplemented)
	const uint32 missing = r.a[0];
	r.d[0] = 0x85;
	Execute68kTrap(0xa346, &r);
	if (r.a[0] == missing) {
		r.d[0] = 0x85;
		r.a[0] = battery_code;
		c68({ 0x0801, 10, 0x6608, 0x203c }, (uint32)-13000);	// btst #10,d1; bne.s; move.l #pmBusyErr,d0
		c68({ M68K_RTS, 0x2038, 0x16a, M68K_RTS });		// move.l Ticks,d0
		Execute68kTrap(0xa247, &r);
	}

	// "There is a power manager": Gestalt 'powr', bit 0, and bit 4 as without a
	// battery (its calls are there); not bits 1 to 3, the power of the processor,
	// the serial ports and the sound, which nobody here can cut
	const uint32 answer = battery_code;
	c68({ 0x206f, 4, 0x20bc }, 0x11);					// the form of install_fixed_gestalt
	c68({ 0x426f, 12, 0x205f, 0x508f, 0x4ed0 });
	r.d[0] = FOURCC('p','o','w','r');
	r.a[0] = answer;
	Execute68kTrap(0xa5ad, &r);			// ReplaceGestalt()
	assert(battery_code <= block + 144);
	D(bug("battery: state at %08x, ReplaceGestalt %d\n", block, (int16)r.d[0]));
}

/*
 *  While Mac OS waits for the user (r95; emul_op.cpp, idle_time). Its clock draws
 *  the battery with the time, once a minute: at a change the menu bar is drawn
 *  again. And "Show the battery level" (Date & Time, Clock Options), grey on a
 *  computer without one, is ticked when Mac OS meets a battery, as on a PowerBook
 *  (Alex, 1 Jan 2027: a laptop cloned from his Mac Pro). Unticked by the user, it
 *  stays so: noted in the PRAM file, where Mac OS never goes. In memory only, in
 *  MenusLib's own flags: its SetMenuBarClockConfig writes a file, and Mac OS's
 *  kernel stops when that is done from here (tried).
 */
enum { CLOCK_ON = 0x40, CLOCK_BATTERY = 0x10, UNTICKED_AT = 0x1210 };
void BatteryIdle(void)
{
	if (!mac_battery)
		return;
	uint8 *const unticked = XPRAM + UNTICKED_AT;
	if (clock_flags == 1) {
		clock_flags = 0;
		const uint32 get = FindLibSymbol("\010MenusLib", "\025GetMenuBarClockConfig");
		for (uint32 a = get ? ReadMacInt32(get) : 0, e = a + 80; a && a < e; a += 4)
			if (ReadMacInt16(a) == 0x3882) {			// addi r4,r2,...: what it copies out
				clock_flags = ReadMacInt32(get + 4) + (int16)ReadMacInt16(a + 2) + 4;
				break;
			}
		if (clock_flags && !(ReadMacInt8(clock_flags) & CLOCK_ON))
			clock_flags = 0;					// no clock in the menu bar, or not this MenusLib
		if (clock_flags && memcmp(unticked, "OFF1", 4)) {
			WriteMacInt8(clock_flags, ReadMacInt8(clock_flags) | CLOCK_BATTERY);
			battery_shown = true;
			battery_told = 0;
		}
	}
	if (clock_flags && battery_shown != !!(ReadMacInt8(clock_flags) & CLOCK_BATTERY)) {
		battery_shown = !battery_shown;			// the user's own click in Clock Options
		memcpy(unticked, battery_shown ? "\0\0\0\0" : "OFF1", 4);
	}
	if (ReadMacInt32(mac_battery) != battery_told) {
		battery_told = ReadMacInt32(mac_battery);
		M68kRegisters r;
		Execute68kTrap(0xa81d, &r);			// InvalMenuBar(): drawn at the next event
	}
}


/*
 *  Patch things after system startup (gets called by disk driver accRun routine)
 */

extern void InstallSSSGestalt(void);

void PatchAfterStartup(void)
{
	boot_mark(BM_DRIVERS);		// the system's first task-level moment (drivers' accRun)
	ExecuteNative(NATIVE_VIDEO_INSTALL_ACCEL);
	InstallExtFS();
	PatchFileManagerScans();	// 0.1.55: setting "fastcachescan"
	InstallSSSGestalt();		// 0.1.59: Gestalt 'SSSi' (kpx_cpu/sheepshaver_glue.cpp)
}
