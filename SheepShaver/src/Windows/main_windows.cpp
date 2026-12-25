/*
 *  main_windows.cpp - Emulation core, Windows implementation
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

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "my_sdl.h"

#include "sysdeps.h"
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
#include "video.h"
#include "sys.h"
#include "macos_util.h"
#include "rom_patches.h"
#include "user_strings.h"
#include "vm_alloc.h"
#include "sigsegv.h"
#include "dsk_compact.h"			// --compact-disk
#include "prefs_check.h"			// settings checked before Mac OS starts
#include "netcheck.h"				// network tested before Mac OS starts (0.1.60)
#include "util_windows.h"
//#include "kernel_windows.h"

#define DEBUG 0
#include "debug.h"

#ifdef ENABLE_MON
#include "mon.h"
#endif

#if !SDL_VERSION_ATLEAST(3, 0, 0)
#define SDL_EVENT_KEY_UP	SDL_KEYUP
#define SDL_EVENT_KEY_DOWN	SDL_KEYDOWN
#endif

// Constants
const char ROM_FILE_NAME[] = "ROM";
const char ROM_FILE_NAME2[] = "Mac OS ROM";

const uintptr ROM_BASE = 0x40800000;		// Base address of ROM

const uint32 SIG_STACK_SIZE = 0x10000;		// Size of signal stack


// Global variables (exported)
uint32 RAMBase;			// Base address of Mac RAM
uint32 RAMSize;			// Size of Mac RAM
uint32 ROMBase;			// Base address of Mac ROM
uint32 KernelDataAddr;	// Address of Kernel Data
uint32 BootGlobsAddr;	// Address of BootGlobs structure at top of Mac RAM
uint32 DRCacheAddr;		// Address of DR Cache
uint32 PVR;				// Theoretical PVR
int64 CPUClockSpeed;	// Processor clock speed (Hz)
int64 BusClockSpeed;	// Bus clock speed (Hz)
int64 TimebaseSpeed;	// Timebase clock speed (Hz)
uint8 *RAMBaseHost;		// Base address of Mac RAM (host address space)
uint8 *ROMBaseHost;		// Base address of Mac ROM (host address space)
DWORD win_os;			// Windows OS id
DWORD win_os_major;		// Windows OS version major

#ifdef MEM_BULK
uint8 gKernelData[0x2000];
#endif
#ifdef SSS_NOZERO
// 64-bit Windows with the JIT (0.1.64): Mac address = host address, as in
// the Linux engine without address 0 (main_unix.cpp) and on Intel Macs. Low
// memory (0-0x3000) and the kernel data pages (0x5fffe000, 0x68ffe000) live
// in one small block that every access is redirected to (vm.hpp, the JIT
// operations, sigsegv.cpp for a few of them); RAM and ROM in one block, and
// every other area Mac OS sees, below 2 GB (vm_alloc.cpp)
uint8 *gZeroPage, *gKernelData;
uint32 ROMEnd;
const uint32 ROM_ALIGNMENT = 0x200000;
#endif

// Global variables
static int kernel_area = -1;				// SHM ID of Kernel Data area
static bool rom_area_mapped = false;		// Flag: Mac ROM mmap()ped
static bool ram_area_mapped = false;		// Flag: Mac RAM mmap()ped
static bool dr_cache_area_mapped = false;	// Flag: Mac DR Cache mmap()ped
static bool dr_emulator_area_mapped = false;// Flag: Mac DR Emulator mmap()ped
static KernelData *kernel_data;				// Pointer to Kernel Data
static EmulatorData *emulator_data;

static uint8 last_xpram[XPRAM_SIZE];		// Buffer for monitoring XPRAM changes
static bool nvram_thread_active = false;	// Flag: NVRAM watchdog installed
static HANDLE nvram_wake = NULL;			// Event: end the NVRAM thread (r77)
static HANDLE nvram_thread = NULL;			// NVRAM watchdog
static bool tick_thread_active = false;		// Flag: MacOS thread installed
static volatile bool tick_thread_cancel;	// Flag: Cancel 60Hz thread
static HANDLE tick_thread = NULL;			// 60Hz thread
static HANDLE emul_thread = NULL;			// MacOS thread
static uintptr sig_stack = 0;				// Stack for PowerPC interrupt routine

uint32  SheepMem::page_size;				// Size of a native page
uintptr SheepMem::zero_page = 0;			// Address of ro page filled in with zeros
uintptr SheepMem::base = 0x51000000;		// Address of SheepShaver data
uintptr SheepMem::proc;						// Bottom address of SheepShave procedures
uintptr SheepMem::data;						// Top of SheepShaver data (stack like storage)

static HHOOK keyboard_hook;					// Hook for intercepting windows key events


// Prototypes
static bool kernel_data_init(void);
static void kernel_data_exit(void);
static void Quit(void);

// Restart in Mac OS (0.1.20, see main_unix.cpp): Quit() starts this program
// again, with the same command line, straight into Mac OS
bool RelaunchRequested = false;
bool DREmulatorReady = false;		// 68k DR emulator memory mapped (setting jit68k; Windows since 0.1.49)
bool DRRequested = false;			// setting jit68k as this session started

// Memory at address 0 (0.1.30, profiles): Windows never gives it to
// programs. JIT build (0.1.64): low memory kept apart, as on Intel Macs;
// interpreter build: Mac memory reached through an offset.
void Address0State(char *state, size_t sn, char *cmd, size_t cn)
{
	cmd[0] = 0;
#ifdef SSS_NOZERO
	snprintf(state, sn, "Memory at address 0: not available on Windows (low memory kept apart, as on Intel Macs)");
#else
	snprintf(state, sn, "Memory at address 0: not available on Windows (offset addressing)");
#endif
}

/*
 *  Settings checked before Mac OS starts (0.1.42, prefs_check.h): no ROM,
 *  no startup disk, a disk moved or renamed, a shared folder or keyboard
 *  map not found. No settings window on Windows yet: the list, then the
 *  settings file in Notepad. False = quit
 */

extern const char *PrefsFilePath(void);		// prefs_windows.cpp
static bool settings_window_shown = false;	// the settings window already opened here

static bool pre_boot_check(void)
{
	bool fatal = false;
	std::string problems = prefs_check::Problems(true, &fatal);
	if (problems.empty())
		return true;
	fprintf(stderr, "Settings to check before Mac OS starts:\n%s", problems.c_str());

	// The settings window (0.1.45): the problems on top, again while Mac
	// OS cannot start. No screen for it: the message box below
	for (;;) {
		boot_user(true);
		const int r = PrefsEditorNew(prefs_check::Notice(problems, fatal, "").c_str());
		boot_user(false);
		if (r == PREFS_EDITOR_QUIT)
			return false;
		if (r != PREFS_EDITOR_START)
			break;
		settings_window_shown = true;
		problems = prefs_check::Problems(true, &fatal);
		if (!fatal)
			return true;
	}
	const std::string file = PrefsFilePath();
	const std::string text = prefs_check::Notice(problems, fatal,
		("Settings file: " + file + "\nAfter changing it, start ShapeShiftShaver again.").c_str());
	SDL_MessageBoxButtonData buttons[3];
	int n = 0;
	if (!fatal) {
		buttons[n].flags = SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT;
		buttons[n].buttonid = 2;
		buttons[n++].text = "Start Anyway";
	}
	buttons[n].flags = fatal ? SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT : 0;
	buttons[n].buttonid = 1;
	buttons[n++].text = "Open Settings File";
	buttons[n].flags = SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT;
	buttons[n].buttonid = 0;
	buttons[n++].text = "Quit";
	SDL_MessageBoxData box;
	memset(&box, 0, sizeof(box));
	box.flags = fatal ? SDL_MESSAGEBOX_ERROR : SDL_MESSAGEBOX_WARNING;
	box.title = GetString(STR_PREFS_TITLE);
	box.message = text.c_str();
	box.numbuttons = n;
	box.buttons = buttons;
	int hit = 0;
	if (SDL_ShowMessageBox(&box, &hit) < 0)
		return !fatal;
	if (hit == 1) {
		std::string cmd = "notepad.exe \"" + file + "\"";
		STARTUPINFOA si;
		PROCESS_INFORMATION pi;
		ZeroMemory(&si, sizeof(si));
		si.cb = sizeof(si);
		ZeroMemory(&pi, sizeof(pi));
		if (CreateProcessA(NULL, &cmd[0], NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
			CloseHandle(pi.hThread);
			CloseHandle(pi.hProcess);
		}
	}
	return hit == 2;
}

// The machines Mac OS reached, tested before it starts (0.1.60): next to
// the PRAM file (setting "xpram", else ShapeShiftShaver_nvram.dat here)
static std::string netcheck_path(void)
{
	const char *x = PrefsFindString("xpram");
	if (x && *x)
		return std::string(x) + "-net";
	char dir[MAX_PATH];
	const DWORD n = GetCurrentDirectoryA(sizeof(dir), dir);
	return n > 0 && n < sizeof(dir) ? std::string(dir) + "\\ShapeShiftShaver_nvram-net" : std::string();
}

static bool relaunched = false;				// started again by a restart in Mac OS

static void relaunch(void)
{
	char path[MAX_PATH];
	if (!GetModuleFileNameA(NULL, path, sizeof(path)))
		return;
	SetEnvironmentVariableA("SSS_RELAUNCHED", "1");
	STARTUPINFOA si;
	PROCESS_INFORMATION pi;
	ZeroMemory(&si, sizeof(si));
	si.cb = sizeof(si);
	ZeroMemory(&pi, sizeof(pi));
	char *cmd = _strdup(GetCommandLineA());
	if (CreateProcessA(path, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
		CloseHandle(pi.hThread);
		CloseHandle(pi.hProcess);
	}
	free(cmd);
}
static DWORD WINAPI nvram_func(void *arg);
static DWORD WINAPI tick_func(void *arg);

static void jump_to_rom(uint32 entry);
extern void emul_ppc(uint32 start);
extern void init_emul_ppc(void);
extern void exit_emul_ppc(void);
sigsegv_return_t sigsegv_handler(sigsegv_info_t *sip);
static LRESULT CALLBACK low_level_keyboard_hook(int nCode, WPARAM wParam, LPARAM lParam);

// The Windows key's hook and the message loop it runs in (SSS 0.1.60)
extern volatile bool winkey_hooked, winkey_down[2];	// video_sdl2.cpp (0.1.66)
static DWORD WINAPI winkey_thread(LPVOID)
{
	keyboard_hook = SetWindowsHookEx(WH_KEYBOARD_LL, low_level_keyboard_hook, GetModuleHandle(NULL), 0);
	winkey_hooked = keyboard_hook != NULL;
	MSG msg;
	while (keyboard_hook && GetMessage(&msg, NULL, 0, 0) > 0)
		;
	return 0;
}


/*
 *  Return signal stack base
 */

uintptr SignalStackBase(void)
{
	return sig_stack + SIG_STACK_SIZE;
}


/*
 *  Memory management helpers
 */

static inline int vm_mac_acquire(uint32 addr, uint32 size)
{
	return vm_acquire_fixed(Mac2HostAddr(addr), size);
}

static inline int vm_mac_release(uint32 addr, uint32 size)
{
	return vm_release(Mac2HostAddr(addr), size);
}


#ifdef SSS_NOZERO
// The common engine (r80) sees low memory and the kernel's data where the Mac
// has them (vm_alloc.h): one block of 64 KB, Windows' unit, three times, and in
// each place no access to what is not there
static void lowmem_mirror(void)
{
#if SSS_COMMON_ENGINE
	const uint32 kernel_low = 0xe000;
	if (vm_mirror && (vm_mirror_at(0, gZeroPage, 0x10000) != 0
					  || vm_mirror_at(KERNEL_DATA_BASE - kernel_low, gZeroPage, 0x10000) != 0
					  || vm_mirror_at(KERNEL_DATA2_BASE - kernel_low, gZeroPage, 0x10000) != 0
					  || vm_protect((void *)(vm_mirror + 0x3000), 0x10000 - 0x3000, VM_PAGE_NOACCESS) != 0
					  || vm_protect((void *)(vm_mirror + KERNEL_DATA_BASE - kernel_low), kernel_low, VM_PAGE_NOACCESS) != 0
					  || vm_protect((void *)(vm_mirror + KERNEL_DATA2_BASE - kernel_low), kernel_low, VM_PAGE_NOACCESS) != 0)) {
		vm_mirror = 0;
		fprintf(stderr, "WARNING: the common engine cannot see the Mac's low memory: ShapeShiftShaver's own translator is used\n");
	}
#endif
}
#endif


/*
 *  Main program
 */

static void usage(const char *prg_name)
{
	printf("Usage: %s [OPTION...]\n", prg_name);
	printf("\nUnix options:\n");
	printf("  --display STRING\n    X display to use\n");
	PrefsPrintUsage();
	printf("\nBuild Date: %s\n", __DATE__);
	exit(0);
}

int main(int argc, char **argv)
{
	boot_mark(BM_MAIN);				// start-up time marks (0.1.55)
	char str[256];
	int16 i16;
	HANDLE rom_fh;
	const char *rom_path;
	uint32 rom_size;
	DWORD actual;
	uint8 *rom_tmp;

	// ShapeShiftShaver --compact-disk IN.dsk [OUT.dsk]: write a copy of a disk
	// image with its free space zeroed (smaller zips), then quit; the
	// emulator does not start (dsk_compact.h)
	if (argc >= 2 && strcmp(argv[1], "--compact-disk") == 0)
		return dskc::run(argc - 2, argv + 2);

	// Initialize variables
	RAMBase = 0;

	// Print some info
	printf(GetString(STR_ABOUT_TEXT1), VERSION_MAJOR, VERSION_MINOR);
	printf(" %s\n", GetString(STR_ABOUT_TEXT2));

	// Parse command line arguments

	// Check for options we want to process before PrefsInit
	for (int i=1; i<argc; i++) {
		if (strcmp(argv[i], "--help") == 0) {
			usage(argv[0]);
		} else if (strcmp(argv[i], "--config") == 0) {
			argv[i++] = NULL;
			if (i < argc) {
				extern std::string UserPrefsPath; // from prefs_windows.cpp
				UserPrefsPath = to_tstring(argv[i]);
				argv[i] = NULL;
			}
		}
	}

	// Remove processed arguments
	for (int i=1; i<argc; i++) {
		int k;
		for (k=i; k<argc; k++)
			if (argv[k] != NULL)
				break;
		if (k > i) {
			k -= i;
			for (int j=i+k; j<argc; j++)
				argv[j-k] = argv[j];
			argc -= k;
		}
	}

	// Read preferences
	PrefsInit(NULL, argc, argv);
	boot_mark(BM_PREFS);
	PrefsAfterLoad();
#if USE_JIT
	// First start of a Windows build with the JIT (0.1.64): "jit" was off,
	// and could not be changed, in the builds before; on once
	if (!PrefsFindBool("jitwincheck")) {
		PrefsReplaceBool("jitwincheck", true);
		PrefsReplaceBool("jit", true);
		SavePrefs();
	}
#endif

	for (int i=1; i<argc; i++) {
		if (argv[i][0] == '-') {
			fprintf(stderr, "Unrecognized option '%s'\n", argv[i]);
			usage(argv[0]);
		}
	}

	// Settings checked before Mac OS starts (0.1.42): nothing else is set up
	// yet, so quitting is a plain return
	if (!pre_boot_check())
		return 0;

	// #chenchijung 2024/2/21: move vm_init(), memory allocation for Mac RAM and Mac ROM here to avoid "cannot map RAM: no Error" bug.
	//   caused by MSI afterburner (RIVA Tuner statistic tuner Server?). It is a workaround since I don't know why. But it works in my test env.
	//
	// ------------ Start of workaround --------------
	int sdl_flags = 0;
	// Initialize VM system
	vm_init();
#if SSS_COMMON_ENGINE
	if (PrefsFindBool("commonengine") && PrefsFindBool("jit") && !vm_mirror_init())
		fprintf(stderr, "WARNING: no place for the common engine's view of memory: ShapeShiftShaver's own translator is used\n");
#endif

	// Create area for Mac RAM
	RAMSize = PrefsFindInt32("ramsize");
	if (RAMSize <= 1000) {
		RAMSize *= 1024 * 1024;
	}
	if (RAMSize < 16 * 1024 * 1024) {
		WarningAlert(GetString(STR_SMALL_RAM_WARN));
		RAMSize = 16 * 1024 * 1024;
	}
#ifdef SSS_NOZERO
	// Low memory and kernel data (see above), then RAM and ROM together
	gZeroPage = (uint8 *)vm_acquire(0x10000);
	if (gZeroPage == VM_MAP_FAILED) {
		sprintf(str, GetString(STR_KD_SHMAT_ERR), "low memory");
		ErrorAlert(str);
		goto quit;
	}
	gKernelData = gZeroPage + 0xe000;		// where it is in its 64 KB in the Mac
	lowmem_mirror();
	RAMBaseHost = (uint8 *)vm_acquire(RAMSize + ROM_AREA_SIZE + ROM_ALIGNMENT);
	if (RAMBaseHost == VM_MAP_FAILED) {
		sprintf(str, GetString(STR_RAM_MMAP_ERR), strerror(errno));
		ErrorAlert(str);
		goto quit;
	}
	RAMBase = Host2MacAddr(RAMBaseHost);
	ROMBase = (RAMBase + RAMSize + ROM_ALIGNMENT - 1) & -ROM_ALIGNMENT;
	ROMBaseHost = Mac2HostAddr(ROMBase);
	ROMEnd = ROMBase + ROM_AREA_SIZE;
	ram_area_mapped = true;					// (one block: released with the RAM)
	D(bug("RAM area at %p (%08x), ROM at %08x\n", RAMBaseHost, RAMBase, ROMBase));
#else
	RAMBase = 0;
	if (vm_mac_acquire(RAMBase, RAMSize) < 0) {
		snprintf(str, sizeof(str), GetString(STR_RAM_MMAP_ERR), strerror(errno));
		ErrorAlert(str);
		goto quit;
	}
	RAMBaseHost = Mac2HostAddr(RAMBase);
	ram_area_mapped = true;
	D(bug("RAM area at %p (%08x)\n", RAMBaseHost, RAMBase));

	// Create area for Mac ROM
	if (vm_mac_acquire(ROM_BASE, ROM_AREA_SIZE) < 0) {
		snprintf(str, sizeof(str), GetString(STR_ROM_MMAP_ERR), strerror(errno));
		ErrorAlert(str);
		goto quit;
	}
	ROMBase = ROM_BASE;
	ROMBaseHost = Mac2HostAddr(ROMBase);
	rom_area_mapped = true;
	D(bug("ROM area at %p (%08x)\n", ROMBaseHost, ROMBase));
#endif

	if (RAMBase > ROMBase) {
		ErrorAlert(GetString(STR_RAM_HIGHER_THAN_ROM_ERR));
		goto quit;
	}
	//#chenchijung ----------------- end of workaround --------------

	// Check we are using a Windows NT kernel >= 4.0
	OSVERSIONINFO osvi;
	ZeroMemory(&osvi, sizeof(OSVERSIONINFO));
	osvi.dwOSVersionInfoSize = sizeof(OSVERSIONINFO);
	if (!GetVersionEx(&osvi)) {
		ErrorAlert("Could not determine OS type");
		QuitEmulator();
	}
	win_os = osvi.dwPlatformId;
	win_os_major = osvi.dwMajorVersion;
	if (win_os != VER_PLATFORM_WIN32_NT || win_os_major < 4) {
		ErrorAlert(GetString(STR_NO_WIN32_NT_4));
		QuitEmulator();
	}

	// Check that drivers are installed
	if (!check_drivers())
		QuitEmulator();

//	// Load win32 libraries
//	KernelInit();

	// Install keyboard hook to block Windows key if enabled in prefs, on a
	// thread of its own (SSS 0.1.60): a low-level hook runs in its thread's
	// message loop and every key of the whole system waits for it, so it
	// must not wait for the emulator thread, busy with Mac OS
	if (PrefsFindBool("reservewindowskey")) {
		HANDLE t = CreateThread(NULL, 0, winkey_thread, NULL, 0, NULL);
		if (t)
			CloseHandle(t);					// it lives until the program quits
	}

	// Initialize SDL system
	sdl_flags = 0; // #chenchijungtw move variable definition forward to avoid complication error
#ifdef USE_SDL_VIDEO
	sdl_flags |= SDL_INIT_VIDEO;
#endif
#ifdef USE_SDL_AUDIO
	sdl_flags |= SDL_INIT_AUDIO;
#endif
	assert(sdl_flags != 0);
	if (!sdl_init_subsystems(sdl_flags)) {
		char str[256];
		snprintf(str, sizeof(str), "Could not initialize SDL: %s.\n", SDL_GetError());
		ErrorAlert(str);
		goto quit;
	}
	atexit(SDL_Quit);

#ifdef ENABLE_MON
	// Initialize mon
	mon_init();
#endif

	// Install SIGSEGV handler for CPU emulator
	if (!sigsegv_install_handler(sigsegv_handler)) {
		snprintf(str, sizeof(str), GetString(STR_SIGSEGV_INSTALL_ERR), strerror(errno));
		ErrorAlert(str);
		goto quit;
	}

	// Get system info
	PVR = 0x00040000;			// Default: 604
	CPUClockSpeed = 100000000;	// Default: 100MHz
	BusClockSpeed = 100000000;	// Default: 100MHz
	TimebaseSpeed =  25000000;	// Default:  25MHz
	PVR = 0x000c0000;			// Default: 7400 (with AltiVec)
	D(bug("PVR: %08x (assumed)\n", PVR));
	{
		int pref_cpu_clock = PrefsFindInt32("cpuclock");
		if (pref_cpu_clock) CPUClockSpeed = 1000000 * pref_cpu_clock;
	}

	// Init system routines
	SysInit();

	// Show preferences editor (not when started again by a restart in Mac OS,
	// nor a second time after the check above)
	// Shift held while starting (r74): the settings window even with "nogui"
	if ((!PrefsFindBool("nogui") || (GetAsyncKeyState(VK_SHIFT) & 0x8000)) && !getenv("SSS_RELAUNCHED") && !settings_window_shown) {
		boot_user(true);					// the user's time, not the start-up's (0.1.55)
		const bool go_on = PrefsEditor();
		boot_user(false);
		if (!go_on)
			goto quit;
	}
	relaunched = getenv("SSS_RELAUNCHED") != NULL;	// network already tested (0.1.60)
	SetEnvironmentVariableA("SSS_RELAUNCHED", NULL);

#if !defined(MEM_BULK) && !defined(SSS_NOZERO)
	// Create areas for Kernel Data
	if (!kernel_data_init())
		goto quit;
#endif
	kernel_data = (KernelData *)Mac2HostAddr(KERNEL_DATA_BASE);
	emulator_data = &kernel_data->ed;
	KernelDataAddr = KERNEL_DATA_BASE;
	D(bug("Kernel Data at %p (%08x)\n", kernel_data, KERNEL_DATA_BASE));
	D(bug("Emulator Data at %p (%08x)\n", emulator_data, KERNEL_DATA_BASE + offsetof(KernelData, ed)));
	// The 68k DR emulator's areas come after SheepShaver's data, below (0.1.49)
	// Create area for SheepShaver data
	if (!SheepMem::Init()) {
		snprintf(str, sizeof(str), GetString(STR_SHEEP_MEM_MMAP_ERR), strerror(errno));
		ErrorAlert(str);
		goto quit;
	}

	// Mac OS's own second 68k emulator, the DR (Eric Traut), translates hot 68k
	// code into PowerPC code (setting jit68k). On Windows since 0.1.49: its code
	// copy and its cache at the addresses the ROM uses, inside the Mac memory
	// block after SheepShaver's data (the block is given out in order).
	// r73 (Alex, 21 Dec): 3D by the host's card and the 68k DR are on by
	// default. A settings file from before holds both as "false", written by
	// the program and not chosen: on once, and from then on the boxes decide
	if (!PrefsFindBool("defaults73")) {
		PrefsReplaceBool("defaults73", true);
		PrefsReplaceBool("raveaccel", true);
		PrefsReplaceBool("jit68k", true);
		PrefsReplaceBool("jit68kintelcheck", true);
		SavePrefs();
	}
	DRRequested = PrefsFindBool("jit68k") || getenv("SSS_DR_INTEL") != NULL;
	if (DRRequested) {
		if (vm_mac_acquire(DR_EMULATOR_BASE, DR_EMULATOR_SIZE) == 0) {
			dr_emulator_area_mapped = true;
			if (vm_mac_acquire(DR_CACHE_BASE, DR_CACHE_SIZE) == 0)
				dr_cache_area_mapped = true;
		}
		if (dr_cache_area_mapped) {
			DRCacheAddr = DR_CACHE_BASE;
			DREmulatorReady = true;
		} else {
			sprintf(str, GetString(STR_DR_CACHE_MMAP_ERR), strerror(errno));
			WarningAlert(str);				// Mac OS starts with the usual 68k emulator
		}
	}

	// Load Mac ROM
	rom_path = PrefsFindString("rom");
	rom_fh = CreateFile(rom_path && *rom_path ? rom_path : ROM_FILE_NAME,
						GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
						FILE_ATTRIBUTE_NORMAL, NULL);

	if (rom_fh == INVALID_HANDLE_VALUE) {
		rom_fh = CreateFile(ROM_FILE_NAME2,
							GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
							FILE_ATTRIBUTE_NORMAL, NULL);

		if (rom_fh == INVALID_HANDLE_VALUE) {
			ErrorAlert(GetString(STR_NO_ROM_FILE_ERR));
			goto quit;
		}
	}
	printf(GetString(STR_READING_ROM_FILE));
	rom_size = GetFileSize(rom_fh, NULL);
	rom_tmp = new uint8[ROM_SIZE];
	ReadFile(rom_fh, (void *)rom_tmp, ROM_SIZE, &actual, NULL);
	CloseHandle(rom_fh);
	
	// Decode Mac ROM
	if (!DecodeROM(rom_tmp, actual)) {
		if (rom_size != 4*1024*1024) {
			ErrorAlert(GetString(STR_ROM_SIZE_ERR));
			goto quit;
		} else {
			ErrorAlert(GetString(STR_ROM_FILE_READ_ERR));
			goto quit;
		}
	}
	delete[] rom_tmp;
	
	// Initialize native timers
	timer_init();

	// The network Mac OS will use, tested now (0.1.60, netcheck.h): the
	// machines it reached, remembered next to the PRAM file
	NetCheckSetFile(netcheck_path());
	if (!relaunched) {
		boot_user(true);					// a window may wait for the user
		NetCheckBeforeBoot();
		boot_user(false);
	}

	// Initialize everything
	boot_mark(BM_ROM);
	if (!InitAll(NULL))
		goto quit;
	boot_mark(BM_INIT);
	D(bug("Initialization complete\n"));

	// Write protect ROM
	vm_protect(ROMBaseHost, ROM_AREA_SIZE, VM_PAGE_READ);

	// Start 60Hz thread
	tick_thread_cancel = false;
	tick_thread_active = ((tick_thread = create_thread(tick_func)) != NULL);
	SetThreadPriority(tick_thread, THREAD_PRIORITY_ABOVE_NORMAL);
	D(bug("Tick thread installed (%ld)\n", tick_thread));

	// Start NVRAM watchdog thread
	memcpy(last_xpram, XPRAM, XPRAM_SIZE);
	nvram_wake = CreateEvent(NULL, TRUE, FALSE, NULL);
	nvram_thread_active = nvram_wake && ((nvram_thread = create_thread(nvram_func, NULL)) != NULL);
	SetThreadPriority(nvram_thread, THREAD_PRIORITY_BELOW_NORMAL);
	D(bug("NVRAM thread installed (%ld)\n", nvram_thread));

	// Get my thread ID and jump to ROM boot routine
	emul_thread = GetCurrentThread();
	D(bug("Jumping to ROM\n"));
	boot_mark(BM_EMUL);
	jump_to_rom(ROMBase + 0x310000);
	SetQuitReason("the emulator's main loop returned (no quit asked)");
	// A quit asked for never gets here (QuitEmulator ends the program):
	// a crash nobody reported yet. Say so instead of vanishing (0.1.37)
	if (!strncmp(QuitReasonText(), "the emulator's main loop", 24) && !getenv("SSS_NO_ALERTS"))
		ErrorAlert("ShapeShiftShaver stopped: Mac OS left the emulator's main loop without any quit asked, a crash in Mac OS or in ShapeShiftShaver. It quits now: disks closed, profile written (please send it).");
	D(bug("Returned from ROM\n"));

quit:
	Quit();
	return 0;
}


/*
 *  Cleanup and quit
 */

static void Quit(void)
{
	// Stop 60Hz thread, before the CPU goes (0.1.51: a tick in between
	// called TriggerInterrupt() on the CPU object being deleted)
	if (tick_thread_active) {
		tick_thread_cancel = true;
		wait_thread(tick_thread);
	}

	// Stop NVRAM watchdog thread
	if (nvram_thread_active) {
		SetEvent(nvram_wake);
		wait_thread(nvram_thread);
	}

	// Exit PowerPC emulation
	exit_emul_ppc();

	// Deinitialize everything
	ExitAll();

	// Delete SheepShaver globals
	SheepMem::Exit();

	// Delete RAM area
	if (ram_area_mapped)
		vm_mac_release(RAMBase, RAMSize);

	// Delete ROM area
	if (rom_area_mapped)
		vm_mac_release(ROMBase, ROM_AREA_SIZE);

	// Delete DR cache areas
	if (dr_emulator_area_mapped)
		vm_mac_release(DR_EMULATOR_BASE, DR_EMULATOR_SIZE);
	if (dr_cache_area_mapped)
		vm_mac_release(DR_CACHE_BASE, DR_CACHE_SIZE);

	// Delete Kernel Data area
	kernel_data_exit();

	// Exit system routines
	SysExit();

	// Exit preferences
	PrefsExit();

//	// Release win32 libraries
//	KernelExit();

#ifdef ENABLE_MON
	// Exit mon
	mon_exit();
#endif

	if (RelaunchRequested)
		relaunch();

	exit(0);
}


/*
 *  Initialize Kernel Data segments
 */

static HANDLE kernel_handle;				// Shared memory handle for Kernel Data
static DWORD allocation_granule;			// Minimum size of allocateable are (64K)
static DWORD kernel_area_size;				// Size of Kernel Data area

static bool kernel_data_init(void)
{
	char str[256];
	SYSTEM_INFO si;
	GetSystemInfo(&si);
	allocation_granule = si.dwAllocationGranularity;
	kernel_area_size = (KERNEL_AREA_SIZE + allocation_granule - 1) & -allocation_granule;

	char rcs[10];
	LPVOID kernel_addr;
	kernel_handle = CreateFileMapping(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, kernel_area_size, NULL);
	if (kernel_handle == NULL) {
		snprintf(rcs, sizeof(rcs), "%d", GetLastError());
		snprintf(str, sizeof(str), GetString(STR_KD_SHMGET_ERR), rcs);
		ErrorAlert(str);
		return false;
	}
	kernel_addr = (LPVOID)Mac2HostAddr(KERNEL_DATA_BASE & -allocation_granule);
	if (MapViewOfFileEx(kernel_handle, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, kernel_area_size, kernel_addr) != kernel_addr) {
		snprintf(rcs, sizeof(rcs), "%d", GetLastError());
		snprintf(str, sizeof(str), GetString(STR_KD_SHMAT_ERR), rcs);
		ErrorAlert(str);
		return false;
	}
	kernel_addr = (LPVOID)Mac2HostAddr(KERNEL_DATA2_BASE & -allocation_granule);
	if (MapViewOfFileEx(kernel_handle, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, kernel_area_size, kernel_addr) != kernel_addr) {
		snprintf(rcs, sizeof(rcs), "%d", GetLastError());
		snprintf(str, sizeof(str), GetString(STR_KD2_SHMAT_ERR), rcs);
		ErrorAlert(str);
		return false;
	}
	return true;
}


/*
 *  Deallocate Kernel Data segments
 */

static void kernel_data_exit(void)
{
	if (kernel_handle) {
		UnmapViewOfFile(Mac2HostAddr(KERNEL_DATA_BASE & -allocation_granule));
		UnmapViewOfFile(Mac2HostAddr(KERNEL_DATA2_BASE & -allocation_granule));
		CloseHandle(kernel_handle);
	}
}


/*
 *  Jump into Mac ROM, start 680x0 emulator
 */

void jump_to_rom(uint32 entry)
{
	init_emul_ppc();
	emul_ppc(entry);
}


/*
 *  Quit emulator (cause return from jump_to_rom)
 */

void QuitEmulator(void)
{
	Quit();
}


/*
 *  Pause/resume emulator
 */

void PauseEmulator(void)
{
	SuspendThread(emul_thread);
}

void ResumeEmulator(void)
{
	ResumeThread(emul_thread);
}


/*
 *  Dump 68k registers
 */

void Dump68kRegs(M68kRegisters *r)
{
	// Display 68k registers
	for (int i=0; i<8; i++) {
		printf("d%d: %08x", i, r->d[i]);
		if (i == 3 || i == 7)
			printf("\n");
		else
			printf(", ");
	}
	for (int i=0; i<8; i++) {
		printf("a%d: %08x", i, r->a[i]);
		if (i == 3 || i == 7)
			printf("\n");
		else
			printf(", ");
	}
}


/*
 *  Make code executable
 */

void MakeExecutable(int dummy, uint32 start, uint32 length)
{
	if ((start >= ROMBase) && (start < (ROMBase + ROM_SIZE)))
		return;
	FlushCodeCache(start, start + length);
}


/*
 *  NVRAM watchdog thread (saves NVRAM every minute)
 */

static void nvram_watchdog(void)
{
	if (memcmp(last_xpram, XPRAM, XPRAM_SIZE)) {
		memcpy(last_xpram, XPRAM, XPRAM_SIZE);
		SaveXPRAM();
	}
}

static DWORD nvram_func(void *arg)
{
	// (r77: one wait of a minute that quitting ends at once; it was sixty of a
	// second each, and quitting waited for the one under way)
	while (WaitForSingleObject(nvram_wake, 60000) == WAIT_TIMEOUT)
		nvram_watchdog();
	return 0;
}


/*
 *  60Hz thread (really 60.15Hz)
 */

bool tick_inhibit;
static DWORD tick_func(void *arg)
{
	int off_ticks = 0;					// ticks in a row with Mac OS's interrupts off
	int tick_counter = 0;
	uint64 start = GetTicks_usec();
	int64 ticks = 0;
	uint64 next = GetTicks_usec();

	while (!tick_thread_cancel) {

		// Wait
		next += 16625;
		int64 delay = next - GetTicks_usec();
		if (delay > 0)
			Delay_usec(delay);
		else if (delay < -16625)
			next = GetTicks_usec();
		if (tick_inhibit) continue;
		ticks++;

		// Pseudo Mac 1Hz interrupt, update local time
		if (++tick_counter > 60) {
			tick_counter = 0;
			WriteMacInt32(0x20c, TimerDateTime());
		}

		// Trigger 60Hz interrupt (TickStats: for the profile; not counted
		// while one of our message boxes pauses Mac OS, 0.1.47)
		const bool count_tick = !prof_box_open;
		TickStats[0] += count_tick;
		// Mac OS in an interrupt: wait for it to come out, as a real Mac's VIA
		// keeps the tick waiting (main_unix.cpp, 0.1.44)
		if (ReadMacInt32(XLM_IRQ_NEST) != 0 && off_ticks == 0) {
			const uint64 limit = next + 16625 - 2000;
			for (int w = 0; ReadMacInt32(XLM_IRQ_NEST) != 0 && !tick_thread_cancel; w++) {
				if (GetTicks_usec() >= limit)
					break;
				Delay_usec(w < 16 ? 250 : 1000);
			}
			if (ReadMacInt32(XLM_IRQ_NEST) == 0)
				TickStats[4] += count_tick;	// late, not lost
		}
		if (ReadMacInt32(XLM_IRQ_NEST) == 0) {
			off_ticks = 0;
			if (InterruptFlags & INTFLAG_VIA) {
				TickStats[2] += count_tick;	// the previous tick still waits: one is lost
				if (count_tick) owe_tick();	// (Mac OS's clock gets it back, 0.1.56)
			}
			SetInterruptFlag(INTFLAG_VIA);
			TriggerInterrupt();
		} else {
			TickStats[1] += count_tick;		// Mac OS still in an interrupt: lost
			if (count_tick) owe_tick();
			// Off for half a second: Mac OS is stuck there. Still wake the
			// emulator's thread so that it handles the window (main_unix.cpp, 0.1.29)
			if (++off_ticks >= 30)
				TriggerInterrupt();
		}
	}

	uint64 end = GetTicks_usec();
	D(bug("%lu ticks in %lu usec = %f ticks/sec\n", (unsigned long)ticks, (unsigned long)(end - start), ticks * 1000000.0 / (end - start)));
	return 0;
}


/*
 *  Mutexes
 */

struct B2_mutex {
	mutex_t m;
};

B2_mutex *B2_create_mutex(void)
{
	return new B2_mutex;
}

void B2_lock_mutex(B2_mutex *mutex)
{
	mutex->m.lock();
}

void B2_unlock_mutex(B2_mutex *mutex)
{
	mutex->m.unlock();
}

void B2_delete_mutex(B2_mutex *mutex)
{
	delete mutex;
}


/*
 *  Interrupt flags (must be handled atomically!)
 */

volatile uint32 InterruptFlags = 0;
static mutex_t intflags_mutex;

void SetInterruptFlag(uint32 flag)
{
	intflags_mutex.lock();
	InterruptFlags |= flag;
	intflags_mutex.unlock();
}

void ClearInterruptFlag(uint32 flag)
{
	intflags_mutex.lock();
	InterruptFlags &= ~flag;
	intflags_mutex.unlock();
}


/*
 *  Disable interrupts
 */

void DisableInterrupt(void)
{
	WriteMacInt32(XLM_IRQ_NEST, int32(ReadMacInt32(XLM_IRQ_NEST)) + 1);
}


/*
 *  Enable interrupts
 */

void EnableInterrupt(void)
{
	WriteMacInt32(XLM_IRQ_NEST, int32(ReadMacInt32(XLM_IRQ_NEST)) - 1);
}


/*
 *  Helpers to share 32-bit addressable data with MacOS
 */

bool SheepMem::Init(void)
{
	// Size of a native page
	page_size = vm_get_page_size();

	// Allocate SheepShaver globals
#ifdef SSS_NOZERO
	uint8 *adr = (uint8 *)vm_acquire(size);	// anywhere below 2 GB (vm_alloc.cpp)
	if (adr == VM_MAP_FAILED)
		return false;
	base = Host2MacAddr(adr);
#endif
	proc = base;
#ifndef SSS_NOZERO
	if (vm_mac_acquire(base, size) < 0)
		return false;
#endif

	// Allocate page with all bits set to 0, right in the middle
	// This is also used to catch undesired overlaps between proc and data areas
	zero_page = proc + (size / 2);
	Mac_memset(zero_page, 0, page_size);
	if (vm_protect(Mac2HostAddr(zero_page), page_size, VM_PAGE_READ) < 0)
		return false;

	// Allocate alternate stack for PowerPC interrupt routine
#ifdef SSS_NOZERO
	uint8 *stk = (uint8 *)vm_acquire(SIG_STACK_SIZE);
	if (stk == VM_MAP_FAILED)
		return false;
	sig_stack = Host2MacAddr(stk);
#else
	sig_stack = base + size;
	if (vm_mac_acquire(sig_stack, SIG_STACK_SIZE) < 0)
		return false;

	// One fixed area for the screen, right after (as on macOS). Mac memory is
	// one block here, given out in order: the screen could not be taken again
	// at its old address when Monitors changed the depth or the size
	// ("Assertion failed ... vm_alloc.cpp ... addr_mac >= mapAddr", 0.1.49)
	if (vm_init_reserved(Mac2HostAddr(sig_stack + SIG_STACK_SIZE)) < 0)
		return false;
#endif

	data = base + size;
	return true;
}

void SheepMem::Exit(void)
{
	if (data) {
		// Delete SheepShaver globals
		vm_mac_release(base, size);

		// Delete alternate stack for PowerPC interrupt routine
		vm_mac_release(sig_stack, SIG_STACK_SIZE);
	}
}


/*
 *  Get the main window handle
 */

#ifdef USE_SDL_VIDEO
#if !SDL_VERSION_ATLEAST(3, 0, 0)
#include <SDL_syswm.h>
#endif
extern SDL_Window *sdl_window;
HWND GetMainWindowHandle(void)
{
	if (!sdl_window) {
		return NULL;
	}
#if SDL_VERSION_ATLEAST(3, 0, 0)
	SDL_PropertiesID props = SDL_GetWindowProperties(sdl_window);
	return (HWND)SDL_GetPointerProperty(props, "SDL.window.cocoa.window", NULL);
#else
	SDL_SysWMinfo wmInfo;
	SDL_VERSION(&wmInfo.version);
	return SDL_GetWindowWMInfo(sdl_window, &wmInfo) ? wmInfo.info.win.window : NULL;
#endif
}
#endif


/*
 *  Display alert
 */

static void display_alert(int title_id, const char *text, int flags, bool back_after = true)
{
	// Never under the full-screen picture, which comes back after; Mac OS
	// waits meanwhile, and the profile says so (0.1.47)
	const int was = VideoBoxBegin();
	prof_box_begin(text);
	HWND hMainWnd = GetMainWindowHandle();
	MessageBox(hMainWnd, text, GetString(title_id), MB_OK | flags);
	prof_box_end();
	if (back_after)
		VideoBoxEnd(was);
}


/*
 *  Display error alert
 */

// (r77: "nogui" only means that the settings window does not open at start; it
// hid every message, and the program then ended without a word)

void ErrorAlert(const char *text)
{
	fprintf(stderr, "Error: %s\n", text);
	if (getenv("SSS_NO_ALERTS"))
		return;

	display_alert(STR_ERROR_ALERT_TITLE, text, MB_ICONSTOP, false);	// the end quits
}


/*
 *  Display warning alert
 */

void WarningAlert(const char *text)
{
	fprintf(stderr, "Warning: %s\n", text);
	if (getenv("SSS_NO_ALERTS"))
		return;

	display_alert(STR_WARNING_ALERT_TITLE, text, MB_ICONINFORMATION);
}


/*
 *  Display choice alert
 */

bool ChoiceAlert(const char *text, const char *pos, const char *neg)
{
	printf(GetString(STR_SHELL_WARNING_PREFIX), text);
	return false;	//!!
}

/*
 *  Low level keyboard hook allowing us to intercept events involving the Windows key
 */
static LRESULT CALLBACK low_level_keyboard_hook(int nCode, WPARAM wParam, LPARAM lParam)
{
	// Not a relevant event, immediately pass it on
	if (nCode != HC_ACTION)
        return CallNextHookEx(keyboard_hook, nCode, wParam, lParam);

	KBDLLHOOKSTRUCT *p = (KBDLLHOOKSTRUCT *)lParam;
	switch (wParam) {
		case WM_KEYDOWN:
		case WM_KEYUP:
		case WM_SYSKEYDOWN:		// (the Windows key while Alt is held: 0.1.66)
		case WM_SYSKEYUP:
			// Intercept left/right windows keys when we have keyboard focus so Windows doesn't handle them.
			// SSS 0.1.66: a press goes whole to us or whole to Windows, decided at its
			// first down: its up follows it whatever has the focus then (before, a
			// key-down taken here and a key-up left to Windows, or the reverse, left
			// Mac OS or Windows itself with the key down: Command stuck, and "held"
			// at the next start). The hook also keeps the keys' real state.
			if (p->vkCode == VK_LWIN || p->vkCode == VK_RWIN) {
				const int k = p->vkCode == VK_RWIN;
				const bool down = wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN;
				static bool ours[2];
				if (down && !winkey_down[k]) {			// a new press (not a repeat)
					bool focus = false;
#ifdef USE_SDL_VIDEO
					focus = sdl_window && (SDL_GetWindowFlags(sdl_window) & SDL_WINDOW_INPUT_FOCUS);
#endif
					ours[k] = focus;
				}
				winkey_down[k] = down;
				const bool intercept_event = ours[k];
				if (!down)
					ours[k] = false;

				// If we've determined we should intercept the event, intercept it. But pass the event onto SDL so SheepShaver handles it.
				if (intercept_event) {
					SDL_Event e;
					memset(&e, 0, sizeof(e));
					e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
#if SDL_VERSION_ATLEAST(3, 0, 0)
					e.key.key = (p->vkCode == VK_LWIN) ? SDLK_LGUI : SDLK_RGUI;
					e.key.scancode = (p->vkCode == VK_LWIN) ? SDL_SCANCODE_LGUI : SDL_SCANCODE_RGUI;
#else
					e.key.keysym.sym = (p->vkCode == VK_LWIN) ? SDLK_LGUI : SDLK_RGUI;
					e.key.keysym.scancode = (p->vkCode == VK_LWIN) ? SDL_SCANCODE_LGUI : SDL_SCANCODE_RGUI;
#endif
					SDL_PushEvent(&e);
					return 1;
				}
			}
			break;
	}

	// If we fall here, we weren't supposed to intercept it.
	return CallNextHookEx(keyboard_hook, nCode, wParam, lParam);
}
