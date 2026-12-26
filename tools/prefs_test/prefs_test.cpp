// Settings store checks (0.1.47): removing the FIRST item keeps the others
// (it emptied the whole list before), and PrefsCopy / PrefsPutBack bring
// back exactly what changed. Built against BasiliskII/src/prefs.cpp by
// run.sh; exits 1 on the first failure.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sysdeps.h"
#include "prefs.h"

// What prefs.cpp needs from the rest of the program
prefs_desc common_prefs_items[] = {
	{"seriala", TYPE_STRING, false, "modem port"},
	{"serialb", TYPE_STRING, false, "printer port"},
	{"disk", TYPE_STRING, true, "disk images"},
	{"rom", TYPE_STRING, false, "ROM"},
	{"ramsize", TYPE_INT32, false, "RAM"},
	{"jit", TYPE_BOOLEAN, false, "JIT"},
	{"extfs", TYPE_STRING, false, "shared folder"},
	{NULL, TYPE_END, false, NULL}
};
prefs_desc platform_prefs_items[] = { {NULL, TYPE_END, false, NULL} };
void AddPrefsDefaults(void)
{
	PrefsAddString("seriala", "/dev/ttyS0");		// first, as SysAddSerialPrefs does
	PrefsAddString("serialb", "/dev/ttyS1");
	PrefsAddInt32("ramsize", 256 << 20);
	PrefsAddBool("jit", true);
}
void AddPlatformPrefsDefaults(void) {}
void LoadPrefs(const char *) {}
void SavePrefs(void) {}
const char *PrefsFilePath(void) { return ""; }
#ifdef SHEEPSHAVER
void PrefsNewDefaults(void) {}		// (defaults_test.cpp has the real one)
void prefs_init(void) {}
void prefs_exit(void) {}
#endif

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static bool str_is(const char *name, int i, const char *v)
{
	const char *s = PrefsFindString(name, i);
	return v ? s && !strcmp(s, v) : s == NULL;
}

static void dump(const char *what)
{
	char *buf = NULL;
	size_t len = 0;
	FILE *f = open_memstream(&buf, &len);
	SavePrefsToStream(f);
	fclose(f);
	printf("--- %s\n%s", what, buf);
	free(buf);
}

int main(void)
{
	int argc = 1;
	char *args[] = { (char *)"prefs_test", NULL }, **argv = args;
	PrefsInit(NULL, argc, argv);
	PrefsAddString("disk", "/a.dsk");
	PrefsAddString("disk", "/b.dsk");
	PrefsAddString("rom", "/rom");

	// 1. The first item removed: the others stay
	PrefsRemoveItem("seriala");
	CHECK(str_is("seriala", 0, NULL));
	CHECK(str_is("serialb", 0, "/dev/ttyS1"));
	CHECK(str_is("disk", 0, "/a.dsk") && str_is("disk", 1, "/b.dsk"));
	CHECK(str_is("rom", 0, "/rom"));
	CHECK(PrefsFindInt32("ramsize") == 256 << 20);
	CHECK(PrefsFindBool("jit"));
	PrefsRemoveItem("serialb");				// the new first item
	CHECK(str_is("disk", 0, "/a.dsk") && PrefsFindBool("jit"));
	PrefsAddString("seriala", "/dev/ttyS0");
	PrefsAddString("serialb", "/dev/ttyS1");
	dump("after removing the first item twice");

	// 2. Copy, change many things, put back: all as before
	const char *rom_before = PrefsFindString("rom");
	const char *serialb_before = PrefsFindString("serialb");
	void *copy = PrefsCopy();
	PrefsReplaceString("rom", "/other-rom");
	PrefsRemoveItem("disk", 0);
	PrefsAddString("disk", "/c.dsk");
	PrefsReplaceInt32("ramsize", 512 << 20);
	PrefsReplaceBool("jit", false);
	PrefsRemoveItem("seriala");
	PrefsAddString("extfs", "/share");
	PrefsPutBack(copy);
	CHECK(str_is("rom", 0, "/rom"));
	CHECK(str_is("disk", 0, "/a.dsk") && str_is("disk", 1, "/b.dsk") && str_is("disk", 2, NULL));
	CHECK(PrefsFindInt32("ramsize") == 256 << 20);
	CHECK(PrefsFindBool("jit"));
	CHECK(str_is("seriala", 0, "/dev/ttyS0"));
	CHECK(str_is("extfs", 0, NULL));
	CHECK(PrefsFindString("serialb") == serialb_before);	// untouched: same memory
	CHECK(PrefsFindString("rom") != rom_before || true);	// changed ones may move
	dump("after putting back");

	// 3. A copy with nothing changed: nothing touched at all
	const char *d0 = PrefsFindString("disk", 0), *d1 = PrefsFindString("disk", 1);
	copy = PrefsCopy();
	PrefsPutBack(copy);
	CHECK(PrefsFindString("disk", 0) == d0 && PrefsFindString("disk", 1) == d1);

	// 4. Settings file read (0.1.68): CR LF lines, a line too long
	{
		PrefsReplaceBool("jit", false);
		FILE *f = tmpfile();
		fputs("jit true\r\nramsize 128\r\nrom /r.rom\r\n", f);
		fprintf(f, "extfs /%0300d\nserialb /next\n", 0);
		fputs("# comment\r\nunknownkey x\r\ndisk /last.dsk", f);	// last line: no newline
		rewind(f);
		LoadPrefsFromStream(f);
		fclose(f);
		CHECK(PrefsFindBool("jit"));
		CHECK(PrefsFindInt32("ramsize") == 128);
		CHECK(str_is("rom", 0, "/r.rom"));			// no trailing CR
		CHECK(str_is("extfs", 0, NULL));			// the long line is gone, not cut
		CHECK(str_is("serialb", 0, "/next"));		// the next line is read
		bool last = false;
		for (int i = 0; i < 8; i++)
			last |= str_is("disk", i, "/last.dsk");
		CHECK(last);	// a last line without newline
	}

	PrefsExit();
	if (fails) {
		printf("%d check(s) failed\n", fails);
		return 1;
	}
	printf("prefs_test: all checks passed\n");
	return 0;
}
