/*
 *  cleaner.c - System Folder Cleaner, for Mac OS 8 and 9
 *
 *  ShapeShiftShaver (C) 2026 Alexandre Lollini (alollini) and contributors
 *  GPL 2 or later (see COPYING)
 *
 *  Asked by Alex, 28 Dec 2026. One 68k program for the three places Mac OS runs
 *  in: ShapeShiftShaver, Basilisk II, Classic; it opens on a real Mac too. Version
 *  2 joins two programs of the same night, this one and Ptolemy-Ports' (its list
 *  for Classic, the boxes to tick, French, the report). In the order that matters
 *  (GaiaVoyage's advice): what is MISSING, DAMAGED or OLD, for that stops
 *  programs; then the drivers of parts this machine does not have, which cost
 *  next to nothing.
 *  It acts only by its three buttons, by the File Manager alone:
 *  - Set Aside: the ticked ones go where Extensions Manager puts what it turns
 *    off, "Extensions (Disabled)": it shows them unticked. None deleted;
 *  - Put Back: those, exactly (their names are kept in a small text file of the
 *    Preferences folder, "System Folder Cleaner");
 *  - Repair: a missing or damaged piece is taken from what is turned off, or
 *    copied from another disk or CD with the same Mac OS, then read again and
 *    compared; the damaged one is set aside, not deleted.
 *  On a real Mac each driver may serve: nothing is called needless there.
 *  Texts: English then French, MacRoman (\216 is e acute).
 */

#include <Multiverse.h>
#include "whole.h"
#include "known.h"

enum { MISSING, DAMAGED, NEEDLESS, ASIDE, KINDS };			/* the window's four groups, in order */
enum { ON, OFF };

typedef struct { short vol; long dir; } Place;
typedef struct { Place at; Str63 name; } Spec;
typedef struct {
	short kind, folder, lib;								/* lib: the missing or old one, else -1 */
	short wrong, ticked;									/* ticked: -1 = no box */
	Str63 name;
	const char *why;
} Item;

enum { MOST = 120 };
static const OSType folder_types[2][2] = { { 'extn', 'ctrl' }, { 'extD', 'ctrD' } };	/* ON, OFF */
static Place folders[2][2];
static Item items[MOST], before[MOST];						/* before: whose boxes to keep at the next look */
static short nitems, nbefore, nfiles[2], here, ppc9, french, gl_all;	/* gl_all: the pieces of OpenGL wanted here */
static long system_version;
static u32 lib_on, lib_version[NLIBS];
static char where[100];
static WindowPtr win;
static ControlHandle button[3], bar;
enum { PUT_BACK, REPAIR, SET_ASIDE };
static char status[200];
static Boolean done;

#define SAY(english, francais) (french ? francais : english)

/* What is wrong with a file: the numbers of whole.h */
static const char *const wrongs[][2] = {
	{ "", "" },
	{ "is cut short", "est coup\216" },
	{ "is damaged", "est ab\224m\216" },
	{ "has lost its type: Mac OS does not see it", "a perdu son type : Mac OS ne le voit pas" },
	{ "has lost its resources", "a perdu ses ressources" },
	{ "has lost its texts: it can stop Classic's start", "a perdu ses textes : il peut emp\220cher Classic de d\216marrer" },
	{ "is older than Mac OS 9's, by an old installer: games quit", "est plus vieux que celui de Mac OS 9 : des jeux quittent" },
	{ "is not of the same version as OpenGLLibrary", "n'est pas de la m\220me version qu'OpenGLLibrary" } };

/* What programs ask Mac OS 9 for by name */
static const struct { short lib, not_in; const char *name, *why[2]; } needs[] = {
	{ L_RAVE, 0, "QuickDraw 3D RAVE", { "3D games such as Unreal do not start", "les jeux en 3D comme Unreal ne d\216marrent pas" } },
	{ L_DRAW, 0, "DrawSprocketLib", { "games that change the screen do not start", "les jeux qui changent l'\216cran ne d\216marrent pas" } },
	{ L_INPUT, 0, "InputSprocket Extension", { "Unreal and other games do not start", "Unreal et d'autres jeux ne d\216marrent pas" } },
	{ L_SOUND, 0, "SoundSprocketLib", { "some 3D games do not start", "certains jeux en 3D ne d\216marrent pas" } },
	{ L_CARBON, 0, "CarbonLib", { "programs made for Carbon do not start", "les programmes faits pour Carbon ne d\216marrent pas" } },
	{ L_LASER, 0, "LaserWriter 8", { "no PostScript printer", "pas d'imprimante PostScript" } },
	{ L_PRINT, 0, "PrintingLib", { "LaserWriter 8 does not print without it", "LaserWriter 8 n'imprime pas sans elle" } },
	{ L_OT, CLASSIC, "Open Transport", { "no network", "pas de r\216seau" } } };

/* ------------------------------------------------------------ strings */

static void c2p(const char *c, unsigned char *p)
{
	short n = strlen(c);
	BlockMoveData(c, p + 1, n);
	p[0] = n;
}
static void add(char *to, const char *c)			/* status and lines: 199 characters at most */
{
	strncat(to, c, 199 - strlen(to));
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
	w->wrong = FINE; w->version = w->libs = 0;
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

/* ticked: 1 or 0 at first, then as it was left; -1: no box */
static void new_item(short kind, short folder, const unsigned char *name, const char *why, short lib, short wrong, short ticked)
{
	Item *i = &items[nitems];
	short k;
	if (nitems >= MOST) return;
	i->kind = kind; i->folder = folder; i->why = why; i->lib = lib; i->wrong = wrong; i->ticked = ticked;
	BlockMoveData(name, i->name, name[0] + 1);
	for (k = 0; k < nbefore && ticked >= 0; k++)
		if (before[k].ticked >= 0 && before[k].kind == kind && before[k].folder == folder && EqualString(before[k].name, name, true, true))
			i->ticked = before[k].ticked;
	nitems++;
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
					new_item(ASIDE, f, name, "", -1, FINE, -1);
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

/* Classic: Tiger keeps its own copy of some extensions, without their texts. One in
   the System Folder that is no longer than it has lost its texts, and such a
   PrintingLib keeps Classic from finishing its start (found by Ptolemy-Ports) */
static Boolean textless(const unsigned char *name, const CInfoPBRec *c)
{
	Str255 path = "\120:System:Library:CoreServices:Classic Startup.app:Contents:Resources:UniversalForks:";
	CInfoPBRec tiger;
	Place root;
	if (here != CLASSIC || !c->hFileInfo.ioFlRLgLen) return false;
	path[0] = strlen((char *)path + 1);
	BlockMoveData(name + 1, path + 1 + path[0], name[0]);
	path[0] += name[0];
	root.vol = folders[ON][0].vol; root.dir = 2 /* the disk itself */;
	return info(&root, 0, path, &tiger) && tiger.hFileInfo.ioFlRLgLen >= c->hFileInfo.ioFlRLgLen;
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
	short f, i, k, u;
	u32 v = 0;
	BlockMoveData(items, before, sizeof(items));
	nbefore = nitems;
	nitems = 0;
	lib_on = 0;
	gl_all = here == CLASSIC ? 1 | 4 | 16 : 31;				/* in Classic the engine and the renderer are Tiger's */
	for (f = 0; f < 2; f++)
		for (nfiles[f] = 0, i = 1; ; i++) {
			CInfoPBRec c;
			Str63 name;
			Whole w;
			if (!info(&folders[ON][f], i, name, &c)) break;
			if ((c.hFileInfo.ioFlAttrib & 0x10) || (c.hFileInfo.ioFlFndrInfo.fdFlags & 0x4000)) continue;	/* folder, invisible */
			nfiles[f]++;
			if (!judge(&folders[ON][f], name, &c, &w)) continue;
			for (k = 0; k < NLIBS; k++)
				if (w.libs >> k & 1) lib_version[k] = w.version;
			lib_on |= w.libs;
			if (!w.wrong && textless(name, &c)) w.wrong = NO_TEXTS;
			if (w.wrong)
				new_item(DAMAGED, f, name, wrongs[w.wrong][french], -1, w.wrong, w.wrong == NO_TEXTS);
			else if ((w.libs >> L_SNDLIB & 1) && ppc9 && here != CLASSIC && w.version && w.version < 0x0360)
				new_item(DAMAGED, f, name, wrongs[TOO_OLD][french], L_SNDLIB, TOO_OLD, 0);
			else if ((u = useless(name, (const char *)&c.hFileInfo.ioFlFndrInfo.fdType, here)) >= 0)
				new_item(NEEDLESS, f, name, reasons[known[u].why][french], -1, FINE, !(known[u].where & CHOICE));
		}
	if (ppc9) {
		if (!(lib_on & gl_all))
			new_item(MISSING, 0, five, SAY("3D programs that use it do not start", "les programmes 3D qui s'en servent ne d\216marrent pas"), 0, FINE, -1);
		for (k = 0; k < 5 && (lib_on & gl_all); k++) {
			Str63 n;
			if (!(gl_all >> k & 1)) continue;
			c2p(lib_names[k], n);
			if (!(lib_on >> k & 1))
				new_item(MISSING, 0, n, SAY("OpenGL without it can stop programs", "OpenGL sans elle peut arr\220ter des programmes"), k, FINE, -1);
			else if ((lib_on & gl_all) == gl_all && lib_version[k] != lib_version[0] && !v++)
				new_item(DAMAGED, 0, n, wrongs[NOT_ALIKE][french], k, NOT_ALIKE, 0);
		}
		for (k = 0; k < (short)(sizeof(needs) / sizeof(needs[0])); k++)
			if (!(lib_on >> needs[k].lib & 1) && !(needs[k].not_in & here)) {
				Str63 n;
				c2p(needs[k].name, n);
				new_item(MISSING, 0, n, needs[k].why[french], needs[k].lib, FINE, -1);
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

static short ticked(void)
{
	short i, n = 0;
	for (i = 0; i < nitems; i++) n += items[i].ticked > 0;
	return n;
}

static void many(short n, const char *english, const char *francais)
{
	status[0] = 0;
	addn(status, n);
	add(status, n < 2 ? SAY(" file ", " fichier ") : SAY(" files ", " fichiers "));
	add(status, SAY(english, francais));
	add(status, SAY(" It counts from the next start (Special > Restart).", " Effet au prochain d\216marrage (Sp\216cial > Red\216marrer)."));
}

static void not_moved(OSErr err)
{
	status[0] = 0;
	add(status, SAY("Some could not be moved (error ", "Certains n'ont pas pu \220tre d\216plac\216s (erreur ")); addn(status, err);
	add(status, SAY("); they are where they were.", ") ; ils sont o\235 ils \216taient."));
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
		if (items[i].ticked > 0) {
			e = move(&folders[ON][items[i].folder], items[i].name, &folders[OFF][items[i].folder]);
			if (e) err = e;
			else items[i].kind = ASIDE, items[i].ticked = -1, n++;
		}
	notes_write();
	FlushVol(0, folders[ON][0].vol);
	many(n, "set aside, none deleted.", "mis de c\231t\216, aucun n'est effac\216.");
	if (err) not_moved(err);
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
	many(n, "put back.", "remis en place.");
	if (err) not_moved(err);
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
		if (it->lib < 0 && (!EqualString(found->name, it->name, false, true) || (it->wrong != NO_TYPE
				&& (c.hFileInfo.ioFlFndrInfo.fdType != like->hFileInfo.ioFlFndrInfo.fdType
				|| c.hFileInfo.ioFlFndrInfo.fdCreator != like->hFileInfo.ioFlFndrInfo.fdCreator))))
			continue;
		if (!judge(at, found->name, &c, &w) || w.wrong) continue;
		if (it->wrong == NO_TEXTS && c.hFileInfo.ioFlRLgLen <= like->hFileInfo.ioFlRLgLen) continue;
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
	const char *as = it->wrong == TOO_OLD ? SAY(" old", " vieux") : SAY(" damaged", " ab\224m\216");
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
		if (one.kind == MISSING && one.lib == 0 && !(lib_on & gl_all)) last = 4;	/* OpenGL: all its pieces, or none */
		for (k = one.lib; k <= last; k++) {
			Spec found;
			const Place *on = &folders[ON][one.folder];
			if (k >= 0 && k < 5 && !(gl_all >> k & 1)) continue;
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
	many(n, "repaired.", "r\216par\216s.");
	if (left) {
		status[0] = 0;
		if (n) { addn(status, n); add(status, SAY(" repaired. ", " r\216par\216s. ")); }
		add(status, SAY("For the rest: insert a CD or a disk with a healthy Mac OS ", "Pour le reste : ins\216rez un CD ou un disque avec un Mac OS "));
		addv(status, system_version);
		add(status, SAY(", then Repair.", " sain, puis R\216parer."));
	}
}

/* ------------------------------------------------------------ the window */

enum { LINE = 14, WIDE = 610, NAME = 38, REASON = 236, TOP = 48, FOOT = 72, BUTTON = 108 };
enum { SPACE = -1, ALL_WELL = -2, HEAD = -3 };				/* rows that are no file; HEAD - kind */

static short rows[MOST + 10], nrows, shown, first;			/* shown: how many fit; first: the one at the top */

static void text(short x, short y, const char *c) { MoveTo(x, y); DrawText((Ptr)c, 0, strlen(c)); }

static void head(char *s, short kind)						/* a group's title */
{
	static const char *const heads[][2] = { { "Missing", "Manque" }, { "Damaged or old", "Ab\224m\216 ou trop vieux" },
		{ "Not needed", "Inutile" }, { "Set aside by this program", "Mis de c\231t\216 par ce programme" } };
	add(s, heads[kind][french]);
	if (kind == NEEDLESS)
		add(s, here & CLASSIC ? SAY(" in Classic; a Mac started from this System Folder needs them",
			" dans Classic ; un Mac d\216marr\216 de ce Dossier Syst\217me en a besoin") : where);
}

static void row(short i)									/* the i-th one shown */
{
	const short y = TOP + i * LINE, r = first + i < nrows ? rows[first + i] : SPACE;
	Rect all;
	char s[200] = "";
	SetRect(&all, 13, y, WIDE - 29, y + LINE);
	EraseRect(&all);
	if (r <= HEAD) {
		TextFace(bold);
		head(s, HEAD - r);
		text(18, y + 10, s);
		TextFace(0);
	} else if (r == ALL_WELL)
		text(18, y + 10, SAY("Nothing is missing, damaged or old.", "Rien ne manque, rien n'est ab\224m\216 ni trop vieux."));
	else if (r >= 0) {
		const Item *it = &items[r];
		if (it->ticked >= 0) {
			Rect box;
			SetRect(&box, 22, y + 2, 32, y + 12);
			FrameRect(&box);
			if (it->ticked) {
				MoveTo(box.left, box.top); LineTo(box.right - 1, box.bottom - 1);
				MoveTo(box.right - 1, box.top); LineTo(box.left, box.bottom - 1);
			}
		}
		MoveTo(NAME, y + 10);
		DrawString(it->name);
		text(REASON, y + 10, it->why);
	}
}

static void draw(void)
{
	const Rect r = win->portRect;
	Rect list;
	char s[200] = "";
	short i;
	EraseRect(&r);
	TextFont(1); TextSize(10); TextFace(bold);
	add(s, "Mac OS "); addv(s, system_version); add(s, where);
	text(13, 18, s);
	TextFace(0);
	s[0] = 0;
	add(s, SAY("System Folder: ", "Dossier Syst\217me : ")); addn(s, nfiles[0]);
	add(s, SAY(" extensions and ", " extensions et ")); addn(s, nfiles[1]);
	add(s, SAY(" control panels, each one read.", " tableaux de bord, tous lus."));
	text(13, 34, s);
	SetRect(&list, 12, TOP - 1, WIDE - 28, TOP + shown * LINE + 1);
	FrameRect(&list);
	for (i = 0; i < shown; i++) row(i);
	text(13, r.bottom - FOOT + 22, status);
	DrawControls(win);
	if ((*button[SET_ASIDE])->contrlHilite != 255) {		/* the button of Return */
		Rect b = (*button[SET_ASIDE])->contrlRect;
		PenSize(3, 3);
		InsetRect(&b, -4, -4);
		FrameRoundRect(&b, 16, 16);
		PenNormal();
	}
}

static void show(void)										/* after a look: rows, size, buttons */
{
	const short room = (qd.screenBits.bounds.bottom - 90 - TOP - FOOT) / LINE;
	short i, k, high;
	nrows = 0;
	if (!count(MISSING) && !count(DAMAGED)) rows[nrows++] = ALL_WELL, rows[nrows++] = SPACE;
	for (k = 0; k < KINDS; k++) {
		if (!count(k)) continue;
		rows[nrows++] = HEAD - k;
		for (i = 0; i < nitems; i++) if (items[i].kind == k) rows[nrows++] = i;
		rows[nrows++] = SPACE;
	}
	nrows--;
	shown = nrows > room ? room : nrows < 6 ? 6 : nrows;
	if (first > nrows - shown) first = nrows > shown ? nrows - shown : 0;
	high = TOP + shown * LINE + FOOT;
	SizeWindow(win, WIDE, high, true);
	MoveControl(button[PUT_BACK], 13, high - 34);			/* what undoes stands apart, at the left */
	MoveControl(button[REPAIR], WIDE - 17 - 2 * BUTTON - 16, high - 34);
	MoveControl(button[SET_ASIDE], WIDE - 17 - BUTTON, high - 34);
	MoveControl(bar, WIDE - 28, TOP - 1);
	SizeControl(bar, 16, shown * LINE + 2);
	SetControlMaximum(bar, nrows > shown ? nrows - shown : 0);
	SetControlValue(bar, first);
	HiliteControl(button[PUT_BACK], count(ASIDE) ? 0 : 255);
	HiliteControl(button[REPAIR], count(MISSING) + count(DAMAGED) ? 0 : 255);
	HiliteControl(button[SET_ASIDE], ticked() ? 0 : 255);
	InvalRect(&win->portRect);
}

static void scroll_to(short to)
{
	short i;
	if (to > nrows - shown) to = nrows - shown;
	if (to < 0) to = 0;
	if (to == first) return;
	first = to;
	SetControlValue(bar, first);
	for (i = 0; i < shown; i++) row(i);
}

static pascal void scrolls(ControlHandle c, short part)
{
	scroll_to(first + (part == 20 ? -1 : part == 21 ? 1 : part == 22 ? 1 - shown : part == 23 ? shown - 1 : 0));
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

/* ------------------------------------------------------------ the report: plain letters, for a mail or a file */

enum { REPORT = 30000 };

static void put(char *t, const char *c)						/* what does not fit is left out */
{
	const char *p;
	char *e = t + strlen(t);
	for (p = c; *p && e < t + REPORT - 2; p++) {
		const char l = (unsigned char)*p < 0x80 ? *p : plain(*p);
		if (l) *e++ = l;
	}
	*e = 0;
}

/* The window's words; "whole": then every file seen, with its type, creator and version */
static char *report(Boolean whole_folder)
{
	char *t = (char *)NewPtrClear(REPORT), s[200];
	short i, k, f, on;
	if (!t) return 0;
	s[0] = 0; add(s, "System Folder Cleaner 2\rMac OS "); addv(s, system_version); add(s, where); add(s, "\r"); put(t, s);
	put(t, SAY("x: ticked, o: not\r", "x : coch\216, o : non coch\216\r"));
	for (k = 0; k < KINDS; k++) {
		if (!count(k)) continue;
		s[0] = 0; add(s, "\r"); head(s, k); add(s, "\r"); put(t, s);
		for (i = 0; i < nitems; i++)
			if (items[i].kind == k) {
				s[0] = 0; add(s, items[i].ticked > 0 ? "  x " : items[i].ticked ? "    " : "  o "); addp(s, items[i].name);
				if (*items[i].why) { add(s, ": "); add(s, items[i].why); }
				add(s, "\r"); put(t, s);
			}
	}
	if (*status) { put(t, "\r"); put(t, status); put(t, "\r"); }
	for (on = ON; on <= OFF && whole_folder; on++)
		for (f = 0; f < 2; f++) {
			CInfoPBRec c;
			Str63 name;
			Whole w;
			put(t, on == OFF ? "\rTurned off: " : "\r"); put(t, folder_names[f]); put(t, "\r");
			for (i = 1; folders[on][f].dir && info(&folders[on][f], i, name, &c); i++) {
				if (c.hFileInfo.ioFlAttrib & 0x10) continue;
				s[0] = 0; add(s, "  "); addp(s, name); add(s, "  ");
				strncat(s, (char *)&c.hFileInfo.ioFlFndrInfo.fdType, 4); add(s, "/"); strncat(s, (char *)&c.hFileInfo.ioFlFndrInfo.fdCreator, 4);
				if (judge(&folders[on][f], name, &c, &w) && w.version) { add(s, "  "); addv(s, w.version); }
				add(s, "  "); addn(s, (c.hFileInfo.ioFlLgLen + c.hFileInfo.ioFlRLgLen + 1023) / 1024); add(s, "K\r");
				put(t, s);
			}
		}
	return t;
}

static void copy_report(void)								/* Edit > Copy */
{
	char *t = report(false);
	if (!t) return;
	ZeroScrap();
	PutScrap(strlen(t), 'TEXT', t);
	DisposePtr(t);
}

/* File > Save Report: in the folder "debug" of a shared folder, else on the desktop */
static void save_report(void)
{
	Place at = { 0, 0 };
	Str63 name;
	Str255 volume;
	unsigned long now;
	DateTimeRec d;
	short v, rn, i;
	long n;
	char *t;
	OSErr err = memFullErr;
	SetCursor(*GetCursor(4));
	for (v = 1; !at.dir; v++) {
		HParamBlockRec p;
		CInfoPBRec c;
		Place root;
		memset(&p, 0, sizeof(p));
		p.volumeParam.ioVolIndex = v; p.volumeParam.ioNamePtr = volume;
		if (PBHGetVInfoSync(&p)) break;
		root.vol = p.volumeParam.ioVRefNum; root.dir = 2;
		c2p("debug", name);
		if (info(&root, 0, name, &c) && (c.hFileInfo.ioFlAttrib & 0x10)) at.vol = root.vol, at.dir = c.dirInfo.ioDrDirID;
	}
	if (!at.dir) FindFolder((short)0x8000, 'desk', true, &at.vol, &at.dir), volume[0] = 0;
	GetDateTime(&now); SecondsToDate(now, &d);
	c2p("Cleaner-MMDDHHMM.txt", name);
	{
		const short part[4] = { d.month, d.day, d.hour, d.minute };
		for (i = 0; i < 4; i++) name[9 + 2 * i] = '0' + part[i] / 10, name[10 + 2 * i] = '0' + part[i] % 10;
	}
	if ((t = report(true)) != 0) {
		n = strlen(t);
		HDelete(at.vol, at.dir, name);
		if ((err = HCreate(at.vol, at.dir, name, 'ttxt', 'TEXT')) == noErr && (err = HOpen(at.vol, at.dir, name, fsRdWrPerm, &rn)) == noErr) {
			err = FSWrite(rn, &n, t);
			FSClose(rn);
		}
		FlushVol(0, at.vol);
		DisposePtr(t);
	}
	status[0] = 0;
	if (err) { add(status, SAY("The report could not be written (error ", "Le compte rendu n'a pas pu \220tre \216crit (erreur ")); addn(status, err); add(status, ")."); }
	else {
		add(status, SAY("Report: ", "Compte rendu : ")); addp(status, name);
		if (volume[0]) { add(status, SAY(", in the folder debug of ", ", dans le dossier debug de ")); addp(status, volume); add(status, "."); }
		else add(status, SAY(", on the desktop.", ", sur le bureau."));
	}
	InvalRect(&win->portRect);
	InitCursor();
}

static void about(void)
{
	Str255 a, b;
	c2p(SAY("For Mac OS in ShapeShiftShaver, Basilisk II and Classic. It deletes nothing.",
			"Pour Mac OS dans ShapeShiftShaver, Basilisk II et Classic. Il n'efface rien."), a);
	c2p(SAY("Alexandre Lollini, 2026, with Claude. Free software, GNU GPL 2 or later.",
			"Alexandre Lollini, 2026, avec Claude. Logiciel libre, GNU GPL 2 ou suivantes."), b);
	ParamText(a, b, "\p", "\p");
	Alert(128, 0);
}

static void menu(long choice)
{
	const short m = choice >> 16, i = choice & 0xffff;
	if (m == 128 && i == 1) about();
	else if (m == 128) { Str255 n; GetMenuItemText(GetMenuHandle(128), i, n); OpenDeskAcc(n); }
	else if (m == 129 && i == 1) save_report();
	else if (m == 129) done = true;
	else if (m == 130 && i == 4) copy_report();
	HiliteMenu(0);
}

static pascal OSErr quit_event(const AppleEvent *e, AppleEvent *reply, long ref) { done = true; return noErr; }
static pascal OSErr other_event(const AppleEvent *e, AppleEvent *reply, long ref) { return noErr; }

static void machine(void)									/* where are we? in which language? */
{
	long r = GetScriptManagerVariable(40 /* smRegionCode */);
	french = r == 1 || r == 6 || r == 11 || r == 18 || r == 98;	/* France, Belgium, Canada, Switzerland */
#ifdef FRENCH
	french = 1;												/* (lab) */
#endif
	if (!Gestalt('SSSi', &r) && r) {						/* ShapeShiftShaver and our Basilisk II: a line that begins with their name */
		const char *s = (const char *)r;
		short i;
		add(where, SAY(" in ", " dans "));
		for (i = 0; s[i] && !(s[i] == ' ' && s[i + 1] == ';') && i < 40; i++) ;
		strncat(where, s, i);
		here = !memcmp(s, "ShapeShift", 10) ? SSS : !memcmp(s, "Basilisk", 8) ? BASILISK : 0;
	} else if (!Gestalt('bbox', &r) && (r & 1))
		here = CLASSIC, add(where, SAY(" in Classic", " dans Classic"));
	else
		add(where, SAY(", on a Mac this program does not know: no driver is called needless",
			", sur un Mac inconnu de ce programme : aucun pilote n'y est dit inutile"));
#ifdef PRETEND												/* (lab: the list for another machine) */
	here = PRETEND;
#endif
	system_version = !Gestalt('sysv', &r) ? r : 0;
	ppc9 = !Gestalt('sysa', &r) && r == 2 && system_version >= 0x0900;
}

int main(void)
{
	static const RGBColor grey = { 0xdddd, 0xdddd, 0xdddd };
	const char *titles[3];
	MenuHandle m;
	Rect r;
	short f, i;
	InitGraf(&qd.thePort); InitFonts(); InitWindows(); InitMenus(); TEInit(); InitDialogs(0); InitCursor();
	machine();
	titles[PUT_BACK] = SAY("Put Back", "Remettre"); titles[REPAIR] = SAY("Repair", "R\216parer"); titles[SET_ASIDE] = SAY("Set Aside", "Mettre de c\231t\216");
	m = NewMenu(128, "\001\024");
	AppendMenu(m, french ? "\p\310 propos de System Folder Cleaner\311;(-" : "\pAbout System Folder Cleaner\311;(-");
	AppendResMenu(m, 'DRVR'); InsertMenu(m, 0);
	m = NewMenu(129, french ? "\pFichier" : "\pFile");
	AppendMenu(m, french ? "\pEnregistrer le compte rendu/S;(-;Fermer/W;Quitter/Q" : "\pSave Report/S;(-;Close/W;Quit/Q"); InsertMenu(m, 0);
	m = NewMenu(130, french ? "\p\203dition" : "\pEdit");
	AppendMenu(m, french ? "\p(Annuler/Z;(-;(Couper/X;Copier/C;(Coller/V" : "\p(Undo/Z;(-;(Cut/X;Copy/C;(Paste/V"); InsertMenu(m, 0);
	DrawMenuBar();
	AEInstallEventHandler('aevt', 'quit', NewAEEventHandlerUPP(quit_event), 0, false);
	AEInstallEventHandler('aevt', 'oapp', NewAEEventHandlerUPP(other_event), 0, false);
	for (i = 0; i < 2; i++)
		for (f = 0; f < 2; f++)
			if (FindFolder((short)0x8000, folder_types[i][f], false, &folders[i][f].vol, &folders[i][f].dir)) folders[i][f].dir = 0;
	SetRect(&r, 0, 0, WIDE, 200);
	OffsetRect(&r, (qd.screenBits.bounds.right - WIDE) / 2, 50);
	win = NewCWindow(0, &r, "\pSystem Folder Cleaner", false, noGrowDocProc, (WindowPtr)-1, true, 0);
	SetPort(win);
	RGBBackColor((RGBColor *)&grey);
	for (i = 0; i < 3; i++) {
		Str31 t;
		c2p(titles[i], t);
		SetRect(&r, 0, 0, BUTTON, 20);
		button[i] = NewControl(win, &r, t, true, 0, 0, 1, pushButProc, 0);
	}
	SetRect(&r, 0, 0, 16, 100);
	bar = NewControl(win, &r, "\p", true, 0, 0, 0, scrollBarProc, 0);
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
					Point at = e.where;
					short part;
					GlobalToLocal(&at);
					part = FindControl(at, w, &c);
					if (part && c == bar && part == 129 /* the thumb */) {
						TrackControl(c, at, 0);
						i = GetControlValue(bar);
						scroll_to(i);
					} else if (part && c == bar)
						TrackControl(c, at, NewControlActionProc(scrolls));
					else if (part) {
						if (TrackControl(c, at, 0))
							for (i = 0; i < 3; i++) if (c == button[i]) press(i);
					} else if (at.h > 12 && at.h < WIDE - 28 && at.v >= TOP && (i = (at.v - TOP) / LINE) < shown
							&& first + i < nrows && rows[first + i] >= 0 && items[rows[first + i]].ticked >= 0) {	/* a line with a box */
						items[rows[first + i]].ticked ^= 1;
						row(i);
						if (((*button[SET_ASIDE])->contrlHilite != 255) != (ticked() > 0)) show();
					}
				}
			}
			break;
		case keyDown:
		case autoKey: {
			const char k = e.message & 255;
			if (e.modifiers & cmdKey) { if (k == '.') done = true; else if (e.what == keyDown) menu(MenuKey(k)); }
			else if ((k == '\r' || k == 3) && e.what == keyDown) press(SET_ASIDE);
			else if (k == 27) done = true;
			else if (k == 30 || k == 31) scroll_to(first + (k == 30 ? -1 : 1));		/* the arrows */
			else if (k == 11 || k == 12) scroll_to(first + (k == 11 ? 1 - shown : shown - 1));	/* page up, page down */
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
