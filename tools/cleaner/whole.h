/*
 *  whole.h - is a file of the System Folder whole?
 *
 *  ShapeShiftShaver (C) 2026 Alexandre Lollini (alollini) and contributors
 *  GPL 2 or later (see COPYING)
 *
 *  The file is only read, byte by byte: the Resource Manager is never given a
 *  file that may be damaged, it could stop the Mac. What is looked at: both
 *  forks reach as far as they say themselves (a copy cut short is the common
 *  damage), the resources are listed as they should be, code is where the
 *  'cfrg' resource says. Also given: the version, and the libraries inside, by
 *  the names programs use (a file's name changes with the language, these not).
 *  Plain C, no Mac header: test_whole.c tries it on a PC.
 */

#ifndef WHOLE_H
#define WHOLE_H

#include <stdlib.h>
#include <string.h>

typedef unsigned char u8;
typedef unsigned int u32;						/* 32 bits, in Retro68 and on a PC */

/* n bytes from place "at" of a fork (0 data, 1 resources); 0 = read */
typedef int (*Reader)(void *file, int fork, u32 at, void *to, u32 n);

typedef struct {
	short wrong;								/* FINE, or what is wrong */
	u32 version;								/* its 'vers' 1: 0x0364 is 3.6.4; 0: none */
	u32 libs;									/* a bit for each name of lib_names it holds */
} Whole;

enum { FINE, CUT, BAD, NO_TYPE, NO_RESOURCES, NO_TEXTS, TOO_OLD, NOT_ALIKE };	/* (the last three: cleaner.c) */

enum { L_GL = 0, L_RAVE = 5, L_DRAW, L_INPUT, L_SOUND, L_CARBON, L_PRINT, L_LASER, L_OT, L_SNDLIB, L_MACE, NLIBS };	/* 0-4: OpenGL's five */
static const char *const lib_names[NLIBS] = {
	"OpenGLLibrary", "OpenGLEngine", "OpenGLMemory", "OpenGLRenderer", "OpenGLUtility",
	"QuickDraw\252 3D Accelerator", "DrawSprocketLib", "InputSprocketLib", "SoundSprocketLib",
	"CarbonLib", "PSUtilsLib", "PrGeneralLib", "OTClientLib", "SoundLib", "mace" };

static u32 get2(const u8 *p) { return (u32)p[0] << 8 | p[1]; }
static u32 get4(const u8 *p) { return get2(p) << 16 | get2(p + 2); }
/* Does [at, at + n) lie within "size"? */
static int within(u32 at, u32 n, u32 size) { return at <= size && n <= size - at; }

/* One code fragment (PEF container) of the data fork */
static short whole_code(Reader rd, void *file, u32 at, u32 size)
{
	u8 h[40];
	u32 i, n;
	if (size < sizeof(h))
		return CUT;
	if (rd(file, 0, at, h, sizeof(h)) || memcmp(h, "Joy!peff", 8))
		return BAD;
	n = get2(h + 32);
	for (i = 0; i < n; i++) {
		u8 s[28];
		if (!within(40 + 28 * i, 28, size))
			return CUT;
		if (rd(file, 0, at + 40 + 28 * i, s, 28))
			return BAD;
		if (!within(get4(s + 20), get4(s + 16), size))
			return CUT;
	}
	return 0;
}

/* The 'cfrg' resource, "size" bytes at "at" in the resource fork */
static short whole_cfrg(Reader rd, void *file, u32 at, u32 size, u32 dlen, Whole *w)
{
	u8 m[43 + 64];
	u32 n, o = 32, k;
	if (size < 32 || rd(file, 1, at, m, 32))
		return BAD;
	for (n = get2(m + 30); n; n--) {
		u32 from, len, got = size - o < sizeof(m) ? size - o : sizeof(m);
		short wrong;
		if (o >= size || got < 43 || rd(file, 1, at + o, m, got) || 43u + m[42] > size - o)
			return BAD;
		for (k = 0; k < NLIBS; k++)
			if (m[42] == strlen(lib_names[k]) && !memcmp(m + 43, lib_names[k], m[42]))
				w->libs |= 1ul << k;
		if (m[23] == 1) {						/* in the data fork */
			from = get4(m + 24);
			len = get4(m + 28);
			if (from > dlen || (len && !within(from, len, dlen)))
				return CUT;
			if ((wrong = whole_code(rd, file, from, len ? len : dlen - from)) != 0)
				return wrong;
		}
		if ((k = get2(m + 40)) < 43)
			return BAD;
		o += k;
	}
	return 0;
}

static short whole_resources(Reader rd, void *file, u32 dlen, u32 rlen, Whole *w)
{
	u8 h[16], *m = 0;
	u32 dat, dl, map, ml, types, names, n, i, last = 0, some = 0, cfrg = 0, cl = 0;
	short wrong = 0;
	if (rlen < 16 + 28 || rd(file, 1, 0, h, 16))
		return CUT;
	dat = get4(h); map = get4(h + 4); dl = get4(h + 8); ml = get4(h + 12);
	if (dat < 16 || ml < 28)
		return BAD;
	if (!within(dat, dl, rlen) || !within(map, ml, rlen))
		return CUT;
	if (ml > 300000 || !(m = (u8 *)malloc(ml)))
		return ml > 300000 ? BAD : 0;			/* (no memory: not judged) */
	if (rd(file, 1, map, m, ml) || !within(types = get2(m + 24), 2, ml) || (names = get2(m + 26)) > ml
			|| !within(types + 2, 8 * (n = (get2(m + types) + 1) & 0xffff), ml)) {
		free(m);
		return BAD;
	}
	for (i = 0; i < n && !wrong; i++) {
		const u8 *t = m + types + 2 + 8 * i;
		u32 count = get2(t + 4) + 1, refs = types + get2(t + 6), j;
		if (!within(refs, 12 * count, ml))
			wrong = BAD;
		for (j = 0; j < count && !wrong; j++) {
			const u8 *r = m + refs + 12 * j;
			const u32 off = get4(r + 4) & 0xffffff, id = get2(r), name = get2(r + 2);
			if (!within(off, 4, dl) || (name != 0xffff && names + name >= ml))
				wrong = BAD;
			if (off >= last)
				last = off, some = 1;
			if (!memcmp(t, "vers", 4) && id == 1 && !wrong && within(off, 6, dl)) {
				if (rd(file, 1, dat + off + 4, h, 2))
					wrong = BAD;
				w->version = get2(h);
			}
			if (!memcmp(t, "cfrg", 4) && id == 0)
				cfrg = dat + off + 4;
		}
	}
	free(m);
	if (!wrong && some && (rd(file, 1, dat + last, h, 4) || !within(last + 4, get4(h), dl)))
		wrong = CUT;
	if (!wrong && cfrg) {
		if (rd(file, 1, cfrg - 4, h, 4) || !within(cfrg - dat, cl = get4(h), dl))
			wrong = BAD;
		else
			wrong = whole_cfrg(rd, file, cfrg, cl, dlen, w);
	}
	return wrong;
}

/* Kinds of files that are nothing without resources; "type" as 4 letters */
static int needs_resources(const char *type)
{
	static const char kinds[] = "INITcdevAPPCappeAPPLthngPRERRDEVndrvshlblibrfbndtbndcbndadevFNDRzsyscomd";
	const char *k;
	for (k = kinds; *k; k += 4)
		if (!memcmp(k, type, 4))
			return 1;
	return 0;
}

static void whole(Reader rd, void *file, const char *type, u32 dlen, u32 rlen, Whole *w)
{
	w->wrong = 0;
	w->version = w->libs = 0;
	if (!memcmp(type, "\0\0\0\0", 4) || !memcmp(type, "????", 4)) {
		u8 h[8];								/* (a text of a PC has no type either, and nothing wrong) */
		if (rlen || (dlen > 8 && !rd(file, 0, 0, h, 8) && !memcmp(h, "Joy!peff", 8)))
			w->wrong = NO_TYPE;
	} else if (rlen)
		w->wrong = whole_resources(rd, file, dlen, rlen, w);
	else if (needs_resources(type))
		w->wrong = NO_RESOURCES;
}

#endif
