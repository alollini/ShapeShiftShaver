/*
 *  prefs_windows.cpp - Preferences handling, Windows specific stuff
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

#include <stdio.h>
#include <stdlib.h>

#include <string>
typedef std::basic_string<TCHAR> tstring;

#include "prefs.h"
#include "host_keyboard.h"
#include "util_windows.h"		// to_string (r75: PrefsFilePath)


// Platform-specific preferences items
prefs_desc platform_prefs_items[] = {
	{"keycodes", TYPE_BOOLEAN, false,      "use keycodes rather than keysyms to decode keyboard"},
	{"keycodefile", TYPE_STRING, false,    "path of keycode translation file"},
	{"mousewheelmode", TYPE_INT32, false,  "mouse wheel support mode (0=page up/down, 1=cursor up/down)"},
	{"mousewheellines", TYPE_INT32, false, "number of lines to scroll in mouse wheel mode 1"},
	{"idlewait", TYPE_BOOLEAN, false,      "sleep when idle"},
	{"enableextfs", TYPE_BOOLEAN, false,   "enable extfs system"},
	{"debugextfs", TYPE_BOOLEAN, false,    "debug extfs system"},
	{"extdrives", TYPE_STRING, false,      "define allowed extfs drives"},
	{"pollmedia", TYPE_BOOLEAN, false,     "poll for new media (e.g. cd, floppy)"},
	{"etherguid", TYPE_STRING, false,      "GUID of the ethernet device to use"},
	{"etherpermanentaddress", TYPE_BOOLEAN, false,  "use permanent NIC address to identify itself"},
	{"ethermulticastmode", TYPE_INT32, false,       "how to multicast packets"},
	{"etherfakeaddress", TYPE_STRING, false,        "optional fake hardware address"},
	{"routerenabled", TYPE_BOOLEAN, false,          "enable NAT/Router module"},
	{"ftp_port_list", TYPE_STRING, false,           "FTP ports list"},
	{"tcp_port", TYPE_STRING, false,                "TCP ports list"},
	{"portfile0", TYPE_STRING, false,               "output file for serial port 0"},
	{"portfile1", TYPE_STRING, false,               "output file for serial port 1"},
#ifdef USE_SDL_VIDEO
	{"sdlrender", TYPE_STRING, false,      "SDL_Renderer driver (\"auto\", \"software\" (may be faster), etc.)"},
	{"sdl_vsync", TYPE_BOOLEAN, false,     "Make SDL_Renderer vertical sync frames to host (eg. with software renderer)"},
#endif
	{"reservewindowskey", TYPE_BOOLEAN, false,      "block Windows key from activating start menu"},
	{"winescape", TYPE_BOOLEAN, false,      "with reservewindowskey: Ctrl+Esc and Alt+Esc stay Windows' (r96)"},


	{NULL, TYPE_END, false, NULL} // End of list
};


// Prefs file name and path
const TCHAR PREFS_FILE_NAME[] = TEXT("BasiliskII_prefs");
tstring UserPrefsPath;
static tstring prefs_path;

// The settings file, for messages and the settings window (r75, as
// ShapeShiftShaver's prefs_windows.cpp)
const char *PrefsFilePath(void)
{
	static std::string s;
	s = to_string(prefs_path.c_str());
	return s.c_str();
}


/*
 *  Load preferences from settings file
 */

void LoadPrefs(const char *vmdir)
{
	// Construct prefs path
	if (UserPrefsPath.empty()) {
		int pwd_len = GetCurrentDirectory(0, NULL);
		prefs_path.resize(pwd_len);
		pwd_len = GetCurrentDirectory(pwd_len, &prefs_path.front());
		prefs_path[pwd_len] = TEXT('\\');
		prefs_path += PREFS_FILE_NAME;
	} else
		prefs_path = UserPrefsPath;

	// Read preferences from settings file
	FILE *f = _tfopen(prefs_path.c_str(), TEXT("r"));
	if (f != NULL) {

		// Prefs file found, load settings
		LoadPrefsFromStream(f);
		fclose(f);

	} else if (GetFileAttributes(prefs_path.c_str()) == INVALID_FILE_ATTRIBUTES) {

		// No prefs file, save defaults (r77: not over one that is there and
		// could not be read just now)
		PrefsNewFile();
		SavePrefs();
	}
}


/*
 *  Save preferences to settings file
 */

void SavePrefs(void)
{
	// To a new file, which then takes the old one's place: a full disk or a
	// stop halfway leaves the old settings (r77: the file was emptied first)
	const tstring fresh = prefs_path + TEXT(".new");
	FILE *f = _tfopen(fresh.c_str(), TEXT("w"));
	if (f != NULL) {
		SavePrefsToStream(f);
		bool ok = fflush(f) == 0 && !ferror(f);
		ok = fclose(f) == 0 && ok;
		const bool placed = ok && MoveFileEx(fresh.c_str(), prefs_path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
		if (!placed)
			DeleteFile(fresh.c_str());
		if (placed || !ok)
			return;
	}
	if ((f = _tfopen(prefs_path.c_str(), TEXT("w"))) != NULL) {	// no new file allowed there: as before
		SavePrefsToStream(f);
		fclose(f);
	}
}


/*
 *  Add defaults of platform-specific prefs items
 *  You may also override the defaults set in PrefsInit()
 */

void AddPlatformPrefsDefaults(void)
{
	PrefsAddBool("keycodes", true);			// raw keys: right for any keyboard layout
	// r75 (issue 16): a settings file without a "keyboardtype" line: Windows'
	// United States layouts mean an ANSI keyboard (2); else ISO (5), as before
	if (const int kt = host_keyboard_type())
		PrefsReplaceInt32("keyboardtype", kt);
	PrefsReplaceBool("pollmedia", true);
	PrefsReplaceBool("enableextfs", false);
	PrefsReplaceString("extfs", "UNIX");	// r75: shared folder "UNIX" next to the .exe, as ShapeShiftShaver
	PrefsReplaceString("extdrives", "CDEFGHIJKLMNOPQRSTUVWXYZ");
	PrefsReplaceInt32("mousewheelmode", 1);
	PrefsReplaceInt32("mousewheellines", 3);
	PrefsAddBool("idlewait", true);
	PrefsReplaceBool("etherpermanentaddress", true);
	PrefsReplaceInt32("ethermulticastmode", 0);
	PrefsReplaceString("ftp_port_list", "21");
	PrefsReplaceString("seriala", "COM1");
	PrefsReplaceString("serialb", "COM2");
	PrefsReplaceString("portfile0", "C:\\B2TEMP0.OUT");
	PrefsReplaceString("portfile1", "C:\\B2TEMP1.OUT");
#ifdef USE_SDL_VIDEO
	PrefsReplaceString("sdlrender", "software");
	PrefsReplaceBool("sdl_vsync", false);
#endif
	PrefsAddBool("winescape", false);
	PrefsAddBool("reservewindowskey", true);	// SSS 0.1.60: the Windows key is Command; a lone
												// press no longer opens the Start menu (issue 8)
}
