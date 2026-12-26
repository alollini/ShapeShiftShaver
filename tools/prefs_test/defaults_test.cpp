// Defaults that changed (r82, SheepShaver/src/prefs_items.cpp PrefsNewDefaults):
// a settings file from before gets them once, at its first start; what is
// chosen after that stays; a first launch has them too. Built by run.sh
// against the program's own prefs.cpp, prefs_unix.cpp, prefs_items.cpp.

#include <stdio.h>
#include <stdlib.h>
#include <string>
#include "sysdeps.h"
#include "prefs.h"

void SysAddSerialPrefs(void) {}
void SysAddFloppyPrefs(void) {}
void SysAddDiskPrefs(void) {}
void SysAddCDROMPrefs(void) {}
void prefs_init(void) {}
void prefs_exit(void) {}
std::string xpram_name;
extern std::string UserPrefsPath;
static int fails, checks;

static void start(std::string path, int bright, bool raveaccel)
{
	int argc = 1;
	char *args[] = { (char *)"defaults_test", NULL }, **argv = args;
	UserPrefsPath = path;
	PrefsInit(NULL, argc, argv);
	const int b = PrefsFindInt32("ravebright");
	checks++;
	if (b != bright || PrefsFindBool("raveaccel") != raveaccel) {
		printf("FAIL %s: ravebright %d, wanted %d; raveaccel %d\n", path.c_str(), b, bright, PrefsFindBool("raveaccel"));
		fails++;
	}
}

int main(int, char **argv)
{
	const std::string d = argv[1];
	static const struct { const char *was; int now; } t[] = {
		{"100", 145}, {"120", 130}, {"140", 145}, {"160", 160}, {"180", 160}, {"200", 160}, {NULL, 145} };
	for (int i = 0; i < 7; i++) {
		const std::string p = d + "/p" + char('0' + i);
		FILE *f = fopen(p.c_str(), "w");
		fprintf(f, "rom /rom\ndisk /a.dsk\nsettingsatstart false\nraveaccel false\n%s", i == 6 ? "" : "defaults73 true\n");
		if (t[i].was) fprintf(f, "ravebright %s\n", t[i].was);
		fclose(f);
		start(p, t[i].now, i == 6);			// (before r73: 3D switched on, once)
		PrefsReplaceInt32("ravebright", 100);	// "As drawn", chosen
		PrefsReplaceBool("raveaccel", false);
		SavePrefs();
		PrefsExit();
		start(p, 100, false);				// ... stays
		PrefsExit();
	}
	unsetenv("XDG_CONFIG_HOME");			// no file at all: a first launch
	setenv("HOME", d.c_str(), 1);
	start("", 145, true);
	PrefsExit();
	printf("defaults that changed: %d checks, %d failed\n", checks, fails);
	return fails != 0;
}
