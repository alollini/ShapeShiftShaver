/*
 *  prefs_items.cpp - Common preferences items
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

#include "sysdeps.h"

#include "sys.h"
#include "prefs.h"


// Common preferences items (those which exist on all platforms)
// Except for "disk", "floppy", "cdrom", "scsiX", "screen", "rom" and "ether",
// these are guaranteed to be in the prefs.
prefs_desc common_prefs_items[] = {
	{"displaycolordepth", TYPE_INT32, false, "display color depth"},
	{"disk", TYPE_STRING, true,       "device/file name of Mac volume"},
	{"usbdisk", TYPE_STRING, true,	"a real disk used directly, by volume name or UUID: mounted when plugged in, ejected with the Trash (Linux, macOS; 0.1.61)"},
	{"floppy", TYPE_STRING, true,     "device/file name of Mac floppy drive"},
	{"cdrom", TYPE_STRING, true,      "device/file names of Mac CD-ROM drive"},
	{"extfs", TYPE_STRING, false,     "root path of ExtFS"},
	{"scsi0", TYPE_STRING, false,     "SCSI target for Mac SCSI ID 0"},
	{"scsi1", TYPE_STRING, false,     "SCSI target for Mac SCSI ID 1"},
	{"scsi2", TYPE_STRING, false,     "SCSI target for Mac SCSI ID 2"},
	{"scsi3", TYPE_STRING, false,     "SCSI target for Mac SCSI ID 3"},
	{"scsi4", TYPE_STRING, false,     "SCSI target for Mac SCSI ID 4"},
	{"scsi5", TYPE_STRING, false,     "SCSI target for Mac SCSI ID 5"},
	{"scsi6", TYPE_STRING, false,     "SCSI target for Mac SCSI ID 6"},
	{"screen", TYPE_STRING, false,    "video mode"},
	{"seriala", TYPE_STRING, false,   "device name of Mac serial port A"},
	{"serialb", TYPE_STRING, false,   "device name of Mac serial port B"},
	{"ether", TYPE_STRING, false,     "device name of Mac ethernet adapter"},
	{"etherconfig", TYPE_STRING, false,"path of network config script"},
	{"udptunnel", TYPE_BOOLEAN, false, "tunnel all network packets over UDP"},
	{"udpport", TYPE_INT32, false,    "IP port number for tunneling"},
	{"udpappletalkonly", TYPE_BOOLEAN, false, "tunnel only AppleTalk over UDP, other packets use ether"},
	{"redir", TYPE_STRING, true,      "port forwarding for slirp"},
	{"netcheck", TYPE_BOOLEAN, false, "test the network before Mac OS starts: macOS permission, machines Mac OS reached, Internet (SSS 0.1.60)"},
	{"redirfromanywhere", TYPE_BOOLEAN, false, "redirected ports also take connections from outside the local network"},
	{"rom", TYPE_STRING, false,       "path of ROM file"},
	{"bootdrive", TYPE_INT32, false,  "boot drive number"},
	{"bootdriver", TYPE_INT32, false, "boot driver number"},
	{"ramsize", TYPE_INT32, false,    "size of Mac RAM in bytes"},
	{"frameskip", TYPE_INT32, false,  "number of frames to skip in refreshed video modes"},
	{"modelid", TYPE_INT32, false,    "Mac Model ID (Gestalt Model ID minus 6)"},
	{"cpu", TYPE_INT32, false,        "CPU type (0 = 68000, 1 = 68010 etc.)"},
	{"fpu", TYPE_BOOLEAN, false,      "enable FPU emulation"},
	{"nocdrom", TYPE_BOOLEAN, false,  "don't install CD-ROM driver"},
	{"nosound", TYPE_BOOLEAN, false,  "don't enable sound output"},
	{"noclipconversion", TYPE_BOOLEAN, false, "don't convert clipboard contents"},
	{"nogui", TYPE_BOOLEAN, false,      "until r79: no settings window at start; kept for the older versions that share this file (settingsatstart)"},
	{"settingsatstart", TYPE_BOOLEAN, false, "the settings window at each start, not only at the first (r80; while Mac OS runs: hotkey + comma)"},
	{"jit", TYPE_BOOLEAN, false,         "enable JIT compiler"},
	{"jitfpu", TYPE_BOOLEAN, false,      "enable JIT compilation of FPU instructions"},
	{"jitdebug", TYPE_BOOLEAN, false,    "enable JIT debugger (requires mon builtin)"},
	{"jitcachesize", TYPE_INT32, false,  "translation cache size in KB"},
	{"jitlazyflush", TYPE_BOOLEAN, false, "enable lazy invalidation of translation cache"},
	{"jitinline", TYPE_BOOLEAN, false,   "enable translation through constant jumps"},
	{"jitblacklist", TYPE_STRING, false, "blacklist opcodes from translation"},
	{"keyboardtype", TYPE_INT32, false, "hardware keyboard type"},
	{"keycodes", TYPE_BOOLEAN, false, "use keycodes rather than keysyms to decode keyboard"},
	{"keycodefile", TYPE_STRING, false, "path of keycode translation file"},
	{"mousewheelmode", TYPE_INT32, false, "mouse wheel support (0=page up/down, 1=cursor up/down)"},
	{"mousewheellines", TYPE_INT32, false, "number of lines to scroll in mouse wheel mode 1"},
	{"hotkey",TYPE_INT32,false,"hotkey modifier"},
	{"mackeys", TYPE_BOOLEAN, false,	"the whole keyboard is Mac OS's while its window is in front: the desktop's shortcuts rest (Linux, macOS; r94)"},
	{"mousekept", TYPE_BOOLEAN, false, "in full screen the mouse stays in the Mac's screen: the corners are Mac OS's (r80)"},
	{"keepsize", TYPE_BOOLEAN, false,	"the screen size chosen in Mac OS (Monitors) is kept in the settings at Shut Down and Restart (r80)"},
	{"scale_nearest",TYPE_BOOLEAN,false,"nearest neighbor scaling"},
	{"scale_integer",TYPE_BOOLEAN,false,"integer scaling"},
	{"scaling", TYPE_STRING, false,     "enlarged screen at other than whole multiples: sharp (default) or smooth"},
	{"scalinglight", TYPE_BOOLEAN, false, "enlarged screen mixed in light by the processor (true), or by the GPU (false: faster, thin bright lines darker)"},
	{"yearofs", TYPE_INT32, 0,			"year offset"},
	{"dayofs", TYPE_INT32, 0,			"day offset"},
	{"mag_rate", TYPE_STRING, 0,			"rate of magnification"},
	{"gammaramp", TYPE_STRING, false,	"gamma ramp (on, off or fullscreen)"},
	{"swap_opt_cmd", TYPE_BOOLEAN, false,	"swap option and command key"},
	{"modkeys", TYPE_STRING, false,	"what the Ctrl, Alt and Windows/Super/Command keys give Mac OS: c control, o option, m command (SSS 0.1.60)"},
	{"ignoresegv", TYPE_BOOLEAN, false,    "ignore illegal memory accesses"},
	{"host_domain", TYPE_STRING, true,	"handle DNS requests for this domain on the host (slirp only)"},
	{"title", TYPE_STRING, false,	"window title"},
	{"sound_buffer", TYPE_INT32, false,	"sound buffer length"},
	{"name_encoding", TYPE_INT32, false,	"file name encoding"},
	{"delay", TYPE_INT32, false,	"additional delay [uS] every 64k instructions"},
	{"init_grab", TYPE_BOOLEAN, false,	"initially grabbing mouse"},
	{"xpram", TYPE_STRING, false, "path of xpram file"},
	// r75 (Alex, 22 Dec: Basilisk II at ShapeShiftShaver's standard): settings
	// the shared code reads already (ether, video_sdl2, startup_sound.h)
	{"nonet", TYPE_BOOLEAN, false,      "don't use Ethernet"},
	{"rightbutton", TYPE_STRING, false, "Right mouse button: ctrlclick (Control-click: Mac OS contextual menus) or button2 (second ADB button)"},
	{"middlebutton", TYPE_STRING, false, "Middle mouse button: f13 (the F13 key, for hot keys) or button3 (third ADB button)"},
	{"chime", TYPE_BOOLEAN, false,      "play the startup sound"},
	{"chimefile", TYPE_STRING, false,   "startup sound, WAV (default startup.wav: next to the app, ROM or program)"},
	{NULL, TYPE_END, false, NULL} // End of list
};


/*
 *  Set default values for preferences items
 */

void AddPrefsDefaults(void)
{
	SysAddSerialPrefs();
	PrefsAddBool("udptunnel", false);
	PrefsAddBool("netcheck", true);
	PrefsAddInt32("udpport", 6066);
	PrefsAddBool("udpappletalkonly", false);
	PrefsAddInt32("bootdriver", 0);
	PrefsAddInt32("bootdrive", 0);
	// r75 (Alex, 22 Dec: "que les reglages par defaut aient un sens"): a
	// Quadra with a 68040 and its FPU, 64 MB, the screen 60 times a second,
	// a 1024x768 window: what Mac OS 8.1 needs and System 7 accepts (his own
	// working set-up). Before: a IIci, 68030 without FPU, 8 MB, 10 pictures a
	// second. A settings file's own lines still win
	PrefsAddInt32("ramsize", 64 * 1024 * 1024);
	PrefsAddInt32("frameskip", 1);
	PrefsAddInt32("modelid", 14);	// Quadra 900
	PrefsAddInt32("cpu", 4);		// 68040
	PrefsAddInt32("displaycolordepth", 0);
	PrefsAddBool("fpu", true);
	PrefsAddString("screen", "win/1024/768");	// (a new settings file: win/0/0, the room available)
	PrefsAddBool("keepsize", true);
	PrefsAddBool("mackeys", true);			// r94: no shortcut leaves for the desktop (Alex, 1 Jan 2027)
	PrefsAddBool("nonet", false);
	PrefsAddBool("chime", true);				// startup.wav, see SDL/startup_sound.h
	PrefsAddString("rightbutton", "ctrlclick");	// right button = Control-click (Mac OS 8's contextual menus)
	PrefsAddString("middlebutton", "f13");
	PrefsAddBool("nocdrom", false);
	PrefsAddBool("nosound", false);
	PrefsAddBool("noclipconversion", false);
	PrefsAddBool("nogui", false);			// (settingsatstart: no default here, prefs.cpp looks whether the file has it)
	// r75 (Alex, 21 Dec: no printing from Basilisk II, Open Transport
	// installed): with no "ether" line it had no network at all, and macOS
	// gives it no settings window to choose one. slirp, as in
	// ShapeShiftShaver: TCP/IP (printers, servers) with nothing to set up
	PrefsAddString("ether", "slirp");
	
#if USE_JIT
	// JIT compiler specific options
//	PrefsAddBool("jit", true);
	PrefsAddBool("jitfpu", true);
	PrefsAddBool("jitdebug", false);
	PrefsAddInt32("jitcachesize", 8192);
	PrefsAddBool("jitlazyflush", true);
	PrefsAddBool("jitinline", true);
#else
	PrefsAddBool("jit", false);
#endif

    PrefsAddInt32("keyboardtype", 5);

	// r75: no swap on every host, as ShapeShiftShaver (0.1.34): Command stays
	// Command; a PC keyboard: Keyboard and Mouse tab, Modifier keys
	PrefsAddBool("swap_opt_cmd", false);
	PrefsAddBool("ignoresegv", true);
	PrefsAddString("scaling", "sharp");		// ShapeShiftShaver 0.1.39: enlarged screen (full screen)
	PrefsAddBool("scalinglight", true);		// ShapeShiftShaver 0.1.41: mixed in light (scale_linear.h)
}
