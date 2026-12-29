/*
 *  extfs_ad_core.h - shared folder storage: what needs no file system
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
 *  Names (Mac <-> host), types from extensions and the AppleDouble layout,
 *  shared by the shared folder itself (extfs_ad.h, included once by the
 *  host's extfs_*.cpp) and by files dropped on the window (host_drop.cpp),
 *  so that both write the same thing (0.1.52). Needs sysdeps.h and
 *  extfs_defs.h first. Everything is static inline: no warning where unused.
 */

#ifndef EXTFS_AD_CORE_H
#define EXTFS_AD_CORE_H

#include <string.h>

/*
 *  Small helpers
 */

static inline uint32 ad_get32(const uint8 *p) { return (uint32(p[0]) << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }
static inline uint16 ad_get16(const uint8 *p) { return (uint16)((p[0] << 8) | p[1]); }
static inline void ad_put32(uint8 *p, uint32 v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static inline void ad_put16(uint8 *p, uint16 v) { p[0] = v >> 8; p[1] = (uint8)v; }

static inline void ad_strlcpy(char *d, const char *s, size_t size)
{
	size_t n = strlen(s);
	if (n >= size)
		n = size - 1;
	memcpy(d, s, n);
	d[n] = 0;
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

static inline uint16 ad_sfm_of(uint8 c, bool last)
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

static inline int ad_sfm_back(uint32 u)	// -1: not one of ours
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

static inline char *ad_put_utf8(char *o, char *end, uint32 u)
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
static inline int ad_get_utf8(const uint8 *s, uint32 &u)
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

static inline int ad_mac_of(uint32 u)	// Unicode -> MacRoman, -1 if none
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
static inline void ad_name_to_host(const char *mac, char *out, size_t size, bool sfm = true)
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
static inline void ad_name_to_mac(const char *host, char *out, size_t size)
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
static inline void ad_sfm_utf8(const char *in, char *out, size_t size)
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

static inline void ad_sfm_utf8_back(const char *in, char *out, size_t size)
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


/*
 *  Type and creator from the name's extension (files with no Finder info).
 *  In capitals too (r78): the Finder gives "PHOTO.JPG" the same type by itself
 *  as soon as it shows it, which made a "._" file for nothing.
 *
 *  Plain files (r78, Alex: "deshabilles de leur resource fork"): text and
 *  pictures whose name says all and whose contents are in the data fork. The
 *  creator, and a resource fork with nothing but what programs make again by
 *  themselves (previews, icons, an editor's window), get no "._" file.
 *  But an 'icns' is an icon somebody chose (r89: Iconizer's, the only thing it
 *  leaves in the fork; it was thrown away here, and found missing at once).
 */

enum { AD_PLAIN_TEXT = 1, AD_PLAIN_PICTURE = 2 };

struct ad_ext2type {
	const char *ext;
	uint32 type;
	uint32 creator;
	int plain;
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
	{".mp3", FOURCC('M','P','E','G'), FOURCC('T','V','O','D')},
	{".wav", FOURCC('W','A','V','E'), FOURCC('T','V','O','D')},
	{".bmp", FOURCC('B','M','P','f'), FOURCC('o','g','l','e')},
	{".gif", FOURCC('G','I','F','f'), FOURCC('o','g','l','e'), AD_PLAIN_PICTURE},
	{".lbm", FOURCC('I','L','B','M'), FOURCC('G','K','O','N')},
	{".ilbm", FOURCC('I','L','B','M'), FOURCC('G','K','O','N')},
	{".jpg", FOURCC('J','P','E','G'), FOURCC('o','g','l','e'), AD_PLAIN_PICTURE},
	{".jpeg", FOURCC('J','P','E','G'), FOURCC('o','g','l','e'), AD_PLAIN_PICTURE},
	{".pict", FOURCC('P','I','C','T'), FOURCC('o','g','l','e')},
	{".png", FOURCC('P','N','G','f'), FOURCC('o','g','l','e'), AD_PLAIN_PICTURE},
	{".sgi", FOURCC('.','S','G','I'), FOURCC('o','g','l','e')},
	{".tga", FOURCC('T','P','I','C'), FOURCC('o','g','l','e')},
	{".tif", FOURCC('T','I','F','F'), FOURCC('o','g','l','e')},
	{".tiff", FOURCC('T','I','F','F'), FOURCC('o','g','l','e')},
	{".htm", FOURCC('T','E','X','T'), FOURCC('M','O','S','S')},
	{".html", FOURCC('T','E','X','T'), FOURCC('M','O','S','S')},
	{".txt", FOURCC('T','E','X','T'), FOURCC('t','t','x','t'), AD_PLAIN_TEXT},
	{".log", FOURCC('T','E','X','T'), FOURCC('t','t','x','t'), AD_PLAIN_TEXT},
	{".ini", FOURCC('T','E','X','T'), FOURCC('t','t','x','t'), AD_PLAIN_TEXT},
	{".csv", FOURCC('T','E','X','T'), FOURCC('t','t','x','t'), AD_PLAIN_TEXT},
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

static inline const ad_ext2type *ad_ext_entry(const char *path)
{
	const char *ext = strrchr(path, '.');
	for (int i = 0; ext && ad_e2t[i].ext; i++) {
		const char *a = ext, *b = ad_e2t[i].ext;
		while (*a && (*a | ((*a >= 'A' && *a <= 'Z') ? 0x20 : 0)) == (*b | ((*b >= 'A' && *b <= 'Z') ? 0x20 : 0)))
			a++, b++;
		if (!*a && !*b)
			return &ad_e2t[i];
	}
	return NULL;
}

static inline void ad_ext_default(const char *path, uint32 &type, uint32 &creator)
{
	const ad_ext2type *e = ad_ext_entry(path);
	type = e ? e->type : 0;
	creator = e ? e->creator : 0;
}

// A plain file (see above): its name says so, and its type does not disagree
static inline int ad_plain(const uint8 *fi, const char *path)
{
	const ad_ext2type *e = ad_ext_entry(path);
	const uint32 t = ad_get32(fi + fdType);
	return e && (t == 0 || t == e->type) ? e->plain : 0;
}

// Finder info with nothing worth a "._" file (positions and window sizes are
// not): fi = FInfo/DInfo + FXInfo/DXInfo, 32 bytes as stored by the Mac.
// Folders: the Finder keeps its own state in other bits (0x03e0 on every
// folder it makes, lab 11 Dec): only icon, invisible, locked name, label
static inline bool ad_finfo_meaningful(const uint8 *fi, bool is_dir, const char *path)
{
	const int plain = is_dir ? 0 : ad_plain(fi, path);
	const uint16 keep = is_dir ? (kIsInvisible | kNameLocked | kHasCustomIcon | 0x000e /* label */) :
						(kIsAlias | kIsInvisible | kHasBundle | kNameLocked | kIsStationery |
						 (plain == AD_PLAIN_PICTURE ? 0 : kHasCustomIcon) | 0x000e /* label */);
	if (ad_get16(fi + fdFlags) & keep)
		return true;
	if ((fi[16 + 9] & 0x80) && fi[16 + 8])	// script of a non-Roman name
		return true;
	if (!is_dir && !plain) {
		uint32 t, c;
		ad_ext_default(path, t, c);
		if (ad_get32(fi + fdType) != t || ad_get32(fi + fdCreator) != c)
			return true;
	}
	return false;
}

// The resource types of a fork (its map, read by the caller) are all of those
// a plain file does without. One we do not know, or a map we cannot read: no
static inline bool ad_map_spare(const uint8 *map, uint32 len, int plain)
{
	static const char text[] = "MPSRBBSTckidSTR vers";
	static const char picture[] = "ICN#icl4icl8ics#ics4ics8pnotPICTSTR vers";
	const char *spare = plain == AD_PLAIN_TEXT ? text : plain == AD_PLAIN_PICTURE ? picture : "";
	if (len < 30)
		return false;
	const uint32 list = ad_get16(map + 24);
	if (list + 2 > len)
		return false;
	const uint32 n = (ad_get16(map + list) + 1) & 0xffff;
	if (list + 2 + 8 * n > len)
		return false;
	for (uint32 i = 0; i < n; i++) {
		const char *s = spare;
		while (*s && memcmp(s, map + list + 2 + 8 * i, 4))
			s += 4;
		if (!*s)
			return false;
	}
	return true;
}

static inline void ad_default_finfo(const char *path, uint8 *fi, bool is_dir)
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

// Apple's empty resource fork (286 bytes)
static inline void ad_fill_placeholder(uint8 *rf)
{
	memset(rf, 0, AD_EMPTY_RSRC);
	ad_put32(rf, 256); ad_put32(rf + 4, 256); ad_put32(rf + 12, 30);
	memcpy(rf + 16, ad_empty_tag, sizeof(ad_empty_tag));
	ad_put32(rf + 256, 256); ad_put32(rf + 260, 256); ad_put32(rf + 268, 30);
	ad_put16(rf + 280, 28); ad_put16(rf + 282, 30); ad_put16(rf + 284, 0xffff);
}

// The 4096 bytes of a new "._" file: header, Finder info fi, empty "ATTR"
// block, the placeholder fork (a real fork replaces it: length at
// AD_RSRC_LEN_AT, the fork from AD_RSRC_OFF on, the file cut there)
static inline void ad_header_init(uint8 *buf, const uint8 *fi)
{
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
}

// Number of entries of an AppleDouble header (its first 26 bytes), 0 if it
// is not one we read (versions 1 and 2, at most 15 entries)
static inline int ad_header_count(const uint8 *h)
{
	uint32 version = ad_get32(h + 4);
	int n = ad_get16(h + 24);
	if (ad_get32(h) != AD_MAGIC || (version != AD_V2 && version != AD_V1) || n < 1 || n > 15)
		return 0;
	return n;
}

// Its entries (h: 26 + n * 12 bytes) in a file of size bytes: where the
// Finder info and the resource fork are. False if one points outside it
static inline bool ad_parse_entries(const uint8 *h, int n, uint32 size, ad_info &ai, int &fi_i, int &rf_i)
{
	uint32 hdr_end = 26 + n * 12;
	memset(&ai, 0, sizeof(ai));
	fi_i = rf_i = -1;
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
	return true;
}

#endif
