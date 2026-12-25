/*
 *  prefs_sdl.cpp - Preferences handling, SDL2 implementation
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
#include "my_sdl.h"

#include "prefs.h"
#include "host_keyboard.h"		// r75: the default of "keyboardtype"


// Platform-specific preferences items
prefs_desc platform_prefs_items[] = {
	{"idlewait", TYPE_BOOLEAN, false,      "sleep when idle"},
	{"sdlrender", TYPE_STRING, false,      "SDL_Renderer driver (\"auto\", \"software\" (may be faster), etc.)"},
	{NULL, TYPE_END, false}	// End of list
};


// Prefs file name and path
const char PREFS_FILE_NAME[] = ".basilisk_ii_prefs";

std::string UserPrefsPath;

// The settings file, as SavePrefs() writes it, for messages
// (ShapeShiftShaver 0.1.42: settings checked before boot)
const char *PrefsFilePath(void)
{
	static std::string path;
	if (!UserPrefsPath.empty())
		return UserPrefsPath.c_str();
	const char *dir = SDL_getenv("HOME");
	path = std::string(dir ? dir : ".") + "/" + PREFS_FILE_NAME;
	return path.c_str();
}


/*
 *  Load preferences from settings file
 */

void LoadPrefs(const char * vmdir)	// TODO: load prefs from 'vmdir'
{
	// Build a full-path to the settings file
	char prefs_path[4096];
	if (!vmdir) {
		vmdir = SDL_getenv("HOME");
	}
	if (!vmdir) {
		vmdir = "./";
	}
	SDL_snprintf(prefs_path, sizeof(prefs_path), "%s/%s", vmdir, PREFS_FILE_NAME);
	
	// Read preferences from settings file
	FILE *f = fopen(UserPrefsPath.empty() ? prefs_path : UserPrefsPath.c_str(), "r");
	if (f != NULL) {

		// Prefs file found, load settings
		LoadPrefsFromStream(f);
		fclose(f);

	} else {
#ifdef __linux__
		PrefsAddString("cdrom", "/dev/cdrom");
#endif
		// No prefs file, save defaults
		PrefsNewFile();
		SavePrefs();
	}
}


/*
 *  Save preferences to settings file
 */

void SavePrefs(void)
{
	// Build a full-path to the settings file
	char prefs_path[4096];
	const char * dir = SDL_getenv("HOME");
	if (!dir) {
		dir = "./";
	}
	SDL_snprintf(prefs_path, sizeof(prefs_path), "%s/%s", dir, PREFS_FILE_NAME);

	// To a new file, which then takes the old one's place: a full disk or a
	// stop halfway leaves the old settings (r80, as the other systems since r77)
	std::string path = UserPrefsPath.empty() ? prefs_path : UserPrefsPath;
	if (char *real = realpath(path.c_str(), NULL)) {		// (a link stays a link)
		path = real;
		free(real);
	}
	const std::string fresh = path + ".new";
	FILE *f = fopen(fresh.c_str(), "w");
	if (f != NULL) {
		SavePrefsToStream(f);
		const bool ok = fflush(f) == 0 && !ferror(f);
		if (fclose(f) != 0 || !ok || rename(fresh.c_str(), path.c_str()) != 0)
			remove(fresh.c_str());
	} else if ((f = fopen(path.c_str(), "w")) != NULL) {	// no new file allowed there: as before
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
	// r75 (this file serves Basilisk II's Mac app): the keycodes file is in
	// the app and used, as in ShapeShiftShaver (raw keys: right for any
	// keyboard layout); the Mac's own keyboard, ANSI or ISO, for a settings
	// file without a "keyboardtype" line
	PrefsAddBool("keycodes", true);
	// r79: on here too, as on Linux and Windows and in ShapeShiftShaver (Alex
	// tried it on the M4, 23 Dec: Lunatic Fringe as fluid as before). A
	// settings file that says idlewait false keeps it off.
	PrefsAddBool("idlewait", true);
	if (const int kt = host_keyboard_type())
		PrefsReplaceInt32("keyboardtype", kt);
}
