// Test of files dropped on the window (BasiliskII/src/host_drop.cpp, 0.1.52):
// which files are disk images, and copies into a shared folder in its
// format (extfs_ad.h): data, "._" companion (Finder info, resource fork),
// Mac names (31 characters, unique, case ignored), folders, refusals.
// Linux and macOS (macOS: its own resource forks and Finder info too).
#include "sysdeps.h"
#include <sys/time.h>
#include <string>
#include <vector>
#if defined(__linux__) || defined(__APPLE__)
#include <sys/xattr.h>
#endif
#ifdef __APPLE__
#include <sys/attr.h>
#endif
#include "extfs.h"
#include "extfs_defs.h"
#include "extfs_ad_core.h"
#include "host_drop.h"
#include "what_file.h"

using std::string;

static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

void media_event(const char *fmt, ...) { (void)fmt; }
// extfs.h's functions are not used by the copy itself
bool ExtFSDropFolder(char *, size_t) { return false; }
void ExtFSNoteHostChange(void) {}

static string T;		// scratch folder

// Write a file; false (and a failed check) if this file system refuses it
static bool put_try(const string &path, const string &data)
{
	FILE *f = fopen(path.c_str(), "wb");
	if (!f)
		return false;
	bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
	return fclose(f) == 0 && ok;
}

static void put(const string &path, const string &data)
{
	if (!put_try(path, data)) {
		fails++;
		printf("FAIL: cannot write %s (%s)\n", path.c_str(), strerror(errno));
	}
}

static string get(const string &path)
{
	FILE *f = fopen(path.c_str(), "rb");
	if (!f)
		return "<none>";
	string s;
	char b[65536];
	size_t n;
	while ((n = fread(b, 1, sizeof(b), f)) > 0)
		s.append(b, n);
	fclose(f);
	return s;
}

static bool exists(const string &p)
{
	struct stat st;
	return stat(p.c_str(), &st) == 0;
}

static string bytes(size_t n, int seed)
{
	string s(n, 0);
	for (size_t i = 0; i < n; i++)
		s[i] = (char)((i * 131 + seed * 7 + (i >> 8)) & 0xff);
	return s;
}

// An AppleDouble companion as macOS writes it, with Finder info and a fork
static string appledouble(uint32 type, uint32 creator, uint16 flags, const string &fork)
{
	uint8 fi[32];
	memset(fi, 0, 32);
	ad_put32(fi + fdType, type);
	ad_put32(fi + fdCreator, creator);
	ad_put16(fi + fdFlags, flags);
	ad_put32(fi + fdLocation, 0x00400080);		// a position on the other Mac
	ad_put32(fi + 16 + fdPutAway, 1234);
	std::vector<uint8> b(AD_FILE_MIN);
	ad_header_init(&b[0], fi);
	string s((char *)&b[0], AD_FILE_MIN);
	if (fork.size()) {
		s.resize(AD_RSRC_OFF);
		ad_put32((uint8 *)&s[AD_RSRC_LEN_AT], (uint32)fork.size());
		s += fork;
	}
	return s;
}

struct ad_read {
	bool ok;
	uint8 fi[32];
	string fork;
};

// Read a companion back as the shared folder does
static ad_read read_companion(const string &path)
{
	ad_read r;
	r.ok = false;
	string s = get(path);
	if (s == "<none>" || s.size() < 26)
		return r;
	const uint8 *h = (const uint8 *)s.data();
	int n = ad_header_count(h);
	ad_info ai;
	int fi_i, rf_i;
	if (!n || !ad_parse_entries(h, n, (uint32)s.size(), ai, fi_i, rf_i) || fi_i < 0)
		return r;
	memcpy(r.fi, h + ai.fi_off, 32);
	if (ai.has_rf_entry && ai.rf_len && !(ai.rf_len == AD_EMPTY_RSRC &&
		memcmp(h + ai.rf_off + 16, ad_empty_tag, sizeof(ad_empty_tag)) == 0))
		r.fork = s.substr(ai.rf_off, ai.rf_len);
	r.ok = true;
	return r;
}

static bool copy(const string &src, const string &dest, string &mac, string *err = NULL)
{
	char m[32], e[512];
	bool ok = hostdrop_copy(src.c_str(), dest.c_str(), m, e, sizeof(e));
	mac = m;
	if (err)
		*err = e;
	return ok;
}

static string host_of(const string &mac)
{
	char h[MAX_PATH_LENGTH];
	ad_name_to_host(mac.c_str(), h, sizeof(h));
	return h;
}

static std::vector<string> listing(const string &dir)
{
	std::vector<string> v;
	DIR *d = opendir(dir.c_str());
	while (struct dirent *de = d ? readdir(d) : NULL)
		if (strcmp(de->d_name, ".") && strcmp(de->d_name, ".."))
			v.push_back(de->d_name);
	if (d)
		closedir(d);
	return v;
}

static void test_images(void)
{
	string d = T + "/img";
	mkdir(d.c_str(), 0777);
	string z(2 << 20, 0);
	// HFS: "BD" at 1024, allocation blocks, their size
	string hfs = z;
	hfs[0x400] = 'B'; hfs[0x401] = 'D';
	ad_put16((uint8 *)&hfs[0x412], 100);
	ad_put32((uint8 *)&hfs[0x414], 4096);
	put(d + "/vol.dsk", hfs);
	CHECK(hostdrop_is_disk_image((d + "/vol.dsk").c_str()));
	put(d + "/vol.anything", hfs);			// the content decides
	CHECK(hostdrop_is_disk_image((d + "/vol.anything").c_str()));
	string bad = hfs;
	ad_put32((uint8 *)&bad[0x414], 100);		// not a multiple of 512
	put(d + "/bad.dsk", bad);
	CHECK(!hostdrop_is_disk_image((d + "/bad.dsk").c_str()));
	// HFS+ version 4, HFSX 5
	string hp = z;
	hp[0x400] = 'H'; hp[0x401] = '+'; ad_put16((uint8 *)&hp[0x402], 4);
	put(d + "/hfsplus.img", hp);
	CHECK(hostdrop_is_disk_image((d + "/hfsplus.img").c_str()));
	// Apple partition map
	string apm = z;
	apm[0] = 'E'; apm[1] = 'R'; ad_put16((uint8 *)&apm[2], 512);
	apm[0x200] = 'P'; apm[0x201] = 'M';
	put(d + "/apm.toast", apm);
	CHECK(hostdrop_is_disk_image((d + "/apm.toast").c_str()));
	// a text starting with "ER" is no image
	string txt = "ERROR: nothing here\n" + string(4000, 'x');
	put(d + "/ERROR.txt", txt);
	CHECK(!hostdrop_is_disk_image((d + "/ERROR.txt").c_str()));
	// ISO 9660 and UDF
	string iso = z;
	memcpy(&iso[0x8001], "CD001", 5);
	put(d + "/disc.iso", iso);
	CHECK(hostdrop_is_disk_image((d + "/disc.iso").c_str()));
	string udf = z;
	memcpy(&udf[0x8001], "BEA01", 5);
	put(d + "/disc.udf", udf);
	CHECK(hostdrop_is_disk_image((d + "/disc.udf").c_str()));
	// DiskCopy 800K: 84-byte header, then MFS/HFS
	string dc(838484, 0);
	dc[84 + 0x400] = (char)0xd2; dc[84 + 0x401] = (char)0xd7;
	put(d + "/floppy.image", dc);
	CHECK(hostdrop_is_disk_image((d + "/floppy.image").c_str()));
	// a header of size % 512 bytes (as the driver reads it)
	string h100 = string(100, 'h') + hfs;
	put(d + "/header.img", h100);
	CHECK(hostdrop_is_disk_image((d + "/header.img").c_str()));
	// no image: a plain file, a small one, an empty one, a compressed .dmg
	put(d + "/data.bin", bytes(1 << 20, 3));
	CHECK(!hostdrop_is_disk_image((d + "/data.bin").c_str()));
	put(d + "/small.dsk", "BD");
	CHECK(!hostdrop_is_disk_image((d + "/small.dsk").c_str()));
	put(d + "/empty.dsk", "");
	CHECK(!hostdrop_is_disk_image((d + "/empty.dsk").c_str()));
	put(d + "/compressed.dmg", bytes(300000, 9));
	CHECK(!hostdrop_is_disk_image((d + "/compressed.dmg").c_str()));
	// .cue (bin/cue), a sparse bundle folder; a plain folder is none
	put(d + "/game.CUE", "FILE \"game.bin\" BINARY\n");
	CHECK(hostdrop_is_disk_image((d + "/game.CUE").c_str()));
	mkdir((d + "/Disk.sparsebundle").c_str(), 0777);
	put(d + "/Disk.sparsebundle/Info.plist", "<plist/>");
	CHECK(hostdrop_is_disk_image((d + "/Disk.sparsebundle").c_str()));
	mkdir((d + "/Folder").c_str(), 0777);
	CHECK(!hostdrop_is_disk_image((d + "/Folder").c_str()));
	CHECK(!hostdrop_is_disk_image((d + "/missing").c_str()));
}

static void test_plain(const string &src, const string &share)
{
	string mac, err;
	put(src + "/Report.txt", "Hello\r");
	CHECK(copy(src + "/Report.txt", share, mac));
	CHECK(mac == "Report.txt");
	CHECK(get(share + "/Report.txt") == "Hello\r");
	CHECK(!exists(share + "/._Report.txt"));	// nothing more than the extension says
	// dates kept
	struct stat a, b;
	stat((src + "/Report.txt").c_str(), &a);
	stat((share + "/Report.txt").c_str(), &b);
	CHECK(a.st_mtime == b.st_mtime);
	// again: "Report 2.txt", never replaced
	put(src + "/Report.txt", "Second\r");
	CHECK(copy(src + "/Report.txt", share, mac));
	CHECK(mac == "Report 2.txt");
	CHECK(get(share + "/Report.txt") == "Hello\r");
	CHECK(get(share + "/Report 2.txt") == "Second\r");
	// case ignored as Mac OS does: "REPORT.TXT" exists -> "report 3.txt"... from the lower-case one
	put(src + "/report.txt", "Third\r");
	CHECK(copy(src + "/report.txt", share, mac));
	CHECK(mac == "report 3.txt");
	// a binary file of 3 MB + a bit: chunks
	string big = bytes(3 * 1048576 + 777, 5);
	put(src + "/Big data.bin", big);
	CHECK(copy(src + "/Big data.bin", share, mac));
	CHECK(get(share + "/Big data.bin") == big);
	// no hidden copy left behind
	std::vector<string> l = listing(share);
	for (size_t i = 0; i < l.size(); i++)
		CHECK(l[i].compare(0, 10, ".sss-drop-") != 0);
}

static void test_names(const string &src, const string &share)
{
	string mac;
	// long name: 31 characters, the extension kept, cut marked
	string longn = "A very long document name from a modern computer.pdf";
	put(src + "/" + longn, "%PDF");
	CHECK(copy(src + "/" + longn, share, mac));
	CHECK(mac.size() == 31);
	CHECK(mac.substr(mac.size() - 4) == ".pdf");
	CHECK((uint8)mac[mac.size() - 5] == 0xc9);			// "…"
	CHECK(get(share + "/" + host_of(mac)) == "%PDF");
	// the same again: a different short name
	string mac2;
	CHECK(copy(src + "/" + longn, share, mac2));
	CHECK(mac2 != mac && mac2.size() <= 31 && mac2.substr(mac2.size() - 6) == " 2.pdf");
	// accents: decomposed (macOS) -> composed MacRoman; host name NFC UTF-8
	string nfd = "Noe\xcc\x88l.txt";
	put(src + "/" + nfd, "x");
	CHECK(copy(src + "/" + nfd, share, mac));
	CHECK(mac == "No\x91l.txt");
	CHECK(exists(share + "/No\xc3\xabl.txt"));
	// what MacRoman lacks: "_"
	string jp = "\xe6\x97\xa5\xe6\x9c\xac.txt";
	put(src + "/" + jp, "y");
	CHECK(copy(src + "/" + jp, share, mac));
	CHECK(mac == "__.txt");
	// not UTF-8 (old Linux names; macOS's disks refuse such names)
	string raw = "caf\xe9.txt";
	if (put_try(src + "/" + raw, "z")) {
		CHECK(copy(src + "/" + raw, share, mac));
		CHECK(mac == "caf_.txt");
	} else
		printf("(names that are not UTF-8 refused here: check skipped)\n");
	// a leading period would hide it from Mac OS
	put(src + "/.profile", "p");
	CHECK(copy(src + "/.profile", share, mac));
	CHECK(mac == "_profile");
	CHECK(exists(share + "/_profile"));
	// characters Windows refuses: stand-ins on the host side
	put(src + "/What?.txt", "q");
	CHECK(copy(src + "/What?.txt", share, mac));
	CHECK(mac == "What?.txt");
	CHECK(exists(share + "/What\xef\x80\xa5.txt"));
	// read back as the shared folder lists it: the same Mac name
	char back[MAX_PATH_LENGTH];
	ad_name_to_mac("What\xef\x80\xa5.txt", back, sizeof(back));
	CHECK(string(back) == "What?.txt");
}

static void test_meta(const string &src, const string &share)
{
	string mac;
	// "._" companion next to it (Dropbox, a USB stick from a Mac, our own folders)
	string fork = bytes(5000, 11);
	put(src + "/Tool", "data fork");
	put(src + "/._Tool", appledouble(FOURCC('A','P','P','L'), FOURCC('T','O','O','L'),
									  kHasBundle | kHasBeenInited | kIsOnDesk, fork));
	CHECK(copy(src + "/Tool", share, mac));
	CHECK(get(share + "/Tool") == "data fork");
	ad_read r = read_companion(share + "/._Tool");
	CHECK(r.ok);
	CHECK(ad_get32(r.fi + fdType) == FOURCC('A','P','P','L') && ad_get32(r.fi + fdCreator) == FOURCC('T','O','O','L'));
	CHECK((ad_get16(r.fi + fdFlags) & kHasBundle) != 0);
	CHECK((ad_get16(r.fi + fdFlags) & (kHasBeenInited | kIsOnDesk)) == 0);	// the Finder places it anew
	CHECK(ad_get32(r.fi + fdLocation) == 0 && ad_get32(r.fi + 16 + fdPutAway) == 0);
	CHECK(r.fork == fork);
	// Finder info only (a text with SimpleText's creator): companion, placeholder fork
	put(src + "/Note", "note");
	put(src + "/._Note", appledouble(FOURCC('T','E','X','T'), FOURCC('t','t','x','t'), 0, ""));
	CHECK(copy(src + "/Note", share, mac));
	r = read_companion(share + "/._Note");
	CHECK(r.ok && ad_get32(r.fi + fdType) == FOURCC('T','E','X','T') && r.fork.empty());
	CHECK(get(share + "/._Note").size() == AD_FILE_MIN);
	// the old helper folders (.finf, .rsrc)
	mkdir((src + "/.finf").c_str(), 0777);
	mkdir((src + "/.rsrc").c_str(), 0777);
	uint8 fi[32];
	memset(fi, 0, 32);
	ad_put32(fi + fdType, FOURCC('X','D','O','C'));
	ad_put32(fi + fdCreator, FOURCC('X','P','R','3'));
	put(src + "/Old doc", "quark");
	put(src + "/.finf/Old doc", string((char *)fi, 32));
	put(src + "/.rsrc/Old doc", "RSRC");
	CHECK(copy(src + "/Old doc", share, mac));
	r = read_companion(share + "/._Old doc");
	CHECK(r.ok && ad_get32(r.fi + fdType) == FOURCC('X','D','O','C') && r.fork == "RSRC");
	// a stale companion of a deleted item in the shared folder: not given to the new one
	put(share + "/._Fresh.txt", appledouble(FOURCC('A','P','P','L'), FOURCC('B','A','D','!'), 0, "old"));
	put(src + "/Fresh.txt", "fresh");
	CHECK(copy(src + "/Fresh.txt", share, mac));
	CHECK(mac == "Fresh.txt" && !exists(share + "/._Fresh.txt"));
#ifdef __linux__
	// attributes as Dropbox writes them on Linux (if this file system has user attributes)
	put(src + "/Synced", "synced");
	ad_put32(fi + fdType, FOURCC('P','D','F',' '));
	ad_put32(fi + fdCreator, FOURCC('C','A','R','O'));
	ad_put16(fi + fdFlags, kHasCustomIcon);
	if (setxattr((src + "/Synced").c_str(), "user.com.apple.FinderInfo", fi, 32, 0) == 0) {
		setxattr((src + "/Synced").c_str(), "user.com.apple.ResourceFork", "icon!", 5, 0);
		CHECK(copy(src + "/Synced", share, mac));
		r = read_companion(share + "/._Synced");
		CHECK(r.ok && ad_get32(r.fi + fdType) == FOURCC('P','D','F',' ') && r.fork == "icon!");
		CHECK((ad_get16(r.fi + fdFlags) & kHasCustomIcon) != 0);
	} else
		printf("(no user attributes here: Linux attribute check skipped)\n");
#endif
#ifdef __APPLE__
	// macOS's own resource fork and Finder info
	put(src + "/Native", "native data");
	string nfork = bytes(70000, 13);
	put(src + "/Native/..namedfork/rsrc", nfork);
	memset(fi, 0, 32);
	ad_put32(fi + fdType, FOURCC('S','I','T','D'));
	ad_put32(fi + fdCreator, FOURCC('S','I','T','x'));
	CHECK(setxattr((src + "/Native").c_str(), "com.apple.FinderInfo", fi, 32, 0, 0) == 0);
	CHECK(copy(src + "/Native", share, mac));
	CHECK(get(share + "/Native") == "native data");
	r = read_companion(share + "/._Native");
	CHECK(r.ok && ad_get32(r.fi + fdType) == FOURCC('S','I','T','D') && r.fork == nfork);
	// the copy itself holds no resource fork of macOS (the companion does)
	struct stat st;
	CHECK(stat((share + "/Native/..namedfork/rsrc").c_str(), &st) != 0 || st.st_size == 0);
#endif
}

static void test_folder(const string &src, const string &share)
{
	string mac, err;
	string f = src + "/Project";
	mkdir(f.c_str(), 0777);
	mkdir((f + "/Sub").c_str(), 0777);
	put(f + "/a.txt", "A");
	put(f + "/A.TXT", "B");						// same Mac name, case aside
	const bool one_file = get(f + "/a.txt") == "B";	// a disk that ignores case (macOS): one file
	put(f + "/Sub/deep.c", "int x;");
	put(f + "/App", "app");
	put(f + "/._App", appledouble(FOURCC('A','P','P','L'), FOURCC('X','Y','Z','!'), kHasBundle, bytes(3000, 2)));
	put(f + "/Icon\r", "");						// the folder's custom icon (macOS's name)
	put(f + "/._Icon\r", appledouble(0, 0, kIsInvisible, "icon resources"));
	put(f + "/.DS_Store", "finder junk");
	if (symlink("/etc", (f + "/link").c_str())) {}
	put(src + "/._Project", appledouble(0, 0, kHasCustomIcon, ""));
	CHECK(copy(f, share, mac));
	CHECK(mac == "Project");
	string d = share + "/Project";
	CHECK(get(d + "/Sub/deep.c") == "int x;");
	CHECK(get(d + "/App") == "app");
	CHECK(read_companion(d + "/._App").fork == bytes(3000, 2));
	// both "a.txt" and "A.TXT": one renamed
	if (one_file)
		CHECK(get(d + "/a.txt") == "B");
	else
		CHECK(exists(d + "/a 2.txt") || exists(d + "/A 2.TXT"));
	int txt = 0;
	std::vector<string> l = listing(d);
	for (size_t i = 0; i < l.size(); i++)
		if (l[i][0] != '.' && (l[i].find(".txt") != string::npos || l[i].find(".TXT") != string::npos))
			txt++;
	CHECK(txt == (one_file ? 1 : 2));
	// custom icon file: "Icon" + U+F00D with its fork; the folder's flag
	CHECK(exists(d + "/Icon\xef\x80\x8d"));
	CHECK(read_companion(d + "/._Icon\xef\x80\x8d").fork == "icon resources");
	ad_read r = read_companion(share + "/._Project");
	CHECK(r.ok && (ad_get16(r.fi + fdFlags) & kHasCustomIcon));
	// not copied: .DS_Store (Mac OS does not list it), the companions as
	// files of their own, the link
	CHECK(!exists(d + "/.DS_Store") && !exists(d + "/_DS_Store") && !exists(d + "/link"));
	CHECK(!exists(d + "/__App") && !exists(d + "/_._App"));
	int shown = 0;
	for (size_t i = 0; i < l.size(); i++)
		shown += l[i][0] != '.';
	CHECK(shown == (one_file ? 4 : 5));		// Sub, a.txt, the other one, App, Icon
	// a folder holding the shared folder: refused
	CHECK(!copy(src, src + "/Project", mac, &err));
	CHECK(err.find("itself") != string::npos);
	// something already in the shared folder: nothing to copy
	CHECK(!copy(share + "/Report.txt", share, mac, &err));
	CHECK(err.find("already") != string::npos);
}

bool hostdrop_rename_new(const char *from, const char *to);	// host_drop.cpp, test builds

static void test_rename(const string &src)
{
	// never over an existing item: file, empty folder
	put(src + "/r1", "one");
	put(src + "/r2", "two");
	CHECK(!hostdrop_rename_new((src + "/r1").c_str(), (src + "/r2").c_str()));
	CHECK(get(src + "/r1") == "one" && get(src + "/r2") == "two");
	mkdir((src + "/d1").c_str(), 0777);
	mkdir((src + "/d2").c_str(), 0777);
	CHECK(!hostdrop_rename_new((src + "/d1").c_str(), (src + "/d2").c_str()));
	CHECK(exists(src + "/d1") && exists(src + "/d2"));
	CHECK(hostdrop_rename_new((src + "/r1").c_str(), (src + "/r3").c_str()));
	CHECK(!exists(src + "/r1") && get(src + "/r3") == "one");
}

static void test_refusals(const string &src, const string &share)
{
	string mac, err;
	// over 2 GB (sparse: no space used)
	string huge = src + "/huge.mov";
	if (put_try(huge, "") && truncate(huge.c_str(), 3000000000LL) == 0) {
		CHECK(!copy(huge, share, mac, &err));
		CHECK(err.find("2 GB") != string::npos);
	}
	unlink(huge.c_str());
	CHECK(!copy(src + "/no such file", share, mac, &err));
	if (geteuid() != 0) {		// unreadable (root reads anything)
		put(src + "/secret", "s");
		chmod((src + "/secret").c_str(), 0);
		CHECK(!copy(src + "/secret", share, mac, &err));
		CHECK(!exists(share + "/secret"));
	}
}

// What a file given to the settings window is (what_file.h, r86; the folders among the disks, r87)
const char *PrefsFindString(const char *, int) { return NULL; }
int32 PrefsFindInt32(const char *) { return 0; }

static int what(const string &path, bool sheepshaver = true)
{
	string why;
	const what_file::Kind kind = what_file::of(path, sheepshaver, why);
	CHECK(why.empty() == (kind != what_file::NOTHING));			// refused: always with a reason
	CHECK(what_file::not_a_disk(path, sheepshaver).empty() == (kind == what_file::DISK || kind == what_file::CD));
	return kind;
}

static void test_what()
{
	const string d = T + "/what";
	mkdir(d.c_str(), 0777);
	mkdir((d + "/unix").c_str(), 0777);
	mkdir((d + "/Game.app").c_str(), 0777);
	mkdir((d + "/Work.sheepvm").c_str(), 0777);
	mkdir((d + "/Disk.sparsebundle").c_str(), 0777);
	mkdir((d + "/Disk.sparsebundle/bands").c_str(), 0777);
	put(d + "/Disk.sparsebundle/Info.plist", "<plist/>");
	string hfs(200 * 1024, 0);
	hfs[1024] = 'H', hfs[1025] = '+', hfs[1027] = 4;
	string text;
	while (text.size() < 200 * 1024)
		text += "a letter, and no disk at all\n";
	string rom68(512 * 1024, 7);								// its first four bytes: the sum of its words
	uint32 sum = 0;
	for (size_t i = 4; i < rom68.size(); i += 2)
		sum += 0x0707;
	for (int i = 0; i < 4; i++)
		rom68[i] = (char)(sum >> (24 - 8 * i));
	put(d + "/disk", hfs);
	put(d + "/blank", string(200 * 1024, 0));					// a new disk
	put(d + "/disc.ISO", hfs);
	put(d + "/letter", text);
	put(d + "/small.dsk", string(12 * 1024, 0));
	put(d + "/keys", "# mine\nsdl x11\n0 1\n");
	put(d + "/chime", string("RIFF\0\0\0\0WAVEfmt ", 16) + text);
	put(d + "/song", string("FORM\0\0\0\0AIFF", 12) + text);
	put(d + "/Mac OS ROM", "<CHRP-BOOT>\n" + text);
	put(d + "/Quadra", rom68);
	CHECK(what(d + "/unix") == what_file::FOLDER);
	CHECK(what(d + "/Game.app") == what_file::NOTHING);
	CHECK(what(d + "/Work.sheepvm") == what_file::NOTHING);
	CHECK(what(d + "/missing") == what_file::NOTHING);
#ifndef _WIN32
	CHECK(what(d + "/Disk.sparsebundle") == what_file::DISK);
#endif
	CHECK(what(d + "/disk") == what_file::DISK);
	CHECK(what(d + "/blank") == what_file::DISK);
	CHECK(what(d + "/disc.ISO") == what_file::CD);
	CHECK(what(d + "/letter") == what_file::NOTHING);
	CHECK(what(d + "/small.dsk") == what_file::NOTHING);
	CHECK(what(d + "/keys") == what_file::KEYMAP);
	CHECK(what(d + "/chime") == what_file::WAV);
	CHECK(what(d + "/song") == what_file::NOTHING);
	CHECK(what(d + "/Mac OS ROM") == what_file::ROM);
	CHECK(what(d + "/Mac OS ROM", false) == what_file::NOTHING);	// each program its own ROM
	CHECK(what(d + "/Quadra", false) == what_file::ROM);
	CHECK(what(d + "/Quadra") == what_file::NOTHING);
	// In a list of disks: a folder never (Windows refuses to open it, and it passed for a disk that is held)
	CHECK(!what_file::is_disk(d + "/unix") && prefs_check::never_a_disk((d + "/unix").c_str()));
	CHECK(!what_file::is_disk(d + "/small.dsk") && what_file::is_disk(d + "/disk"));
	CHECK(!prefs_check::never_a_disk((d + "/disk").c_str()) && !prefs_check::never_a_disk((d + "/missing").c_str()));
}

int main(int argc, char **argv)
{
	setvbuf(stdout, NULL, _IONBF, 0);		// a crash still shows how far it got
	T = argc > 1 ? argv[1] : "/tmp/hostdrop-test";
	string src = T + "/src", share = T + "/share";
	mkdir(src.c_str(), 0777);
	mkdir(share.c_str(), 0777);
	printf("images\n");
	test_images();
	printf("what a file is\n");
	test_what();
	printf("plain files\n");
	test_plain(src, share);
	printf("names\n");
	test_names(src, share);
	printf("Finder info and resource forks\n");
	test_meta(src, share);
	printf("folders\n");
	test_folder(src, share);
	printf("never replacing\n");
	test_rename(src);
	printf("refusals\n");
	test_refusals(src, share);
	// nothing half-written anywhere
	std::vector<string> l = listing(share);
	for (size_t i = 0; i < l.size(); i++)
		CHECK(l[i].compare(0, 9, ".sss-drop") != 0);
	printf("%d checks, %d failed\n", checks, fails);
	return fails ? 1 : 0;
}
