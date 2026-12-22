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
	{NULL, TYPE_END, false, NULL}
};
void AddPrefsDefaults(void) {}
#ifdef SHEEPSHAVER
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

	printf(fails ? "save_test: %d FAILED\n" : "save_test: all right\n", fails);
	return fails != 0;
}
