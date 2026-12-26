// The settings file written to a new one that takes its place (r77,
// prefs_unix.cpp write_settings): the old one survives a full disk, a link
// stays a link, its access rights stay. Built by run.sh.

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>
#include <string>
#include "sysdeps.h"
#include "prefs.h"

prefs_desc common_prefs_items[] = {
	{"rom", TYPE_STRING, false, "ROM"},
	{"disk", TYPE_STRING, true, "disk images"},
	{"screen", TYPE_STRING, false, "video mode"},
	{"keepsize", TYPE_BOOLEAN, false, "r80"},
	{"nogui", TYPE_BOOLEAN, false, "until r79"},
	{"settingsatstart", TYPE_BOOLEAN, false, "r80"},
	{NULL, TYPE_END, false, NULL}
};
void AddPrefsDefaults(void)
{
	PrefsAddString("screen", "win/1024/768");
	PrefsAddBool("keepsize", true);
	PrefsAddBool("nogui", false);
}
#ifdef SHEEPSHAVER
void PrefsNewDefaults(void) {}		// (defaults_test.cpp has the real one)
void prefs_init(void) {}
void prefs_exit(void) {}
#endif
std::string xpram_name;
extern std::string UserPrefsPath;

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static std::string text(const std::string &path)
{
	std::string s;
	if (FILE *f = fopen(path.c_str(), "r")) {
		for (int c; (c = getc(f)) != EOF; )
			s += (char)c;
		fclose(f);
	}
	return s;
}

static void write(const std::string &path, const char *what)
{
	FILE *f = fopen(path.c_str(), "w");
	fputs(what, f);
	fclose(f);
}

// The settings read again, as at a start; true: the first launch (r80)
static bool launch(const std::string &path)
{
	char *none[2] = { (char *)"test", NULL }, **av = none;
	int n = 1;
	PrefsExit();
	PrefsFirstLaunch = false;
	UserPrefsPath = path;
	PrefsInit(NULL, n, av);
	return PrefsFirstLaunch;
}

// A session with this file, then the size chosen in Mac OS at its Shut Down
static std::string session(const std::string &path, const char *before, const char *meanwhile, int w, int h)
{
	write(path, before);
	launch(path);
	PrefsScreenStarted(PrefsFindString("screen"), 1024, 768);
	if (meanwhile)
		write(path, meanwhile);
	PrefsScreenChosen(w, h);
	return text(path);
}

int main(int argc, char **argv)
{
	const std::string dir = argv[1], real = dir + "/real", link = dir + "/prefs";
	FILE *f = fopen(real.c_str(), "w");
	fputs("rom /old/rom\ndisk /a.dsk\n", f);
	fclose(f);
	chmod(real.c_str(), 0640);
	CHECK(symlink("real", link.c_str()) == 0);
	UserPrefsPath = link;
	int n = 1;
	char *none[2] = { argv[0], NULL }, **av = none;
	PrefsInit(NULL, n, av);
	CHECK(PrefsFindString("rom") && std::string(PrefsFindString("rom")) == "/old/rom");

	PrefsReplaceString("rom", "/new/rom");
	SavePrefs();
	struct stat st;
	CHECK(text(real).find("rom /new/rom\n") != std::string::npos && text(real).find("disk /a.dsk\n") != std::string::npos);
	CHECK(lstat(link.c_str(), &st) == 0 && S_ISLNK(st.st_mode));
	CHECK(stat(real.c_str(), &st) == 0 && (st.st_mode & 07777) == 0640);

	// no room for more than 20 bytes in a file: a full disk
	const std::string before = text(real);
	signal(SIGXFSZ, SIG_IGN);
	const struct rlimit few = { 20, RLIM_INFINITY }, many = { RLIM_INFINITY, RLIM_INFINITY };
	PrefsReplaceString("rom", "/a/much/longer/path/to/the/rom");
	setrlimit(RLIMIT_FSIZE, &few);
	fclose(stderr);
	SavePrefs();
	setrlimit(RLIMIT_FSIZE, &many);
	CHECK(text(real) == before);
	CHECK(access((real + ".new").c_str(), F_OK) != 0);
	SavePrefs();
	CHECK(text(real).find("/a/much/longer/path") != std::string::npos);

	// the first launch: a file of an older version, then written by this one;
	// the window turned off before; no file at all
	const std::string p = dir + "/p";
	write(p, "rom /r\nnogui false\n");
#ifdef __APPLE__								// ShapeShiftShaver there never opened it for a file that exists (prefs.cpp)
	CHECK(!launch(p) && !PrefsWindowAtStart());
#else
	CHECK(launch(p) && PrefsWindowAtStart());
	SavePrefs();
	CHECK(launch(p) && PrefsWindowAtStart());	// (the window was closed by Quit)
#endif
	PrefsFirstLaunch = false;					// Start or Save in it
	SavePrefs();
	CHECK(!launch(p) && !PrefsWindowAtStart());
	PrefsReplaceBool("settingsatstart", true);
	SavePrefs();
	CHECK(!launch(p) && PrefsWindowAtStart());
	write(p, "rom /r\nnogui true\n");
	CHECK(!launch(p) && !PrefsWindowAtStart());
	PrefsFirstLaunch = false;
	PrefsNewFile();
	CHECK(PrefsWindowAtStart() && std::string(PrefsFindString("screen")) == "win/0/0");

	// the size chosen in Mac OS: this line only, the rest as it is there
	CHECK(session(p, "# mine\nrom /r\nscreen win/1024/768\ndisk /a\n", NULL, 1152, 870) == "# mine\nrom /r\nscreen win/1152/870\ndisk /a\n");
	CHECK(session(p, "screen dga/0/0\n", NULL, 1152, 870) == "screen dga/1152/870\n");
	CHECK(session(p, "screen\t win/0/0 \r\nrom /r\r\n", NULL, 800, 600) == "screen\t win/800/600 \r\nrom /r\r\n");
	CHECK(session(p, "rom /r", NULL, 1152, 870) == "rom /r\nscreen win/1152/870\n");
	CHECK(session(p, "screen win/640/480\nscreen win/1024/768", NULL, 800, 600) == "screen win/640/480\nscreen win/800/600");
	CHECK(session(p, "screens x\nscreen win/1024/768\n", NULL, 800, 600) == "screens x\nscreen win/800/600\n");
	// not chosen, or chosen and put back; turned off; changed meanwhile in the settings window
	CHECK(session(p, "screen win/1024/768\n", NULL, 0, 0) == "screen win/1024/768\n");
	CHECK(session(p, "screen win/1024/768\n", NULL, 1024, 768) == "screen win/1024/768\n");
	CHECK(session(p, "keepsize false\nscreen win/1024/768\n", NULL, 800, 600) == "keepsize false\nscreen win/1024/768\n");
	CHECK(session(p, "screen win/1024/768\n", "screen dga/0/0\n", 800, 600) == "screen dga/0/0\n");

	printf(fails ? "save_test: %d FAILED\n" : "save_test: all right\n", fails);
	return fails != 0;
}
