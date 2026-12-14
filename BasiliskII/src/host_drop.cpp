/*
 *  host_drop.cpp - files and folders dropped on the Mac window
 *
 *  ShapeShiftShaver (C) 2026 Alexandre Lollini (alollini) and contributors
 *  Part of Basilisk II / SheepShaver (C) 1997-2008 Christian Bauer et al.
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
 */

/*
 *  What a drop does (ShapeShiftShaver 0.1.52, after an idea from Ptolemy's
 *  drag and drop):
 *  - A disk image is mounted as a CD-ROM, read-only, as before (cdrom.cpp).
 *    "Disk image" is decided by the content, as the CD-ROM driver reads it:
 *    HFS, HFS+, MFS or an Apple partition map (after a header of 0-511
 *    bytes, or DiskCopy's 84 for 400K/800K), ISO 9660 or UDF; also .cue
 *    files and .sparsebundle folders.
 *  - Anything else, file or folder, is copied into the shared folder (the
 *    "Unix" volume), on a thread of its own, in the shared folder's format
 *    (extfs_ad.h): data in the file, resource fork and Finder info in a
 *    "._" companion when they hold something. They come from the host's own
 *    storage (macOS: its forks and Finder info; Linux: user.com.apple.*
 *    attributes as Dropbox writes them) or from companions next to the item
 *    ("._name", netatalk's .AppleDouble, the old .finf/.rsrc folders).
 *  - Names become valid Mac names: MacRoman, 31 characters at most (the
 *    extension kept), unique in the folder as Mac OS compares them (case
 *    ignored): "Name 2.ext" when taken. Nothing is ever replaced: the copy
 *    is written under a hidden name (Mac OS does not list names starting
 *    with a period), then renamed, never over an existing item.
 *  - Then the folder's date moves on and the volume's date changes
 *    (extfs.cpp): the Finder shows the new item within a few seconds.
 */

#include "sysdeps.h"

#include <sys/types.h>
#include <sys/stat.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <string>
#include <vector>
#include <set>
#include <deque>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <chrono>

#ifdef _WIN32
# include <windows.h>
# include <io.h>
# include <direct.h>
#else
# include <unistd.h>
# include <dirent.h>
# include <utime.h>
# include <sys/statvfs.h>
# if defined(__APPLE__) || defined(__linux__)
#  include <sys/xattr.h>
# endif
# ifdef __APPLE__
#  include <sys/attr.h>
# endif
#endif

#include "extfs.h"				// MAX_PATH_LENGTH, ExtFSDropFolder, ExtFSNoteHostChange
#include "extfs_defs.h"			// Finder info layout
#include "extfs_ad_core.h"		// names, types from extensions, AppleDouble layout
#include "host_drop.h"
#ifndef HOSTDROP_TEST
# include "cdrom.h"
# include "sys.h"				// media_event
# include "user_strings.h"
#else
extern void media_event(const char *fmt, ...);
#endif

using std::string;


/*
 *  Host file access, UTF-8 paths (Windows: the program runs with the UTF-8
 *  code page, its manifest). Not the shared folder's own layer: that one
 *  belongs to the emulator thread (Windows maps its paths in shared buffers)
 */

#ifdef _WIN32
# define HD_SEP '\\'
typedef struct _stat64 hd_stat_t;
static int hd_stat(const char *p, hd_stat_t *st) { return _stat64(p, st); }
static bool hd_is_link(const char *p)
{
	DWORD a = GetFileAttributesA(p);
	return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT);
}
static int hd_open_read(const char *p) { return _open(p, _O_RDONLY | _O_BINARY); }
static int hd_create(const char *p) { return _open(p, _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY, _S_IREAD | _S_IWRITE); }
static int hd_read(int fd, void *b, size_t n) { return _read(fd, b, (unsigned)n); }
static int hd_write(int fd, const void *b, size_t n) { return _write(fd, b, (unsigned)n); }
static int hd_close(int fd) { return _close(fd); }
static int64 hd_seek(int fd, int64 off) { return _lseeki64(fd, off, SEEK_SET); }
static int hd_mkdir(const char *p) { return _mkdir(p); }
static int hd_rmdir(const char *p) { return _rmdir(p); }
static int hd_unlink(const char *p) { return _unlink(p); }
#else
# define HD_SEP '/'
typedef struct stat hd_stat_t;
static int hd_stat(const char *p, hd_stat_t *st) { return stat(p, st); }
static bool hd_is_link(const char *p)
{
	struct stat st;
	return lstat(p, &st) == 0 && S_ISLNK(st.st_mode);
}
static int hd_open_read(const char *p) { return open(p, O_RDONLY | O_CLOEXEC); }
static int hd_create(const char *p) { return open(p, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666); }
static int hd_read(int fd, void *b, size_t n) { return (int)read(fd, b, n); }
static int hd_write(int fd, const void *b, size_t n) { return (int)write(fd, b, n); }
static int hd_close(int fd) { return close(fd); }
static int64 hd_seek(int fd, int64 off) { return lseek(fd, off, SEEK_SET); }
static int hd_mkdir(const char *p) { return mkdir(p, 0777); }
static int hd_rmdir(const char *p) { return rmdir(p); }
static int hd_unlink(const char *p) { return unlink(p); }
#endif

static bool hd_pread(int fd, void *buf, size_t n, int64 off)
{
	return hd_seek(fd, off) == off && hd_read(fd, buf, n) == (int)n;
}

static string hd_join(const string &dir, const string &name)
{
	if (!dir.empty() && dir[dir.size() - 1] != HD_SEP && dir[dir.size() - 1] != '/')
		return dir + HD_SEP + name;
	return dir + name;
}

static void hd_split(const string &path, string &dir, string &name)
{
	string p = path;
	while (p.size() > 1 && (p[p.size() - 1] == '/' || p[p.size() - 1] == HD_SEP))
		p.erase(p.size() - 1);		// "folder/" from some drops
	size_t s = p.find_last_of(HD_SEP == '/' ? "/" : "/\\");
	if (s == string::npos) {
		dir = ".";
		name = p;
	} else {
		dir = p.substr(0, s ? s : 1);
		name = p.substr(s + 1);
	}
}

// Names in a folder, but "." and ".."
static bool hd_list(const string &dir, std::vector<string> &names)
{
	names.clear();
#ifdef _WIN32
	WIN32_FIND_DATAA fd;
	HANDLE h = FindFirstFileA(hd_join(dir, "*").c_str(), &fd);
	if (h == INVALID_HANDLE_VALUE)
		return GetLastError() == ERROR_FILE_NOT_FOUND;
	do {
		if (strcmp(fd.cFileName, ".") && strcmp(fd.cFileName, ".."))
			names.push_back(fd.cFileName);
	} while (FindNextFileA(h, &fd));
	FindClose(h);
#else
	DIR *d = opendir(dir.c_str());
	if (!d)
		return false;
	while (struct dirent *de = readdir(d))
		if (strcmp(de->d_name, ".") && strcmp(de->d_name, ".."))
			names.push_back(de->d_name);
	closedir(d);
#endif
	return true;
}

// Rename that never replaces an existing item (false, EEXIST)
static bool hd_rename_new(const char *from, const char *to)
{
#if defined(_WIN32)
	return MoveFileExA(from, to, 0) != 0;	// no MOVEFILE_REPLACE_EXISTING
#else
# if defined(__APPLE__)
	if (renamex_np(from, to, RENAME_EXCL) == 0)
		return true;
	if (errno != ENOTSUP && errno != EINVAL)
		return false;
# elif defined(__linux__) && defined(RENAME_NOREPLACE)
	if (renameat2(AT_FDCWD, from, AT_FDCWD, to, RENAME_NOREPLACE) == 0)
		return true;
	if (errno != EINVAL && errno != ENOSYS)
		return false;
# endif
	hd_stat_t st;			// a file system without it: look, then rename
	if (hd_stat(to, &st) == 0) {
		errno = EEXIST;
		return false;
	}
	return rename(from, to) == 0;
#endif
}

// Rename over our own companion file
static bool hd_rename_over(const char *from, const char *to)
{
#ifdef _WIN32
	return MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING) != 0;
#else
	return rename(from, to) == 0;
#endif
}

static void hd_hide(const char *path)
{
#ifdef _WIN32
	DWORD a = GetFileAttributesA(path);		// "._" files, as the shared folder's own
	if (a != INVALID_FILE_ATTRIBUTES)
		SetFileAttributesA(path, a | FILE_ATTRIBUTE_HIDDEN);
#else
	(void)path;
#endif
}

// Modification (and macOS: creation) date of src given to dst
static void hd_copy_dates(const char *src, const hd_stat_t &st, const char *dst, bool is_dir)
{
#ifdef _WIN32
	(void)src;
	HANDLE h = CreateFileA(dst, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
						   is_dir ? FILE_FLAG_BACKUP_SEMANTICS : 0, NULL);
	if (h != INVALID_HANDLE_VALUE) {
		ULARGE_INTEGER t;
		t.QuadPart = (uint64)st.st_mtime * 10000000ULL + 116444736000000000ULL;
		FILETIME ft;
		ft.dwLowDateTime = t.LowPart;
		ft.dwHighDateTime = t.HighPart;
		SetFileTime(h, NULL, NULL, &ft);
		CloseHandle(h);
	}
#else
	(void)is_dir;
	struct utimbuf ub;
	ub.actime = st.st_atime;
	ub.modtime = st.st_mtime;
	utime(dst, &ub);
# ifdef __APPLE__
	struct attrlist al;
	memset(&al, 0, sizeof(al));
	al.bitmapcount = ATTR_BIT_MAP_COUNT;
	al.commonattr = ATTR_CMN_CRTIME;
	struct { uint32 len; uint8 t[sizeof(struct timespec)]; } ab;	// values follow the length, 4-aligned
	if (getattrlist(src, &al, &ab, sizeof(ab), 0) == 0)
		setattrlist(dst, &al, ab.t, sizeof(ab.t), 0);
# else
	(void)src;
# endif
#endif
}

// The folder's date one second on from now's: the Finder compares it with
// the one it saw last, to the second (an item arriving in the same second
// as its last look would stay unseen)
static void hd_touch_dir_later(const char *dir)
{
	time_t t0 = time(NULL);
	while (time(NULL) == t0)
		std::this_thread::sleep_for(std::chrono::milliseconds(50));
#ifdef _WIN32
	HANDLE h = CreateFileA(dir, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
						   OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
	if (h != INVALID_HANDLE_VALUE) {
		FILETIME ft;
		GetSystemTimeAsFileTime(&ft);
		SetFileTime(h, NULL, NULL, &ft);
		CloseHandle(h);
	}
#else
	utime(dir, NULL);
#endif
}

static bool hd_free_space(const char *dir, uint64 &bytes)
{
#ifdef _WIN32
	ULARGE_INTEGER avail;
	if (!GetDiskFreeSpaceExA(dir, &avail, NULL, NULL))
		return false;
	bytes = avail.QuadPart;
#else
	struct statvfs sv;
	if (statvfs(dir, &sv) < 0)
		return false;
	bytes = (uint64)sv.f_bavail * sv.f_frsize;
#endif
	return true;
}

// Full path, for the "into itself" test
static string hd_real(const char *p)
{
#ifdef _WIN32
	char buf[MAX_PATH_LENGTH];
	DWORD n = GetFullPathNameA(p, sizeof(buf), buf, NULL);
	return (n > 0 && n < sizeof(buf)) ? string(buf) : string(p);
#else
	char *r = realpath(p, NULL);
	string s = r ? r : p;
	free(r);
	return s;
#endif
}

static bool hd_inside(const string &inner, const string &outer)
{
	if (inner.size() < outer.size())
		return false;
#ifdef _WIN32
	if (_strnicmp(inner.c_str(), outer.c_str(), outer.size()))
#else
	if (inner.compare(0, outer.size(), outer))
#endif
		return false;
	return inner.size() == outer.size() || inner[outer.size()] == HD_SEP || inner[outer.size()] == '/';
}

static bool hd_has_ext(const string &name, const char *ext)
{
	size_t n = strlen(ext);
	if (name.size() < n)
		return false;
	for (size_t i = 0; i < n; i++)
		if (tolower((unsigned char)name[name.size() - n + i]) != ext[i])
			return false;
	return true;
}


/*
 *  Disk images: what the CD-ROM driver can mount
 */

bool hostdrop_is_disk_image(const char *path)
{
	string dir, name;
	hd_split(path, dir, name);
	hd_stat_t st;
	if (hd_stat(path, &st) < 0)
		return false;
	if (S_ISDIR(st.st_mode)) {		// macOS's sparse bundle, a folder (disk_sparsebundle.cpp)
		hd_stat_t s2;
		return hd_has_ext(name, ".sparsebundle") && hd_stat(hd_join(path, "Info.plist").c_str(), &s2) == 0;
	}
	if (hd_has_ext(name, ".cue"))	// with its .bin (bin/cue builds)
		return true;
	int64 size = st.st_size;
	if (size < 0x400 + 512)
		return false;
	int fd = hd_open_read(path);
	if (fd < 0)
		return false;
	// The driver's own reading (FileDiskLayout): a header of size % 512
	// bytes, DiskCopy's 84 for 400K and 800K images
	int64 sb = (size == 419284 || size == 838484) ? 84 : (size & 0x1ff);
	uint8 b[64];
	bool image = false;
	// Apple partition map: driver descriptor "ER", a block size, a "PM" entry
	if (hd_pread(fd, b, 4, sb) && b[0] == 'E' && b[1] == 'R') {
		uint16 bs = ad_get16(b + 2);
		uint8 pm[2];
		if ((bs == 512 || bs == 1024 || bs == 2048 || bs == 4096) &&
			((hd_pread(fd, pm, 2, sb + 512) && pm[0] == 'P' && pm[1] == 'M') ||
			 (hd_pread(fd, pm, 2, sb + bs) && pm[0] == 'P' && pm[1] == 'M')))
			image = true;
	}
	// HFS (also HFS+ in its HFS wrapper), HFS+ or HFSX, MFS: at 1024
	if (!image && hd_pread(fd, b, 64, sb + 0x400)) {
		uint16 sig = ad_get16(b);
		if (sig == 0x4244)
			image = ad_get16(b + 0x12) != 0 && ad_get32(b + 0x14) != 0 && (ad_get32(b + 0x14) & 0x1ff) == 0;
		else if (sig == 0x482b || sig == 0x4858)
			image = ad_get16(b + 2) == 4 || ad_get16(b + 2) == 5;
		else if (sig == 0xd2d7)
			image = true;
	}
	// ISO 9660 or UDF: volume descriptors from sector 16 (2048 bytes)
	if (!image && size >= sb + 0x8000 + 2048 && hd_pread(fd, b, 6, sb + 0x8000))
		image = memcmp(b + 1, "CD001", 5) == 0 || memcmp(b + 1, "BEA01", 5) == 0;
	hd_close(fd);
	return image;
}


/*
 *  Mac names
 */

// Unicode letter -> its capital, for the comparisons Mac OS makes (case
// ignored, accents kept): the Latin-1 range and the few others MacRoman has
static uint32 hd_upper(uint32 u)
{
	if (u >= 'a' && u <= 'z')
		return u - 32;
	if (u >= 0xe0 && u <= 0xfe && u != 0xf7)
		return u - 32;
	if (u == 0xff)
		return 0x178;
	if (u == 0x153)
		return 0x152;
	return u;
}

// A Mac name (MacRoman, the Mac's "/" as ":" as inside extfs.cpp) as Mac OS
// compares names: 31 characters at most, capitals
static string hd_fold(const string &mac)
{
	string out;
	for (size_t i = 0; i < mac.size() && i < 31; i++) {
		uint8 c = mac[i];
		uint32 u = c < 0x80 ? c : ad_macroman_hi[c - 0x80];
		u = hd_upper(u);
		int back = ad_mac_of(u);
		out += (char)(back >= 0 ? back : c);
	}
	return out;
}

// Host name -> Mac name for a new item: MacRoman, what MacRoman lacks
// becomes "_", the private-use stand-ins go back, letters followed by a
// combining accent (macOS) joined, no leading period (Mac OS would not
// list it), not empty. Not shortened here
static string hd_mac_name(const char *host)
{
	string out;
	const uint8 *s = (const uint8 *)host;
	while (*s) {
		uint32 u;
		int n = ad_get_utf8(s, u);
		if (n == 0) {			// not UTF-8
			out += '_';
			s++;
			continue;
		}
		s += n;
		int c = ad_sfm_back(u);
		if (c < 0)
			c = ad_mac_of(u);
		if (c < 0) {			// a combining accent: on the letter before
			bool joined = false;
			if (!out.empty())
				for (size_t i = 0; i < sizeof(ad_compose) / sizeof(ad_compose[0]); i++)
					if (ad_compose[i].mark == u && ad_compose[i].base == (uint8)out[out.size() - 1]) {
						out[out.size() - 1] = (char)ad_compose[i].mac;
						joined = true;
						break;
					}
			if (joined)
				continue;
			if (u >= 0x300 && u <= 0x36f)
				continue;		// an accent MacRoman cannot put on that letter: dropped
			c = '_';
		}
		out += (char)c;
	}
	if (out.empty())
		out = "untitled";
	if (out[0] == '.')
		out[0] = '_';
	return out;
}

// At most 31 characters: the extension (up to 5 characters) is kept, the
// rest cut and marked with "…" (MacRoman 0xc9)
static string hd_shorten(const string &mac, const string &suffix = "")
{
	string base = mac, ext;
	size_t dot = mac.rfind('.');
	if (dot != string::npos && dot > 0 && mac.size() - dot <= 6) {
		base = mac.substr(0, dot);
		ext = mac.substr(dot);
	}
	if (base.size() + suffix.size() + ext.size() <= 31)
		return base + suffix + ext;
	size_t keep = 31 - 1 - suffix.size() - ext.size();
	return base.substr(0, keep) + "\xc9" + suffix + ext;
}

// The Mac names already in a folder (folded), as the shared folder shows
// them (its names cut at 31 characters)
static void hd_names_in(const string &dir, std::set<string> &taken)
{
	std::vector<string> names;
	hd_list(dir, names);
	for (size_t i = 0; i < names.size(); i++) {
		if (names[i][0] == '.')
			continue;
		char mac[MAX_PATH_LENGTH];
		ad_name_to_mac(names[i].c_str(), mac, sizeof(mac));
		taken.insert(hd_fold(mac));
	}
}

// A free Mac name: the item's own, else "Name 2.ext", "Name 3.ext"...
static bool hd_free_name(const string &wanted, const std::set<string> &taken, string &mac)
{
	mac = hd_shorten(wanted);
	if (!taken.count(hd_fold(mac)))
		return true;
	for (int i = 2; i < 10000; i++) {
		char sfx[16];
		snprintf(sfx, sizeof(sfx), " %d", i);
		mac = hd_shorten(wanted, sfx);
		if (!taken.count(hd_fold(mac)))
			return true;
	}
	return false;
}

static string hd_host_name(const string &mac)
{
	char h[MAX_PATH_LENGTH];
	ad_name_to_host(mac.c_str(), h, sizeof(h));
	return h;
}

// The Mac name as the user reads it (UTF-8, the Mac's "/" back)
static string hd_shown(const string &mac)
{
	string m = mac;
	for (size_t i = 0; i < m.size(); i++)
		if (m[i] == ':')
			m[i] = '/';
	char h[MAX_PATH_LENGTH];
	ad_name_to_host(m.c_str(), h, sizeof(h), false);
	return h;
}


/*
 *  Resource fork and Finder info of a host item
 */

struct hd_meta {
	uint8 fi[32];
	bool has_fi;
	string rsrc_file;			// the fork: in this file...
	int64 rsrc_off, rsrc_len;	// ...here
	std::vector<uint8> rsrc_mem;	// or held here
	bool has_rsrc() const { return rsrc_len > 0 || !rsrc_mem.empty(); }
};

static const int64 HD_FORK_MAX = 16 << 20;		// resource forks: 16 MB at most

static bool hd_zero(const uint8 *p, size_t n)
{
	for (size_t i = 0; i < n; i++)
		if (p[i])
			return false;
	return true;
}

// An AppleDouble file (a "._" companion, netatalk's): what is still missing
static void hd_meta_from_appledouble(const string &path, hd_meta &m)
{
	int fd = hd_open_read(path.c_str());
	if (fd < 0)
		return;
	hd_stat_t st;
	uint8 h[26 + 15 * 12];
	int n;
	if (hd_stat(path.c_str(), &st) == 0 && st.st_size >= 26 && st.st_size < 0x7fffffff &&
		hd_pread(fd, h, 26, 0) && (n = ad_header_count(h)) != 0 && hd_pread(fd, h + 26, n * 12, 26)) {
		ad_info ai;
		int fi_i, rf_i;
		if (ad_parse_entries(h, n, (uint32)st.st_size, ai, fi_i, rf_i)) {
			uint8 fi[32];
			if (!m.has_fi && fi_i >= 0 && hd_pread(fd, fi, 32, ai.fi_off) && !hd_zero(fi, 32)) {
				memcpy(m.fi, fi, 32);
				m.has_fi = true;
			}
			if (!m.has_rsrc() && ai.has_rf_entry && ai.rf_len > 0 && ai.rf_len <= HD_FORK_MAX) {
				char tag[sizeof(ad_empty_tag)];
				bool placeholder = ai.rf_len == AD_EMPTY_RSRC && hd_pread(fd, tag, sizeof(tag), ai.rf_off + 16) &&
								   memcmp(tag, ad_empty_tag, sizeof(tag)) == 0;
				if (!placeholder) {
					m.rsrc_file = path;
					m.rsrc_off = ai.rf_off;
					m.rsrc_len = ai.rf_len;
				}
			}
		}
	}
	hd_close(fd);
}

#if defined(__linux__)
// An AppleDouble header held in an attribute (netatalk 3's metadata)
static void hd_meta_from_ad_memory(const uint8 *b, size_t len, hd_meta &m)
{
	int n;
	if (m.has_fi || len < 26 || (n = ad_header_count(b)) == 0 || len < (size_t)(26 + n * 12))
		return;
	ad_info ai;
	int fi_i, rf_i;
	if (ad_parse_entries(b, n, (uint32)len, ai, fi_i, rf_i) && fi_i >= 0 && !hd_zero(b + ai.fi_off, 32)) {
		memcpy(m.fi, b + ai.fi_off, 32);
		m.has_fi = true;
	}
}
#endif

static void hd_gather(const string &src, bool is_dir, hd_meta &m)
{
	memset(m.fi, 0, sizeof(m.fi));
	m.has_fi = false;
	m.rsrc_off = m.rsrc_len = 0;
	m.rsrc_file.clear();
	m.rsrc_mem.clear();

#if defined(__APPLE__)
	// macOS's own (also read from "._" files on FAT and SMB disks by macOS)
	struct attrlist al;
	memset(&al, 0, sizeof(al));
	al.bitmapcount = ATTR_BIT_MAP_COUNT;
	al.commonattr = ATTR_CMN_FNDRINFO;
	struct { uint32 len; uint8 fi[32]; } ab;
	if (getattrlist(src.c_str(), &al, &ab, sizeof(ab), 0) == 0 && !hd_zero(ab.fi, 32)) {
		memcpy(m.fi, ab.fi, 32);
		m.has_fi = true;
	}
	if (!is_dir) {
		string rp = src + "/..namedfork/rsrc";
		hd_stat_t st;
		if (hd_stat(rp.c_str(), &st) == 0 && st.st_size > 0 && st.st_size <= HD_FORK_MAX) {
			m.rsrc_file = rp;
			m.rsrc_off = 0;
			m.rsrc_len = st.st_size;
		}
	}
	if (!m.has_fi) {	// Basilisk II and SheepShaver before ShapeShiftShaver 0.1.44
		uint8 fi[32];
		memset(fi, 0, sizeof(fi));
		if (getxattr(src.c_str(), "org.BasiliskII.FinderInfo", fi, 16, 0, 0) == 16 && !hd_zero(fi, 16)) {
			getxattr(src.c_str(), "org.BasiliskII.ExtendedFinderInfo", fi + 16, 16, 0, 0);
			memcpy(m.fi, fi, 32);
			m.has_fi = true;
		}
	}
#elif defined(__linux__)
	// Attributes as Dropbox (Apple's names) and netatalk 3 write them
	uint8 fi[32];
	if (getxattr(src.c_str(), "user.com.apple.FinderInfo", fi, 32) == 32 && !hd_zero(fi, 32)) {
		memcpy(m.fi, fi, 32);
		m.has_fi = true;
	}
	if (!is_dir) {
		ssize_t n = getxattr(src.c_str(), "user.com.apple.ResourceFork", NULL, 0);
		if (n > 0 && n <= HD_FORK_MAX) {
			m.rsrc_mem.resize(n);
			if (getxattr(src.c_str(), "user.com.apple.ResourceFork", &m.rsrc_mem[0], n) != n)
				m.rsrc_mem.clear();
		}
	}
	if (!m.has_fi) {
		uint8 md[1024];
		ssize_t n = getxattr(src.c_str(), "user.org.netatalk.Metadata", md, sizeof(md));
		if (n > 0)
			hd_meta_from_ad_memory(md, n, m);
	}
#endif

	// Companions next to it: AppleDouble "._name", netatalk's .AppleDouble
	// folder, then Basilisk II's and SheepShaver's old .finf/.rsrc folders
	string dir, name;
	hd_split(src, dir, name);
	hd_meta_from_appledouble(hd_join(dir, "._" + name), m);
	hd_meta_from_appledouble(hd_join(hd_join(dir, ".AppleDouble"), name), m);
	if (!m.has_fi) {
		int fd = hd_open_read(hd_join(hd_join(dir, ".finf"), name).c_str());
		if (fd >= 0) {
			uint8 fi[32];
			memset(fi, 0, sizeof(fi));
			int r = hd_read(fd, fi, 32);
			hd_close(fd);
			if (r >= 16 && !hd_zero(fi, 32)) {
				memcpy(m.fi, fi, 32);
				m.has_fi = true;
			}
		}
	}
	if (!is_dir && !m.has_rsrc()) {
		string rp = hd_join(hd_join(dir, ".rsrc"), name);
		hd_stat_t st;
		if (hd_stat(rp.c_str(), &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0 && st.st_size <= HD_FORK_MAX) {
			m.rsrc_file = rp;
			m.rsrc_off = 0;
			m.rsrc_len = st.st_size;
		}
	}
}

// The Finder info for the copy: what belonged to the other Mac's desktop
// and windows goes (position, window, comment, put-away folder); the
// Finder places the item and looks at its bundle again (kHasBeenInited off)
static void hd_finfo_for_copy(hd_meta &m, bool is_dir, const string &host_name)
{
	uint8 *fi = m.fi;
	if (!m.has_fi) {
		ad_default_finfo(host_name.c_str(), fi, is_dir);
	} else if (!is_dir && ad_get32(fi + fdType) == 0 && ad_get32(fi + fdCreator) == 0) {
		uint32 t, c;		// flags only (a label...): the extension's type
		ad_ext_default(host_name.c_str(), t, c);
		ad_put32(fi + fdType, t);
		ad_put32(fi + fdCreator, c);
	}
	ad_put16(fi + fdFlags, ad_get16(fi + fdFlags) & ~(kIsOnDesk | kHasBeenInited));
	ad_put32(fi + fdLocation, 0);
	if (is_dir) {
		memset(fi, 0, 8);					// frRect: the window
		memset(fi + 16, 0, 8);				// frScroll, frOpenChain
	} else {
		ad_put16(fi + fdFldr, 0);
		ad_put16(fi + 16 + fdIconID, 0);
	}
	ad_put16(fi + 16 + fdComment, 0);
	ad_put32(fi + 16 + fdPutAway, 0);
}


/*
 *  Writing
 */

static int hd_abort = 0;				// atomic: quit, stop copying
static unsigned hd_serial = 0;

static string hd_temp_name(const char *what)
{
	char t[64];
#ifdef _WIN32
	int pid = (int)GetCurrentProcessId();
#else
	int pid = (int)getpid();
#endif
	snprintf(t, sizeof(t), ".sss-drop-%d-%u%s", pid, __atomic_add_fetch(&hd_serial, 1, __ATOMIC_RELAXED), what);
	return t;
}

struct hd_err {
	string text;
	void set(const string &what, int e)
	{
		if (text.empty())
			text = what + ": " + strerror(e);
	}
	void say(const string &what)
	{
		if (text.empty())
			text = what;
	}
};

// Data from src (open fd or file) into a new file dst
static bool hd_copy_bytes(int in, int64 off, int64 len, int out, hd_err &err, const string &name)
{
	static const size_t CHUNK = 1 << 20;
	std::vector<uint8> buf(CHUNK);
	if (hd_seek(in, off) != off) {
		err.set(name, errno);
		return false;
	}
	for (int64 done = 0; len < 0 || done < len; ) {
		if (__atomic_load_n(&hd_abort, __ATOMIC_RELAXED)) {
			err.say("stopped (the program quit)");
			return false;
		}
		size_t want = (len < 0 || len - done > (int64)CHUNK) ? CHUNK : (size_t)(len - done);
		int r = hd_read(in, &buf[0], want);
		if (r < 0) {
			err.set("reading " + name, errno);
			return false;
		}
		if (r == 0) {
			if (len >= 0) {
				err.say("reading " + name + ": it got shorter");
				return false;
			}
			break;
		}
		for (int w = 0; w < r; ) {
			int k = hd_write(out, &buf[w], r - w);
			if (k <= 0) {
				err.set("writing into the shared folder", errno);
				return false;
			}
			w += k;
		}
		done += r;
	}
	return true;
}

// The "._" companion: under a hidden name in dir, renamed to final_name
// (or left for the caller under tmp_out)
static bool hd_write_companion(const string &dir, const string &final_name, const hd_meta &m, hd_err &err,
							   string *tmp_out = NULL)
{
	string tmp = hd_join(dir, hd_temp_name("-ad"));
	int fd = hd_create(tmp.c_str());
	if (fd < 0) {
		err.set("writing into the shared folder", errno);
		return false;
	}
	std::vector<uint8> buf(AD_FILE_MIN);
	ad_header_init(&buf[0], m.fi);
	bool ok;
	if (!m.has_rsrc())
		ok = hd_write(fd, &buf[0], AD_FILE_MIN) == AD_FILE_MIN;
	else {
		int64 len = m.rsrc_mem.empty() ? m.rsrc_len : (int64)m.rsrc_mem.size();
		ad_put32(&buf[AD_RSRC_LEN_AT], (uint32)len);	// the fork in place of the placeholder
		ok = hd_write(fd, &buf[0], AD_RSRC_OFF) == AD_RSRC_OFF;
		if (ok && !m.rsrc_mem.empty())
			ok = hd_write(fd, &m.rsrc_mem[0], m.rsrc_mem.size()) == (int)m.rsrc_mem.size();
		else if (ok) {
			int in = hd_open_read(m.rsrc_file.c_str());
			ok = in >= 0 && hd_copy_bytes(in, m.rsrc_off, m.rsrc_len, fd, err, "the resource fork");
			if (in >= 0)
				hd_close(in);
		}
	}
	if (hd_close(fd) < 0)
		ok = false;
	if (!ok) {
		err.set("writing into the shared folder", errno);
		hd_unlink(tmp.c_str());
		return false;
	}
	hd_hide(tmp.c_str());
	if (tmp_out) {
		*tmp_out = tmp;
		return true;
	}
	if (!hd_rename_over(tmp.c_str(), hd_join(dir, "._" + final_name).c_str())) {
		err.set("writing into the shared folder", errno);
		hd_unlink(tmp.c_str());
		return false;
	}
	return true;
}

// A copy we started: away (our own hidden folder, never followed links)
static void hd_remove_tree(const string &path)
{
	hd_stat_t st;
	if (!hd_is_link(path.c_str()) && hd_stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
		std::vector<string> names;
		hd_list(path, names);
		for (size_t i = 0; i < names.size(); i++)
			hd_remove_tree(hd_join(path, names[i]));
		hd_rmdir(path.c_str());
	} else
		hd_unlink(path.c_str());
}

// What a folder holds: items and bytes (forks counted roughly), before
// anything is written
struct hd_scan {
	uint64 bytes;
	uint32 items;
	bool too_deep;
	string too_big;		// a file Mac OS 9 cannot take (over 2 GB)
};

static const uint32 HD_MAX_ITEMS = 100000;
static const int HD_MAX_DEPTH = 32;
static const int64 HD_MAX_FILE = 0x7fffffff;	// Mac OS 9's files: 2 GB at most

static bool hd_skip(const string &name)
{
	return name[0] == '.';		// "._" companions, .DS_Store...: Mac OS does not list them
}

static void hd_prescan(const string &path, int depth, hd_scan &sc)
{
	if (depth > HD_MAX_DEPTH) {
		sc.too_deep = true;
		return;
	}
	std::vector<string> names;
	hd_list(path, names);
	for (size_t i = 0; i < names.size() && sc.items <= HD_MAX_ITEMS; i++) {
		if (hd_skip(names[i]))
			continue;
		string p = hd_join(path, names[i]);
		hd_stat_t st;
		if (hd_is_link(p.c_str()) || hd_stat(p.c_str(), &st) < 0)
			continue;
		sc.items++;
		if (S_ISDIR(st.st_mode))
			hd_prescan(p, depth + 1, sc);
		else if (S_ISREG(st.st_mode)) {
			if (st.st_size > HD_MAX_FILE && sc.too_big.empty())
				sc.too_big = names[i];
			sc.bytes += st.st_size + 4096;
		}
	}
}

struct hd_tally {
	uint32 copied, skipped;
};

static bool hd_copy_item(const string &src, const hd_stat_t &st, const string &dir, const string &mac, bool top,
						 hd_err &err, hd_tally &t, int depth);

// A folder's items into the new folder dst (hidden yet, or inside one)
static bool hd_copy_children(const string &src, const string &dst, hd_err &err, hd_tally &t, int depth)
{
	std::vector<string> names;
	if (!hd_list(src, names)) {
		err.set("reading " + src, errno);
		return false;
	}
	std::set<string> taken;
	for (size_t i = 0; i < names.size(); i++) {
		if (hd_skip(names[i]))
			continue;
		string p = hd_join(src, names[i]);
		hd_stat_t st;
		if (hd_is_link(p.c_str()) || hd_stat(p.c_str(), &st) < 0 ||
			(!S_ISREG(st.st_mode) && !S_ISDIR(st.st_mode)) || (S_ISREG(st.st_mode) && st.st_size > HD_MAX_FILE)) {
			t.skipped++;		// links, devices, files too big: not copied
			continue;
		}
		string mac;
		if (!hd_free_name(hd_mac_name(names[i].c_str()), taken, mac)) {
			t.skipped++;
			continue;
		}
		taken.insert(hd_fold(mac));
		if (!hd_copy_item(p, st, dst, mac, false, err, t, depth + 1))
			return false;
	}
	return true;
}

// One item into dir under the Mac name mac. top: dir is the shared folder
// itself (written hidden, renamed at the end, never over an existing item)
static bool hd_copy_item(const string &src, const hd_stat_t &st, const string &dir, const string &mac, bool top,
						 hd_err &err, hd_tally &t, int depth)
{
	const bool is_dir = S_ISDIR(st.st_mode);
	const string host = hd_host_name(mac);
	const string final_path = hd_join(dir, host);
	const string work = top ? hd_join(dir, hd_temp_name("")) : final_path;

	hd_meta m;
	hd_gather(src, is_dir, m);
	hd_finfo_for_copy(m, is_dir, host);
	const bool companion = m.has_rsrc() || ad_finfo_meaningful(m.fi, is_dir, host.c_str());

	if (is_dir) {
		if (hd_mkdir(work.c_str()) < 0) {
			err.set("writing into the shared folder", errno);
			return false;
		}
		if (!hd_copy_children(src, work, err, t, depth)) {
			if (top)
				hd_remove_tree(work);
			return false;
		}
	} else {
		int in = hd_open_read(src.c_str());
		if (in < 0) {
			err.set("reading it", errno);
			return false;
		}
		int out = hd_create(work.c_str());
		if (out < 0) {
			err.set("writing into the shared folder", errno);
			hd_close(in);
			return false;
		}
		bool ok = hd_copy_bytes(in, 0, -1, out, err, "it");
		hd_close(in);
		if (hd_close(out) < 0 && ok) {
			err.set("writing into the shared folder", errno);
			ok = false;
		}
		if (!ok) {
			hd_unlink(work.c_str());
			return false;
		}
	}
	hd_copy_dates(src.c_str(), st, work.c_str(), is_dir);

	if (!top) {
		if (companion && !hd_write_companion(dir, host, m, err))
			return false;
		t.copied++;
		return true;
	}

	// In the shared folder itself: the companion ready under a hidden name,
	// a stale "._" of that name (its item deleted on the host side) away,
	// then the item, then its companion
	string ad_tmp;
	if (companion && !hd_write_companion(dir, host, m, err, &ad_tmp)) {
		hd_remove_tree(work);
		return false;
	}
	const string ad_final = hd_join(dir, "._" + host);
	hd_stat_t s2;
	if (hd_stat(final_path.c_str(), &s2) < 0) {		// left by items deleted on the host side
		hd_unlink(ad_final.c_str());
		hd_unlink(hd_join(hd_join(dir, ".finf"), host).c_str());
		hd_unlink(hd_join(hd_join(dir, ".rsrc"), host).c_str());
	}
	if (!hd_rename_new(work.c_str(), final_path.c_str())) {
		err.set("naming it in the shared folder", errno);
		hd_remove_tree(work);
		if (!ad_tmp.empty())
			hd_unlink(ad_tmp.c_str());
		return false;
	}
	if (!ad_tmp.empty() && !hd_rename_over(ad_tmp.c_str(), ad_final.c_str())) {
		err.set("writing into the shared folder", errno);
		hd_unlink(ad_tmp.c_str());
		return false;		// the item is there, without its type or fork: said
	}
	t.copied++;
	return true;
}

// src (file or folder) into the shared folder dest_dir. mac_name: the Mac
// name it got (MacRoman, 32 bytes). False: err says why
bool hostdrop_copy(const char *src_in, const char *dest_dir, char *mac_name, char *err_out, size_t err_size)
{
	hd_err err;
	string src = src_in;
	string dir, name;
	hd_split(src, dir, name);
	mac_name[0] = 0;
	err_out[0] = 0;

	hd_stat_t st;
	if (hd_stat(src.c_str(), &st) < 0) {
		snprintf(err_out, err_size, "it cannot be read (%s)", strerror(errno));
		return false;
	}
	const bool is_dir = S_ISDIR(st.st_mode);
	if (!is_dir && !S_ISREG(st.st_mode)) {
		snprintf(err_out, err_size, "it is not a file or a folder");
		return false;
	}
	string real_src = hd_real(src.c_str()), real_dest = hd_real(dest_dir);
	if (is_dir && hd_inside(real_dest, real_src)) {
		snprintf(err_out, err_size, "the shared folder is inside it: a folder cannot be copied into itself");
		return false;
	}
	if (hd_inside(real_src, real_dest)) {		// dragged from the shared folder itself
		snprintf(err_out, err_size, "it is in the shared folder already: Mac OS sees it there");
		return false;
	}

	// Room for it? (Mac OS 9 takes files up to 2 GB)
	hd_scan sc = {0, 1, false, ""};
	if (is_dir)
		hd_prescan(src, 1, sc);
	else {
		sc.bytes = st.st_size + 4096;
		if (st.st_size > HD_MAX_FILE)
			sc.too_big = name;
	}
	if (!is_dir && !sc.too_big.empty()) {
		snprintf(err_out, err_size, "it is larger than 2 GB, more than Mac OS 9 takes in one file");
		return false;
	}
	if (sc.items > HD_MAX_ITEMS || sc.too_deep) {
		snprintf(err_out, err_size, "it holds more than %u items or %d levels of folders: copy it in parts",
				 HD_MAX_ITEMS, HD_MAX_DEPTH);
		return false;
	}
	uint64 free_bytes;
	if (hd_free_space(dest_dir, free_bytes) && sc.bytes + (64 << 20) > free_bytes) {
		snprintf(err_out, err_size, "not enough room in the shared folder (%llu MB needed, %llu MB free)",
				 (unsigned long long)(sc.bytes >> 20) + 1, (unsigned long long)(free_bytes >> 20));
		return false;
	}

	// A Mac name free in the shared folder; again if taken meanwhile
	hd_tally t = {0, 0};
	for (int attempt = 0; attempt < 3; attempt++) {
		std::set<string> taken;
		hd_names_in(dest_dir, taken);
		string mac;
		if (!hd_free_name(hd_mac_name(name.c_str()), taken, mac)) {
			snprintf(err_out, err_size, "no free name for it in the shared folder");
			return false;
		}
		err.text.clear();
		if (hd_copy_item(src, st, dest_dir, mac, true, err, t, 0)) {
			snprintf(mac_name, 32, "%s", mac.c_str());
			if (t.skipped)
				media_event("  %u item(s) inside not copied (links, devices, files over 2 GB)", t.skipped);
			return true;
		}
		if (err.text.find("naming it") == string::npos || __atomic_load_n(&hd_abort, __ATOMIC_RELAXED))
			break;
	}
	snprintf(err_out, err_size, "%s", err.text.c_str());
	return false;
}


#ifdef HOSTDROP_TEST
bool hostdrop_rename_new(const char *from, const char *to) { return hd_rename_new(from, to); }
#else

/*
 *  The copy thread and what the window shows
 */

struct hd_job {
	string src, dest, shown;
};

static std::mutex hd_lock;
static std::condition_variable hd_wake, hd_idle;
static std::deque<hd_job> hd_queue;
static std::thread hd_thread;
static bool hd_started = false, hd_stop = false, hd_running = false;
static string hd_volume = "Unix";		// the shared volume's name, as Mac OS shows it

// For the window title and the notice (under hd_lock)
static string hd_current;				// the item being copied
static uint32 hd_burst_ok = 0;			// copied since the queue was last empty
static string hd_last_ok;				// the last one copied (its Mac name)
static uint64 hd_done_at = 0;			// when the queue became empty (ms)
static uint64 hd_burst_at = 0;			// when the series began (ms)
static string hd_burst_first;			// its first item's name
static std::vector<string> hd_failures;	// for the notice
static string hd_notice_text;
static bool hd_notice_ready = false;

static uint64 hd_now_ms(void)
{
	return (uint64)std::chrono::duration_cast<std::chrono::milliseconds>(
		std::chrono::steady_clock::now().time_since_epoch()).count();
}

static void hd_worker(void)
{
	std::unique_lock<std::mutex> lk(hd_lock);
	for (;;) {
		hd_wake.wait(lk, [] { return hd_stop || !hd_queue.empty(); });
		if (hd_stop)
			break;
		hd_job job = hd_queue.front();
		hd_queue.pop_front();
		hd_current = job.shown;
		hd_running = true;
		lk.unlock();

		char mac[32], err[512];
		bool ok = hostdrop_copy(job.src.c_str(), job.dest.c_str(), mac, err, sizeof(err));
		if (ok)
			media_event("dropped %.44s: in the shared folder as %.31s", job.shown.c_str(), hd_shown(mac).c_str());
		else
			media_event("dropped %.60s: not copied (%.120s)", job.shown.c_str(), err);

		bool last;
		{
			std::lock_guard<std::mutex> g(hd_lock);
			last = hd_queue.empty();
		}
		if (ok && last) {		// the Finder looks again (extfs.cpp)
			hd_touch_dir_later(job.dest.c_str());
			ExtFSNoteHostChange();
		}

		lk.lock();
		hd_running = false;
		hd_current.clear();
		if (ok) {
			hd_burst_ok++;
			hd_last_ok = hd_shown(mac);
		} else
			hd_failures.push_back("\xe2\x80\x9c" + job.shown + "\xe2\x80\x9d: " + err);
		if (hd_queue.empty()) {
			hd_done_at = hd_now_ms();
			if (!hd_failures.empty()) {
				string t = hd_failures.size() == 1 ? "This could not be copied into the " + hd_volume + " volume (the shared folder):\n\n"
												   : "These could not be copied into the " + hd_volume + " volume (the shared folder):\n\n";
				for (size_t i = 0; i < hd_failures.size() && i < 6; i++)
					t += hd_failures[i] + "\n";
				if (hd_failures.size() > 6)
					t += "...\n";
				hd_notice_text = t;
				hd_notice_ready = true;
				hd_failures.clear();
			}
			hd_idle.notify_all();
		}
	}
	hd_running = false;
	hd_idle.notify_all();
}

static void hd_notice(const string &t)
{
	std::lock_guard<std::mutex> g(hd_lock);
	hd_notice_text = t;
	hd_notice_ready = true;
}

void HostDropItem(const char *path)
{
	string dir, name;
	hd_split(path, dir, name);

	// A disk image: mounted as a CD-ROM, as before
	if (hostdrop_is_disk_image(path)) {
		CDROMDrop(path);
		return;
	}

	hd_stat_t st;
	if (hd_stat(path, &st) < 0) {
		media_event("dropped %.60s: cannot be read (%s)", name.c_str(), strerror(errno));
		hd_notice("\xe2\x80\x9c" + name + "\xe2\x80\x9d cannot be read: " + strerror(errno) + ".");
		return;
	}
	const char *v = GetString(STR_EXTFS_VOLUME_NAME);
	char dest[MAX_PATH_LENGTH];
	if (!ExtFSDropFolder(dest, sizeof(dest))) {
		media_event("dropped %.60s: not copied, no shared folder", name.c_str());
		hd_notice("\xe2\x80\x9c" + name + "\xe2\x80\x9d would be copied into the shared folder (the Mac's " +
				  (v ? v : "Unix") + " volume), but there is none, or Mac OS has not mounted it yet.\n\n"
				  "To have one: Settings, Disks tab, \"Shared folder\" (a folder of this computer), "
				  "then start Mac OS again.");
		return;
	}
	std::lock_guard<std::mutex> g(hd_lock);
	if (v && *v)
		hd_volume = v;
	if (hd_queue.empty() && !hd_running && hd_now_ms() - hd_done_at > 6000) {
		hd_burst_ok = 0;		// a new series
		hd_burst_at = hd_now_ms();
		hd_burst_first = name;
	}
	hd_job job = { path, dest, name };
	hd_queue.push_back(job);
	if (!hd_started) {
		hd_started = true;
		hd_thread = std::thread(hd_worker);
	}
	hd_wake.notify_one();
}

// 0.1.60, ccmac6100 on Windows (issue 5): the title was cut ("... is in U")
// and gone before it could be read. Now plain ASCII, put first in the title
// by the screen code, "copying" kept at least 1.5 s and the result 8 s.
bool HostDropTitle(char *out, size_t size)
{
	static string last;
	string s;
	{
		std::lock_guard<std::mutex> g(hd_lock);
		const uint64 now = hd_now_ms();
		const size_t left = hd_queue.size() + (hd_running ? 1 : 0);
		const bool hold = left == 0 && hd_burst_ok == 1 && now - hd_burst_at < 1500;	// a small file
		if ((left == 1 && hd_burst_ok == 0) || hold)
			s = "Copying \"" + (hd_running ? hd_current : hd_burst_first) + "\" into " + hd_volume + "...";
		else if (left > 0)		// the volume's name can be long (Windows: the folder's)
			s = "Copying into " + hd_volume + ": " + std::to_string((unsigned)left) + " left...";
		else if (hd_burst_ok && now - hd_done_at < 8000) {
			if (hd_burst_ok == 1)
				s = "\"" + hd_last_ok + "\" is in " + hd_volume;
			else
				s = std::to_string((unsigned)hd_burst_ok) + " items copied into " + hd_volume;
		}
	}
	if (s == last)
		return false;
	last = s;
	snprintf(out, size, "%s", s.c_str());
	return true;
}

const char *HostDropNotice(void)
{
	static string shown;
	std::lock_guard<std::mutex> g(hd_lock);
	if (!hd_notice_ready)
		return NULL;
	hd_notice_ready = false;
	shown = hd_notice_text;
	return shown.c_str();
}

void HostDropExit(void)
{
	if (!hd_started)
		return;
	__atomic_store_n(&hd_abort, 1, __ATOMIC_RELAXED);	// the copy under way stops at its next megabyte
	std::unique_lock<std::mutex> lk(hd_lock);
	hd_stop = true;
	hd_queue.clear();
	hd_wake.notify_all();
	// A disk that does not answer (a network share): do not keep the quit waiting
	bool done = hd_idle.wait_for(lk, std::chrono::seconds(3), [] { return !hd_running; });
	lk.unlock();
	if (done && hd_thread.joinable())
		hd_thread.join();
	else if (hd_thread.joinable())
		hd_thread.detach();
	hd_started = false;
}

#endif
