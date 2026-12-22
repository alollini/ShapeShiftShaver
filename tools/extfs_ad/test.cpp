// tools/extfs_ad/test.cpp - the shared folder's storage (extfs_ad.h) through
// the Linux layer (extfs_unix.cpp), in a scratch folder: names, "._" files
// (byte layout = macOS's), resource forks, old .finf/.rsrc folders, foreign
// AppleDouble files. Build and run: tools/extfs_ad/run.sh

#include <string>
#include <utime.h>
#include "sysdeps.h"
#include "cpu_emulation.h"
#include "extfs.h"
#include "extfs_defs.h"

uint8 test_mem[65536];
static char root[MAX_PATH_LENGTH];
const char *extfs_root_path(void) { return root; }
#ifdef __APPLE__
#include <sys/xattr.h>
#include "prefs.h"
const char *PrefsFindString(const char *name, int index) { return strcmp(name, "extfs") ? NULL : root; }
int32 PrefsFindInt32(const char *name) { return 0; }	// name_encoding: MacRoman
#endif
uint32 TimeToMacTime(time_t t) { return (uint32)t + 2082844800u; }
time_t MacTimeToTime(uint32 t) { return (time_t)t - 2082844800u; }

static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

// A fake HFileParam at 0x1000: Finder info at +32, extended at +84, dates 0
static const uint32 PB = 0x1000, FI = PB + ioFlFndrInfo, FX = PB + ioFlXFndrInfo;

static std::string P(const char *name) { return std::string(root) + "/" + name; }
static bool exists(const std::string &p) { struct stat st; return stat(p.c_str(), &st) == 0; }
static off_t fsize(const std::string &p) { struct stat st; return stat(p.c_str(), &st) == 0 ? st.st_size : -1; }
static void touch(const std::string &p, const void *d = NULL, size_t n = 0)
{
	int fd = open(p.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0666);
	if (n) write(fd, d, n);
	close(fd);
}
static std::string slurp(const std::string &p)
{
	std::string s; char b[4096]; int fd = open(p.c_str(), O_RDONLY); ssize_t n;
	while (fd >= 0 && (n = read(fd, b, sizeof(b))) > 0) s.append(b, n);
	if (fd >= 0) close(fd);
	return s;
}
static uint32 be32(const std::string &s, size_t o) { return (uint32((uint8)s[o]) << 24) | ((uint8)s[o+1] << 16) | ((uint8)s[o+2] << 8) | (uint8)s[o+3]; }

static void set_fi(uint32 type, uint32 creator, uint16 flags, uint32 loc = 0x00100020)
{
	memset(test_mem + PB, 0, 128);
	WriteMacInt32(FI + fdType, type);
	WriteMacInt32(FI + fdCreator, creator);
	WriteMacInt16(FI + fdFlags, flags);
	WriteMacInt32(FI + fdLocation, loc);
}

// macOS's empty "._" file, from xnu's create_xattrfile (vfs_xattr.c)
static std::string xnu_reference(const uint8 *finfo32)
{
	std::string b(4096, '\0');
	auto p32 = [&](size_t o, uint32 v) { b[o] = v >> 24; b[o+1] = v >> 16; b[o+2] = v >> 8; b[o+3] = v; };
	auto p16 = [&](size_t o, uint16 v) { b[o] = v >> 8; b[o+1] = v; };
	p32(0, 0x00051607); p32(4, 0x00020000); memcpy(&b[8], "Mac OS X        ", 16); p16(24, 2);
	p32(26, 9); p32(30, 50); p32(34, 4096 - 50 - 286);		// offsetof(finfo) = 50
	p32(38, 2); p32(42, 4096 - 286); p32(46, 286);
	memcpy(&b[50], finfo32, 32);
	p32(84, 0x41545452); p32(88, 0); p32(92, 4096 - 286); p32(96, 120);	// attr header, debug tag 0 (ours)
	size_t r = 4096 - 286;
	p32(r, 256); p32(r + 4, 256); p32(r + 12, 30);
	memcpy(&b[r + 16], "This resource fork intentionally left blank   ", 47);
	p32(r + 256, 256); p32(r + 260, 256); p32(r + 268, 30);
	p16(r + 280, 28); p16(r + 282, 30); p16(r + 284, 0xffff);
	return b;
}

static void test_names()
{
	// every MacRoman byte survives host and back (':' is the Mac's '/')
	for (int c = 1; c < 256; c++) {
		char mac[4] = {'a', (char)c, 'z', 0}, back[64];
		strcpy(back, host_encoding_to_macroman(macroman_to_host_encoding(mac)));
		CHECK(strcmp(back, mac) == 0);
		const char *h = macroman_to_host_encoding(mac);
		for (const char *q = h; *q; q++)		// nothing Windows refuses
			CHECK(!strchr("\"*:<>?\\|", *q) && (uint8)*q >= ' ');
	}
	CHECK(strcmp(macroman_to_host_encoding("Icon\r"), "Icon\xef\x80\x8d") == 0);
	CHECK(strcmp(macroman_to_host_encoding("A:B"), "A\xef\x80\xa2" "B") == 0);	// Mac "A/B"
	CHECK(strcmp(macroman_to_host_encoding("\x8et\x8e"), "\xc3\xa9t\xc3\xa9") == 0);	// ete accents
	CHECK(strcmp(macroman_to_host_encoding("end."), "end\xef\x80\xa9") == 0);
	CHECK(strcmp(macroman_to_host_encoding("end "), "end\xef\x80\xa8") == 0);
	CHECK(strcmp(macroman_to_host_encoding("a.b c"), "a.b c") == 0);
	CHECK(strcmp(macroman_to_host_encoding("\xf0"), "\xef\xa3\xbf") == 0);	// Apple logo
	CHECK(strcmp(host_encoding_to_macroman("e\xcc\x81t\xc3\xa9"), "\x8et\x8e") == 0);	// decomposed
	CHECK(strcmp(host_encoding_to_macroman("\x8et\x8e"), "\x8et\x8e") == 0);	// old Linux bytes
	CHECK(strcmp(host_encoding_to_macroman("\xe6\x9d\xb1.txt"), "\xe6\x9d\xb1.txt") == 0);	// no MacRoman: kept
	CHECK(strcmp(host_encoding_to_macroman("12:30"), "12:30") == 0);	// a host ':' (the Mac shows '/')
}

static void test_finfo()
{
	// no extension: defaults, positions alone make no "._" file
	touch(P("f1"));
	get_finfo(P("f1").c_str(), FI, FX, false);
	CHECK(ReadMacInt16(FI + fdFlags) == kHasBeenInited && ReadMacInt32(FI + fdLocation) == 0xffffffff);
	set_fi(0, 0, kHasBeenInited);
	set_finfo(P("f1").c_str(), FI, FX, false);
	CHECK(!exists(P("._f1")));
	// a type: macOS's file, byte for byte
	set_fi(FOURCC('A','P','P','L'), FOURCC('T','E','S','T'), kHasBeenInited | kHasBundle);
	set_finfo(P("f1").c_str(), FI, FX, false);
	CHECK(fsize(P("._f1")) == 4096);
	CHECK(slurp(P("._f1")) == xnu_reference(test_mem + FI));
	memset(test_mem + PB, 0, 128);
	get_finfo(P("f1").c_str(), FI, FX, false);
	CHECK(ReadMacInt32(FI + fdType) == FOURCC('A','P','P','L') && ReadMacInt32(FI + fdCreator) == FOURCC('T','E','S','T'));
	CHECK(ReadMacInt32(FI + fdLocation) == 0x00100020);	// kept while there is a "._" file
	// back to nothing worth keeping: the "._" file goes
	set_fi(0, 0, kHasBeenInited);
	set_finfo(P("f1").c_str(), FI, FX, false);
	CHECK(!exists(P("._f1")));
	// the extension's type and creator need none; another creator does
	touch(P("pic.jpg"));
	set_fi(FOURCC('J','P','E','G'), FOURCC('o','g','l','e'), kHasBeenInited);
	set_finfo(P("pic.jpg").c_str(), FI, FX, false);
	CHECK(!exists(P("._pic.jpg")));
	touch(P("pic.tif"));
	set_fi(FOURCC('T','I','F','F'), FOURCC('8','B','I','M'), kHasBeenInited);
	set_finfo(P("pic.tif").c_str(), FI, FX, false);
	CHECK(exists(P("._pic.tif")));
	// a label alone keeps one; FXInfo given separately is kept
	touch(P("lab"));
	set_fi(0, 0, kHasBeenInited | 0x0004);
	WriteMacInt8(FX + 8, 3); WriteMacInt8(FX + 9, 0x80);	// script code (non-Roman name)
	set_finfo(P("lab").c_str(), FI, FX, false);
	set_fi(0, 0, kHasBeenInited | 0x0004);
	set_finfo(P("lab").c_str(), FI, 0, false);		// FInfo only: FXInfo stays
	memset(test_mem + PB, 0, 128);
	get_finfo(P("lab").c_str(), FI, FX, false);
	CHECK(ReadMacInt8(FX + 8) == 3 && ReadMacInt16(FI + fdFlags) == (kHasBeenInited | 0x0004));
	// a folder with only the Finder's own state bits: none; a custom icon:
	// one; the shared folder's own: "._."
	mkdir(P("d1").c_str(), 0777);
	set_fi(0x003f001d, 0x011901b1, 0x03e0);			// a new folder, lab 11 Dec
	set_finfo(P("d1").c_str(), FI, FX, true);
	CHECK(!exists(P("._d1")));
	set_fi(0, 0, kHasCustomIcon);
	set_finfo(P("d1").c_str(), FI, FX, true);
	CHECK(exists(P("._d1")));
	set_finfo(root, FI, FX, true);
	CHECK(exists(P("._\xef\x80\xa9")) && !exists(P("._.")));	// "._." with the period's stand-in
	memset(test_mem + PB, 0, 128);
	get_finfo(root, FI, FX, true);
	CHECK(ReadMacInt16(FI + fdFlags) == kHasCustomIcon);
	rename(P("._\xef\x80\xa9").c_str(), P("._.").c_str());	// macOS's own spelling: read too
	memset(test_mem + PB, 0, 128);
	get_finfo(root, FI, FX, true);
	CHECK(ReadMacInt16(FI + fdFlags) == kHasCustomIcon);
}

// A resource fork with one resource of each given type ("ICN#PICT"...)
static std::string rsrc(const char *types)
{
	const int n = (int)strlen(types) / 4;
	std::string d, m(28, '\0');
	auto p16 = [](std::string &s, int v) { s += (char)(v >> 8); s += (char)v; };
	auto p32 = [&](std::string &s, uint32 v) { p16(s, v >> 16); p16(s, v & 0xffff); };
	p16(m, n - 1);
	std::string refs;
	for (int i = 0; i < n; i++) {
		m.append(types + 4 * i, 4); p16(m, 0); p16(m, 2 + 8 * n + 12 * i);
		p16(refs, 128); p16(refs, 0xffff); p32(refs, (uint32)d.size()); p32(refs, 0);
		p32(d, 5); d += "hello";
	}
	m += refs;
	m[24] = 0; m[25] = 28; m[26] = (char)(m.size() >> 8); m[27] = (char)m.size();
	std::string h;
	p32(h, 256); p32(h, 256 + (uint32)d.size()); p32(h, (uint32)d.size()); p32(h, (uint32)m.size());
	h.resize(256, '\0');
	return h + d + m;
}
static bool put_fork(const char *name, const std::string &r)
{
	int fd = open_rfork(P(name).c_str(), O_RDWR);
	if (fd < 0) return false;
	const bool ok = extfs_write(fd, (void *)r.data(), r.size()) == (ssize_t)r.size();
	close_rfork(P(name).c_str(), fd);
	return ok;
}
static uint32 type_of(const char *name)
{
	memset(test_mem + PB, 0, 128);
	get_finfo(P(name).c_str(), FI, FX, false);
	return ReadMacInt32(FI + fdType);
}

// r78: plain text and pictures get no "._" file for nothing, in capitals too;
// what a person made (styles, a label) stays; "._" files without their item go
static void test_plain()
{
	const uint32 JPEG = FOURCC('J','P','E','G'), TEXT = FOURCC('T','E','X','T'), BIM = FOURCC('8','B','I','M');
	touch(P("A.JPG"));
	CHECK(type_of("A.JPG") == JPEG);
	set_finfo(P("A.JPG").c_str(), FI, FX, false);
	CHECK(!exists(P("._A.JPG")));
	set_fi(JPEG, BIM, kHasBeenInited | kHasCustomIcon);
	set_finfo(P("A.JPG").c_str(), FI, FX, false);
	CHECK(!exists(P("._A.JPG")));
	CHECK(put_fork("A.JPG", rsrc("ICN#icl8pnotPICT")) && !exists(P("._A.JPG")));	// previews only
	CHECK(put_fork("A.JPG", rsrc("ICN#ANPA")) && exists(P("._A.JPG")));	// one we do not know: kept whole
	CHECK(get_rfork_size(P("A.JPG").c_str()) == rsrc("ICN#ANPA").size());
	touch(P("B.jpg"));
	CHECK(put_fork("B.jpg", "not a resource fork at all, but long enough to have a header") && exists(P("._B.jpg")));
	touch(P("C.jpg"));									// a label, with the previews
	set_fi(JPEG, BIM, kHasBeenInited | 0x0004);
	set_finfo(P("C.jpg").c_str(), FI, FX, false);
	CHECK(exists(P("._C.jpg")) && put_fork("C.jpg", rsrc("PICT")) && get_rfork_size(P("C.jpg").c_str()) == rsrc("PICT").size());
	set_fi(JPEG, BIM, kHasBeenInited);					// label taken off: nothing left
	set_finfo(P("C.jpg").c_str(), FI, FX, false);
	CHECK(!exists(P("._C.jpg")));
	touch(P("D.jpg"));									// not a JPEG at all
	set_fi(TEXT, BIM, kHasBeenInited);
	set_finfo(P("D.jpg").c_str(), FI, FX, false);
	CHECK(exists(P("._D.jpg")) && type_of("D.jpg") == TEXT);
	touch(P("n.TXT"));
	set_fi(TEXT, FOURCC('R','*','c','h'), kHasBeenInited);
	set_finfo(P("n.TXT").c_str(), FI, FX, false);
	CHECK(!exists(P("._n.TXT")) && type_of("n.TXT") == TEXT);
	CHECK(put_fork("n.TXT", rsrc("MPSR")) && !exists(P("._n.TXT")));	// an editor's window
	CHECK(put_fork("n.TXT", rsrc("MPSRstyl")) && exists(P("._n.TXT")));	// SimpleText's fonts and colours
	CHECK(slurp(P("._n.TXT")).substr(0xee2) == rsrc("MPSRstyl"));
	// Finder info written while a program writes in the fork: the "._" file stays
	touch(P("w.txt"));
	int fd = open_rfork(P("w.txt").c_str(), O_RDWR);
	set_fi(TEXT, FOURCC('t','t','x','t'), kHasBeenInited);
	set_finfo(P("w.txt").c_str(), FI, FX, false);
	const std::string st = rsrc("styl");
	CHECK(extfs_write(fd, (void *)st.data(), st.size()) == (ssize_t)st.size());
	close_rfork(P("w.txt").c_str(), fd);
	CHECK(get_rfork_size(P("w.txt").c_str()) == st.size());
	// renamed: the type stays, a "._" file only when the new name says another
	touch(P("r.jpg")); touch(P("r2.txt"));
	CHECK(extfs_rename(P("r.jpg").c_str(), P("r").c_str()) && type_of("r") == JPEG);
	CHECK(extfs_rename(P("r2.txt").c_str(), P("r2.log").c_str()) && type_of("r2.log") == TEXT && !exists(P("._r2.log")));
}

static void test_tidy()
{
	mkdir(P("t").c_str(), 0777);
	const std::string aside = P("t/aside");
	const time_t now = time(NULL), day = 86400;
	uint8 fi[32]; memset(fi, 0, 32); memcpy(fi, "PICTttxt", 8);
	const std::string bare = xnu_reference(fi);
	touch(P("t/._gone"), bare.data(), bare.size());
	touch(P("t/kept")); touch(P("t/._kept"), bare.data(), bare.size());
	memcpy(fi, "JPEG8BIM", 8);
	const std::string jpeg = xnu_reference(fi);
	touch(P("t/x.JPG")); touch(P("t/._x.JPG"), jpeg.data(), jpeg.size());
	touch(P("t/._text"), "a file of somebody's", 20);
	touch(P("t/._\xef\x80\xa9"), bare.data(), bare.size());
	for (const char *n : {"t/f", "t/g"}) {
		touch(P(n));
		CHECK(put_fork(n, rsrc("CODE")));
	}
	rename(P("t/f").c_str(), P("t/f1").c_str()); rename(P("t/g").c_str(), P("t/g1").c_str());
	extfs_tidy(P("t").c_str(), aside.c_str());			// today: only the plain file's
	CHECK(exists(P("t/._gone")) && exists(P("t/._f")) && exists(P("t/._kept")) && !exists(P("t/._x.JPG")));
	extfs_tidy(P("t").c_str(), aside.c_str(), now + 6 * day);
	CHECK(exists(P("t/._gone")) && exists(P("t/._f")) && exists(P("t/._g")) && exists(P("t/._kept")) && !exists(aside));
	extfs_tidy(P("t").c_str(), NULL, now + 8 * day);
	CHECK(exists(P("t/._f")) && !exists(aside));
	const std::string f = slurp(P("t/._f"));
	extfs_tidy(P("t").c_str(), aside.c_str(), now + 8 * day);
	CHECK(!exists(P("t/._f")) && !exists(P("t/._g")) && slurp(aside + "/f.appledouble") == f);
	CHECK(!exists(P("t/._gone")) && slurp(aside + "/gone.appledouble") == bare);
	touch(P("t/._f"), f.data(), f.size());				// a second of the same name
	extfs_tidy(P("t").c_str(), aside.c_str(), now + 8 * day);
	CHECK(!exists(P("t/._f")) && slurp(aside + "/f 2.appledouble") == f && slurp(aside + "/f.appledouble") == f);
	CHECK(exists(P("t/._text")) && exists(P("t/._\xef\x80\xa9")) && exists(P("t/._kept")) && exists(P("t/f1")));
}

static void test_fork()
{
	char data[3000], buf[3000];
	for (int i = 0; i < 3000; i++) data[i] = (char)(i * 7 + 1);
	touch(P("app"));
	CHECK(get_rfork_size(P("app").c_str()) == 0);
	CHECK(open_rfork(P("app").c_str(), O_RDONLY) < 0);		// none yet: "pseudo" fork
	int fd = open_rfork(P("app").c_str(), O_RDWR);
	CHECK(fd >= 0);
	off_t sz = -1;
	CHECK(extfs_fsize(fd, sz) && sz == 0);
	CHECK(extfs_write(fd, data, 1000) == 1000);
	CHECK(extfs_fsize(fd, sz) && sz == 1000);
	close_rfork(P("app").c_str(), fd);
	CHECK(fsize(P("._app")) == 0xee2 + 1000);
	std::string s = slurp(P("._app"));
	CHECK(be32(s, 0x2e) == 1000 && memcmp(&s[0xee2], data, 1000) == 0);
	CHECK(get_rfork_size(P("app").c_str()) == 1000);
	// read, seek from the end, from the mark
	fd = open_rfork(P("app").c_str(), O_RDONLY);
	CHECK(fd >= 0 && extfs_read(fd, buf, 3000) == 1000 && memcmp(buf, data, 1000) == 0);
	CHECK(extfs_read(fd, buf, 10) == 0);					// end of fork, not of file
	CHECK(extfs_lseek(fd, -10, SEEK_END) == 990 && extfs_read(fd, buf, 10) == 10 && memcmp(buf, data + 990, 10) == 0);
	CHECK(extfs_lseek(fd, 0, SEEK_CUR) == 1000);
	CHECK(extfs_lseek(fd, -500, SEEK_CUR) == 500);
	CHECK(extfs_write(fd, data, 10) < 0);					// read-only
	close_rfork(P("app").c_str(), fd);
	// truncate, write past the end (gap of zeros), grow
	fd = open_rfork(P("app").c_str(), O_RDWR);
	CHECK(extfs_ftruncate(fd, 500) == 0 && extfs_fsize(fd, sz) && sz == 500);
	CHECK(extfs_lseek(fd, 700, SEEK_SET) == 700 && extfs_write(fd, data, 10) == 10);
	CHECK(extfs_fsize(fd, sz) && sz == 710);
	CHECK(extfs_lseek(fd, 0, SEEK_SET) == 0 && extfs_read(fd, buf, 3000) == 710);
	CHECK(memcmp(buf, data, 500) == 0 && buf[600] == 0 && memcmp(buf + 700, data, 10) == 0);
	CHECK(extfs_ftruncate(fd, 2000) == 0 && extfs_fsize(fd, sz) && sz == 2000);
	close_rfork(P("app").c_str(), fd);
	CHECK(fsize(P("._app")) == 0xee2 + 2000);
	// emptied: no type, nothing else: the "._" file goes
	fd = open_rfork(P("app").c_str(), O_RDWR);
	CHECK(extfs_ftruncate(fd, 0) == 0);
	close_rfork(P("app").c_str(), fd);
	CHECK(!exists(P("._app")));
	// emptied with a type to keep: Apple's placeholder comes back
	set_fi(FOURCC('A','P','P','L'), FOURCC('T','E','S','T'), 0);
	set_finfo(P("app").c_str(), FI, FX, false);
	fd = open_rfork(P("app").c_str(), O_RDWR);
	CHECK(extfs_write(fd, data, 100) == 100);
	close_rfork(P("app").c_str(), fd);
	fd = open_rfork(P("app").c_str(), O_RDWR);
	CHECK(extfs_ftruncate(fd, 0) == 0);
	close_rfork(P("app").c_str(), fd);
	CHECK(fsize(P("._app")) == 4096 && get_rfork_size(P("app").c_str()) == 0);
	CHECK(slurp(P("._app")).substr(0xee2) == xnu_reference(test_mem + FI).substr(0xee2));
	// a real fork of exactly 286 bytes (an empty resource map) is not the placeholder
	fd = open_rfork(P("app").c_str(), O_RDWR);
	CHECK(extfs_write(fd, data, 286) == 286);
	close_rfork(P("app").c_str(), fd);
	CHECK(get_rfork_size(P("app").c_str()) == 286);
}

static void test_old_format()
{
	// .finf + .rsrc of an older version: read as they are
	mkdir(P(".finf").c_str(), 0777);
	mkdir(P(".rsrc").c_str(), 0777);
	uint8 fi[32] = {'A','P','P','L','O','L','D','1', 0x21, 0x00, 0,5,0,7};
	char fork[2000];
	for (int i = 0; i < 2000; i++) fork[i] = (char)(i ^ 0x5a);
	touch(P("old"));
	touch(P(".finf/old"), fi, 32);
	touch(P(".rsrc/old"), fork, 2000);
	memset(test_mem + PB, 0, 128);
	get_finfo(P("old").c_str(), FI, FX, false);
	CHECK(ReadMacInt32(FI + fdCreator) == FOURCC('O','L','D','1'));
	CHECK(get_rfork_size(P("old").c_str()) == 2000);
	char buf[2000];
	int fd = open_rfork(P("old").c_str(), O_RDONLY);
	CHECK(fd >= 0 && extfs_read(fd, buf, 2000) == 2000 && memcmp(buf, fork, 2000) == 0);
	close_rfork(P("old").c_str(), fd);
	// Mac OS writes its Finder info (the Finder moved its icon): all moves
	WriteMacInt32(FI + fdLocation, 0x00300040);
	set_finfo(P("old").c_str(), FI, FX, false);
	CHECK(exists(P("._old")) && !exists(P(".finf/old")) && !exists(P(".rsrc/old")));
	CHECK(get_rfork_size(P("old").c_str()) == 2000);
	fd = open_rfork(P("old").c_str(), O_RDONLY);
	CHECK(fd >= 0 && extfs_read(fd, buf, 2000) == 2000 && memcmp(buf, fork, 2000) == 0);
	close_rfork(P("old").c_str(), fd);
	// positions only in an old .finf: it goes, nothing replaces it
	uint8 pos[32] = {'J','P','E','G','o','g','l','e', 0x01, 0x00, 0,9,0,9};
	touch(P("p2.jpg"));
	touch(P(".finf/p2.jpg"), pos, 32);
	get_finfo(P("p2.jpg").c_str(), FI, FX, false);
	set_finfo(P("p2.jpg").c_str(), FI, FX, false);
	CHECK(!exists(P(".finf/p2.jpg")) && !exists(P("._p2.jpg")));
	// opening an old fork for writing moves it first
	touch(P("old2"));
	touch(P(".rsrc/old2"), fork, 100);
	fd = open_rfork(P("old2").c_str(), O_RDWR);
	off_t sz = -1;
	CHECK(fd >= 0 && !exists(P(".rsrc/old2")) && extfs_fsize(fd, sz) && sz == 100);
	CHECK(extfs_lseek(fd, 0, SEEK_END) == 100 && extfs_write(fd, fork, 50) == 50);
	close_rfork(P("old2").c_str(), fd);
	CHECK(get_rfork_size(P("old2").c_str()) == 150);
}

static void test_foreign()
{
	// a "._" file from macOS with an extended attribute in its ATTR block
	std::string f = xnu_reference((const uint8 *)"TEXTttxt\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0");
	auto p32 = [&](size_t o, uint32 v) { f[o] = v >> 24; f[o+1] = v >> 16; f[o+2] = v >> 8; f[o+3] = v; };
	f[0x76] = 0; f[0x77] = 1;				// num_attrs 1
	p32(0x64, 5);							// data length
	p32(0x78, 0x200); p32(0x7c, 5); f[0x80] = 0; f[0x81] = 0; f[0x82] = 17;	// entry: offset, length, flags, namelen
	memcpy(&f[0x83], "com.example.test", 17);
	memcpy(&f[0x200], "hello", 5);
	std::string rf(300, 'R');
	f = f.substr(0, 0xee2) + rf;
	p32(46, 300);
	touch(P("mac"));
	touch(P("._mac"), f.data(), f.size());
	memset(test_mem + PB, 0, 128);
	get_finfo(P("mac").c_str(), FI, FX, false);
	CHECK(ReadMacInt32(FI + fdType) == FOURCC('T','E','X','T'));
	CHECK(get_rfork_size(P("mac").c_str()) == 300);
	set_fi(FOURCC('T','E','X','T'), FOURCC('R','*','c','h'), kHasBeenInited);
	set_finfo(P("mac").c_str(), FI, FX, false);
	std::string g = slurp(P("._mac"));
	CHECK(g.size() == f.size() && g.substr(0x52) == f.substr(0x52));	// ATTR block and fork as they were
	CHECK(be32(g, 0x36) == FOURCC('R','*','c','h'));
	set_fi(FOURCC('T','E','X','T'), FOURCC('t','t','x','t'), kHasBeenInited);
	set_finfo(P("noext").c_str(), FI, FX, false);	// (no such file: nothing happens)
	set_fi(0, 0, kHasBeenInited);
	set_finfo(P("mac").c_str(), FI, FX, false);	// nothing to keep but its attribute: kept
	CHECK(exists(P("._mac")));

	// netatalk-like: version 2, dates first, fork not last; and version 1
	std::string n(26 + 3 * 12, '\0');
	auto q32 = [&](std::string &s, size_t o, uint32 v) { s[o] = v >> 24; s[o+1] = v >> 16; s[o+2] = v >> 8; s[o+3] = v; };
	q32(n, 0, 0x00051607); q32(n, 4, 0x00020000); n[25] = 3;
	size_t o = n.size();
	q32(n, 26, 8); q32(n, 30, o); q32(n, 34, 16); o += 16;
	q32(n, 38, 2); q32(n, 42, o); q32(n, 46, 40); o += 40;
	q32(n, 50, 9); q32(n, 54, o); q32(n, 58, 32); o += 32;
	n += std::string(16, 'D') + std::string(40, 'F') + std::string("SIT!SITx") + std::string(24, '\0');
	touch(P("net"));
	touch(P("._net"), n.data(), n.size());
	memset(test_mem + PB, 0, 128);
	get_finfo(P("net").c_str(), FI, FX, false);
	CHECK(ReadMacInt32(FI + fdType) == FOURCC('S','I','T','!'));
	CHECK(get_rfork_size(P("net").c_str()) == 40);
	int fd = open_rfork(P("net").c_str(), O_RDWR);			// rewritten in macOS's layout
	char buf[64];
	CHECK(fd >= 0 && extfs_read(fd, buf, 64) == 40 && memcmp(buf, std::string(40, 'F').data(), 40) == 0);
	close_rfork(P("net").c_str(), fd);
	std::string c = slurp(P("._net"));
	CHECK(c.size() == 0xee2 + 40 && be32(c, 0x32) == FOURCC('S','I','T','!') && be32(c, 0x2e) == 40);
	std::string v1 = n;
	q32(v1, 4, 0x00010000);
	touch(P("v1"));
	touch(P("._v1"), v1.data(), v1.size());
	CHECK(get_rfork_size(P("v1").c_str()) == 40);
	// not AppleDouble at all: ignored
	touch(P("bad"));
	touch(P("._bad"), "garbage", 7);
	CHECK(get_rfork_size(P("bad").c_str()) == 0);
}

static void test_rename_remove()
{
	touch(P("a"));
	set_fi(FOURCC('A','P','P','L'), FOURCC('T','E','S','T'), 0);
	set_finfo(P("a").c_str(), FI, FX, false);
	CHECK(extfs_rename(P("a").c_str(), P("b").c_str()));
	CHECK(exists(P("b")) && exists(P("._b")) && !exists(P("._a")));
	mkdir(P("sub").c_str(), 0777);
	CHECK(extfs_rename(P("b").c_str(), P("sub/c").c_str()));
	CHECK(exists(P("sub/._c")) && !exists(P("._b")));
	// a stale "._x" (its file deleted on the host side) must not stick to a newcomer
	touch(P("._x"), "stale", 5);
	touch(P("y"));
	CHECK(extfs_rename(P("y").c_str(), P("x").c_str()));
	CHECK(exists(P("x")) && !exists(P("._x")));
	touch(P("._n"), "stale", 5);
	touch(P(".finf/n"), "stale", 5);
	touch(P("n"));
	extfs_new_item(P("n").c_str());
	CHECK(!exists(P("._n")) && !exists(P(".finf/n")));
	// remove: the file and its "._"; a folder with leftovers inside
	CHECK(extfs_remove(P("sub/c").c_str()) && !exists(P("sub/c")) && !exists(P("sub/._c")));
	touch(P("sub/._orphan"), "x", 1);
	mkdir(P("sub/.finf").c_str(), 0777);
	touch(P("sub/.finf/gone"), "x", 1);
	set_fi(0, 0, kIsInvisible);
	set_finfo(P("sub").c_str(), FI, FX, true);
	CHECK(exists(P("._sub")));
	CHECK(extfs_remove(P("sub").c_str()) && !exists(P("sub")) && !exists(P("._sub")));
	// a folder with a real item left is not removed
	mkdir(P("full").c_str(), 0777);
	touch(P("full/keep"));
	CHECK(!extfs_remove(P("full").c_str()) && exists(P("full/keep")));
}

static void test_lookup()
{
	char out[MAX_PATH_LENGTH];
#ifndef __APPLE__		// (macOS refuses names that are not UTF-8)
	touch(P("\x8et\x8e"));							// older Linux version: MacRoman bytes
	extfs_host_name(root, "\x8et\x8e", out);
	CHECK(strcmp(out, "\x8et\x8e") == 0);
#endif
	extfs_host_name(root, "\x8ft\x8f", out);		// none there: the new spelling
	CHECK(strcmp(out, "\xc3\xa8t\xc3\xa8") == 0);
	touch(P("old:slash"));							// the Mac's "/" written ":" before
	extfs_host_name(root, "old:slash", out);
	CHECK(strcmp(out, "old:slash") == 0);
	extfs_host_name(root, "new:slash", out);
	CHECK(strcmp(out, "new\xef\x80\xa2slash") == 0);
	// a custom folder icon file and its "._"
	char icon[MAX_PATH_LENGTH];
	strcpy(icon, P(macroman_to_host_encoding("Icon\r")).c_str());
	touch(icon);
	set_fi(FOURCC('i','c','o','n'), FOURCC('M','A','C','S'), kIsInvisible);
	set_finfo(icon, FI, FX, false);
	CHECK(exists(P("._Icon\xef\x80\x8d")));
}

#ifdef __APPLE__
// macOS's own resource fork and Finder info: read, then moved into "._"
// (the fork leaves the file: Dropbox does not sync such files to Linux)
static void test_macos_native()
{
	char data[500], buf[500];
	for (int i = 0; i < 500; i++) data[i] = (char)(i * 3);
	touch(P("nat"));
	int fd = open((P("nat") + "/..namedfork/rsrc").c_str(), O_WRONLY | O_CREAT, 0666);
	CHECK(fd >= 0 && write(fd, data, 500) == 500);
	close(fd);
	uint8 fi[32] = {'A','P','P','L','N','A','T','V', 0x20, 0x00};
	CHECK(setxattr(P("nat").c_str(), "com.apple.FinderInfo", fi, 32, 0, 0) == 0);
	memset(test_mem + PB, 0, 128);
	get_finfo(P("nat").c_str(), FI, FX, false);
	CHECK(ReadMacInt32(FI + fdCreator) == FOURCC('N','A','T','V'));
	CHECK(get_rfork_size(P("nat").c_str()) == 500);
	fd = open_rfork(P("nat").c_str(), O_RDONLY);
	CHECK(fd >= 0 && extfs_read(fd, buf, 500) == 500 && memcmp(buf, data, 500) == 0);
	close_rfork(P("nat").c_str(), fd);
	WriteMacInt32(FI + fdLocation, 0x00200020);
	set_finfo(P("nat").c_str(), FI, FX, false);
	CHECK(exists(P("._nat")) && get_rfork_size(P("nat").c_str()) == 500);
	CHECK(getxattr(P("nat").c_str(), "com.apple.ResourceFork", NULL, 0, 0, 0) < 0);
	CHECK(getxattr(P("nat").c_str(), "com.apple.FinderInfo", NULL, 0, 0, 0) == 32);	// macOS's own: stays
	fd = open_rfork(P("nat").c_str(), O_RDONLY);
	CHECK(fd >= 0 && extfs_read(fd, buf, 500) == 500 && memcmp(buf, data, 500) == 0);
	close_rfork(P("nat").c_str(), fd);
	// a new file Mac OS writes: no fork of macOS's own appears
	touch(P("new"));
	fd = open_rfork(P("new").c_str(), O_RDWR);
	CHECK(fd >= 0 && extfs_write(fd, data, 100) == 100);
	close_rfork(P("new").c_str(), fd);
	CHECK(exists(P("._new")) && getxattr(P("new").c_str(), "com.apple.ResourceFork", NULL, 0, 0, 0) < 0);
}
#endif

// r77: a fork opened to write and left as it was keeps its "._" file and its
// date (Dropbox sent it again at each start of a program); the lock; folders
// the host's file browser has been in
static void test_r77()
{
	char data[300];
	struct stat st;
	const struct utimbuf old = { 1000000000, 1000000000 };
	memset(data, 'r', sizeof(data));
	touch(P("u"));
	int fd = open_rfork(P("u").c_str(), O_RDWR);
	CHECK(fd >= 0 && extfs_write(fd, data, 300) == 300);
	close_rfork(P("u").c_str(), fd);
	touch(P("v"));					// Finder info alone, an empty fork
	set_fi(FOURCC('T','y','p','e'), FOURCC('C','r','e','a'), 0);
	set_finfo(P("v").c_str(), FI, FX, false);
	for (const char *name : {"u", "v"}) {
		const std::string f = P(name), side = P((std::string("._") + name).c_str());
		utime(side.c_str(), &old);
		const auto before = slurp(side);
		fd = open_rfork(f.c_str(), O_RDWR);
		CHECK(fd >= 0 && extfs_read(fd, data, 300) == (name[0] == 'u' ? 300 : 0));
		close_rfork(f.c_str(), fd);
		CHECK(stat(side.c_str(), &st) == 0 && st.st_mtime == 1000000000 && slurp(side) == before);
	}
	fd = open_rfork(P("v").c_str(), O_RDWR);	// the first change over Apple's placeholder
	off_t sz;
	CHECK(fd >= 0 && extfs_write(fd, data, 10) == 10 && extfs_fsize(fd, sz) && sz == 10);
	close_rfork(P("v").c_str(), fd);
	CHECK(get_rfork_size(P("v").c_str()) == 10);

	CHECK(extfs_lock(P("u").c_str(), true) == 0 && stat(P("u").c_str(), &st) == 0);
#ifdef UF_IMMUTABLE
	CHECK(st.st_flags & UF_IMMUTABLE);
#else
	CHECK(!(st.st_mode & 0222));
#endif
	CHECK(extfs_lock(P("u").c_str(), false) == 0 && stat(P("u").c_str(), &st) == 0 && (st.st_mode & 0200));

	mkdir(P("seen").c_str(), 0777);
	touch(P("seen/.DS_Store"));
	touch(P("seen/._gone"));
	CHECK(extfs_remove(P("seen").c_str()) && !exists(P("seen")));
	mkdir(P("kept").c_str(), 0777);
	touch(P("kept/.somebodys"));
	CHECK(!extfs_remove(P("kept").c_str()) && exists(P("kept/.somebodys")));
}

int main(int argc, char **argv)
{
	snprintf(root, sizeof(root), "%s", argc > 1 ? argv[1] : "/tmp/extfs_ad_test");
#ifdef __APPLE__
	extfs_init();
	test_macos_native();
#endif
	test_names();
	test_finfo();
	test_fork();
	test_plain();
	test_tidy();
	test_old_format();
	test_foreign();
	test_rename_remove();
	test_lookup();
	test_r77();
	printf("%d checks, %d failed\n", checks, fails);
	return fails != 0;
}
