// alone_test.cpp - extfs_alone.h, "._" files left alone, on any system:
//   alone_test FOLDER     (an empty folder; everything is made and removed in it)
// The days are given to the program; the files' own dates stay today's: "a day
// later" is always counted from now. Exit status 0 when every check passes.
#include "sysdeps.h"
#include "extfs.h"
#include "extfs_defs.h"
#include "extfs_ad_core.h"
#include "extfs_alone.h"

static int checks, fails;
#define CHECK(x) do { checks++; if (!(x)) { fails++; printf("line %d: %s\n", __LINE__, #x); } } while (0)
static std::string base, unix_dir, memo;		// the scratch folder; in it the shared folder, and this computer's note
static const time_t today = time(NULL);

static std::string P(const std::string &n) { return unix_dir + "/" + n; }
static bool there(const std::string &p) { return al_what(p) != AL_NOTHING; }
static void put(const std::string &p, const std::string &data)
{
	FILE *f = al_fopen(p, "wb");
	CHECK(f && fwrite(data.data(), 1, data.size(), f) == data.size());
	if (f) fclose(f);
}
static std::string get(const std::string &p)
{
	std::string s;
	char b[8192];
	FILE *f = al_fopen(p, "rb");
	for (size_t n; f && (n = fread(b, 1, sizeof(b), f)) > 0; ) s.append(b, n);
	if (f) fclose(f);
	return s;
}
static std::string companion(const std::string &fork = "")		// as ours: 4 KB, or cut after the fork
{
	uint8 b[AD_FILE_MIN], fi[32] = { 'A', 'P', 'P', 'L', 'T', 'O', 'O', 'L' };
	ad_header_init(b, fi);
	if (fork.empty())
		return std::string((char *)b, sizeof(b));
	ad_put32(b + AD_RSRC_LEN_AT, (uint32)fork.size());
	return std::string((char *)b, AD_RSRC_OFF) + fork;
}
static void wipe(const std::string &dir)
{
	std::vector<al_item> items;
	al_list(dir, items);
	for (const al_item &i : items)
		if (i.kind == AL_FOLDER) wipe(dir + "/" + i.name); else al_delete(dir + "/" + i.name);
	al_rmdir(dir);
}
static void fresh() { wipe(base + "/u"); al_delete(memo); al_mkdir(unix_dir); }
static ad_alone *last;
static ad_alone &start(double days, const std::string &note = "")		// a start of the program, so many days from now
{
	delete last;
	last = new ad_alone;
	al_tidy(*last, unix_dir, note.empty() ? memo : note, today + (time_t)(days * 86400)).run();
	return *last;
}
static std::string aside(double days, const std::string &path)
{
	const time_t t = today + (time_t)(days * 86400);
	char d[32];
	strftime(d, sizeof(d), "%Y-%m-%d", localtime(&t));
	return P(".macos/Lost companions/") + d + (path.empty() ? "" : "/" + path);
}
static int count(const std::string &dir)		// files in a folder and under it
{
	std::vector<al_item> items;
	int n = 0;
	al_list(dir, items);
	for (const al_item &i : items) n += i.kind == AL_FOLDER ? count(dir + "/" + i.name) : 1;
	return n;
}

int main(int argc, char **argv)
{
	base = argc > 1 ? argv[1] : ".";
	for (char &c : base) if (c == '\\') c = '/';
#ifdef _WIN32		// the whole path, as the program gives it (long paths have rules of their own)
	char whole[1024];
	if (GetFullPathNameA(base.c_str(), sizeof(whole), whole, NULL))
		base = whole;
#else
	if (char *whole = realpath(base.c_str(), NULL))		// (the links below)
		base = whole, free(whole);
#endif
	unix_dir = base + "/u"; memo = base + "/prefs_companions";
	const std::string bare = companion(), app = companion("the application itself"), big = companion(std::string(70000, 'r'));

	// deleted on the computer's side, at the top and deep in the folders
	fresh();
	al_mkdir(P("A")); al_mkdir(P("A/B c")); put(P("._top"), bare); put(P("A/B c/._deep"), app);
	put(P("A/here"), "x"); put(P("A/._here"), app);
	{ ad_alone &a = start(0); CHECK(a.found == 2 && a.waiting == 2 && !a.aside && a.folders == 3 && !there(P(".macos"))); }
	{ ad_alone &a = start(0.99); CHECK(a.waiting == 2 && !a.aside); }
	{ ad_alone &a = start(1.01); CHECK(a.found == 2 && a.aside == 2 && !a.waiting && !a.failed); }
	CHECK(!there(P("._top")) && !there(P("A/B c/._deep")) && get(P("A/._here")) == app);
	CHECK(get(aside(1.01, "top.appledouble")) == bare && get(aside(1.01, "A/B c/deep.appledouble")) == app);
	CHECK(!there(memo) || get(memo).find("\t") == std::string::npos);
	{ ad_alone &a = start(2); CHECK(!a.found && !a.aside && !a.back && !a.erased); }
	// 30 days, by the folder's name, not by the files' dates
	{ ad_alone &a = start(31); CHECK(!a.erased && count(P(".macos")) == 2); }
	{ ad_alone &a = start(32.1); CHECK(a.erased == 2 && count(P(".macos")) == 0 && !there(aside(1.01, ""))); }

	// deleted just now, the "._" file being old: 24 hours from the first time it is seen alone
	fresh();
	put(P("f"), "x"); put(P("._f"), app);
	start(5); al_delete(P("f"));
	{ ad_alone &a = start(5.1); CHECK(a.waiting == 1 && get(P("._f")) == app); }
	put(P("f"), "x");		// (a program saving it again)
	{ ad_alone &a = start(7); CHECK(!a.found && get(P("._f")) == app); }
	al_delete(P("f"));		// the count starts again
	{ ad_alone &a = start(7.1); CHECK(a.waiting == 1); }

	// renamed on the computer's side, then given its name back
	fresh();
	put(P("old"), "x"); put(P("._old"), big);
	al_move(P("old"), P("new"));
	start(1); { ad_alone &a = start(2.1); CHECK(a.aside == 1 && there(P("new")) && !there(P("._new")) && !there(P("._old"))); }
	al_move(P("new"), P("old"));
	{ ad_alone &a = start(9); CHECK(a.back == 1 && !a.found && get(P("._old")) == big && count(P(".macos")) == 0 && !there(aside(2.1, ""))); }

	// moved into another folder, then back in a folder that was deleted meanwhile
	fresh();
	al_mkdir(P("A")); al_mkdir(P("Z")); put(P("A/f"), "x"); put(P("A/._f"), app);
	al_move(P("A/f"), P("Z/f"));
	start(1); start(2.1); CHECK(get(aside(2.1, "A/f.appledouble")) == app);
	al_rmdir(P("A"));
	{ ad_alone &a = start(3); CHECK(!a.back && !a.failed && !there(P("A"))); }
	al_mkdir(P("A")); al_move(P("Z/f"), P("A/f"));
	{ ad_alone &a = start(20); CHECK(a.back == 1 && get(P("A/._f")) == app); }

	// "._x" arrived before x (Dropbox): too early, then after 24 hours
	fresh();
	put(P("._late"), app);
	start(0); put(P("late"), "x");
	{ ad_alone &a = start(1.5); CHECK(!a.found && get(P("._late")) == app); }
	fresh();
	put(P("._late"), app);
	start(0); start(1.5); put(P("late"), "x");
	{ ad_alone &a = start(1.6); CHECK(a.back == 1 && get(P("._late")) == app); }
	// it arrived just now, and a note says "alone for days" (an earlier one)
	fresh();
	put(P("._f"), app); start(-3); { ad_alone &a = start(0.5); CHECK(a.waiting == 1 && there(P("._f"))); }

	// never over another one; no fork there, one aside: kept for ever, else erased
	fresh();
	put(P("._f"), app); put(P("._g"), app); start(1); start(2.1);
	put(P("f"), "x"); put(P("._f"), bare); put(P("g"), "x"); put(P("._g"), companion("newer"));
	{ ad_alone &a = start(3); CHECK(!a.back && !a.erased && get(P("._f")) == bare && get(aside(2.1, "f.appledouble")) == app); }
	{ ad_alone &a = start(40); CHECK(a.kept == 1 && a.erased == 1 && get(aside(2.1, "f.appledouble")) == app && get(P("._g")) == companion("newer")); }
	al_delete(P("._f"));
	{ ad_alone &a = start(90); CHECK(a.back == 1 && !a.erased && get(P("._f")) == app); }

	// aside twice: the newest goes back, the older one's days go on
	fresh();
	put(P("._f"), bare); start(1); start(2.1); put(P("._f"), app); start(3); start(4.1);
	CHECK(count(P(".macos")) == 2); put(P("f"), "x");
	{ ad_alone &a = start(5); CHECK(a.back == 1 && get(P("._f")) == app && get(aside(2.1, "f.appledouble")) == bare); }
	{ ad_alone &a = start(34); CHECK(a.erased == 1 && count(P(".macos")) == 0); }

	// what r78 to r82 put aside: 30 days from the first start of r83
	fresh();
	al_mkdir(P(".macos")); al_mkdir(P(".macos/Lost companions"));
	put(P(".macos/Lost companions/f.appledouble"), app); put(P(".macos/Lost companions/f 2.appledouble"), bare);
	put(P(".macos/Lost companions/note.txt"), "somebody's"); put(P("f"), "x");
	{ ad_alone &a = start(1); CHECK(!a.back && !a.erased && get(aside(1, "") + " unplaced/f.appledouble") == app && !there(P("._f"))); }
	// (days of the calendar: 30.5 later is the 31st day from noon on: whole days here, so that
	// the test is right at every hour; r84)
	{ ad_alone &a = start(31); CHECK(!a.erased); }
	{ ad_alone &a = start(32.5); CHECK(a.erased == 2 && !a.back && count(P(".macos")) == 1); }

	// not ours to touch: files that are not AppleDouble, cut ones, folders, the shared folder's own, hidden folders, trash
	fresh();
	put(P("._text"), "a file of somebody's"); put(P("._cut"), app.substr(0, 100)); put(P("._none"), ""); al_mkdir(P("._dir"));
	put(P("._."  "\xef\x80\xa9"), "x"); put(P("._\xef\x80\xa9"), bare);
	for (const char *d : { ".git", ".dropbox.cache", "Trash", "$RECYCLE.BIN" }) { al_mkdir(P(d)); put(P(d) + "/._f", app); }
	start(1); { ad_alone &a = start(5); CHECK(!a.found && !a.aside && !a.failed && a.folders == 1 && there(P("._cut")) && there(P("._none")) && there(P("._\xef\x80\xa9"))); }

	// one name for the Mac, written two ways: accents in one or two pieces, stand-ins, capitals
	fresh();
	put(P("\xc3\xa9t\xc3\xa9"), "x"); put(P("._e\xcc\x81te\xcc\x81"), app);
	put(P("READ me"), "x"); put(P("._read ME"), app); put(P("a\xef\x80\xa2" "b"), "x"); put(P("._a\xef\x80\xa2" "b"), app);
	start(1); { ad_alone &a = start(5); CHECK(!a.found && there(P("._e\xcc\x81te\xcc\x81")) && there(P("._read ME"))); }

	// folders have one too; a file's fork never goes to a folder
	fresh();
	al_mkdir(P("D")); put(P("._D"), bare); start(1); al_rmdir(P("D")); start(2); start(3.1); put(P("._E"), app); start(4); start(5.1);
	al_mkdir(P("D")); al_mkdir(P("E"));
	{ ad_alone &a = start(6); CHECK(a.back == 1 && get(P("._D")) == bare && !there(P("._E"))); }

	// two programs on one folder, each with its note, at the same moment
	for (int round = 0; round < 40; round++) {
		fresh();
		al_delete(memo + "2");
		for (int i = 0; i < 60; i++) { const std::string d = P("d" + std::to_string(i % 6)); al_mkdir(d); put(d + "/._f" + std::to_string(i), app); }
		start(1); start(1, memo + "2");
		ad_alone a, b;
		std::thread t([&] { al_tidy(a, unix_dir, memo + "2", today + 3 * 86400).run(); });
		al_tidy(b, unix_dir, memo, today + 3 * 86400).run();
		t.join();
		CHECK(a.aside + b.aside >= 60 && !a.failed && !b.failed &&		// (Windows says "moved" to both at times)
			  count(P(".macos")) == 60 && count(unix_dir) == 60);
		for (int i = 0; i < 60; i++) put(P("d" + std::to_string(i % 6)) + "/f" + std::to_string(i), "x");
		ad_alone c, d;
		std::thread u([&] { al_tidy(c, unix_dir, memo + "2", today + 4 * 86400).run(); });
		al_tidy(d, unix_dir, memo, today + 4 * 86400).run();
		u.join();
		start(5);
		int back = 0;
		for (int i = 0; i < 60; i++) back += get(P("d" + std::to_string(i % 6)) + "/._f" + std::to_string(i)) == app;
		CHECK(back == 60 && count(P(".macos")) == 0);
	}
	al_delete(memo + "2");

	// a name too long for ".appledouble", another shared folder's note, a clock of 1980
	fresh();
	const std::string lng(250, 'n');
	put(P("._" + lng), app); put(P("._f"), app); start(1);
	{ ad_alone &a = start(2.1); CHECK(a.aside == 1 && a.failed == 1 && get(P("._" + lng)) == app); }
	fresh();
	put(memo, "\"._\" files seen without their file, since when, in /elsewhere\n1000000000\t._f\n"); put(P("._f"), app);
	{ ad_alone &a = start(5); CHECK(a.waiting == 1 && !a.aside); }
	{ ad_alone &a = start(-18000); CHECK(!a.found && !a.folders); }

#ifndef _WIN32
	// links are not followed; a folder that cannot be read says nothing
	fresh();
	al_mkdir(base + "/out"); put(base + "/out/._f", app); al_mkdir(P("A")); put(P("A/._f"), app); put(P("._l"), app);
	CHECK(symlink((base + "/out").c_str(), P("link").c_str()) == 0 && symlink("/nowhere", P("l").c_str()) == 0);
	start(1); { ad_alone &a = start(2.1); CHECK(a.aside == 1 && there(base + "/out/._f") && there(P("._l"))); }
	al_rmdir(P("A")); al_mkdir(base + "/out2"); put(base + "/out2/f", "x");
	CHECK(symlink((base + "/out2").c_str(), P("A").c_str()) == 0);
	{ ad_alone &a = start(3); CHECK(!a.back && !there(base + "/out2/._f")); }
	al_delete(P("link")); al_delete(P("l")); al_delete(P("A"));
	wipe(base + "/out"); wipe(base + "/out2");
#endif

	// as the program calls it: a thread, its end, the profile's line
	fresh();
	put(P("._f"), app);
	static ad_alone a;
	char line[300];
	ad_alone_start(a, unix_dir + "/", memo);
	for (int i = 0; i < 500 && a.running; i++) std::this_thread::sleep_for(std::chrono::milliseconds(10));
	ad_alone_stop(a);
	ad_alone_line(a, line, sizeof(line));
	CHECK(!a.running && a.waiting == 1 && strstr(line, "1 found in 1 folders") && strstr(line, "1 wait for"));
	puts(line);
	wipe(unix_dir); al_delete(memo);
	std::vector<al_item> left;
	al_list(base, left);
	CHECK(left.empty());
	printf("alone_test: %d checks, %d failed\n", checks, fails);
	return fails != 0;
}
