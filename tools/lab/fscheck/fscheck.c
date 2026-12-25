/* fscheck.c - FSCheck: the same File Manager calls on the startup disk (Mac
 * OS's own HFS code: the yardstick) and on the shared folder "Unix" (our
 * extfs.cpp), the answers side by side (r77, old-code review; lab only).
 * Works in a folder of its own, "FSCheck tmp", at the top of each volume,
 * and writes FSCheck.txt next to itself: lines "same" or "DIFF". A dated or
 * numbered answer is turned into a relation first ("id kept", "= parent"),
 * so that two right volumes give the same text. */
#include <Quickdraw.h>
#include <Windows.h>
#include <Dialogs.h>
#include <Files.h>
#include <Memory.h>
#include <OSUtils.h>
#include <Resources.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdarg.h>

#define MAXL 400
typedef struct { char name[44], val[84]; } Answer;
static Answer *L[2];
static int n[2], col;
static short vref;
static long dir;			/* "FSCheck tmp" on the volume under test */
static char big[70000];

static void note(const char *name, const char *fmt, ...)
{
	va_list a;
	Answer *l;
	if (n[col] >= MAXL) return;
	l = &L[col][n[col]++];
	strncpy(l->name, name, sizeof(l->name) - 1);
	va_start(a, fmt); vsnprintf(l->val, sizeof(l->val), fmt, a); va_end(a);
}
static unsigned char *P(const char *s)		/* C -> Pascal, a few at a time */
{
	static unsigned char b[8][256];
	static int k;
	unsigned char *p = b[k++ & 7];
	size_t len = strlen(s);
	p[0] = (unsigned char)len; memcpy(p + 1, s, len);
	return p;
}

/* --- calls, by folder ID */
static OSErr create(long d, const char *name)
{
	HParamBlockRec p; memset(&p, 0, sizeof(p));
	p.fileParam.ioNamePtr = P(name); p.fileParam.ioVRefNum = vref; p.fileParam.ioDirID = d;
	return PBHCreateSync(&p);
}
static OSErr mkdr(long d, const char *name, long *id)
{
	HParamBlockRec p; OSErr e; memset(&p, 0, sizeof(p));
	p.fileParam.ioNamePtr = P(name); p.fileParam.ioVRefNum = vref; p.fileParam.ioDirID = d;
	e = PBDirCreateSync(&p); if (id) *id = p.fileParam.ioDirID;
	return e;
}
static OSErr del(long d, const char *name)
{
	HParamBlockRec p; memset(&p, 0, sizeof(p));
	p.fileParam.ioNamePtr = P(name); p.fileParam.ioVRefNum = vref; p.fileParam.ioDirID = d;
	return PBHDeleteSync(&p);
}
static OSErr ren(long d, const char *from, const char *to)
{
	HParamBlockRec p; memset(&p, 0, sizeof(p));
	p.ioParam.ioNamePtr = P(from); p.ioParam.ioVRefNum = vref; p.fileParam.ioDirID = d;
	p.ioParam.ioMisc = (Ptr)P(to);
	return PBHRenameSync(&p);
}
static OSErr move(long d, const char *name, long to)
{
	CMovePBRec p; memset(&p, 0, sizeof(p));
	p.ioNamePtr = P(name); p.ioVRefNum = vref; p.ioDirID = d; p.ioNewDirID = to;
	return PBCatMoveSync(&p);
}
static OSErr opn(int rf, long d, const char *name, int perm, short *ref)
{
	HParamBlockRec p; OSErr e; memset(&p, 0, sizeof(p));
	p.ioParam.ioNamePtr = P(name); p.ioParam.ioVRefNum = vref; p.ioParam.ioPermssn = perm;
	p.fileParam.ioDirID = d;
	e = rf ? PBHOpenRFSync(&p) : PBHOpenDFSync(&p);
	*ref = p.ioParam.ioRefNum;
	return e;
}
static OSErr lock(long d, const char *name, int on)
{
	HParamBlockRec p; memset(&p, 0, sizeof(p));
	p.fileParam.ioNamePtr = P(name); p.fileParam.ioVRefNum = vref; p.fileParam.ioDirID = d;
	return on ? PBHSetFLockSync(&p) : PBHRstFLockSync(&p);
}
static OSErr rdwr(int wr, short ref, void *buf, long want, short mode, long off, long *got, long *pos)
{
	ParamBlockRec p; OSErr e; memset(&p, 0, sizeof(p));
	p.ioParam.ioRefNum = ref; p.ioParam.ioBuffer = buf; p.ioParam.ioReqCount = want;
	p.ioParam.ioPosMode = mode; p.ioParam.ioPosOffset = off;
	e = wr ? PBWriteSync(&p) : PBReadSync(&p);
	if (got) *got = p.ioParam.ioActCount;
	if (pos) *pos = p.ioParam.ioPosOffset;
	return e;
}
static OSErr info(long d, const char *name, short idx, CInfoPBRec *c, unsigned char *out)
{
	memset(c, 0, sizeof(*c));
	if (name) memcpy(out, P(name), strlen(name) + 1); else out[0] = 0;
	c->hFileInfo.ioNamePtr = out; c->hFileInfo.ioVRefNum = vref;
	c->hFileInfo.ioFDirIndex = idx; c->hFileInfo.ioDirID = d;
	return PBGetCatInfoSync(c);
}
static long eofof(short ref) { long e = -1; return GetEOF(ref, &e) == noErr ? e : -999; }
static long posof(short ref) { long e = -1; return GetFPos(ref, &e) == noErr ? e : -999; }

/* --- the tests */
static void t_create(void)
{
	long id;
	note("create a file", "%d", create(dir, "alpha"));
	note("create it again", "%d", create(dir, "alpha"));
	note("create it in capitals", "%d", create(dir, "ALPHA"));
	note("create a folder", "%d", mkdr(dir, "folder", &id));
	note("folder of a file's name", "%d", mkdr(dir, "alpha", &id));
	note("file of a folder's name", "%d", create(dir, "folder"));
	note("create in a folder that is not there", "%d", create(987654, "x"));
	note("name of 31 characters", "%d", create(dir, "0123456789012345678901234567890"));
	note("name of 32 characters", "%d", create(dir, "01234567890123456789012345678901"));
	note("name of 60 characters", "%d", create(dir, "012345678901234567890123456789012345678901234567890123456789"));
	note("path, folder of 60 characters", "%d", create(dir, ":012345678901234567890123456789012345678901234567890123456789:x"));
	note("path :folder:beta", "%d", create(dir, ":folder:beta"));
	note("path :alpha:x (alpha is a file)", "%d", create(dir, ":alpha:x"));
	note("path :nothing:x", "%d", create(dir, ":nothing:x"));
	note("path :folder::gamma", "%d", create(dir, ":folder::gamma"));
	note("delete gamma", "%d", del(dir, "gamma"));
}
static void t_rw(void)
{
	short r, r2; long got, pos, k; OSErr e; int i; FCBPBRec f; unsigned char nm[64]; CInfoPBRec c;
	for (i = 0; i < 26 * 10; i++) big[i] = i % 13 == 12 ? 13 : 'a' + i % 26;
	note("open data, current permission", "%d", opn(0, dir, "alpha", fsCurPerm, &r));
	e = rdwr(1, r, big, 100, fsAtMark, 0, &got, &pos); note("write 100", "%d got %ld pos %ld", e, got, pos);
	memset(&f, 0, sizeof(f)); f.ioNamePtr = nm; f.ioRefNum = r;
	e = PBGetFCBInfoSync(&f); note("its FCB after the write", "%d eof %ld mark %ld flags %04x", e, (long)f.ioFCBEOF, (long)f.ioFCBCrPs, f.ioFCBFlags & 0xff00);
	note("  parent and name in the FCB", "%s %.*s", f.ioFCBParID == dir ? "= folder" : "other", nm[0], nm + 1);
	note("end of file", "%ld mark %ld", eofof(r), posof(r));
	e = info(dir, "alpha", 0, &c, nm); note("catalogue while open", "%d size %ld attrib %02x ref %s", e, (long)c.hFileInfo.ioFlLgLen, c.hFileInfo.ioFlAttrib & 0xfd, c.hFileInfo.ioFRefNum == r ? "= ours" : c.hFileInfo.ioFRefNum ? "other" : "0");
	e = rdwr(0, r, big + 1000, 50, fsFromStart, 80, &got, &pos); note("read 50 at 80 of 100", "%d got %ld pos %ld", e, got, pos);
	e = rdwr(0, r, big + 1000, 50, fsAtMark, 0, &got, &pos); note("read at the end", "%d got %ld pos %ld", e, got, pos);
	e = rdwr(0, r, big + 1000, 0, fsAtMark, 0, &got, &pos); note("read 0 bytes at the end", "%d got %ld", e, got);
	e = rdwr(0, r, big + 1000, 10, fsFromStart, 500, &got, &pos); note("read from past the end", "%d got %ld pos %ld", e, got, pos);
	e = rdwr(0, r, big + 1000, 10, fsFromStart, -5, &got, &pos); note("read from -5", "%d got %ld", e, got);
	memset(big + 1000, 0, 100);
	e = rdwr(0, r, big + 1000, 60, fsFromStart | 0x80 | (13 << 8), 0, &got, &pos); note("read to a return (newline mode)", "%d got %ld pos %ld", e, got, pos);
	e = rdwr(0, r, big + 1000, 60, fsAtMark | 0x80 | (13 << 8), 0, &got, &pos); note("  the next line", "%d got %ld pos %ld", e, got, pos);
	e = rdwr(0, r, big + 1000, 5, fsAtMark | 0x80 | (13 << 8), 0, &got, &pos); note("  5 bytes, no return in them", "%d got %ld pos %ld", e, got, pos);
	note("mark to 30", "%d mark %ld", SetFPos(r, fsFromStart, 30), posof(r));
	note("mark 10 before the end", "%d mark %ld", SetFPos(r, fsFromLEOF, -10), posof(r));
	note("mark 5 on", "%d mark %ld", SetFPos(r, fsFromMark, 5), posof(r));
	note("mark to 500 (past the end)", "%d mark %ld", SetFPos(r, fsFromStart, 500), posof(r));
	SetFPos(r, fsFromStart, 20);
	note("mark 50 back from 20", "%d mark %ld", SetFPos(r, fsFromMark, -50), posof(r));
	SetFPos(r, fsFromStart, 90);
	note("end cut to 40, mark was 90", "%d eof %ld mark %ld", SetEOF(r, 40), eofof(r), posof(r));
	e = rdwr(1, r, big, 5, fsFromStart, 60, &got, &pos); note("write 5 at 60 of 40", "%d got %ld pos %ld eof %ld", e, got, pos, eofof(r));
	note("end moved to 300", "%d eof %ld", SetEOF(r, 300), eofof(r));
	note("end moved to -1", "%d eof %ld", SetEOF(r, -1), eofof(r));
	e = rdwr(1, r, big, 5, fsFromStart, -5, &got, &pos); note("write at -5", "%d got %ld", e, got);
	k = 77; e = Allocate(r, &k); note("allocate 77 bytes", "%d", e);
	/* a second path to the same file */
	e = opn(0, dir, "alpha", fsRdPerm, &r2); note("second path, to read", "%d", e);
	rdwr(1, r, big, 100, fsFromLEOF, 0, &got, &pos);
	note("  sees what the first adds", "eof %ld", eofof(r2));
	e = rdwr(1, r2, big, 5, fsFromStart, 0, &got, &pos); note("  writing by it", "%d got %ld", e, got);
	note("  cutting by it", "%d", SetEOF(r2, 10));
	note("  closing it", "%d", FSClose(r2));
	e = opn(0, dir, "alpha", fsCurPerm, &r2); note("second path, current permission", "%d ref %s", e, r2 == r ? "= first" : r2 ? "new" : "0"); if (e == noErr) FSClose(r2);
	e = opn(0, dir, "alpha", fsRdWrPerm, &r2); note("second path, read and write", "%d ref %s", e, r2 == r ? "= first" : r2 ? "new" : "0"); if (e == noErr) FSClose(r2);
	e = opn(0, dir, "alpha", fsRdWrShPerm, &r2); note("second path, shared", "%d ref %s", e, r2 == r ? "= first" : r2 ? "new" : "0"); if (e == noErr) FSClose(r2);
	note("delete it while open", "%d", del(dir, "alpha"));
	note("  still there", "%d", info(dir, "alpha", 0, &c, nm));
	note("rename it while open", "%d", ren(dir, "alpha", "alpha2"));
	e = rdwr(1, r, big, 7, fsFromStart, 0, &got, &pos); note("  write on", "%d got %ld", e, got);
	note("  and back", "%d", ren(dir, "alpha2", "alpha"));
	note("close", "%d", FSClose(r));
	note("close again", "%d", FSClose(r));
	create(dir, "alpha");				/* (there again if it could be deleted) */
	opn(0, dir, "alpha", fsCurPerm, &r); rdwr(1, r, big, 300, fsFromStart, 0, &got, &pos); FSClose(r);
	e = rdwr(1, r, big, 5, fsAtMark, 0, &got, &pos); note("write when closed", "%d", e);
	e = opn(0, dir, "alpha", fsRdPerm, &r); note("open to read", "%d", e);
	e = rdwr(1, r, big, 5, fsAtMark, 0, &got, &pos); note("  write", "%d got %ld", e, got);
	note("  cut", "%d", SetEOF(r, 1)); FSClose(r);
	e = opn(0, dir, "alpha", fsWrPerm, &r); note("open to write", "%d", e);
	e = rdwr(0, r, big + 1000, 5, fsFromStart, 0, &got, &pos); note("  read", "%d got %ld", e, got); FSClose(r);
	e = opn(0, dir, "folder", fsRdPerm, &r); note("open a folder", "%d", e); if (e == noErr) FSClose(r);
	e = opn(0, dir, "nothing", fsRdPerm, &r); note("open what is not there", "%d", e); if (e == noErr) FSClose(r);
	e = opn(0, 987654, "nothing", fsRdPerm, &r); note("open in a folder that is not there", "%d", e); if (e == noErr) FSClose(r);
	e = opn(0, dir, ":nothing:x", fsRdPerm, &r); note("open :nothing:x", "%d", e); if (e == noErr) FSClose(r);
	e = opn(0, dir, ":alpha:x", fsRdPerm, &r); note("open :alpha:x (a file)", "%d", e); if (e == noErr) FSClose(r);
}
static void t_rsrc(void)
{
	short r; long got, pos; OSErr e; unsigned char nm[64]; CInfoPBRec c; Handle h; int i;
	create(dir, "rf");
	e = opn(1, dir, "rf", fsRdPerm, &r); note("resource fork, to read, none yet", "%d eof %ld", e, eofof(r)); if (e == noErr) FSClose(r);
	e = opn(1, dir, "rf", fsCurPerm, &r); note("resource fork, current permission", "%d", e);
	e = rdwr(1, r, big, 50000, fsAtMark, 0, &got, &pos); note("  write 50000", "%d got %ld eof %ld", e, got, eofof(r));
	note("  cut to 300", "%d eof %ld mark %ld", SetEOF(r, 300), eofof(r), posof(r));
	e = info(dir, "rf", 0, &c, nm); note("  catalogue while open", "%d rsrc %ld data %ld attrib %02x", e, (long)c.hFileInfo.ioFlRLgLen, (long)c.hFileInfo.ioFlLgLen, c.hFileInfo.ioFlAttrib & 0xfd);
	note("  delete while open", "%d", del(dir, "rf"));
	FSClose(r);
	e = info(dir, "rf", 0, &c, nm); note("  catalogue when closed", "%d rsrc %ld data %ld", e, (long)c.hFileInfo.ioFlRLgLen, (long)c.hFileInfo.ioFlLgLen);
	del(dir, "rf");
	/* the Resource Manager */
	HCreateResFile(vref, dir, P("res"));
	note("make a resource file", "%d", ResError());
	r = HOpenResFile(vref, dir, P("res"), fsRdWrPerm); note("open it", "%d", ResError());
	for (i = 0; i < 40; i++) { h = NewHandle(500 + i * 37); memset(*h, i, GetHandleSize(h)); AddResource(h, 'TeSt', 128 + i, P("r")); }
	note("40 resources added", "%d", ResError());
	RemoveResource(Get1Resource('TeSt', 130)); note("one removed", "%d", ResError());
	CloseResFile(r); note("closed", "%d", ResError());
	r = HOpenResFile(vref, dir, P("res"), fsRdPerm); i = Count1Resources('TeSt'); note("counted after", "%d", i);
	{ short a = HOpenResFile(vref, dir, P("res"), fsCurPerm), a2 = HOpenResFile(vref, dir, P("res"), fsCurPerm);
	  note("opened twice to write", "%s", a == a2 && a > 0 ? "one and the same" : a > 0 && a2 > 0 ? "TWO MAPS" : "refused"); if (a > 0) CloseResFile(a); if (a2 > 0 && a2 != a) CloseResFile(a2); }
	UseResFile(r);
	h = Get1Resource('TeSt', 150); note("number 150", "%s size %ld byte %d", h ? "there" : "none", h ? GetHandleSize(h) : 0L, h ? **h : -1);
	CloseResFile(r); del(dir, "res");
}
static void t_names(void)
{
	long sub, in, id2; unsigned char nm[64]; CInfoPBRec c; OSErr e; short r; long got;
	note("rename to a name in use", "%d", (create(dir, "one"), create(dir, "two"), ren(dir, "one", "two")));
	note("change of case only", "%d", ren(dir, "one", "One"));
	e = info(dir, "one", 0, &c, nm); note("  found in small letters", "%d", e);
	note("rename to its own name", "%d", ren(dir, "One", "One"));
	create(dir, ":folder:beta"); note("rename :folder:beta to beta 2", "%d", ren(dir, ":folder:beta", "beta 2"));
	{ long f = 0; if (info(dir, "folder", 0, &c, nm) == noErr) f = c.dirInfo.ioDrDirID;
	  note("  it is", "%s", info(f, "beta 2", 0, &c, nm) == noErr ? "in its folder" : info(dir, "beta 2", 0, &c, nm) == noErr ? "MOVED OUT" : "nowhere"); del(f, "beta 2"); del(f, "beta"); del(dir, "beta 2"); }
	note("rename One to :folder:x", "%d", ren(dir, "One", ":folder:x")); ren(dir, ":folder:x", "One"); ren(dir, "x", "One");
	note("rename what is not there", "%d", ren(dir, "nothing", "three"));
	note("rename to 40 characters", "%d", ren(dir, "One", "0123456789012345678901234567890123456789"));
	/* folders: what is inside keeps its ID */
	mkdr(dir, "outer", &sub); mkdr(sub, "inner", &in); create(in, "doc");
	opn(0, in, "doc", fsCurPerm, &r);
	note("rename a folder with a folder inside", "%d", ren(dir, "outer", "Outer 2"));
	e = info(sub, 0, -1, &c, nm); note("  the folder by its ID", "%d %.*s parent %s", e, nm[0], nm + 1, c.dirInfo.ioDrParID == dir ? "right" : "WRONG");
	e = info(in, 0, -1, &c, nm); note("  the one inside by its ID", "%d %.*s parent %s", e, nm[0], nm + 1, c.dirInfo.ioDrParID == sub ? "right" : "WRONG");
	e = info(in, "doc", 0, &c, nm); note("  the document in it", "%d parent %s", e, c.hFileInfo.ioFlParID == in ? "right" : "WRONG");
	note("  a new document in it", "%d", create(in, "doc 2"));
	e = rdwr(1, r, big, 30, fsAtMark, 0, &got, 0); note("  writing in the open one", "%d got %ld", e, got);
	mkdr(dir, "place", &id2);
	note("move the folder", "%d", move(dir, "Outer 2", id2));
	e = info(sub, 0, -1, &c, nm); note("  the folder by its ID", "%d %.*s parent %s", e, nm[0], nm + 1, c.dirInfo.ioDrParID == id2 ? "right" : "WRONG");
	e = info(in, 0, -1, &c, nm); note("  the one inside by its ID", "%d %.*s parent %s", e, nm[0], nm + 1, c.dirInfo.ioDrParID == sub ? "right" : "WRONG");
	note("  a new document in it", "%d", create(in, "doc 3"));
	FSClose(r);
	note("move it where it is", "%d", move(id2, "Outer 2", id2));
	note("move it to a folder not there", "%d", move(id2, "Outer 2", 987654));
	note("move a folder into itself", "%d", move(id2, "Outer 2", in));
	note("move a file onto its name", "%d", (create(id2, "two"), move(dir, "two", id2)));
	note("delete a folder that is not empty", "%d", del(id2, "Outer 2"));
	del(in, "doc"); del(in, "doc 2"); del(in, "doc 3"); 
	note("delete the inner folder", "%d", del(sub, "inner"));
	note("delete the outer folder", "%d", del(id2, "Outer 2"));
	e = info(in, 0, -1, &c, nm); note("  the inner one by its ID", "%d", e);
	del(id2, "two"); del(dir, "place"); del(dir, "One"); del(dir, "one"); del(dir, "two");
}
static void t_index(void)
{
	long d, id; int i, k; CInfoPBRec c; unsigned char nm[64]; OSErr e; HParamBlockRec p;
	static const char *f[] = { "delta", "Bravo", "alfa", "Echo", "charlie", "2 two", "10 ten" };
	mkdr(dir, "list", &d);
	for (i = 0; i < 7; i++) if (i & 1) mkdr(d, f[i], &id); else create(d, f[i]);
	info(d, 0, -1, &c, nm); note("items in the folder", "%d", c.dirInfo.ioDrNmFls);
	for (i = 1; i <= 8; i++) { char s[44]; e = info(d, 0, i, &c, nm); sprintf(s, "item %d", i); note(s, "%d %.*s%s", e, e ? 0 : nm[0], nm + 1, !e && (c.hFileInfo.ioFlAttrib & 16) ? " (folder)" : ""); }
	for (i = 1; i <= 5; i++) {
		char s[44]; memset(&p, 0, sizeof(p)); nm[0] = 0;
		p.fileParam.ioNamePtr = nm; p.fileParam.ioVRefNum = vref; p.fileParam.ioDirID = d; p.fileParam.ioFDirIndex = i;
		e = PBHGetFInfoSync(&p); sprintf(s, "GetFInfo, index %d", i); note(s, "%d %.*s", e, e ? 0 : nm[0], nm + 1);
	}
	create(d, "one more"); info(d, 0, -1, &c, nm); note("items after one more", "%d", c.dirInfo.ioDrNmFls);
	for (i = k = 0; (e = info(d, 0, 1, &c, nm)) == noErr && k < 20; k++) { nm[nm[0] + 1] = 0; if (del(d, (char *)nm + 1)) break; }
	note("deleting the first until none", "%d deleted, then %d", k, e);
	del(dir, "list");
}
static void t_info(void)
{
	CInfoPBRec c; unsigned char nm[64]; OSErr e; long now; FSSpec s;
	create(dir, "info"); GetDateTime((unsigned long *)&now);
	e = info(dir, "info", 0, &c, nm);
	note("dates of a new file", "%d made %s changed %s", e, labs((long)c.hFileInfo.ioFlCrDat - now) < 10 ? "now" : "?", labs((long)c.hFileInfo.ioFlMdDat - now) < 10 ? "now" : "?");
	c.hFileInfo.ioFlFndrInfo.fdType = 'TEXT'; c.hFileInfo.ioFlFndrInfo.fdCreator = 'ttxt'; c.hFileInfo.ioFlFndrInfo.fdFlags = 0x2000;
	c.hFileInfo.ioFlMdDat = 2900000000UL; c.hFileInfo.ioDirID = dir;
	note("set type, stationery, date", "%d", PBSetCatInfoSync(&c));
	e = info(dir, "info", 0, &c, nm); note("  read back", "%d type %s flags %04x date %s", e, c.hFileInfo.ioFlFndrInfo.fdType == 'TEXT' ? "TEXT" : "?", c.hFileInfo.ioFlFndrInfo.fdFlags & 0xfffe, c.hFileInfo.ioFlMdDat == 2900000000UL ? "kept" : "?");
	note("lock it", "%d", lock(dir, "info", 1));
	info(dir, "info", 0, &c, nm); note("  attributes", "%02x", c.hFileInfo.ioFlAttrib & 0xfd);
	note("  delete it", "%d", del(dir, "info"));
	{ short r; e = opn(0, dir, "info", fsRdWrPerm, &r); note("  open to write", "%d", e); if (e == noErr) FSClose(r);
	  e = opn(0, dir, "info", fsCurPerm, &r); note("  open, current permission", "%d", e); if (e == noErr) { long g; e = rdwr(1, r, big, 5, 0, 0, &g, 0); note("    write", "%d", e); FSClose(r); } }
	note("  rename it", "%d", ren(dir, "info", "info 2")); ren(dir, "info 2", "info");
	{ long f; mkdr(dir, "to", &f); note("  move it", "%d", move(dir, "info", f)); move(f, "info", dir); lock(f, "info", 0); del(f, "info"); del(dir, "to"); }
	note("lock a folder", "%d", lock(dir, "folder", 1)); lock(dir, "folder", 0);
	note("unlock", "%d", lock(dir, "info", 0)); lock(dir, "info 2", 0);
	note("FSMakeFSSpec, there", "%d parent %s", (e = FSMakeFSSpec(vref, dir, P("folder"), &s)), s.parID == dir ? "right" : "WRONG");
	note("FSMakeFSSpec, new name", "%d parent %s", (e = FSMakeFSSpec(vref, dir, P("new"), &s)), s.parID == dir ? "right" : "WRONG");
	note("FSMakeFSSpec, folder not there", "%d", FSMakeFSSpec(vref, dir, P(":no:new"), &s));
	note("FSMakeFSSpec, folder ID not there", "%d", FSMakeFSSpec(vref, 987654, P("new"), &s));
	note("folder made in one not there", "%d", mkdr(987654, "new", &now));
	note("rename in a folder not there", "%d", ren(987654, "new", "newer"));
	note("lock what is not there", "%d", lock(dir, "nothing", 1));
	note("information on what is not there", "%d", info(dir, "nothing", 0, &c, nm));
	note("  in a folder that is not there", "%d", info(987654, "nothing", 0, &c, nm));
	note("  :nothing:x", "%d", info(dir, ":nothing:x", 0, &c, nm));
	note("  :info:x (a file)", "%d", info(dir, ":info:x", 0, &c, nm));
	note("  item 1 of a folder not there", "%d", info(987654, 0, 1, &c, nm));
	note("delete what is not there", "%d", del(dir, "nothing"));
	note("  in a folder that is not there", "%d", del(987654, "nothing"));
	note("  :nothing:x", "%d", del(dir, ":nothing:x"));
	note("  a folder ID that is not there", "%d", info(987654, 0, -1, &c, nm));
	del(dir, "info"); del(dir, "info 2");
}
/* Folder ID 0: the one the volume or working directory number stands for, as
 * old programs ask (r80: Distiller, climbing up a path, never came back) */
static const char *which(long d, long f) { return d == f ? "that folder" : d == dir ? "its parent" : d == 2 ? "the top" : "another"; }
static void t_wd(void)
{
	WDPBRec w; CInfoPBRec c; unsigned char nm[64]; OSErr e; long f; short wd, i;
	mkdr(dir, "work", &f); create(f, "in it");
	memset(&w, 0, sizeof(w)); w.ioVRefNum = vref; w.ioWDDirID = f; w.ioWDProcID = 'FSCk';
	note("open a working directory", "%d", e = PBOpenWDSync(&w)); wd = w.ioVRefNum;
	if (e) return;
	for (i = 0; i < 4; i++) {
		static const char *what[] = { "it, folder 0, index -1", "the volume, folder 0, index -1", "it, a folder's ID, index -1", "it, folder 0, item 1" };
		memset(&c, 0, sizeof(c)); nm[0] = 0; c.hFileInfo.ioNamePtr = nm;
		c.hFileInfo.ioVRefNum = i == 1 ? vref : wd; c.hFileInfo.ioFDirIndex = i == 3 ? 1 : -1; c.hFileInfo.ioDirID = i == 2 ? dir : 0;
		e = PBGetCatInfoSync(&c);
		if (i == 3) note(what[i], "%d %.*s in %s", e, e ? 0 : nm[0], nm + 1, e ? "" : which(c.hFileInfo.ioFlParID, f));
		else note(what[i], "%d %s, parent %s", e, e ? "" : which(c.dirInfo.ioDrDirID, f), e ? "" : c.dirInfo.ioDrParID == 1 ? "1" : which(c.dirInfo.ioDrParID, f));
	}
	{	/* the default folder, and no number at all */
		WDPBRec old;
		memset(&old, 0, sizeof(old)); PBHGetVolSync(&old);
		memset(&w, 0, sizeof(w)); w.ioVRefNum = vref; w.ioWDDirID = dir; PBHSetVolSync(&w);
		memset(&c, 0, sizeof(c)); nm[0] = 0; c.hFileInfo.ioNamePtr = nm; c.hFileInfo.ioFDirIndex = -1;
		e = PBGetCatInfoSync(&c); note("no number, folder 0, index -1", "%d %s", e, e ? "" : c.dirInfo.ioDrDirID == dir ? "the default folder" : "another");
		w.ioVRefNum = old.ioWDVRefNum; w.ioWDDirID = old.ioWDDirID; PBHSetVolSync(&w);
	}
	memset(&w, 0, sizeof(w)); w.ioVRefNum = wd; PBCloseWDSync(&w);
	del(dir, ":work:in it"); del(dir, "work");
}
static void clean(long d, int depth)		/* empties folder d */
{
	CInfoPBRec c; unsigned char nm[64]; int i, tries = 0;
	for (i = 1; tries < 200 && info(d, 0, i, &c, nm) == noErr; tries++) {
		OSErr e;
		nm[nm[0] + 1] = 0;
		if ((c.hFileInfo.ioFlAttrib & 16) && depth < 6) clean(c.dirInfo.ioDrDirID, depth + 1);
		lock(d, (char *)nm + 1, 0);
		e = del(d, (char *)nm + 1);
		if (e != noErr) i++;
	}
}
int main(void)
{
	short out; char b[400]; long k; int i, diff = 0; HParamBlockRec p; unsigned char nm[64]; CInfoPBRec c;
	InitGraf(&qd.thePort); InitFonts(); InitWindows(); InitDialogs(0L);
	L[0] = (Answer *)NewPtrClear(sizeof(Answer) * MAXL); L[1] = (Answer *)NewPtrClear(sizeof(Answer) * MAXL);
	Create(P("FSCheck.txt"), 0, 'ttxt', 'TEXT');
	if (!L[1] || FSOpen(P("FSCheck.txt"), 0, &out) != noErr) return 1;
	SetEOF(out, 0);
	for (col = 0; col < 2; col++) {
		vref = 0;
		if (col == 0) vref = -1;		/* the startup disk */
		else for (i = 1; ; i++) {		/* the shared folder */
			memset(&p, 0, sizeof(p)); nm[0] = 0; p.volumeParam.ioNamePtr = nm; p.volumeParam.ioVolIndex = i;
			if (PBHGetVInfoSync(&p) != noErr) break;
			if (p.volumeParam.ioVFSID != 0) { vref = p.volumeParam.ioVRefNum; break; }	/* not HFS: ours */
		}
		if (vref == 0) { note("no shared folder", "-"); break; }
		if (mkdr(2, "FSCheck tmp", &dir) != noErr) {
			if (info(2, "FSCheck tmp", 0, &c, nm) != noErr) { note("no folder to work in", "-"); continue; }
			dir = c.dirInfo.ioDrDirID; clean(dir, 0);
		}
		t_create(); t_rw(); t_rsrc(); t_names(); t_index(); t_info(); t_wd();
		clean(dir, 0); note("the working folder goes", "%d", del(2, "FSCheck tmp"));
		FlushVol(0L, vref);
	}
	for (i = 0; i < n[0] || i < n[1]; i++) {
		int same = i < n[0] && i < n[1] && !strcmp(L[0][i].name, L[1][i].name) && !strcmp(L[0][i].val, L[1][i].val);
		diff += !same;
		if (same) sprintf(b, "same  %-38s %s\r", L[0][i].name, L[0][i].val);
		else sprintf(b, "DIFF  %-38s Mac OS: %-34s Unix: %s%s%s\r", i < n[0] ? L[0][i].name : "-", i < n[0] ? L[0][i].val : "-",
			i < n[1] ? L[1][i].val : "-", i < n[1] && strcmp(L[0][i].name, L[1][i].name) ? "   at " : "", i < n[1] && strcmp(L[0][i].name, L[1][i].name) ? L[1][i].name : "");
		k = strlen(b); FSWrite(out, &k, b);
	}
	sprintf(b, "%d lines, %d differ\r", n[0], diff); k = strlen(b); FSWrite(out, &k, b);
	FSClose(out); FlushVol(0L, 0);
	return 0;
}
