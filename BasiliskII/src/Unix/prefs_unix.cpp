/*
 *  prefs_unix.cpp - Preferences handling, Unix specific stuff
 *
 *  Basilisk II, SheepShaver (C) 1997-2008 Christian Bauer and Marc Hellwig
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
#include <sys/stat.h>
#include <errno.h>
#include <string>
using std::string;

#include "prefs.h"
#include "host_keyboard.h"

// Platform-specific preferences items
prefs_desc platform_prefs_items[] = {
#ifdef SHEEPSHAVER
	{"ether", TYPE_STRING, false,          "device name of Mac ethernet adapter"},
	{"etherconfig", TYPE_STRING, false,    "path of network config script"},
	{"keycodes", TYPE_BOOLEAN, false,      "use keycodes rather than keysyms to decode keyboard"},
	{"keycodefile", TYPE_STRING, false,    "path of keycode translation file"},
	{"mousewheelmode", TYPE_INT32, false,  "mouse wheel support mode (0=page up/down, 1=cursor up/down)"},
	{"mousewheellines", TYPE_INT32, false, "number of lines to scroll in mouse wheel mode 1"},
#else
	{"fbdevicefile", TYPE_STRING, false,   "path of frame buffer device specification file"},
#endif
	{"dsp", TYPE_STRING, false,            "audio output (dsp) device name"},
	{"mixer", TYPE_STRING, false,          "audio mixer device name"},
	{"idlewait", TYPE_BOOLEAN, false,      "sleep when idle"},
#ifdef __linux__
	{"reservewindowskey", TYPE_BOOLEAN, false, "Super (Command) and the desktop's other shortcuts for Mac OS, its window in front"},
#endif
#ifdef USE_SDL_VIDEO
	{"sdlrender", TYPE_STRING, false,      "SDL_Renderer driver (\"auto\", \"software\" (may be faster), etc.)"},
	{"sdl_vsync", TYPE_BOOLEAN, false,     "Make SDL_Renderer vertical sync frames to host"},
#endif
	{NULL, TYPE_END, false, NULL} // End of list
};


// The settings go to a new file, which then takes the old one's place: a full
// disk or a stop halfway leaves the old settings (r77: the file was emptied
// first, and what did not fit was lost without a word). A link to a settings
// file kept elsewhere stays a link
static bool write_settings(const string &path)
{
	char *real = realpath(path.c_str(), NULL);
	const string name = real ? string(real) : path, fresh = name + ".new";
	free(real);
	FILE *f = fopen(fresh.c_str(), "w");
	if (f == NULL) {						// no new file allowed there: as before
		if ((f = fopen(name.c_str(), "w")) == NULL)
			return false;
		SavePrefsToStream(f);
		return fclose(f) == 0;
	}
	SavePrefsToStream(f);
	struct stat st;
	if (stat(name.c_str(), &st) == 0)
		fchmod(fileno(f), st.st_mode & 07777);
	bool ok = fflush(f) == 0 && !ferror(f) && fsync(fileno(f)) == 0;
	ok = fclose(f) == 0 && ok;
	if (ok && rename(fresh.c_str(), name.c_str()) == 0)
		return true;
	const int err = errno;
	unlink(fresh.c_str());
	errno = err;
	return false;
}


#if defined(__linux__) || defined(__HAIKU__)


// Standard file names and paths
#ifdef SHEEPSHAVER
// ShapeShiftShaver: own file names, never touches SheepShaver's settings
static const char PREFS_FILE_NAME[] = "/.shapeshiftshaver_prefs";
static const char XDG_PREFS_FILE_NAME[] = "/prefs";
static const char XPRAM_FILE_NAME[] = "/.shapeshiftshaver_nvram";
static const char XDG_XPRAM_FILE_NAME[] = "/nvram";
static const char XDG_CONFIG_SUBDIR[] = "/ShapeShiftShaver";
#else
static const char PREFS_FILE_NAME[] = "/.basilisk_ii_prefs";
static const char XDG_PREFS_FILE_NAME[] = "/prefs";
static const char XPRAM_FILE_NAME[] = "/.basilisk_ii_xpram";
static const char XDG_XPRAM_FILE_NAME[] = "/xpram";
static const char XDG_CONFIG_SUBDIR[] = "/BasiliskII";
#endif

// Prefs file name and path
string UserPrefsPath;
static string home_dir;
static string xdg_config_dir;
static string prefs_name;

// The settings file, for messages (ShapeShiftShaver 0.1.42: settings
// checked before boot)
const char *PrefsFilePath(void)
{
	return prefs_name.c_str();
}
extern string xpram_name;

static string get_xdg_config_dir(void)
{
	char *env;
	// XDG spec: an empty variable counts as unset (else the path becomes "/...")
	if ((env = getenv("XDG_CONFIG_HOME")) && *env)
		return string(env) + XDG_CONFIG_SUBDIR;
	if ((env = getenv("HOME")) && *env)
#ifdef __HAIKU__
		return string(env) + "/config/settings" + XDG_CONFIG_SUBDIR;	// Haiku's own place for them
#else
		return string(env) + "/.config" + XDG_CONFIG_SUBDIR;
#endif
	return "";
}

static string get_home_dir(void)
{
	char *env;
	if ((env = getenv("HOME")) && *env)
		return string(env);
	return "."; // last resort, use the current directory
}

static string get_dir(string *path)
{
	int pos = path->find_last_of('/');
	if (pos == 0)
		return ""; // file is in root folder
	if (pos == std::string::npos)
		return "."; // file is in current folder
	return path->substr(0, pos);
}

static void exit_if_dir(const string& path)
{
	struct stat info;
	if (stat(path.c_str(), &info) != 0){
		return;
	}
	if ((info.st_mode & S_IFDIR) != 0)
	{
		fprintf(stderr, "ERROR: Cannot open %s (Is a directory)\n", prefs_name.c_str());
		exit(1);
	}
}

static bool load_prefs_file(const string& path, bool exit_on_failure)
{
	exit_if_dir(path);
	FILE *prefs = fopen(path.c_str(), "r");
	if (prefs != NULL)
	{
		LoadPrefsFromStream(prefs);
		fclose(prefs);
		printf("Using prefs file at %s\n", prefs_name.c_str());
		return true;
	}
	else if (exit_on_failure)
	{
		fprintf(stderr, "ERROR: Could not load prefs file from %s (%s)\n",
		        path.c_str(), strerror(errno));
		exit(1);
	}
	return false;
}

// A file "prefs" beside the program (r89, Alex: /EMULATION, one folder per
// emulator): it serves, alone, the PRAM file beside it, and a path without a
// "/" in front starts from that folder. No such file: as before
static bool load_prefs_beside_program(void)
{
#ifdef __linux__
	char self[4096];
	const ssize_t n = readlink("/proc/self/exe", self, sizeof(self) - 1);
	if (n <= 0)
		return false;
	self[n] = 0;
	const string program = self, dir = program.substr(0, program.find_last_of('/'));
	struct stat st;
	if (stat((dir + XDG_PREFS_FILE_NAME).c_str(), &st) != 0 || !S_ISREG(st.st_mode))
		return false;
	prefs_name = dir + XDG_PREFS_FILE_NAME;
	xpram_name = dir + XDG_XPRAM_FILE_NAME;
	if (chdir(dir.empty() ? "/" : dir.c_str()) != 0)
		fprintf(stderr, "WARNING: Cannot go to %s (%s)\n", dir.c_str(), strerror(errno));
	return load_prefs_file(prefs_name, true);
#else
	return false;
#endif
}

/*
 *  Look for prefs file in the following locations (in order of priority):
 *  1. From vmdir/.basilisk_ii_prefs if a vmdir has been specified
 *  2. From path specified with --config command line
 *  2b. From the program's own folder, if there is a file "prefs" (r89)
 *  3. From $HOME/.basilisk_ii_prefs if it exists
 *  4. From $XDG_CONFIG_HOME/BasiliskII/prefs if it exists
 *  5. Create a new prefs file at $XDG_CONFIG_HOME/BasiliskII/prefs
 *  (or the equivalent paths for SheepShaver)
 *  If $XDG_CONFIG_HOME doesn't exist, $HOME/.config is used instead,
 *  in accordance with XDG Base Directory Specification:
 *  https://specifications.freedesktop.org/basedir-spec/basedir-spec-latest.html
 */

void LoadPrefs(const char* vmdir)
{
	home_dir = get_home_dir();
	xdg_config_dir = get_xdg_config_dir();

	// vmdir was specified on the command line
	if (vmdir)
	{
		prefs_name = string(vmdir) + XDG_PREFS_FILE_NAME;
		xpram_name = string(vmdir) + XDG_XPRAM_FILE_NAME;
		if (load_prefs_file(prefs_name, true))
			return;
	}

	// --config was specified
	if (!UserPrefsPath.empty())
	{
		prefs_name = UserPrefsPath;
		xpram_name = get_dir(&prefs_name) + XPRAM_FILE_NAME;
		if (load_prefs_file(prefs_name, true))
			return;
	}

	if (load_prefs_beside_program())
		return;

	// Load .basilisk_ii_prefs from $HOME if it exists
	if (!home_dir.empty())
	{
		prefs_name = home_dir + PREFS_FILE_NAME;
		xpram_name = home_dir + XPRAM_FILE_NAME;
		if (load_prefs_file(prefs_name, false))
			return;
	}

	// If no other prefs file exists, try the $XDG_CONFIG_HOME directory
	if (!xdg_config_dir.empty())
	{
		prefs_name = xdg_config_dir + XDG_PREFS_FILE_NAME;
		xpram_name = xdg_config_dir + XDG_XPRAM_FILE_NAME;
		if (load_prefs_file(prefs_name, false))
			return;
	}

	// No prefs file, save defaults in $XDG_CONFIG_HOME directory
#ifndef __HAIKU__
	PrefsAddString("cdrom", "/dev/cdrom");
#endif
	PrefsNewFile();
	printf("No prefs file found, creating new one at %s\n", prefs_name.c_str());
	SavePrefs();
}

static bool is_dir(const string& path)
{
	struct stat info;
	if (stat(path.c_str(), &info) != 0){
		return false;
	}
	return (info.st_mode & S_IFDIR) != 0;
}

static bool create_directories(const string& path, mode_t mode)
{
	if (mkdir(path.c_str(), mode) == 0)
		return true;

	switch (errno)
	{
		case ENOENT:
			{
				int pos = path.find_last_of('/');
				if (pos == std::string::npos)
					return false;
				if (!create_directories(path.substr(0,pos),mode))
					return false;
			}
			return 0 == mkdir(path.c_str(),mode);

		case EEXIST:
			return is_dir(path);
		default:
			return false;
	}
}

/*
 *  Save preferences to settings file
 */


void SavePrefs(void)
{
	string prefs_dir = get_dir(&prefs_name);
	if (!prefs_dir.empty() && !is_dir(prefs_dir))
	{
		create_directories(prefs_dir, 0700);
	}
	if (!write_settings(prefs_name))
		fprintf(stderr, "WARNING: Unable to save %s (%s)\n",
		        prefs_name.c_str(), strerror(errno));
}


#else	// __linux__


// Prefs file name and path
#ifdef SHEEPSHAVER
static const char PREFS_FILE_NAME[] = ".shapeshiftshaver_prefs"; // macOS: ~/.shapeshiftshaver_prefs
#else
static const char PREFS_FILE_NAME[] = ".basilisk_ii_prefs";
#endif
string UserPrefsPath;
static string prefs_path;

// The settings file, for messages (0.1.42: settings checked before boot)
const char *PrefsFilePath(void)
{
	return prefs_path.c_str();
}


/*
 *  Load preferences from settings file
 */

void LoadPrefs(const char *vmdir)
{
	if (vmdir) {
		prefs_path = string(vmdir) + '/' + string("prefs");
		FILE *prefs = fopen(prefs_path.c_str(), "r");
		if (!prefs) {
			printf("No file at %s found.\n", prefs_path.c_str());
			exit(1);
		}
		LoadPrefsFromStream(prefs);
		fclose(prefs);
		return;
	}

	// Construct prefs path
	if (UserPrefsPath.empty()) {
		char *home = getenv("HOME");
		if (home)
			prefs_path = string(home) + '/';
		prefs_path += PREFS_FILE_NAME;
	} else
		prefs_path = UserPrefsPath;

	// Read preferences from settings file
	FILE *f = fopen(prefs_path.c_str(), "r");
	if (f != NULL) {

		// Prefs file found, load settings
		LoadPrefsFromStream(f);
		fclose(f);

	} else {
//#ifdef __linux__
//		PrefsAddString("cdrom", "/dev/cdrom");
//#endif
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
	if (!write_settings(prefs_path))
		fprintf(stderr, "WARNING: Unable to save %s (%s)\n", prefs_path.c_str(), strerror(errno));
}


#endif	// __linux__


/*
 *  Add defaults of platform-specific prefs items
 *  You may also override the defaults set in PrefsInit()
 */

void AddPlatformPrefsDefaults(void)
{
	// A settings file without a "keyboardtype" line: this computer's own
	// keyboard where it can be known (r75, issue 16: macOS)
	if (const int kt = host_keyboard_type())
		PrefsReplaceInt32("keyboardtype", kt);
	PrefsAddBool("keycodes", true);			// raw keys: right for any keyboard layout (Basilisk II too since r75)
	PrefsReplaceString("extfs", "/");
	PrefsReplaceInt32("mousewheelmode", 1);
#ifdef SHEEPSHAVER
	PrefsReplaceInt32("mousewheellines", 1);
#else
	PrefsReplaceInt32("mousewheellines", 3);
#endif
#ifdef __linux__
	if (access("/dev/sound/dsp", F_OK) == 0)
	{
		PrefsReplaceString("dsp", "/dev/sound/dsp");
	}
	else
	{
		PrefsReplaceString("dsp", "/dev/dsp");
	}
	if (access("/dev/sound/mixer", F_OK) == 0)
	{
		PrefsReplaceString("mixer", "/dev/sound/mixer");
	}
	else
	{
		PrefsReplaceString("mixer", "/dev/mixer");
	}
#elif defined (__NetBSD__)
	PrefsReplaceString("dsp", "/dev/audio");
	PrefsReplaceString("mixer", "/dev/mixer");
#else
	PrefsReplaceString("dsp", "/dev/dsp");
	PrefsReplaceString("mixer", "/dev/mixer");
#endif
	PrefsAddBool("idlewait", true);
#ifdef __linux__
	PrefsAddBool("reservewindowskey", false);	// it would take Alt+Tab from whoever uses it
#endif
}
