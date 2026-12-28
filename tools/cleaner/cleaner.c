/*
 *  cleaner.c - System Folder Cleaner, for Mac OS 8 and 9
 *
 *  ShapeShiftShaver (C) 2026 Alexandre Lollini (alollini) and contributors
 *  GPL 2 or later (see COPYING)
 *
 *  Asked by Alex, 28 Dec 2026. One 68k program for the three places Mac OS runs
 *  in: ShapeShiftShaver, Basilisk II, Classic (Ptolemy-Ports), and it opens on
 *  a real Mac too. In the order that matters (GaiaVoyage's advice): what is
 *  MISSING, DAMAGED or OLD, for that stops programs; then the drivers of parts
 *  this machine does not have, which cost next to nothing.
 *  It acts only by its three buttons, by the File Manager alone:
 *  - Set Aside: the needless ones go where Extensions Manager puts what it
 *    turns off, "Extensions (Disabled)": it shows them unticked. None deleted;
 *  - Put Back: those, exactly (their names are kept in a small text file of the
 *    Preferences folder, "System Folder Cleaner");
 *  - Repair: a missing or damaged piece is taken from what is turned off, or
 *    copied from another disk or CD with the same Mac OS, then read again and
 *    compared; the damaged one is set aside, not deleted.
 *  On a real Mac each driver may serve: nothing is called needless there.
 */

#include <Multiverse.h>
#include "whole.h"

enum { SSS = 1, BASILISK = 2, CLASSIC = 4 };
enum { MISSING, DAMAGED, NEEDLESS, ASIDE, KINDS };			/* the window's four groups, in order */
enum { ON, OFF };

typedef struct { short vol; long dir; } Place;
typedef struct { Place at; Str63 name; } Spec;
typedef struct {
	short kind, folder, lib;								/* lib: the missing or old one, else -1 */
	Str63 name;
	const char *why;
} Item;

static const OSType folder_types[2][2] = { { 'extn', 'ctrl' }, { 'extD', 'ctrD' } };	/* ON, OFF */
static Place folders[2][2];
static Item items[80];
static short nitems, nfiles[2], here, ppc9;
static long system_version;
static u32 lib_on, lib_version[NLIBS];
static char where[64];
static WindowPtr win;
static ControlHandle button[3];
enum { PUT_BACK, REPAIR, SET_ASIDE };
static char status[160];
static Boolean done;

/* ------------------------------------------------------------ what is needless, and where */

static const struct { const char *type_creator; short lib, in; const char *why; } needless[] = {
	{ "INITaaud", -1, SSS, "drives the sound chip of a real Mac" },
	{ "INITpsap", -1, SSS | BASILISK, "drives a real CD drive" },
	{ "ndrvcfrg", L_MACE, SSS | BASILISK, "drives a real Mac's network port" },
	{ "INITpbc2", -1, SSS | BASILISK, "shares an old printer plugged into a Mac" },
	{ "appetims", -1, SSS, "sets the clock: the computer's is used" },
	{ "APPCwnkl", -1, SSS | BASILISK, "puts a real Mac to sleep" },
	{ "APPCircp", -1, SSS | BASILISK, "the infrared port of a PowerBook" },
	{ "ndrvdvfw", -1, SSS, "FireWire cameras" },
	{ "INITdvfw", -1, SSS, "FireWire cameras" } };
static const struct { const char *begins, *why; } families[] = {		/* names no language changes; SSS and Classic */
	{ "ATI ", "drives a graphics card" }, { "OpenGLRendererATI", "drives a graphics card" }, { "NVIDIA", "drives a graphics card" },
	{ "3dfx", "drives a graphics card" }, { "USB", "drives USB devices" }, { "FireWire", "drives FireWire devices" },
	{ "AirPort", "drives a wireless card" } };

/* What programs ask Mac OS 9 for by name */
static const struct { short lib; const char *name, *why; } needs[] = {
	{ L_RAVE, "QuickDraw 3D RAVE", "missing: 3D games such as Unreal do not start" },
	{ L_DRAW, "DrawSprocketLib", "missing: games that change the screen do not start" },
	{ L_INPUT, "InputSprocket Extension", "missing: Unreal and other games do not start" },
	{ L_SOUND, "SoundSprocketLib", "missing: some 3D games do not start" } };

/* ------------------------------------------------------------ strings */

static void c2p(const char *c, unsigned char *p)
{
	short n = strlen(c);
	BlockMoveData(c, p + 1, n);
	p[0] = n;
}
static void add(char *to, const char *c)			/* status and lines: 159 characters at most */
{
	strncat(to, c, 159 - strlen(to));
}
static void addp(char *to, const unsigned char *p)
{
	char c[256];
	BlockMoveData(p + 1, c, p[0]);
	c[p[0]] = 0;
	add(to, c);
}
static void addn(char *to, long n)
{
	Str255 s;
	NumToString(n, s);
	addp(to, s);
}
static void addv(char *to, u32 v)					/* 0x0364: 3.6.4 */
{
	addn(to, (v >> 12) * 10 + (v >> 8 & 15)); add(to, "."); addn(to, v >> 4 & 15);
	if (v & 15) { add(to, "."); addn(to, v & 15); }
}
static Boolean begins(const unsigned char *name, const char *with)
{
	short i;
	for (i = 0; with[i]; i++)
		if (i >= name[0] || (name[i + 1] | 32) != (with[i] | 32))
			return false;
	return true;
}

/* ------------------------------------------------------------ files */

typedef struct { short rn[2]; } Forks;

static int read_fork(void *file, int fork, u32 at, void *to, u32 n)
{
	Forks *f = (Forks *)file;
	long count = n;
	return f->rn[fork] == 0 || SetFPos(f->rn[fork], 1 /* fsFromStart */, at) || FSRead(f->rn[fork], &count, to);
}

static Boolean info(const Place *at, short index, unsigned char *name, CInfoPBRec *c)
{
	memset(c, 0, sizeof(*c));
	c->hFileInfo.ioNamePtr = name;
	c->hFileInfo.ioVRefNum = at->vol;
	c->hFileInfo.ioDirID = at->dir;
	c->hFileInfo.ioFDirIndex = index;
	return PBGetCatInfoSync(c) == noErr;
}

/* Is this file whole? false: could not be opened, not judged */
static Boolean judge(const Place *at, const unsigned char *name, CInfoPBRec *c, Whole *w)
{
	Forks f = { { 0, 0 } };
	Boolean ok = true;
	if (c->hFileInfo.ioFlLgLen && HOpen(at->vol, at->dir, name, fsRdPerm, &f.rn[0]))
		f.rn[0] = 0, ok = false;
	if (c->hFileInfo.ioFlRLgLen && HOpenRF(at->vol, at->dir, name, fsRdPerm, &f.rn[1]))
		f.rn[1] = 0, ok = false;
	w->wrong = 0; w->version = w->libs = 0;
	if (ok)
		whole(read_fork, &f, (const char *)&c->hFileInfo.ioFlFndrInfo.fdType, c->hFileInfo.ioFlLgLen, c->hFileInfo.ioFlRLgLen, w);
	if (f.rn[0]) FSClose(f.rn[0]);
	if (f.rn[1]) FSClose(f.rn[1]);
	return ok;
}

static OSErr move(const Place *from, const unsigned char *name, const Place *to)
{
	CMovePBRec p;
	memset(&p, 0, sizeof(p));
	p.ioNamePtr = (StringPtr)name;
	p.ioVRefNum = from->vol;
	p.ioDirID = from->dir;
	p.ioNewDirID = to->dir;
	return from->dir && to->dir ? PBCatMoveSync(&p) : fnfErr;
}

/* A file with both its forks, type and dates; read again and compared. A name
   already there is never written over */
static OSErr copy(const Spec *from, const Place *to)
{
	CInfoPBRec c, n;
	short a = 0, b = 0, fork, pass;
	const long size = 32768;
	Ptr buf = NewPtr(2 * size);
	OSErr err = buf ? noErr : memFullErr;
	Str63 name;
	BlockMoveData(from->name, name, from->name[0] + 1);
	if (!err && !info(&from->at, 0, name, &c)) err = fnfErr;
	if (!err) err = HCreate(to->vol, to->dir, name, c.hFileInfo.ioFlFndrInfo.fdCreator, c.hFileInfo.ioFlFndrInfo.fdType);
	if (err) {
		if (buf) DisposePtr(buf);
		return err;
	}
	for (pass = 0; pass < 2 && !err; pass++)				/* 0 writes, 1 compares */
		for (fork = 0; fork < 2 && !err; fork++) {
			long left = fork ? c.hFileInfo.ioFlRLgLen : c.hFileInfo.ioFlLgLen, k, k2;
			if (!left) continue;
			err = fork ? HOpenRF(from->at.vol, from->at.dir, name, fsRdPerm, &a) : HOpen(from->at.vol, from->at.dir, name, fsRdPerm, &a);
			if (err) { a = 0; break; }
			err = fork ? HOpenRF(to->vol, to->dir, name, pass ? fsRdPerm : fsRdWrPerm, &b) : HOpen(to->vol, to->dir, name, pass ? fsRdPerm : fsRdWrPerm, &b);
			if (err) b = 0;
			while (left > 0 && !err) {
				k = k2 = left < size ? left : size;
				err = FSRead(a, &k, buf);
				if (!err) err = pass ? FSRead(b, &k2, buf + size) : FSWrite(b, &k2, buf);
				if (!err && pass && memcmp(buf, buf + size, k)) err = ioErr;
				left -= k;
			}
			if (b && FSClose(b) && !err) err = ioErr;
			FSClose(a);
			a = b = 0;
			if (!pass) FlushVol(0, to->vol);
		}
	if (!err && info(to, 0, name, &n)) {					/* the Finder's information and the dates */
		n.hFileInfo.ioFlFndrInfo.fdFlags = c.hFileInfo.ioFlFndrInfo.fdFlags & ~0x0100;		/* not "seen" yet */
		n.hFileInfo.ioFlCrDat = c.hFileInfo.ioFlCrDat;
		n.hFileInfo.ioFlMdDat = c.hFileInfo.ioFlMdDat;
		n.hFileInfo.ioDirID = to->dir;
		err = PBSetCatInfoSync(&n);
	}
	if (err) HDelete(to->vol, to->dir, name);				/* the one just made, not whole */
	FlushVol(0, to->vol);
	DisposePtr(buf);
	return err;
}

/* ------------------------------------------------------------ the names set aside: a text file a person can read */

static const char notes_head[] = "Set aside by System Folder Cleaner. Extensions Manager shows them turned off.\r";
static const unsigned char notes_name[] = "\025System Folder Cleaner";
static const char *const folder_names[2] = { "Extensions:", "Control Panels:" };

static Boolean notes_place(Place *p)
{
	return FindFolder((short)0x8000, 'pref', true, &p->vol, &p->dir) == noErr;
}

static Item *new_item(short kind, short folder, const unsigned char *name, const char *why, short lib)
{
	Item *i = &items[nitems];
	if (nitems >= 80) return 0;
	i->kind = kind; i->folder = folder; i->why = why; i->lib = lib;
	BlockMoveData(name, i->name, name[0] + 1);
	nitems++;
	return i;
}

static void notes_read(void)
{
	Place p;
	short rn, f;
	long n = 8000;
	char *buf = (char *)NewPtrClear(n + 1), *line, *end;
	if (buf && notes_place(&p) && !HOpen(p.vol, p.dir, notes_name, fsRdPerm, &rn)) {
		FSRead(rn, &n, buf);
		FSClose(rn);
		for (line = buf; *line; line = end) {
			for (end = line; *end && *end != '\r'; end++) ;
			for (f = 0; f < 2; f++) {
				const short k = strlen(folder_names[f]), len = end - line - k;
				CInfoPBRec c;
				Str63 name;
				if (len < 1 || len > 31 || memcmp(line, folder_names[f], k)) continue;
				BlockMoveData(line + k, name + 1, len);
				name[0] = len;
				if (info(&folders[OFF][f], 0, name, &c))	/* still there: not turned on again by hand */
					new_item(ASIDE, f, name, "", -1);
			}
			while (*end == '\r') end++;
		}
	}
	if (buf) DisposePtr(buf);
}

static void notes_write(void)
{
	Place p;
	short rn, i;
	long n;
	Boolean any = false;
	for (i = 0; i < nitems; i++) any |= items[i].kind == ASIDE;
	if (!notes_place(&p)) return;
	HDelete(p.vol, p.dir, notes_name);
	if (!any || HCreate(p.vol, p.dir, notes_name, 'ttxt', 'TEXT') || HOpen(p.vol, p.dir, notes_name, fsRdWrPerm, &rn)) return;
	n = strlen(notes_head);
	FSWrite(rn, &n, notes_head);
	for (i = 0; i < nitems; i++)
		if (items[i].kind == ASIDE) {
			char line[160] = "";
			add(line, folder_names[items[i].folder]); addp(line, items[i].name); add(line, "\r");
			n = strlen(line);
			FSWrite(rn, &n, line);
		}
	FSClose(rn);
	FlushVol(0, p.vol);
}

/* ------------------------------------------------------------ the look at the System Folder */

static const char *is_needless(const unsigned char *name, const CInfoPBRec *c, const Whole *w)
{
	short i;
	for (i = 0; i < (short)(sizeof(needless) / sizeof(needless[0])); i++)
		if ((needless[i].in & here) && !memcmp(&c->hFileInfo.ioFlFndrInfo.fdType, needless[i].type_creator, 8)
				&& (needless[i].lib < 0 || (w->libs >> needless[i].lib & 1)))
			return needless[i].why;
	if (here & (SSS | CLASSIC))
		for (i = 0; i < (short)(sizeof(families) / sizeof(families[0])); i++)
			if (begins(name, families[i].begins))
				return families[i].why;
	return 0;
}

/* Which Mac OS is in this System Folder? A number to compare: how long the System
   file's data fork is, all code. (Its version says 9.0 in 9.0.4 too, its resources
   change with use; ours is open, and could not be read.) 0: not known */
static u32 which_system(const Place *system)
{
	short i;
	for (i = 1; ; i++) {
		CInfoPBRec c;
		Str63 name;
		if (!info(system, i, name, &c)) return 0;
		if (!(c.hFileInfo.ioFlAttrib & 0x10) && c.hFileInfo.ioFlFndrInfo.fdType == 'zsys') return c.hFileInfo.ioFlLgLen;
	}
}

static void look(void)
{
	static const unsigned char five[] = "\006OpenGL";
	short f, i, k, gl = 0;
	u32 v = 0;
	nitems = 0;
	lib_on = 0;
	for (f = 0; f < 2; f++)
		for (nfiles[f] = 0, i = 1; ; i++) {
			CInfoPBRec c;
			Str63 name;
			Whole w;
			const char *why;
			if (!info(&folders[ON][f], i, name, &c)) break;
			if ((c.hFileInfo.ioFlAttrib & 0x10) || (c.hFileInfo.ioFlFndrInfo.fdFlags & 0x4000)) continue;	/* folder, invisible */
			nfiles[f]++;
			if (!judge(&folders[ON][f], name, &c, &w)) continue;
			for (k = 0; k < NLIBS; k++)
				if (w.libs >> k & 1) lib_version[k] = w.version;
			lib_on |= w.libs;
			if (w.wrong)
				new_item(DAMAGED, f, name, w.wrong, -1);
			else if ((w.libs >> L_SNDLIB & 1) && ppc9 && w.version && w.version < 0x0360)
				new_item(DAMAGED, f, name, "is older than Mac OS 9's, by an old installer: games quit", L_SNDLIB);
			else if ((why = is_needless(name, &c, &w)) != 0)
				new_item(NEEDLESS, f, name, why, -1);
		}
	if (ppc9) {
		for (k = 0; k < 5; k++) gl += lib_on >> k & 1;
		if (!gl) new_item(MISSING, 0, five, "missing: 3D programs that use it do not start", 0);
		for (k = 0; k < 5; k++) {
			Str63 n;
			c2p(lib_names[k], n);
			if (gl && !(lib_on >> k & 1))
				new_item(MISSING, 0, n, "missing: OpenGL without it can stop programs", k);
			else if (gl == 5 && lib_version[k] != lib_version[0] && !v++)
				new_item(DAMAGED, 0, n, "is not of the same version as OpenGLLibrary", k);
		}
		for (k = 0; k < (short)(sizeof(needs) / sizeof(needs[0])); k++)
			if (!(lib_on >> needs[k].lib & 1)) {
				Str63 n;
				c2p(needs[k].name, n);
				new_item(MISSING, 0, n, needs[k].why, needs[k].lib);
			}
	}
	notes_read();
}

/* ------------------------------------------------------------ the three buttons */

static short count(short kind)
{
	short i, n = 0;
	for (i = 0; i < nitems; i++) n += items[i].kind == kind;
	return n;
}

static void many(short n, const char *what)
{
	status[0] = 0;
	addn(status, n); add(status, n == 1 ? " file " : " files "); add(status, what);
}

static void make_off_folders(void)
{
	short i;
	for (i = 0; i < 2; i++)
		if (FindFolder((short)0x8000, folder_types[OFF][i], true, &folders[OFF][i].vol, &folders[OFF][i].dir)) folders[OFF][i].dir = 0;
}

static void set_aside(void)
{
	short i, n = 0;
	OSErr err = noErr, e;
	make_off_folders();
	for (i = 0; i < nitems; i++)
		if (items[i].kind == NEEDLESS) {
			e = move(&folders[ON][items[i].folder], items[i].name, &folders[OFF][items[i].folder]);
			if (e) err = e;
			else items[i].kind = ASIDE, n++;
		}
	notes_write();
	FlushVol(0, folders[ON][0].vol);
	many(n, "set aside, none deleted. It counts from the next start (Special > Restart).");
	if (err) { status[0] = 0; add(status, "Some could not be moved (error "); addn(status, err); add(status, "); they are where they were."); }
}

static void put_back(void)
{
	short i, n = 0;
	OSErr err = noErr, e;
	for (i = 0; i < nitems; i++)
		if (items[i].kind == ASIDE) {
			e = move(&folders[OFF][items[i].folder], items[i].name, &folders[ON][items[i].folder]);
			if (e) err = e;
			else items[i].kind = NEEDLESS, n++;
		}
	notes_write();
	FlushVol(0, folders[ON][0].vol);
	many(n, "put back. It counts from the next start (Special > Restart).");
	if (err) { status[0] = 0; add(status, "Some could not be moved (error "); addn(status, err); add(status, "): there is another of the same name?"); }
}

/* A healthy file for an item, in one folder: by its library, or by its name, type and creator */
static Boolean healthy_in(const Place *at, const Item *it, const CInfoPBRec *like, Spec *found)
{
	short i;
	for (i = 1; ; i++) {
		CInfoPBRec c;
		Whole w;
		if (!info(at, i, found->name, &c)) return false;
		if (c.hFileInfo.ioFlAttrib & 0x10) continue;
		if (it->lib < 0 && (!EqualString(found->name, it->name, false, true) || (it->why != lost
				&& (c.hFileInfo.ioFlFndrInfo.fdType != like->hFileInfo.ioFlFndrInfo.fdType
				|| c.hFileInfo.ioFlFndrInfo.fdCreator != like->hFileInfo.ioFlFndrInfo.fdCreator))))
			continue;
		if (!judge(at, found->name, &c, &w) || w.wrong) continue;
		if (it->lib >= 0 && (!(w.libs >> it->lib & 1) || (it->lib == L_SNDLIB && w.version < 0x0360)
				|| (it->lib < 5 && (lib_on & 31) && lib_version[0] && w.version != lib_version[0])))
			continue;
		found->at = *at;
		return true;
	}
}

/* First what is turned off here, then the other disks with the same Mac OS */
static Boolean healthy(const Item *it, Spec *found)
{
	CInfoPBRec like, c;
	Str63 name, folder;
	Place at;
	u32 ours;
	short v, f = it->folder;
	BlockMoveData(it->name, name, it->name[0] + 1);
	if (it->lib < 0 && !info(&folders[ON][f], 0, name, &like)) return false;
	if (folders[OFF][f].dir && healthy_in(&folders[OFF][f], it, &like, found)) return true;
	if (!info(&folders[ON][f], -1, folder, &c)) return false;	/* there, the folder has the name it has here: same Mac OS */
	if (FindFolder((short)0x8000, 'macs', false, &at.vol, &at.dir) || !(ours = which_system(&at))) return false;
	for (v = 1; ; v++) {
		HParamBlockRec p;
		short k;
		memset(&p, 0, sizeof(p));
		p.volumeParam.ioVolIndex = v;
		if (PBHGetVInfoSync(&p)) return false;
		if (p.volumeParam.ioVRefNum == folders[ON][0].vol) continue;
		for (k = 0; k <= 3; k += 3) {						/* the System Folder it starts from; 3: Mac OS 9's, beside a Mac OS X */
			at.vol = p.volumeParam.ioVRefNum;
			at.dir = p.volumeParam.ioVFndrInfo[k];
			if (!at.dir || which_system(&at) != ours || !info(&at, 0, folder, &c) || !(c.hFileInfo.ioFlAttrib & 0x10)) continue;
			at.dir = c.dirInfo.ioDrDirID;
			if (healthy_in(&at, it, &like, found)) return true;
		}
	}
}

/* The damaged one goes among those turned off, under a name that says it; back: "false" */
static OSErr damaged_away(const Item *it, Boolean away)
{
	const Place *on = &folders[ON][it->folder], *off = &folders[OFF][it->folder];
	Str63 name;
	OSErr err;
	const char *as = it->lib == L_SNDLIB ? " old" : " damaged";
	const short k = strlen(as), n = it->name[0] < 31 - k ? it->name[0] : 31 - k;
	BlockMoveData(it->name, name, n + 1);
	BlockMoveData(as, name + 1 + n, k);
	name[0] = n + k;
	if (!away) {
		if ((err = move(off, name, on)) == noErr) err = HRename(on->vol, on->dir, name, it->name);
		return err;
	}
	if ((err = HRename(on->vol, on->dir, it->name, name)) != noErr) return err;
	if ((err = move(on, name, off)) != noErr) HRename(on->vol, on->dir, name, it->name);
	return err;
}

static void repair(void)
{
	short i, n = 0, left = 0, k;
	make_off_folders();
	for (i = 0; i < nitems; i++) {
		Item one = items[i];
		short last = one.lib;
		if (one.kind != MISSING && one.kind != DAMAGED) continue;
		if (one.kind == MISSING && one.lib == 0 && !(lib_on & 31)) last = 4;	/* OpenGL: all five, or none */
		for (k = one.lib; k <= last; k++) {
			Spec found;
			const Place *on = &folders[ON][one.folder];
			one.lib = k;
			if (!healthy(&one, &found) || (one.kind == DAMAGED && damaged_away(&one, true)))
				left++;
			else if ((found.at.vol == on->vol ? move(&found.at, found.name, on) : copy(&found, on)) == noErr)
				n++;
			else {
				if (one.kind == DAMAGED) damaged_away(&one, false);
				left++;
			}
		}
	}
	many(n, "repaired. It counts from the next start (Special > Restart).");
	if (left) {
		if (!n) status[0] = 0;
		else { status[0] = 0; addn(status, n); add(status, " repaired. "); }
		add(status, "For the rest: insert a CD or a disk with a healthy Mac OS ");
		addv(status, system_version);
		add(status, ", then Repair.");
	}
}

/* ------------------------------------------------------------ the window */

enum { LINE = 14, WIDE = 590, REASON = 224 };

static void text(short x, short y, const char *c) { MoveTo(x, y); DrawText((Ptr)c, 0, strlen(c)); }

static short lines(void)
{
	short k, n = 0;
	for (k = 0; k < KINDS; k++) if (count(k)) n += count(k) + 1;
	return n + (count(MISSING) + count(DAMAGED) ? 0 : 1);
}

static void draw(void)
{
	static const char *const heads[] = { "Missing", "Damaged or old", 0, "Set aside by this program" };
	const Rect r = win->portRect;
	char s[160] = "";
	short k, i, y = 20;
	EraseRect(&r);
	TextFont(1); TextSize(10); TextFace(bold);
	add(s, "Mac OS "); addv(s, system_version); add(s, where);
	text(16, y, s);
	TextFace(0);
	s[0] = 0;
	add(s, "System Folder: "); addn(s, nfiles[0]); add(s, " extensions and "); addn(s, nfiles[1]);
	add(s, " control panels, each one read.");
	text(16, y += LINE, s);
	y += 6;
	if (!count(MISSING) && !count(DAMAGED)) text(16, y += LINE, "Nothing is missing, damaged or old."), y += 6;
	for (k = 0; k < KINDS; k++) {
		if (!count(k)) continue;
		TextFace(bold);
		s[0] = 0;
		if (heads[k]) add(s, heads[k]);
		else { add(s, "Not needed"); add(s, here & CLASSIC ? " in Classic; a Mac started from this System Folder needs them" : where); }
		text(16, y += LINE, s);
		TextFace(0);
		for (i = 0; i < nitems; i++)
			if (items[i].kind == k) {
				MoveTo(28, y += LINE);
				DrawString(items[i].name);
				text(REASON, y, items[i].why);
			}
		y += 6;
	}
	text(16, r.bottom - 48, status);
	DrawControls(win);
	if ((*button[SET_ASIDE])->contrlHilite != 255) {		/* the button of Return */
		Rect b = (*button[SET_ASIDE])->contrlRect;
		PenSize(3, 3);
		InsetRect(&b, -4, -4);
		FrameRoundRect(&b, 16, 16);
		PenNormal();
	}
}

static void show(void)										/* after a look: size, buttons */
{
	const short high = 20 + LINE + 6 + lines() * LINE + 6 * (KINDS + 1) + 66;
	short i;
	SizeWindow(win, WIDE, high, true);
	for (i = 0; i < 3; i++) MoveControl(button[i], WIDE - 16 - 96 * (3 - i) + (i == SET_ASIDE ? 0 : -8), high - 34);
	HiliteControl(button[PUT_BACK], count(ASIDE) ? 0 : 255);
	HiliteControl(button[REPAIR], count(MISSING) + count(DAMAGED) ? 0 : 255);
	HiliteControl(button[SET_ASIDE], count(NEEDLESS) ? 0 : 255);
	InvalRect(&win->portRect);
}

static void press(short which)
{
	if ((*button[which])->contrlHilite == 255) return;
	SetCursor(*GetCursor(4 /* watch */));
	if (which == SET_ASIDE) set_aside();
	else if (which == PUT_BACK) put_back();
	else repair();
	look();
	show();
	InitCursor();
}

static void copy_report(void)								/* Edit > Copy: the window's words, to paste in a mail */
{
	char *t = (char *)NewPtrClear(14000), s[160];
	short i;
	if (!t) return;
	s[0] = 0; add(s, "System Folder Cleaner 1\rMac OS "); addv(s, system_version); add(s, where); add(s, "\r"); strcat(t, s);
	for (i = 0; i < nitems; i++) {
		static const char *const words[] = { "missing", "damaged or old", "not needed", "set aside" };
		s[0] = 0; add(s, words[items[i].kind]); add(s, ": "); addp(s, items[i].name);
		if (*items[i].why) { add(s, ": "); add(s, items[i].why); }
		add(s, "\r"); strcat(t, s);
	}
	strcat(t, status);
	ZeroScrap();
	PutScrap(strlen(t), 'TEXT', t);
	DisposePtr(t);
}

static void menu(long choice)
{
	const short m = choice >> 16, i = choice & 0xffff;
	if (m == 128 && i == 1) Alert(128, 0);
	else if (m == 128) { Str255 n; GetMenuItemText(GetMenuHandle(128), i, n); OpenDeskAcc(n); }
	else if (m == 129) done = true;
	else if (m == 130 && i == 4) copy_report();
	HiliteMenu(0);
}

static pascal OSErr quit_event(const AppleEvent *e, AppleEvent *reply, long ref) { done = true; return noErr; }
static pascal OSErr other_event(const AppleEvent *e, AppleEvent *reply, long ref) { return noErr; }

static void machine(void)									/* where are we? */
{
	long r;
	if (!Gestalt('SSSi', &r) && r) {						/* ShapeShiftShaver and our Basilisk II: a line that begins with their name */
		const char *s = (const char *)r;
		short i;
		add(where, " in ");
		for (i = 0; s[i] && !(s[i] == ' ' && s[i + 1] == ';') && i < 40; i++) ;
		strncat(where, s, i);
		here = !memcmp(s, "ShapeShift", 10) ? SSS : !memcmp(s, "Basilisk", 8) ? BASILISK : 0;
	} else if (!Gestalt('bbox', &r) && (r & 1))
		here = CLASSIC, add(where, " in Classic");
	else
		add(where, ", on a Mac this program does not know: no driver is called needless");
	system_version = !Gestalt('sysv', &r) ? r : 0;
	ppc9 = !Gestalt('sysa', &r) && r == 2 && system_version >= 0x0900;
}

int main(void)
{
	static const char *const titles[] = { "Put Back", "Repair", "Set Aside" };
	static const RGBColor grey = { 0xdddd, 0xdddd, 0xdddd };
	MenuHandle m;
	Rect r;
	short f, i;
	InitGraf(&qd.thePort); InitFonts(); InitWindows(); InitMenus(); TEInit(); InitDialogs(0); InitCursor();
	machine();
	m = NewMenu(128, "\001\024"); AppendMenu(m, "\pAbout System Folder Cleaner\311;(-"); AppendResMenu(m, 'DRVR'); InsertMenu(m, 0);
	m = NewMenu(129, "\pFile"); AppendMenu(m, "\pClose/W;Quit/Q"); InsertMenu(m, 0);
	m = NewMenu(130, "\pEdit"); AppendMenu(m, "\p(Undo/Z;(-;(Cut/X;Copy/C;(Paste/V"); InsertMenu(m, 0);
	DrawMenuBar();
	AEInstallEventHandler('aevt', 'quit', NewAEEventHandlerUPP(quit_event), 0, false);
	AEInstallEventHandler('aevt', 'oapp', NewAEEventHandlerUPP(other_event), 0, false);
	for (i = 0; i < 2; i++)
		for (f = 0; f < 2; f++)
			if (FindFolder((short)0x8000, folder_types[i][f], false, &folders[i][f].vol, &folders[i][f].dir)) folders[i][f].dir = 0;
	SetRect(&r, 0, 0, WIDE, 200);
	OffsetRect(&r, (qd.screenBits.bounds.right - WIDE) / 2, 70);
	win = NewCWindow(0, &r, "\pSystem Folder Cleaner", false, noGrowDocProc, (WindowPtr)-1, true, 0);
	SetPort(win);
	RGBBackColor((RGBColor *)&grey);
	for (i = 0; i < 3; i++) {
		Str31 t;
		c2p(titles[i], t);
		SetRect(&r, 0, 0, 88, 20);
		button[i] = NewControl(win, &r, t, true, 0, 0, 1, pushButProc, 0);
	}
	SetCursor(*GetCursor(4));
	look();
	show();
	ShowWindow(win);
	InitCursor();
	while (!done) {
		EventRecord e;
		WindowPtr w;
		if (!WaitNextEvent(everyEvent, &e, 60, 0)) continue;
		switch (e.what) {
		case mouseDown:
			switch (FindWindow(e.where, &w)) {
			case inMenuBar: menu(MenuSelect(e.where)); break;
			case inSysWindow: SystemClick(&e, w); break;
			case inDrag: { Rect all = qd.screenBits.bounds; DragWindow(w, e.where, &all); break; }
			case inGoAway: if (TrackGoAway(w, e.where)) done = true; break;
			case inContent:
				if (w != FrontWindow()) SelectWindow(w);	/* the first click only brings it to the front */
				else {
					ControlHandle c;
					GlobalToLocal(&e.where);
					if (FindControl(e.where, w, &c) && TrackControl(c, e.where, 0))
						for (i = 0; i < 3; i++) if (c == button[i]) press(i);
				}
			}
			break;
		case keyDown: {
			const char k = e.message & 255;
			if (e.modifiers & cmdKey) { if (k == '.') done = true; else menu(MenuKey(k)); }
			else if (k == '\r' || k == 3) press(SET_ASIDE);
			else if (k == 27) done = true;
			break; }
		case updateEvt:
			BeginUpdate(win); draw(); EndUpdate(win); break;
		case activateEvt:
			break;
		case kHighLevelEvent:
			AEProcessAppleEvent(&e); break;
		}
	}
	return 0;
}
