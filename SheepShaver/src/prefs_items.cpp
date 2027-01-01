/*
 *  prefs_items.cpp - Common preferences items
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

#include "sys.h"
#include "prefs.h"


// Common preferences items (those which exist on all platforms)
prefs_desc common_prefs_items[] = {
	{"disk", TYPE_STRING, true,         "device/file name of Mac volume"},
	{"usbdisk", TYPE_STRING, true,	"a real disk used directly, by volume name or UUID: mounted when plugged in, ejected with the Trash (Linux, macOS; 0.1.61)"},
	{"floppy", TYPE_STRING, true,       "device/file name of Mac floppy drive"},
	{"cdrom", TYPE_STRING, true,        "device/file names of Mac CD-ROM drive"},
	{"extfs", TYPE_STRING, false,       "root path of ExtFS"},
	{"scsi0", TYPE_STRING, false,       "SCSI target for Mac SCSI ID 0"},
	{"scsi1", TYPE_STRING, false,       "SCSI target for Mac SCSI ID 1"},
	{"scsi2", TYPE_STRING, false,       "SCSI target for Mac SCSI ID 2"},
	{"scsi3", TYPE_STRING, false,       "SCSI target for Mac SCSI ID 3"},
	{"scsi4", TYPE_STRING, false,       "SCSI target for Mac SCSI ID 4"},
	{"scsi5", TYPE_STRING, false,       "SCSI target for Mac SCSI ID 5"},
	{"scsi6", TYPE_STRING, false,       "SCSI target for Mac SCSI ID 6"},
	{"screen", TYPE_STRING, false,      "video mode"},
	{"windowmodes", TYPE_INT32, false,  "bitmap of allowed window video modes"},
	{"screenmodes", TYPE_INT32, false,  "bitmap of allowed fullscreen video modes"},
	{"seriala", TYPE_STRING, false,     "device name of Mac serial port A"},
	{"serialb", TYPE_STRING, false,     "device name of Mac serial port B"},
	{"rom", TYPE_STRING, false,         "path of ROM file"},
	{"bootdrive", TYPE_INT32, false,    "boot drive number"},
	{"bootdriver", TYPE_INT32, false,   "boot driver number"},
	{"ramsize", TYPE_INT32, false,      "size of Mac RAM in bytes"},
	{"frameskip", TYPE_INT32, false,    "number of frames to skip in refreshed video modes"},
	{"framesync", TYPE_BOOLEAN, false,  "screen updates in step with Mac OS: each one whole, at even intervals (false = the old way)"},
	{"gfxaccel", TYPE_BOOLEAN, false,   "turn on QuickDraw acceleration"},
	{"nativeblockmove", TYPE_BOOLEAN, false, "BlockMove from PowerPC code copied by the host (0.1.46)"},
	{"gfxstretch", TYPE_BOOLEAN, false, "CopyBits stretched by a whole factor done by the host (r70)"},
	{"sssh", TYPE_BOOLEAN, false, "Gestalt 'SSSh': a page of the web asked by a Mac program (Plume) is fetched by this computer, encryption included (r80)"},
	{"sssw", TYPE_BOOLEAN, false, "Gestalt 'SSSw': a dragged window shown as a picture by the host, for UX fixer (r76)"},
	{"quickstart", TYPE_BOOLEAN, false, "start without Mac OS's 1 s wait for USB devices (there is no USB here; 0.1.55)"},
	{"fastcachescan", TYPE_BOOLEAN, false, "the File Manager's disk-cache searches done by the host (0.1.55)"},
	{"idlenaps", TYPE_BOOLEAN, false,   "short naps while Mac OS settles after work, sleep after 50 ms (false = fully awake those 50 ms; 0.1.57)"},
	{"battery", TYPE_BOOLEAN, false,    "on a laptop, Mac OS knows the battery and the mains: its menu bar shows them, as on a PowerBook (false = a Mac without a battery; r91)"},
	{"netwake", TYPE_BOOLEAN, false,    "while TCP data moves, WaitNextEvent sleeps one tick at most: the Finder's copies by AppleShare no longer wait 10 ticks after each piece (false = as Mac OS does; r88)"},
	{"nocdrom", TYPE_BOOLEAN, false,    "don't install CD-ROM driver"},
	{"nonet", TYPE_BOOLEAN, false,      "don't use Ethernet"},
	{"netcheck", TYPE_BOOLEAN, false,   "test the network before Mac OS starts: macOS permission, machines Mac OS reached, Internet (0.1.60)"},
	{"nosound", TYPE_BOOLEAN, false,    "don't enable sound output"},
	{"chime", TYPE_BOOLEAN, false,      "play the startup sound (chimefile)"},
	{"chimefile", TYPE_STRING, false,   "startup sound, WAV (default startup.wav: next to the app, ROM or program)"},
	{"nogui", TYPE_BOOLEAN, false,      "until r79: no settings window at start; kept for the older versions that share this file (settingsatstart)"},
	{"settingsatstart", TYPE_BOOLEAN, false, "the settings window at each start, not only at the first (r80; while Mac OS runs: hotkey + comma)"},
	{"settingswindow", TYPE_STRING, false, "no effect since 0.1.53 (the settings window that is the same on every system is the only one); kept so older settings files load"},
	{"noclipconversion", TYPE_BOOLEAN, false, "don't convert clipboard contents"},
	{"ignoresegv", TYPE_BOOLEAN, false, "ignore illegal memory accesses"},
	{"ignoreillegal", TYPE_BOOLEAN, false, "ignore illegal instructions"},
	{"opttabswitch", TYPE_BOOLEAN, false, "Option-Tab is Command-Tab for Mac OS: its application switch (r72)"},
	{"callbackskip", TYPE_BOOLEAN, false, "a call-back of system code whose code is gone returns at once (r72)"},
	{"raveaccel", TYPE_BOOLEAN, false, "3D (RAVE) for Mac OS's programs through the host's OpenGL (r72; on since r73)"},
	{"defaults73", TYPE_BOOLEAN, false, "r73: raveaccel and jit68k were switched on once in this settings file"},
	{"defaults82", TYPE_BOOLEAN, false, "r82: ravebright was moved once to the new list (100, 130, 145, 160) in this settings file"},
	{"ravebright", TYPE_INT32, false,  "with raveaccel: brightness of the 3D pictures on the screen in percent, 100 = as drawn (r75)"},
	{"glaccel", TYPE_BOOLEAN, false, "with raveaccel: Mac OS's OpenGL drawn by the host's graphics card (r87, a first version)"},
	{"raveonly", TYPE_BOOLEAN, false, "with raveaccel: Apple's own RAVE engines are not listed after ours (r72)"},
	{"crashstop", TYPE_BOOLEAN, false, "a program that runs into data is stopped as on a real Mac (r69)"},
	{"jit", TYPE_BOOLEAN, false,        "enable JIT compiler"},
	{"profile", TYPE_BOOLEAN, false,    "write where the time goes at quit (ShapeShiftShaver-*-profile-*.txt)"},
	{"profileeverysession", TYPE_BOOLEAN, false, "a profile every session became the default once (0.1.48)"},
	{"profilenext", TYPE_BOOLEAN, false, "profile the next session only, then this setting turns itself off"},
	{"jitthreshold", TYPE_INT32, false, "JIT: runs in the interpreter before compiling (0 = automatic)"},
	{"jitfastfpu", TYPE_BOOLEAN, false, "JIT: old native FPU/AltiVec-float code (faster, not G4-exact)"},
	{"jit68k", TYPE_BOOLEAN, false,     "enable 68k DR emulator"},
	{"jit68kmap", TYPE_BOOLEAN, false,  "68k DR emulator: its map of translated code sized for the Mac's RAM (r74)"},
	{"jit68kintelcheck", TYPE_BOOLEAN, false, "Intel processors: a 68k DR setting left on before 0.1.38 was turned off once"},
	{"jitwincheck", TYPE_BOOLEAN, false, "Windows: the JIT, off in the builds without it (before 0.1.64), turned on once"},
	{"ramzero", TYPE_BOOLEAN, false,    "Mac RAM at address 0 as on a real Mac (Apple silicon; false = old place 0x10000000)"},
	{"restartrelaunch", TYPE_BOOLEAN, false, "Restart in Mac OS starts a fresh ShapeShiftShaver (false = Mac OS restarts inside the running one, as upstream)"},
	{"busycursor", TYPE_BOOLEAN, false, "Clock cursor over the window when Mac OS has not taken a click or key for 2 s"},
	{"rightbutton", TYPE_STRING, false, "Right mouse button: ctrlclick (Control-click: Mac OS contextual menus) or button2 (second ADB button, as SheepShaver)"},
	{"middlebutton", TYPE_STRING, false, "Middle mouse button: f13 (the F13 key, for hot keys) or button3 (third ADB button, as SheepShaver)"},
	{"keyboardtype", TYPE_INT32, false, "hardware keyboard type"},
	{"hardcursor", TYPE_BOOLEAN, false, "hardware mouse cursor"},
	{"hotkey", TYPE_INT32, false,       "hotkey modifier"},
	{"scale_nearest",TYPE_BOOLEAN,false,"nearest neighbor scaling"},
	{"scale_integer",TYPE_BOOLEAN,false,"integer scaling"},
	{"scaling", TYPE_STRING, false,     "enlarged screen at other than whole multiples: sharp (default) or smooth"},
	{"scalinglight", TYPE_BOOLEAN, false, "enlarged screen mixed in light by the processor (true), or by the GPU (false: faster, thin bright lines darker)"},
	{"cpuclock", TYPE_INT32, 0,			"CPU clock [MHz] of system info"},
	{"yearofs", TYPE_INT32, 0,			"year offset"},
	{"dayofs", TYPE_INT32, 0,			"day offset"},
	{"mag_rate", TYPE_STRING, 0,			"rate of magnification"},
	{"gammaramp", TYPE_STRING, false,	"gamma ramp (on, off or fullscreen)"},
	{"swap_opt_cmd", TYPE_BOOLEAN, false,	"swap option and command key"},
	{"modkeys", TYPE_STRING, false,	"what the Ctrl, Alt and Windows/Super/Command keys give Mac OS: c control, o option, m command (0.1.60)"},
	{"host_domain", TYPE_STRING, true,	"handle DNS requests for this domain on the host (slirp only)"},
	{"redir", TYPE_STRING, true,		"port forwarding for slirp"},
	{"redirfromanywhere", TYPE_BOOLEAN, false, "redirected ports also take connections from outside the local network (0.1.54)"},
	{"title", TYPE_STRING, false,	"window title"},
	{"sound_buffer", TYPE_INT32, false,	"sound buffer length"},
	{"name_encoding", TYPE_INT32, false,	"file name encoding"},
	{"init_grab", TYPE_BOOLEAN, false,	"initially grabbing mouse"},
	{"commonengine", TYPE_BOOLEAN, false, "PowerPC code run by the translator shared with Ptolemy-Ports (r80, Intel and AMD; for tests)"},
	{"autograb", TYPE_BOOLEAN, false,	"the mouse is captured while a program reads it itself (InputSprocket games; r80)"},
	{"mackeys", TYPE_BOOLEAN, false,	"the whole keyboard is Mac OS's while its window is in front: the desktop's shortcuts rest (Linux, macOS; r94)"},
	{"mousekept", TYPE_BOOLEAN, false,	"in full screen the mouse stays in the Mac's screen: the corners are Mac OS's (r80)"},
	{"keepsize", TYPE_BOOLEAN, false,	"the screen size chosen in Mac OS (Monitors) is kept in the settings at Shut Down and Restart (r80)"},
	{NULL, TYPE_END, false, NULL} // End of list
};

/*
 *  Set default values for preferences items
 */

void AddPrefsDefaults(void)
{
#ifndef PREFS_EDITOR
	SysAddSerialPrefs();
#endif
	PrefsAddInt32("bootdriver", 0);
	PrefsAddInt32("bootdrive", 0);
	// ShapeShiftShaver defaults = a setup that works for Mac OS 9.0.4 out of
	// the box (Alex, 30 Nov 2026): 256 MB, 1024x768 window, dynamic refresh,
	// network on (slirp: no privileges needed), CD-ROM polling off.
	PrefsAddInt32("ramsize", 256 * 1024 * 1024);
	PrefsAddInt32("frameskip", 0);			// "Dynamic"
	PrefsAddBool("framesync", true);		// 0.1.26: smooth moving windows
	PrefsAddString("screen", "win/1024/768");	// (a new settings file: win/0/0, the room available)
	PrefsAddBool("keepsize", true);
	PrefsAddString("ether", "slirp");
	PrefsAddBool("gfxaccel", true);
	PrefsAddBool("nativeblockmove", true);
	PrefsAddBool("gfxstretch", true);
	PrefsAddBool("sssw", true);
	PrefsAddBool("sssh", true);
	PrefsAddBool("quickstart", true);		// 0.1.55: no 1 s USB wait at every start
	PrefsAddBool("fastcachescan", true);	// 0.1.55: FlushFile, SetEOF: cache searched by the host
	PrefsAddBool("idlenaps", true);			// 0.1.57: much less host processor while Mac OS rests
	PrefsAddBool("battery", true);			// r91: a laptop's battery is the Mac's (main.cpp)
	PrefsAddBool("netwake", true);			// r88: copies do not wait for the clock (ether.cpp)
	PrefsAddBool("nocdrom", false);			// 0.1.51: CD-ROM driver on (upstream's default): physical
											// discs, and files dropped on the window, mount (issue 5)
	PrefsAddBool("nonet", false);
	PrefsAddBool("netcheck", true);		// 0.1.60: problems shown before Mac OS starts
	PrefsAddBool("nosound", false);
	PrefsAddBool("chime", true);			// startup.wav, see SDL/startup_sound.h
	PrefsAddBool("nogui", false);			// (settingsatstart: no default here, prefs.cpp looks whether the file has it)
	PrefsAddBool("noclipconversion", false);
	PrefsAddBool("ignoresegv", true);
	PrefsAddBool("ignoreillegal", true);
	PrefsAddBool("crashstop", true);
	PrefsAddBool("callbackskip", true);
	PrefsAddBool("raveaccel", true);		// r73 (Alex, 21 Dec): on, a box in the settings window
	PrefsAddBool("defaults73", false);		// r73: a settings file from before gets both new defaults once
	PrefsAddBool("raveonly", false);
	PrefsAddBool("defaults82", false);		// r82: PrefsNewDefaults, below
	PrefsAddInt32("ravebright", 145);		// r82 (Alex, 26 Dec): as a Mac's monitor showed it
	PrefsAddBool("commonengine", false);
	PrefsAddBool("autograb", true);			// r80: Unreal turns with the mouse, no key to know
	PrefsAddBool("mackeys", true);			// r94: no shortcut leaves for the desktop (Alex, 1 Jan 2027)
#ifdef __APPLE__
	PrefsAddBool("opttabswitch", true);		// Command-Tab is macOS's own there
#else
	PrefsAddBool("opttabswitch", false);
#endif

#if USE_JIT
	// JIT compiler specific options
	PrefsAddBool("jit", true);
	PrefsAddBool("jitfastfpu", false);		// exact (G4) results by default
#else
	PrefsAddBool("jit", false);
#endif
	PrefsAddBool("jit68k", true);			// r73 (Alex, 21 Dec): on by default
	PrefsAddBool("jit68kmap", false);		// r74, rom_patches.cpp: for tests, no gain measured yet
	PrefsAddBool("jit68kintelcheck", true);	// 0.1.38, main_unix.cpp (r73: a new file has nothing to check)
	PrefsAddBool("jitwincheck", false);		// 0.1.64, main_windows.cpp
	PrefsAddBool("profile", true);			// B0 profiler, every session since 0.1.48 (Alex)
	PrefsAddBool("profileeverysession", false);	// 0.1.48: settings files before it switched once
	PrefsAddBool("profilenext", true);		// a first profile after install or update (Alex, 4 Dec)
	PrefsAddInt32("jitthreshold", 0);		// tiered JIT, 0 = automatic (50, Rosetta 500)
	PrefsAddBool("ramzero", true);			// 0.1.18: RAM at Mac address 0 (direct addressing too)
	PrefsAddBool("restartrelaunch", true);	// 0.1.20: Restart = clean quit + fresh start
	PrefsAddBool("busycursor", true);		// 0.1.20: Mac OS not taking clicks
	PrefsAddString("rightbutton", "ctrlclick");	// 0.1.23: right button = Control-click
	PrefsAddString("middlebutton", "f13");	// 0.1.25: middle button = F13 key
	PrefsAddString("scaling", "sharp");		// 0.1.39: enlarged screen (full screen)
	PrefsAddBool("scalinglight", true);		// 0.1.41: mixed in light (scale_linear.h)

	PrefsAddInt32("keyboardtype", 5);

	// 0.1.34 (Alex): no swap on every host. A Mac keyboard on Linux or Windows
	// reports Command as Super/Windows and Option as Alt: Command stays Command.
	// (A PC keyboard's Alt sits where Command is: tick the swap for that one.)
	PrefsAddBool("swap_opt_cmd", false);
}


/*
 *  Right after the settings file is read (main_unix.cpp, main_windows.cpp),
 *  before any settings window: one-time changes of defaults
 */

void PrefsAfterLoad(void)
{
	// A profile every session (0.1.48, Alex: freezes and crashes went
	// unrecorded in sessions without one). Files written before hold
	// "profile false" (every setting is written out): switched on once;
	// "No profile" chosen after that stays
	if (!PrefsFindBool("profileeverysession")) {
		PrefsReplaceBool("profileeverysession", true);
		PrefsReplaceBool("profile", true);
		SavePrefs();
	}
}


/*
 *  Defaults that changed: once in a settings file from before, which holds the
 *  old ones as if they had been chosen; from then on the window decides
 */

void PrefsNewDefaults(void)
{
	const bool r73 = !PrefsFindBool("defaults73"), r82 = !PrefsFindBool("defaults82");
	// r73 (Alex, 21 Dec): 3D by the host's card and the 68k DR are on
	// (r77: on Apple silicon too; r73-r76 did it on Intel processors only)
	if (r73) {
		PrefsReplaceBool("defaults73", true);
		PrefsReplaceBool("raveaccel", true);
		PrefsReplaceBool("jit68k", true);
		PrefsReplaceBool("jit68kintelcheck", true);
	}
	// r82 (Alex, 26 Dec): 3D brightness 145 %, and a shorter list
	if (r82) {
		const int32 b = PrefsFindInt32("ravebright");
		PrefsReplaceBool("defaults82", true);
		PrefsReplaceInt32("ravebright", b == 120 ? 130 : b > 145 ? 160 : 145);
	}
	if ((r73 || r82) && !PrefsFirstLaunch)		// (then the window saves, or nothing)
		SavePrefs();
}
