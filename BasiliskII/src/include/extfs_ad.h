/*
 *  extfs_ad.h - shared folder ("extfs") storage, the same on every host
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
 *  One format on Linux, macOS and Windows (ShapeShiftShaver 0.1.44), so that
 *  a shared folder copied or synced (Dropbox...) between them keeps Mac files
 *  whole:
 *
 *  - Resource fork and Finder info (type, creator, flags) go into an
 *    AppleDouble companion "._name" next to "name" (Apple's format, RFC 1740,
 *    laid out byte for byte as macOS writes it on FAT, exFAT and SMB disks,
 *    so macOS, Tiger and Samba read them too). The shared folder's own
 *    Finder info: "._" + U+F029 inside it ("._." as macOS writes it at a FAT
 *    disk's root, with the period's stand-in: Windows drops a final period).
 *  - A "._" file only when it holds something: a resource fork, a type or
 *    creator other than the name's extension gives, or a meaningful Finder
 *    flag (alias, invisible, custom icon, bundle, locked name, stationery,
 *    label, shared, no INITs). Icon positions and window sizes alone are not
 *    kept (they would add one file per item the Finder shows).
 *  - Names: UTF-8. Characters Windows or Dropbox refuse ("*:<>?\|, control
 *    characters, a final space or period; the Mac's "/" is ":" here) become
 *    the private-use characters U+F001-U+F029 that macOS's SMB client and
 *    Samba (fruit:encoding = private) use. A folder's custom icon file
 *    "Icon\r", which Dropbox never syncs, is thus "Icon" + U+F00D.
 *  - Read as before: old helper folders .finf/.rsrc (Linux, Windows), macOS's
 *    own resource forks and Finder info, and names written by older
 *    versions. Whatever Mac OS changes moves to the new format; the old
 *    copy of what moved is deleted then (macOS: only our own attributes and
 *    the resource fork, never macOS's Finder info).
 *
 *  Included once, by the host's extfs_*.cpp, after it defines the plat_*
 *  hooks declared below (old storage and dates differ per host).
 */

#ifndef EXTFS_AD_H
#define EXTFS_AD_H

#include <string.h>

#ifdef _WIN32
# define AD_SEP '\\'
# define ad_pid() ((int)GetCurrentProcessId())
#else
# define AD_SEP '/'
# define ad_pid() ((int)getpid())
#endif
#ifdef O_BINARY
# define O_BINARY_AD O_BINARY
#else
# define O_BINARY_AD 0
#endif
#ifndef O_ACCMODE
# define O_ACCMODE (O_RDONLY | O_WRONLY | O_RDWR)
#endif

// Hooks the host file defines (static, after including this file)
static bool plat_old_finfo(const char *path, uint8 *fi, bool is_dir);	// old Finder info, 32 bytes
static int plat_old_rfork_open(const char *path);		// old resource fork, read only, or -1
static uint32 plat_old_rfork_size(const char *path);
static void plat_old_forget(const char *path, bool fork_moved);	// drop old copies of what moved
static void plat_old_rename(const char *from, const char *to);
static void plat_old_clean_dir(const char *dir);		// old helper folders inside a folder
static void plat_set_dates(const char *path, uint32 finfo);
static void plat_hide(const char *path);				// Windows: hidden attribute
static bool plat_old_name(const char *mac, char *out);	// older spelling of a name, if any

// The shared folder's path (extfs.cpp)
extern const char *extfs_root_path(void);


/*
 *  Small helpers
 */

static inline uint32 ad_get32(const uint8 *p) { return (uint32(p[0]) << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }
static inline uint16 ad_get16(const uint8 *p) { return (uint16)((p[0] << 8) | p[1]); }
static inline void ad_put32(uint8 *p, uint32 v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static inline void ad_put16(uint8 *p, uint16 v) { p[0] = v >> 8; p[1] = (uint8)v; }

static void ad_strlcpy(char *d, const char *s, size_t size)
{
	size_t n = strlen(s);
	if (n >= size)
		n = size - 1;
	memcpy(d, s, n);
	d[n] = 0;
}

// read/write at an offset, the file position kept (no pread on Windows)
static bool ad_pread(int fd, void *buf, size_t n, off_t off)
{
	off_t cur = lseek(fd, 0, SEEK_CUR);
	if (cur < 0 || lseek(fd, off, SEEK_SET) < 0)
		return false;
	ssize_t r = read(fd, buf, n);
	lseek(fd, cur, SEEK_SET);
	return r == (ssize_t)n;
}

static bool ad_pwrite(int fd, const void *buf, size_t n, off_t off)
{
	off_t cur = lseek(fd, 0, SEEK_CUR);
	if (cur < 0 || lseek(fd, off, SEEK_SET) < 0)
		return false;
	ssize_t w = write(fd, buf, n);
	lseek(fd, cur, SEEK_SET);
	return w == (ssize_t)n;
}

static bool ad_exists(const char *path)
{
	struct stat st;
	return stat(path, &st) == 0;
}

static bool ad_is_dir(const char *path)
{
	struct stat st;
	return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static int ad_rmdir(const char *path)
{
#ifdef _WIN32
	return remove(path);		// posix_emu removes folders too
#else
	return rmdir(path);
#endif
}

// dir + separator + name (out: MAX_PATH_LENGTH); false if too long
static bool ad_join(const char *dir, const char *name, char *out)
{
	size_t dl = strlen(dir), nl = strlen(name);
	bool sep = dl && dir[dl - 1] != AD_SEP;
	if (dl + sep + nl >= MAX_PATH_LENGTH)
		return false;
	memcpy(out, dir, dl);
	if (sep)
		out[dl++] = AD_SEP;
	memcpy(out + dl, name, nl + 1);
	return true;
}


/*
 *  File names: Mac (MacRoman, the Mac's "/" written ":" inside extfs.cpp)
 *  <-> host (UTF-8, unsafe characters in the private-use range)
 */

static const uint16 ad_macroman_hi[128] = {	// 0x80-0xff (Apple's ROMAN.TXT, 0xdb = euro)
	0x00c4, 0x00c5, 0x00c7, 0x00c9, 0x00d1, 0x00d6, 0x00dc, 0x00e1,
	0x00e0, 0x00e2, 0x00e4, 0x00e3, 0x00e5, 0x00e7, 0x00e9, 0x00e8,
	0x00ea, 0x00eb, 0x00ed, 0x00ec, 0x00ee, 0x00ef, 0x00f1, 0x00f3,
	0x00f2, 0x00f4, 0x00f6, 0x00f5, 0x00fa, 0x00f9, 0x00fb, 0x00fc,
	0x2020, 0x00b0, 0x00a2, 0x00a3, 0x00a7, 0x2022, 0x00b6, 0x00df,
	0x00ae, 0x00a9, 0x2122, 0x00b4, 0x00a8, 0x2260, 0x00c6, 0x00d8,
	0x221e, 0x00b1, 0x2264, 0x2265, 0x00a5, 0x00b5, 0x2202, 0x2211,
	0x220f, 0x03c0, 0x222b, 0x00aa, 0x00ba, 0x03a9, 0x00e6, 0x00f8,
	0x00bf, 0x00a1, 0x00ac, 0x221a, 0x0192, 0x2248, 0x2206, 0x00ab,
	0x00bb, 0x2026, 0x00a0, 0x00c0, 0x00c3, 0x00d5, 0x0152, 0x0153,
	0x2013, 0x2014, 0x201c, 0x201d, 0x2018, 0x2019, 0x00f7, 0x25ca,
	0x00ff, 0x0178, 0x2044, 0x20ac, 0x2039, 0x203a, 0xfb01, 0xfb02,
	0x2021, 0x00b7, 0x201a, 0x201e, 0x2030, 0x00c2, 0x00ca, 0x00c1,
	0x00cb, 0x00c8, 0x00cd, 0x00ce, 0x00cf, 0x00cc, 0x00d3, 0x00d4,
	0xf8ff, 0x00d2, 0x00da, 0x00db, 0x00d9, 0x0131, 0x02c6, 0x02dc,
	0x00af, 0x02d8, 0x02d9, 0x02da, 0x00b8, 0x02dd, 0x02db, 0x02c7,
};

// Letter + combining mark (names written decomposed, as macOS often does)
static const struct { uint16 base, mark; uint8 mac; } ad_compose[] = {
	{0x0041, 0x0308, 0x80}, {0x0041, 0x030a, 0x81}, {0x0043, 0x0327, 0x82}, {0x0045, 0x0301, 0x83},
	{0x004e, 0x0303, 0x84}, {0x004f, 0x0308, 0x85}, {0x0055, 0x0308, 0x86}, {0x0061, 0x0301, 0x87},
	{0x0061, 0x0300, 0x88}, {0x0061, 0x0302, 0x89}, {0x0061, 0x0308, 0x8a}, {0x0061, 0x0303, 0x8b},
	{0x0061, 0x030a, 0x8c}, {0x0063, 0x0327, 0x8d}, {0x0065, 0x0301, 0x8e}, {0x0065, 0x0300, 0x8f},
	{0x0065, 0x0302, 0x90}, {0x0065, 0x0308, 0x91}, {0x0069, 0x0301, 0x92}, {0x0069, 0x0300, 0x93},
	{0x0069, 0x0302, 0x94}, {0x0069, 0x0308, 0x95}, {0x006e, 0x0303, 0x96}, {0x006f, 0x0301, 0x97},
	{0x006f, 0x0300, 0x98}, {0x006f, 0x0302, 0x99}, {0x006f, 0x0308, 0x9a}, {0x006f, 0x0303, 0x9b},
	{0x0075, 0x0301, 0x9c}, {0x0075, 0x0300, 0x9d}, {0x0075, 0x0302, 0x9e}, {0x0075, 0x0308, 0x9f},
	{0x003d, 0x0338, 0xad}, {0x0041, 0x0300, 0xcb}, {0x0041, 0x0303, 0xcc}, {0x004f, 0x0303, 0xcd},
	{0x0079, 0x0308, 0xd8}, {0x0059, 0x0308, 0xd9}, {0x0041, 0x0302, 0xe5}, {0x0045, 0x0302, 0xe6},
	{0x0041, 0x0301, 0xe7}, {0x0045, 0x0308, 0xe8}, {0x0045, 0x0300, 0xe9}, {0x0049, 0x0301, 0xea},
	{0x0049, 0x0302, 0xeb}, {0x0049, 0x0308, 0xec}, {0x0049, 0x0300, 0xed}, {0x004f, 0x0301, 0xee},
	{0x004f, 0x0302, 0xef}, {0x004f, 0x0300, 0xf1}, {0x0055, 0x0301, 0xf2}, {0x0055, 0x0302, 0xf3},
	{0x0055, 0x0300, 0xf4},
};

// Private-use stand-ins (SFM): 0x01-0x1f -> U+F001-U+F01F, then these
static const char ad_sfm_ascii[] = "\"*:<>?\\|";		// U+F020-U+F027; U+F028/F029: final space/period

static uint16 ad_sfm_of(uint8 c, bool last)
{
	if (c >= 0x01 && c <= 0x1f)
		return 0xf000 + c;
	if (c) {
		const char *p = strchr(ad_sfm_ascii, c);
		if (p)
			return 0xf020 + (uint16)(p - ad_sfm_ascii);
	}
	if (last && c == ' ')
		return 0xf028;
	if (last && c == '.')
		return 0xf029;
	return 0;
}

static int ad_sfm_back(uint32 u)	// -1: not one of ours
{
	if (u >= 0xf001 && u <= 0xf01f)
		return u - 0xf000;
	if (u >= 0xf020 && u <= 0xf027)
		return (uint8)ad_sfm_ascii[u - 0xf020];
	if (u == 0xf028)
		return ' ';
	if (u == 0xf029)
		return '.';
	return -1;
}

static char *ad_put_utf8(char *o, char *end, uint32 u)
{
	if (u < 0x80) {
		if (o + 1 < end) *o++ = (char)u;
	} else if (u < 0x800) {
		if (o + 2 < end) { *o++ = (char)(0xc0 | (u >> 6)); *o++ = (char)(0x80 | (u & 0x3f)); }
	} else {
		if (o + 3 < end) { *o++ = (char)(0xe0 | (u >> 12)); *o++ = (char)(0x80 | ((u >> 6) & 0x3f)); *o++ = (char)(0x80 | (u & 0x3f)); }
	}
	return o;
}

// Strict UTF-8 reader: returns bytes used, 0 if not valid UTF-8
static int ad_get_utf8(const uint8 *s, uint32 &u)
{
	if (s[0] < 0x80) { u = s[0]; return 1; }
	if (s[0] >= 0xc2 && s[0] <= 0xdf && (s[1] & 0xc0) == 0x80) {
		u = ((s[0] & 0x1f) << 6) | (s[1] & 0x3f);
		return 2;
	}
	if (s[0] >= 0xe0 && s[0] <= 0xef && (s[1] & 0xc0) == 0x80 && (s[2] & 0xc0) == 0x80) {
		u = ((s[0] & 0x0f) << 12) | ((s[1] & 0x3f) << 6) | (s[2] & 0x3f);
		return (u >= 0x800 && (u < 0xd800 || u > 0xdfff)) ? 3 : 0;
	}
	if (s[0] >= 0xf0 && s[0] <= 0xf4 && (s[1] & 0xc0) == 0x80 && (s[2] & 0xc0) == 0x80 && (s[3] & 0xc0) == 0x80) {
		u = ((s[0] & 0x07) << 18) | ((s[1] & 0x3f) << 12) | ((s[2] & 0x3f) << 6) | (s[3] & 0x3f);
		return (u >= 0x10000 && u <= 0x10ffff) ? 4 : 0;
	}
	return 0;
}

static int ad_mac_of(uint32 u)	// Unicode -> MacRoman, -1 if none
{
	if (u < 0x80)
		return (int)u;
	for (int i = 0; i < 128; i++)
		if (ad_macroman_hi[i] == u)
			return 0x80 + i;
	switch (u) {		// other spellings of the same characters
		case 0x2126: return 0xbd;	// ohm sign
		case 0x0394: return 0xc6;	// Greek delta
		case 0x03bc: return 0xb5;	// Greek mu
		case 0x00a4: return 0xdb;	// currency sign (before Mac OS 8.5)
	}
	return -1;
}

// Mac name -> host name. sfm false: the old macOS spelling (no stand-ins)
static void ad_name_to_host(const char *mac, char *out, size_t size, bool sfm = true)
{
	char *o = out, *end = out + size;
	for (const uint8 *s = (const uint8 *)mac; *s; s++) {
		uint32 u = *s < 0x80 ? *s : ad_macroman_hi[*s - 0x80];
		if (sfm) {
			uint16 p = ad_sfm_of(*s, s[1] == 0);
			if (p)
				u = p;
		}
		o = ad_put_utf8(o, end, u);
	}
	*o = 0;
}

// Host name -> Mac name. Not UTF-8 (older Linux versions wrote MacRoman bytes)
// or a character MacRoman lacks: the name stays as it is (as before).
static void ad_name_to_mac(const char *host, char *out, size_t size)
{
	char *o = out, *end = out + size - 1;
	const uint8 *s = (const uint8 *)host;
	while (*s && o < end) {
		uint32 u;
		int n = ad_get_utf8(s, u);
		if (n == 0)
			goto raw;
		s += n;
		int c = ad_sfm_back(u);
		if (c < 0) {
			c = ad_mac_of(u);
			if (c < 0) {	// a combining mark: join it to the letter before
				bool joined = false;
				if (o > out)
					for (size_t i = 0; i < sizeof(ad_compose) / sizeof(ad_compose[0]); i++)
						if (ad_compose[i].mark == u && ad_compose[i].base == (uint8)o[-1]) {
							o[-1] = (char)ad_compose[i].mac;
							joined = true;
							break;
						}
				if (!joined)
					goto raw;
				continue;
			}
		}
		*o++ = (char)c;
	}
	*o = 0;
	return;
raw:
	ad_strlcpy(out, host, size);
}

// Same stand-ins on a name already in UTF-8 (macOS, other Mac scripts)
static void ad_sfm_utf8(const char *in, char *out, size_t size)
{
	char *o = out, *end = out + size;
	for (const uint8 *s = (const uint8 *)in; *s; s++) {
		uint16 p = *s < 0x80 ? ad_sfm_of(*s, s[1] == 0) : 0;
		if (p)
			o = ad_put_utf8(o, end, p);
		else if (o + 1 < end)
			*o++ = (char)*s;
	}
	*o = 0;
}

static void ad_sfm_utf8_back(const char *in, char *out, size_t size)
{
	char *o = out, *end = out + size - 1;
	const uint8 *s = (const uint8 *)in;
	while (*s && o < end) {
		uint32 u;
		int n = ad_get_utf8(s, u);
		int c = n ? ad_sfm_back(u) : -1;
		if (c >= 0) {
			*o++ = (char)c;
			s += n;
		} else
			*o++ = (char)*s++;
	}
	*o = 0;
}

// Names older versions gave the same Mac name, newest first: the bytes as
// they are (Linux, Windows), UTF-8 without stand-ins (macOS: ":" for the
// Mac's "/"), and the host's own older spelling (Windows: %XX escapes)
static int ad_old_names(const char *mac, char (*cand)[MAX_PATH_LENGTH], int max)
{
	int n = 0;
	if (n < max)
		ad_strlcpy(cand[n++], mac, MAX_PATH_LENGTH);
	if (n < max)
		ad_name_to_host(mac, cand[n++], MAX_PATH_LENGTH, false);
	if (n < max && plat_old_name(mac, cand[n]))
		n++;
	return n;
}


/*
 *  Type and creator from the name's extension (files with no Finder info)
 */

struct ad_ext2type {
	const char *ext;
	uint32 type;
	uint32 creator;
};

static const ad_ext2type ad_e2t[] = {
	{".Z", FOURCC('Z','I','V','M'), FOURCC('L','Z','I','V')},
	{".gz", FOURCC('G','z','i','p'), FOURCC('G','z','i','p')},
	{".hqx", FOURCC('T','E','X','T'), FOURCC('S','I','T','x')},
	{".bin", FOURCC('T','E','X','T'), FOURCC('S','I','T','x')},
	{".pdf", FOURCC('P','D','F',' '), FOURCC('C','A','R','O')},
	{".ps", FOURCC('T','E','X','T'), FOURCC('t','t','x','t')},
	{".sit", FOURCC('S','I','T','!'), FOURCC('S','I','T','x')},
	{".tar", FOURCC('T','A','R','F'), FOURCC('T','A','R',' ')},
	{".uu", FOURCC('T','E','X','T'), FOURCC('S','I','T','x')},
	{".uue", FOURCC('T','E','X','T'), FOURCC('S','I','T','x')},
	{".zip", FOURCC('Z','I','P',' '), FOURCC('Z','I','P',' ')},
	{".8svx", FOURCC('8','S','V','X'), FOURCC('S','N','D','M')},
	{".aifc", FOURCC('A','I','F','C'), FOURCC('T','V','O','D')},
	{".aiff", FOURCC('A','I','F','F'), FOURCC('T','V','O','D')},
	{".au", FOURCC('U','L','A','W'), FOURCC('T','V','O','D')},
	{".mid", FOURCC('M','I','D','I'), FOURCC('T','V','O','D')},
	{".midi", FOURCC('M','I','D','I'), FOURCC('T','V','O','D')},
	{".mp2", FOURCC('M','P','G',' '), FOURCC('T','V','O','D')},
	{".mp3", FOURCC('M','P','G',' '), FOURCC('T','V','O','D')},
	{".wav", FOURCC('W','A','V','E'), FOURCC('T','V','O','D')},
	{".bmp", FOURCC('B','M','P','f'), FOURCC('o','g','l','e')},
	{".gif", FOURCC('G','I','F','f'), FOURCC('o','g','l','e')},
	{".lbm", FOURCC('I','L','B','M'), FOURCC('G','K','O','N')},
	{".ilbm", FOURCC('I','L','B','M'), FOURCC('G','K','O','N')},
	{".jpg", FOURCC('J','P','E','G'), FOURCC('o','g','l','e')},
	{".jpeg", FOURCC('J','P','E','G'), FOURCC('o','g','l','e')},
	{".pict", FOURCC('P','I','C','T'), FOURCC('o','g','l','e')},
	{".png", FOURCC('P','N','G','f'), FOURCC('o','g','l','e')},
	{".sgi", FOURCC('.','S','G','I'), FOURCC('o','g','l','e')},
	{".tga", FOURCC('T','P','I','C'), FOURCC('o','g','l','e')},
	{".tif", FOURCC('T','I','F','F'), FOURCC('o','g','l','e')},
	{".tiff", FOURCC('T','I','F','F'), FOURCC('o','g','l','e')},
	{".htm", FOURCC('T','E','X','T'), FOURCC('M','O','S','S')},
	{".html", FOURCC('T','E','X','T'), FOURCC('M','O','S','S')},
	{".txt", FOURCC('T','E','X','T'), FOURCC('t','t','x','t')},
	{".rtf", FOURCC('T','E','X','T'), FOURCC('M','S','W','D')},
	{".c", FOURCC('T','E','X','T'), FOURCC('R','*','c','h')},
	{".C", FOURCC('T','E','X','T'), FOURCC('R','*','c','h')},
	{".cc", FOURCC('T','E','X','T'), FOURCC('R','*','c','h')},
	{".cpp", FOURCC('T','E','X','T'), FOURCC('R','*','c','h')},
	{".cxx", FOURCC('T','E','X','T'), FOURCC('R','*','c','h')},
	{".h", FOURCC('T','E','X','T'), FOURCC('R','*','c','h')},
	{".hh", FOURCC('T','E','X','T'), FOURCC('R','*','c','h')},
	{".hpp", FOURCC('T','E','X','T'), FOURCC('R','*','c','h')},
	{".hxx", FOURCC('T','E','X','T'), FOURCC('R','*','c','h')},
	{".s", FOURCC('T','E','X','T'), FOURCC('R','*','c','h')},
	{".S", FOURCC('T','E','X','T'), FOURCC('R','*','c','h')},
	{".i", FOURCC('T','E','X','T'), FOURCC('R','*','c','h')},
	{".mpg", FOURCC('M','P','E','G'), FOURCC('T','V','O','D')},
	{".mpeg", FOURCC('M','P','E','G'), FOURCC('T','V','O','D')},
	{".mov", FOURCC('M','o','o','V'), FOURCC('T','V','O','D')},
	{".fli", FOURCC('F','L','I',' '), FOURCC('T','V','O','D')},
	{".avi", FOURCC('V','f','W',' '), FOURCC('T','V','O','D')},
	{".qxd", FOURCC('X','D','O','C'), FOURCC('X','P','R','3')},
	{".hfv", FOURCC('D','D','i','m'), FOURCC('d','d','s','k')},
	{".dsk", FOURCC('D','D','i','m'), FOURCC('d','d','s','k')},
	{".img", FOURCC('r','o','h','d'), FOURCC('d','d','s','k')},
	{NULL, 0, 0}
};

static void ad_ext_default(const char *path, uint32 &type, uint32 &creator)
{
	type = creator = 0;
	size_t len = strlen(path);
	for (int i = 0; ad_e2t[i].ext; i++) {
		size_t el = strlen(ad_e2t[i].ext);
		if (len >= el && strcmp(path + len - el, ad_e2t[i].ext) == 0) {
			type = ad_e2t[i].type;
			creator = ad_e2t[i].creator;
			return;
		}
	}
}

// Finder info with nothing worth a "._" file (positions and window sizes are
// not): fi = FInfo/DInfo + FXInfo/DXInfo, 32 bytes as stored by the Mac.
// Folders: the Finder keeps its own state in other bits (0x03e0 on every
// folder it makes, lab 11 Dec): only icon, invisible, locked name, label
static bool ad_finfo_meaningful(const uint8 *fi, bool is_dir, const char *path)
{
	const uint16 keep = is_dir ? (kIsInvisible | kNameLocked | kHasCustomIcon | 0x000e /* label */) :
						(kIsAlias | kIsInvisible | kHasBundle | kNameLocked | kIsStationery |
						 kHasCustomIcon | 0x000e /* label */);
	if (ad_get16(fi + fdFlags) & keep)
		return true;
	if ((fi[16 + 9] & 0x80) && fi[16 + 8])	// script of a non-Roman name
		return true;
	if (!is_dir) {
		uint32 t, c;
		ad_ext_default(path, t, c);
		if (ad_get32(fi + fdType) != t || ad_get32(fi + fdCreator) != c)
			return true;
	}
	return false;
}

static void ad_default_finfo(const char *path, uint8 *fi, bool is_dir)
{
	memset(fi, 0, 32);
	ad_put16(fi + fdFlags, kHasBeenInited);
	ad_put32(fi + fdLocation, 0xffffffff);
	if (!is_dir) {
		uint32 t, c;
		ad_ext_default(path, t, c);
		ad_put32(fi + fdType, t);
		ad_put32(fi + fdCreator, c);
	}
}


/*
 *  "._" companion files (AppleDouble version 2)
 *
 *  Written as macOS writes them (xnu vfs_xattr.c): header with two entries,
 *  Finder info at 0x32 followed by an empty "ATTR" block (macOS keeps its
 *  extended attributes there), resource fork last, at 0xee2. With no
 *  resource fork, Apple's 286-byte "This resource fork intentionally left
 *  blank" placeholder: 4096 bytes in all.
 */

enum {
	AD_MAGIC = 0x00051607, AD_V2 = 0x00020000, AD_V1 = 0x00010000,
	AD_FINFO_OFF = 0x32, AD_RSRC_OFF = 0xee2, AD_RSRC_LEN_AT = 0x2e,	// entries[1].length
	AD_EMPTY_RSRC = 286, AD_FILE_MIN = 4096
};
static const char ad_empty_tag[] = "This resource fork intentionally left blank   ";

struct ad_info {
	uint32 fi_off, fi_len;		// Finder info entry (first 32 bytes: the Finder info)
	uint32 rf_off, rf_len;		// resource fork (rf_len 0: none or placeholder)
	bool has_rf_entry;
	bool ours;					// our (= macOS's) layout: Finder info then the fork, last
	bool attrs;					// macOS's extended attributes stored inside
};

// The shared folder's own: "._." as macOS names it at a FAT disk's root,
// with the final period's stand-in (Windows drops a final period), which is
// what macOS's SMB client writes on a Samba share; "._." itself is read too
static const char ad_root_name[] = "._\xef\x80\xa9";

static void ad_sidecar_path(const char *path, char *out)
{
	const char *root = extfs_root_path();
	if (strcmp(path, root) == 0) {	// the shared folder itself
		if (!ad_join(path, ad_root_name, out))
			out[0] = 0;
		else if (!ad_exists(out)) {
			char mac_name[MAX_PATH_LENGTH];
			if (ad_join(path, "._.", mac_name) && ad_exists(mac_name))
				strcpy(out, mac_name);
		}
		return;
	}
	const char *name = strrchr(path, AD_SEP);
	name = name ? name + 1 : path;
	size_t dl = name - path;
	if (dl + 2 + strlen(name) >= MAX_PATH_LENGTH) {
		out[0] = 0;
		return;
	}
	memcpy(out, path, dl);
	out[dl] = '.';
	out[dl + 1] = '_';
	strcpy(out + dl + 2, name);
}

static bool ad_is_placeholder(int fd, uint32 off)
{
	char tag[sizeof(ad_empty_tag)];
	return ad_pread(fd, tag, sizeof(tag), off + 16) && memcmp(tag, ad_empty_tag, sizeof(tag)) == 0;
}

static bool ad_read_info(int fd, ad_info &ai)
{
	uint8 h[26 + 15 * 12];
	struct stat st;
	if (fstat(fd, &st) < 0 || st.st_size < 26 || !ad_pread(fd, h, 26, 0))
		return false;
	uint32 version = ad_get32(h + 4);
	int n = ad_get16(h + 24);
	if (ad_get32(h) != AD_MAGIC || (version != AD_V2 && version != AD_V1) || n < 1 || n > 15)
		return false;
	if (!ad_pread(fd, h + 26, n * 12, 26))
		return false;
	uint32 size = (uint32)st.st_size, hdr_end = 26 + n * 12;
	memset(&ai, 0, sizeof(ai));
	int fi_i = -1, rf_i = -1;
	for (int i = 0; i < n; i++) {
		const uint8 *e = h + 26 + i * 12;
		uint32 type = ad_get32(e), off = ad_get32(e + 4), len = ad_get32(e + 8);
		if (off < hdr_end || off + len < off || off + len > size)
			return false;
		if (type == 9 && len >= 32) {
			ai.fi_off = off; ai.fi_len = len; fi_i = i;
		} else if (type == 2) {
			ai.rf_off = off; ai.rf_len = len; rf_i = i; ai.has_rf_entry = true;
		}
	}
	if (ai.has_rf_entry && ai.rf_len == AD_EMPTY_RSRC && ad_is_placeholder(fd, ai.rf_off))
		ai.rf_len = 0;
	ai.ours = version == AD_V2 && n == 2 && fi_i == 0 && rf_i == 1 && ai.fi_off == AD_FINFO_OFF &&
			  ai.rf_off == AD_FINFO_OFF + ai.fi_len;
	if (fi_i >= 0 && ai.fi_len >= 0x78 - AD_FINFO_OFF) {	// macOS's "ATTR" block
		uint8 a[8];
		if (ad_pread(fd, a, 4, ai.fi_off + 34) && ad_pread(fd, a + 4, 2, ai.fi_off + 34 + 34))
			ai.attrs = ad_get32(a) == 0x41545452 && ad_get16(a + 4) != 0;
	}
	return true;
}

// Open an item's "._" file if it is one we can read; ai filled
static int ad_open_sidecar(const char *path, int flags, ad_info &ai, char *spath)
{
	ad_sidecar_path(path, spath);
	if (!spath[0])
		return -1;
	int fd = open(spath, flags);
	if (fd < 0)
		return -1;
	if (!ad_read_info(fd, ai)) {
		close(fd);
		return -1;
	}
	return fd;
}

// Apple's empty resource fork (286 bytes)
static void ad_fill_placeholder(uint8 *rf)
{
	memset(rf, 0, AD_EMPTY_RSRC);
	ad_put32(rf, 256); ad_put32(rf + 4, 256); ad_put32(rf + 12, 30);
	memcpy(rf + 16, ad_empty_tag, sizeof(ad_empty_tag));
	ad_put32(rf + 256, 256); ad_put32(rf + 260, 256); ad_put32(rf + 268, 30);
	ad_put16(rf + 280, 28); ad_put16(rf + 282, 30); ad_put16(rf + 284, 0xffff);
}

// A temporary name in the folder of path (dot name: Mac OS never sees it)
static bool ad_temp_path(const char *path, char *tmp)
{
	static int serial = 0;
	const char *name = strrchr(path, AD_SEP);
	size_t dl = name ? name + 1 - path : 0;
	if (dl + 40 >= MAX_PATH_LENGTH)
		return false;
	memcpy(tmp, path, dl);
	sprintf(tmp + dl, ".sss-tmp-%d-%d", ad_pid(), ++serial);
	return true;
}

// Write a new "._" file (temporary name, then renamed: never half written).
// The resource fork comes from rsrc_fd at rsrc_off, or from memory rsrc_mem
static bool ad_write_new(const char *spath, const uint8 *fi, int rsrc_fd, uint32 rsrc_off, uint32 rsrc_len,
						 const uint8 *rsrc_mem = NULL)
{
	char tmp[MAX_PATH_LENGTH];
	if (!ad_temp_path(spath, tmp))
		return false;

	uint8 *buf = new uint8[AD_FILE_MIN];
	memset(buf, 0, AD_FILE_MIN);
	ad_put32(buf, AD_MAGIC);
	ad_put32(buf + 4, AD_V2);
	memcpy(buf + 8, "Mac OS X        ", 16);
	ad_put16(buf + 24, 2);
	ad_put32(buf + 26, 9);						// Finder info + ATTR block
	ad_put32(buf + 30, AD_FINFO_OFF);
	ad_put32(buf + 34, AD_RSRC_OFF - AD_FINFO_OFF);
	ad_put32(buf + 38, 2);						// resource fork
	ad_put32(buf + 42, AD_RSRC_OFF);
	ad_put32(buf + 46, AD_EMPTY_RSRC);
	memcpy(buf + AD_FINFO_OFF, fi, 32);
	ad_put32(buf + 0x54, 0x41545452);			// 'ATTR', no attributes
	ad_put32(buf + 0x5c, AD_RSRC_OFF);			// total size
	ad_put32(buf + 0x60, 0x78);					// data start
	ad_fill_placeholder(buf + AD_RSRC_OFF);

	bool ok = false;
	int fd = open(tmp, O_RDWR | O_CREAT | O_TRUNC | O_BINARY_AD, 0666);
	if (fd >= 0) {
		ok = write(fd, buf, AD_FILE_MIN) == AD_FILE_MIN;
		if (ok && (rsrc_fd >= 0 || rsrc_mem) && rsrc_len) {	// the fork replaces the placeholder
			uint8 len[4];
			ad_put32(len, rsrc_len);
			ok = ftruncate(fd, AD_RSRC_OFF) == 0 && ad_pwrite(fd, len, 4, AD_RSRC_LEN_AT) &&
				 lseek(fd, AD_RSRC_OFF, SEEK_SET) == AD_RSRC_OFF;
			if (ok && rsrc_mem)
				ok = write(fd, rsrc_mem, rsrc_len) == (ssize_t)rsrc_len;
			else if (ok) {
				ok = lseek(rsrc_fd, rsrc_off, SEEK_SET) == (off_t)rsrc_off;
				for (uint32 done = 0; ok && done < rsrc_len; ) {
					ssize_t r = read(rsrc_fd, buf, rsrc_len - done < AD_FILE_MIN ? rsrc_len - done : AD_FILE_MIN);
					ok = r > 0 && write(fd, buf, r) == r;
					done += r > 0 ? r : 0;
				}
			}
		}
		close(fd);
		if (ok) {
#ifdef _WIN32
			remove(spath);					// rename does not replace there
#endif
			ok = rename(tmp, spath) == 0;
		}
		if (!ok)
			remove(tmp);
		else
			plat_hide(spath);
	}
	delete[] buf;
	return ok;
}

// Rewrite a "._" file in our layout (a foreign one: netatalk, version 1...).
// Read into memory and closed first (Windows replaces no open file)
static bool ad_convert(int fd, const ad_info &ai, const char *spath)
{
	uint8 fi[32];
	if (ai.fi_len < 32 || !ad_pread(fd, fi, 32, ai.fi_off))
		memset(fi, 0, 32);
	uint8 *rf = ai.rf_len ? new uint8[ai.rf_len] : NULL;
	bool ok = !rf || ad_pread(fd, rf, ai.rf_len, ai.rf_off);
	close(fd);
	if (ok)
		ok = ad_write_new(spath, fi, -1, 0, ai.rf_len, rf);
	delete[] rf;
	return ok;
}

// The shared folder itself: versions before 0.1.44 kept its Finder info
// outside it (in its parent's .finf folder); left alone
static bool ad_is_root(const char *path)
{
	return strcmp(path, extfs_root_path()) == 0;
}

// Finder info of an item: "._" file, else old storage, else defaults
static bool ad_get_finfo_raw(const char *path, uint8 *fi, bool is_dir)
{
	char spath[MAX_PATH_LENGTH];
	ad_info ai;
	int fd = ad_open_sidecar(path, O_RDONLY | O_BINARY_AD, ai, spath);
	if (fd >= 0) {
		bool ok = ai.fi_len >= 32 && ad_pread(fd, fi, 32, ai.fi_off);
		close(fd);
		if (ok) {
			if (!is_dir && ad_get32(fi + fdType) == 0 && ad_get32(fi + fdCreator) == 0) {
				uint32 t, c;	// a "._" from macOS with no type: the extension's
				ad_ext_default(path, t, c);
				ad_put32(fi + fdType, t);
				ad_put32(fi + fdCreator, c);
			}
			return true;
		}
	}
	if (!ad_is_root(path) && plat_old_finfo(path, fi, is_dir))
		return true;
	ad_default_finfo(path, fi, is_dir);
	return false;
}

// Move an item to a new "._" file: Finder info fi, resource fork from old storage
static bool ad_migrate(const char *path, const uint8 *fi)
{
	char spath[MAX_PATH_LENGTH];
	ad_sidecar_path(path, spath);
	if (!spath[0])
		return false;
	int rfd = ad_is_root(path) ? -1 : plat_old_rfork_open(path);
	uint32 rlen = 0;
	if (rfd >= 0) {
		off_t end = lseek(rfd, 0, SEEK_END);
		rlen = end > 0 ? (uint32)end : 0;
	}
	bool ok = ad_write_new(spath, fi, rfd, 0, rlen);
	if (rfd >= 0)
		close(rfd);
	if (ok && !ad_is_root(path))
		plat_old_forget(path, true);
	return ok;
}


/*
 *  Open resource forks: inside a "._" file the fork starts at its offset
 *  and ends at the length in the header; extfs.cpp sees offsets from 0
 */

struct ad_fork {
	int fd;					// -1: free slot
	uint32 base;			// fork's offset in the "._" file
	uint32 fixed_len;		// foreign layout, read only: its length
	bool ours, writable;
};

static ad_fork ad_forks[512];			// open resource forks (Mac OS: a few dozen at most)
static int ad_nforks = 0;

static ad_fork *ad_find_fork(int fd)
{
	for (int i = 0; i < ad_nforks; i++)
		if (ad_forks[i].fd == fd)
			return &ad_forks[i];
	return NULL;
}

static ad_fork *ad_add_fork(int fd)
{
	ad_fork *f = ad_find_fork(-1);
	if (!f && ad_nforks < (int)(sizeof(ad_forks) / sizeof(ad_forks[0])))
		f = &ad_forks[ad_nforks++];
	if (f)
		f->fd = fd;
	return f;
}

static uint32 ad_fork_len(const ad_fork *f)
{
	if (!f->ours)
		return f->fixed_len;
	uint8 b[4];
	if (!ad_pread(f->fd, b, 4, AD_RSRC_LEN_AT))
		return 0;
	uint32 len = ad_get32(b);
	if (len == AD_EMPTY_RSRC && ad_is_placeholder(f->fd, f->base))
		return 0;
	return len;
}

static bool ad_set_fork_len(ad_fork *f, uint32 len)
{
	uint8 b[4];
	ad_put32(b, len);
	return ad_pwrite(f->fd, b, 4, AD_RSRC_LEN_AT);
}


/*
 *  The extfs host interface (extfs.h)
 */

void get_finfo(const char *path, uint32 finfo, uint32 fxinfo, bool is_dir)
{
	uint8 fi[32];
	ad_get_finfo_raw(path, fi, is_dir);
	Host2Mac_memcpy(finfo, fi, SIZEOF_FInfo);
	if (fxinfo)
		Host2Mac_memcpy(fxinfo, fi + 16, SIZEOF_FXInfo);
}

void set_finfo(const char *path, uint32 finfo, uint32 fxinfo, bool is_dir)
{
	if (!ad_exists(path))
		return;
	plat_set_dates(path, finfo);

	uint8 fi[32];
	ad_get_finfo_raw(path, fi, is_dir);		// keeps FXInfo when none is given
	Mac2Host_memcpy(fi, finfo, SIZEOF_FInfo);
	if (fxinfo)
		Mac2Host_memcpy(fi + 16, fxinfo, SIZEOF_FXInfo);
	const bool meaningful = ad_finfo_meaningful(fi, is_dir, path);

	char spath[MAX_PATH_LENGTH];
	ad_info ai;
	int fd = ad_open_sidecar(path, O_RDWR | O_BINARY_AD, ai, spath);
	if (fd >= 0) {
		if (!meaningful && !ai.rf_len && !ai.attrs) {	// nothing left to keep
			close(fd);
			remove(spath);
			return;
		}
		if (ai.ours || (ai.fi_off == AD_FINFO_OFF && ai.fi_len >= 32))	// macOS's layouts: in place
			ad_pwrite(fd, fi, 32, ai.fi_off);
		else {
			ad_convert(fd, ai, spath);				// (closes fd)
			fd = ad_open_sidecar(path, O_RDWR | O_BINARY_AD, ai, spath);
			if (fd >= 0)
				ad_pwrite(fd, fi, 32, ai.fi_off);
		}
		if (fd >= 0)
			close(fd);
		return;
	}
	if (meaningful || (!ad_is_root(path) && plat_old_rfork_size(path) > 0))
		ad_migrate(path, fi);
	else if (!ad_is_root(path))
		plat_old_forget(path, false);	// old Finder info with positions only
}

uint32 get_rfork_size(const char *path)
{
	char spath[MAX_PATH_LENGTH];
	ad_info ai;
	int fd = ad_open_sidecar(path, O_RDONLY | O_BINARY_AD, ai, spath);
	if (fd >= 0) {
		close(fd);
		return ai.rf_len;
	}
	return plat_old_rfork_size(path);
}

int open_rfork(const char *path, int flag)
{
	const bool writable = (flag & O_ACCMODE) != O_RDONLY;
	char spath[MAX_PATH_LENGTH];
	ad_info ai;
	int fd = ad_open_sidecar(path, (writable ? O_RDWR : O_RDONLY) | O_BINARY_AD, ai, spath);
	if (fd < 0) {
		if (!writable)
			return plat_old_rfork_open(path);	// old storage, read as it is
		uint8 fi[32];
		ad_get_finfo_raw(path, fi, false);
		if (!ad_migrate(path, fi))
			return -1;
		fd = ad_open_sidecar(path, O_RDWR | O_BINARY_AD, ai, spath);
		if (fd < 0)
			return -1;
	} else if (writable && !ai.ours) {
		if (!ad_convert(fd, ai, spath))		// (closes fd)
			return -1;
		fd = ad_open_sidecar(path, O_RDWR | O_BINARY_AD, ai, spath);
		if (fd < 0)
			return -1;
	}
	ad_fork *f = ad_add_fork(fd);
	if (!f) {
		close(fd);
		errno = EMFILE;
		return -1;
	}
	f->base = ai.rf_off;
	f->fixed_len = ai.rf_len;
	f->ours = ai.ours;
	f->writable = writable;
	if (writable && ad_fork_len(f) == 0)
		ad_set_fork_len(f, 0);			// the placeholder is not fork data
	lseek(fd, f->base, SEEK_SET);
	return fd;
}

void close_rfork(const char *path, int fd)
{
	ad_fork *f = ad_find_fork(fd);
	if (!f) {
		if (fd >= 0)
			close(fd);
		return;
	}
	bool drop = false;
	if (f->writable) {
		uint32 len = ad_fork_len(f);
		if (len) {
			if (ftruncate(fd, f->base + len) < 0)	// nothing after the fork
				D(bug("extfs: trimming %s failed\n", path));
		} else {
			uint8 fi[32];
			ad_info ai;
			if (ad_read_info(fd, ai) && ad_pread(fd, fi, 32, ai.fi_off) && !ai.attrs &&
				!ad_finfo_meaningful(fi, false, path))
				drop = true;				// nothing left to keep
			else {							// Apple's placeholder again
				uint8 rf[AD_EMPTY_RSRC];
				ad_fill_placeholder(rf);
				if (ad_pwrite(fd, rf, AD_EMPTY_RSRC, f->base) && ftruncate(fd, f->base + AD_EMPTY_RSRC) == 0)
					ad_set_fork_len(f, AD_EMPTY_RSRC);
			}
		}
	}
	f->fd = -1;
	close(fd);
	if (drop) {
		char spath[MAX_PATH_LENGTH];
		ad_sidecar_path(path, spath);
		remove(spath);
	}
}

ssize_t extfs_read(int fd, void *buffer, size_t length)
{
	ad_fork *f = ad_find_fork(fd);
	if (f) {
		off_t pos = lseek(fd, 0, SEEK_CUR) - f->base;
		uint32 len = ad_fork_len(f);
		if (pos < 0 || (uint32)pos >= len)
			return 0;
		if (length > (size_t)(len - pos))
			length = len - pos;
	}
	return read(fd, buffer, length);
}

ssize_t extfs_write(int fd, void *buffer, size_t length)
{
	ad_fork *f = ad_find_fork(fd);
	if (f && !f->writable) {
		errno = EBADF;
		return -1;
	}
	ssize_t w = write(fd, buffer, length);
	if (f && w > 0) {
		off_t end = lseek(fd, 0, SEEK_CUR) - f->base;
		if (end > 0 && (uint32)end > ad_fork_len(f))
			ad_set_fork_len(f, (uint32)end);
	}
	return w;
}

off_t extfs_lseek(int fd, off_t offset, int whence)
{
	ad_fork *f = ad_find_fork(fd);
	if (!f)
		return lseek(fd, offset, whence);
	off_t pos;
	switch (whence) {
		case SEEK_SET: pos = offset; break;
		case SEEK_CUR: pos = lseek(fd, 0, SEEK_CUR) - f->base + offset; break;
		case SEEK_END: pos = (off_t)ad_fork_len(f) + offset; break;
		default: errno = EINVAL; return -1;
	}
	if (pos < 0) {
		errno = EINVAL;
		return -1;
	}
	if (lseek(fd, f->base + pos, SEEK_SET) < 0)
		return -1;
	return pos;
}

bool extfs_fsize(int fd, off_t &size)
{
	ad_fork *f = ad_find_fork(fd);
	if (f) {
		size = ad_fork_len(f);
		return true;
	}
	struct stat st;
	if (fstat(fd, &st) < 0)
		return false;
	size = st.st_size;
	return true;
}

int extfs_ftruncate(int fd, off_t size)
{
	ad_fork *f = ad_find_fork(fd);
	if (!f)
		return ftruncate(fd, size);
	if (!f->writable) {
		errno = EBADF;
		return -1;
	}
	if (ftruncate(fd, f->base + size) < 0)
		return -1;
	return ad_set_fork_len(f, (uint32)size) ? 0 : -1;
}

// A file or folder Mac OS just created: no "._" left by an item deleted on
// the host side may give it someone else's icon, type or fork
void extfs_new_item(const char *path)
{
	char spath[MAX_PATH_LENGTH];
	ad_sidecar_path(path, spath);
	if (spath[0])
		remove(spath);
	plat_old_forget(path, true);
}

bool extfs_remove(const char *path)
{
	char spath[MAX_PATH_LENGTH];
	ad_sidecar_path(path, spath);
	if (ad_is_dir(path)) {
		// Mac OS emptied it; "._" files and old helper folders may be left
		// (the Mac does not see them)
		DIR *d = opendir(path);
		if (d) {
			struct dirent *de;
			char sub[MAX_PATH_LENGTH];
			while ((de = readdir(d)) != NULL)
				if (de->d_name[0] == '.' && de->d_name[1] == '_' && ad_join(path, de->d_name, sub))
					remove(sub);
			closedir(d);
		}
		plat_old_clean_dir(path);
		if (ad_rmdir(path) < 0)
			return false;
	} else if (remove(path) < 0)
		return false;
	if (spath[0])
		remove(spath);
	plat_old_forget(path, true);
	return true;
}

bool extfs_rename(const char *old_path, const char *new_path)
{
	char sold[MAX_PATH_LENGTH], snew[MAX_PATH_LENGTH], tmp[MAX_PATH_LENGTH];
	ad_sidecar_path(old_path, sold);
	ad_sidecar_path(new_path, snew);
	// The "._" file first, to a temporary name: if it cannot move (open, on
	// Windows), nothing moves; on a host that ignores case, "._a" and "._A"
	// are one file, which removing the stale one below would delete
	bool moved = false;
	if (sold[0] && snew[0] && ad_exists(sold)) {
		if (!ad_temp_path(sold, tmp) || rename(sold, tmp) != 0)
			return false;
		moved = true;
	}
	if (rename(old_path, new_path) != 0) {
		int e = errno;
		if (moved)
			rename(tmp, sold);
		errno = e;
		return false;
	}
	if (snew[0])
		remove(snew);				// a stale one would give its data to the item
	if (moved)
		rename(tmp, snew);
	plat_old_rename(old_path, new_path);
	return true;
}

// Host name for a Mac name in folder dir: the new spelling, or an older one
// that is there already (a folder written by an older version)
void extfs_host_name(const char *dir, const char *mac, char *out)
{
	char path[MAX_PATH_LENGTH];
	ad_strlcpy(out, macroman_to_host_encoding(mac), MAX_PATH_LENGTH);
	if (!ad_join(dir, out, path) || ad_exists(path))
		return;
	char cand[3][MAX_PATH_LENGTH];
	int n = ad_old_names(mac, cand, 3);
	for (int i = 0; i < n; i++) {
		if (strcmp(cand[i], out) != 0 && ad_join(dir, cand[i], path) && ad_exists(path)) {
			strcpy(out, cand[i]);
			return;
		}
	}
}


/*
 *  Old helper folders (.finf and .rsrc, Linux and Windows before 0.1.44;
 *  macOS before Tiger used .finf too)
 */

static void ad_helper_path(const char *path, char *out, const char *helper)
{
	const char *name = strrchr(path, AD_SEP);
	name = name ? name + 1 : path;
	size_t dl = name - path;
	if (dl + strlen(helper) + 1 + strlen(name) >= MAX_PATH_LENGTH) {
		out[0] = 0;
		return;
	}
	memcpy(out, path, dl);
	sprintf(out + dl, "%s%c%s", helper, AD_SEP, name);
}

static bool ad_helper_finfo(const char *path, uint8 *fi)
{
	char hp[MAX_PATH_LENGTH];
	ad_helper_path(path, hp, ".finf");
	int fd = hp[0] ? open(hp, O_RDONLY | O_BINARY_AD) : -1;
	if (fd < 0)
		return false;
	memset(fi, 0, 32);
	ssize_t n = read(fd, fi, 32);
	close(fd);
	return n >= 16;
}

static int ad_helper_rsrc_open(const char *path)
{
	char hp[MAX_PATH_LENGTH];
	ad_helper_path(path, hp, ".rsrc");
	return hp[0] ? open(hp, O_RDONLY | O_BINARY_AD) : -1;
}

static uint32 ad_helper_rsrc_size(const char *path)
{
	char hp[MAX_PATH_LENGTH];
	ad_helper_path(path, hp, ".rsrc");
	struct stat st;
	return (hp[0] && stat(hp, &st) == 0) ? (uint32)st.st_size : 0;
}

static void ad_helper_forget(const char *path, bool rsrc_too)
{
	char hp[MAX_PATH_LENGTH];
	ad_helper_path(path, hp, ".finf");
	if (hp[0])
		remove(hp);
	if (rsrc_too) {
		ad_helper_path(path, hp, ".rsrc");
		if (hp[0])
			remove(hp);
	}
}

static void ad_helper_rename(const char *from, const char *to)
{
	static const char *helpers[2] = {".finf", ".rsrc"};
	for (int i = 0; i < 2; i++) {
		char a[MAX_PATH_LENGTH], b[MAX_PATH_LENGTH], dir[MAX_PATH_LENGTH];
		ad_helper_path(from, a, helpers[i]);
		if (!a[0] || !ad_exists(a))
			continue;
		ad_helper_path(to, b, helpers[i]);
		if (!b[0])
			continue;
		ad_strlcpy(dir, b, sizeof(dir));
		char *s = strrchr(dir, AD_SEP);
		if (s) {
			*s = 0;
			mkdir(dir, 0777);
		}
		rename(a, b);
	}
}

static void ad_helper_clean_dir(const char *dir)
{
	static const char *helpers[2] = {".finf", ".rsrc"};
	for (int i = 0; i < 2; i++) {
		char hp[MAX_PATH_LENGTH], sub[MAX_PATH_LENGTH];
		if (!ad_join(dir, helpers[i], hp))
			continue;
		DIR *d = opendir(hp);			// files of items deleted on the host side
		if (d) {
			struct dirent *de;
			while ((de = readdir(d)) != NULL)
				if (strcmp(de->d_name, ".") && strcmp(de->d_name, "..") && ad_join(hp, de->d_name, sub))
					remove(sub);
			closedir(d);
		}
		ad_rmdir(hp);
	}
}

#endif
