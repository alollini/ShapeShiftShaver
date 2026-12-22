/* videocheck.c - VideoCheck: asks the main screen's driver directly what
 * programs ask it (r77, old-code review; lab only). In 256 colours:
 *  - GetEntries over the 256 colours: is the last one (black) given?
 *  - SetEntries running past entry 255: refused or cut, nothing broken, the
 *    entries up to 255 taken;
 *  - SetGamma with a straight table, and with one that has formula data
 *    before its values (the profile's "not straight" count must not move).
 *  - then every size and depth of its list, one after the other: the screen's
 *    whole memory written and read back, a little work done, on to the next
 *    (r77: a larger screen was mapped over the program's own compiled code).
 *    ShapeShiftShaver refuses another size until a click or a key: click once.
 * Writes VideoCheck.txt next to itself, puts the screen back, quits. */
#include <Quickdraw.h>
#include <Windows.h>
#include <Dialogs.h>
#include <Events.h>
#include <Files.h>
#include <Devices.h>
#include <Memory.h>
#include <OSUtils.h>
#include <stdio.h>
#include <string.h>

typedef struct { short value; unsigned short r, g, b; } Spec;
typedef struct { Spec *table; short start, count; } SetEntry;
typedef struct { void *table; } Gamma;
typedef struct { unsigned short mode; unsigned long data; unsigned short page; unsigned long *base; unsigned long zero; }
	__attribute__((packed, aligned(2))) Switch;
typedef struct { unsigned long previous, id, w, h, rate; unsigned short depths; unsigned long more; }
	__attribute__((packed, aligned(2))) SizeRec;

static short ref, out;
static Spec t[300], saved[256];

static void say(const char *s)
{
	long n = strlen(s);
	FSWrite(out, &n, s);
}
static OSErr call(int control, short code, void *rec)
{
	CntrlParam p;
	memset(&p, 0, sizeof(p));
	p.ioCRefNum = ref;
	p.csCode = code;
	memcpy(p.csParam, &rec, sizeof(rec));
	return control ? PBControlSync((ParmBlkPtr)&p) : PBStatusSync((ParmBlkPtr)&p);
}
static OSErr entries(int control, Spec *table, int start, int count)
{
	SetEntry e;
	e.table = table; e.start = start; e.count = count;
	return call(control, 3, &e);				/* cscSetEntries, cscGetEntries */
}

int main(void)
{
	char b[200];
	GDHandle gd;
	short depth, i;
	OSErr err;
	static unsigned char gamma[12 + 8 + 256];

	InitGraf(&qd.thePort); InitFonts(); InitWindows(); InitDialogs(0L); InitCursor();
	gd = GetMainDevice();
	ref = (**gd).gdRefNum;
	depth = (**(**gd).gdPMap).pixelSize;
	Create((ConstStringPtr)"\pVideoCheck.txt", 0, 'ttxt', 'TEXT');
	if (FSOpen((ConstStringPtr)"\pVideoCheck.txt", 0, &out) != noErr) return 1;
	SetEOF(out, 0);
	sprintf(b, "VideoCheck, screen driver %d, depth %d\r", ref, depth); say(b);
	err = SetDepth(gd, 8, 1, 1);
	sprintf(b, "SetDepth 256 colours: %d\r", err); say(b);

	for (i = 0; i < 300; i++) { t[i].value = i; t[i].r = t[i].g = t[i].b = 0x1234; }
	err = entries(0, t, 0, 255);
	memcpy(saved, t, sizeof(saved));
	sprintf(b, "GetEntries 0, count 255: err %d; entry 0 = %04x %04x %04x, 254 = %04x %04x %04x, 255 = %04x %04x %04x\r", err,
		t[0].r, t[0].g, t[0].b, t[254].r, t[254].g, t[254].b, t[255].r, t[255].g, t[255].b); say(b);
	say(t[255].r == 0x1234 ? "BAD : the last entry was not given\r" : "ok  : the last entry was given\r");

	for (i = 0; i < 300; i++) t[i].r = t[i].g = t[i].b = 0x4400;
	err = entries(1, t, 250, 40);
	sprintf(b, "SetEntries 250, count 40 (past 255): err %d\r", err); say(b);
	for (i = 0; i < 300; i++) t[i].r = 0x1234;
	entries(0, t, 0, 255);
	sprintf(b, "  then entry 249 = %04x, 250 = %04x, 255 = %04x\r", t[249].r, t[250].r, t[255].r); say(b);
	err = entries(1, t, 1000, 200);
	sprintf(b, "SetEntries 1000, count 200: err %d\r", err); say(b);
	err = entries(1, saved, 0, 255);
	sprintf(b, "SetEntries, the saved colours back: err %d\r", err); say(b);

	{	/* gamma: version, type, formula size, channels, entries, bits */
		short *h = (short *)gamma;
		Gamma g;
		g.table = gamma;
		h[0] = 0; h[1] = 0; h[2] = 0; h[3] = 1; h[4] = 256; h[5] = 8;
		for (i = 0; i < 256; i++) gamma[12 + i] = i;
		err = call(1, 4, &g);					/* cscSetGamma */
		sprintf(b, "SetGamma, straight table: err %d\r", err); say(b);
		h[2] = 8;
		for (i = 0; i < 8; i++) gamma[12 + i] = 0xee;
		for (i = 0; i < 256; i++) gamma[20 + i] = i;
		err = call(1, 4, &g);
		sprintf(b, "SetGamma, straight table after 8 bytes of formula: err %d\r", err); say(b);
	}
	{	/* every size and depth */
		Switch was, sw;
		SizeRec z;
		unsigned long prev = 0xfffffffeUL, tried = 0, refused = 0, bad = 0, most = 0;	/* first resolution */
		memset(&was, 0, sizeof(was));
		err = call(0, 10, &was);				/* cscGetCurMode */
		sprintf(b, "now mode %x, size %lx: err %d\r", was.mode, was.data, err); say(b);
		for (;;) {
			unsigned long n, d, k, diff;
			memset(&z, 0, sizeof(z));
			z.previous = prev;
			if (call(0, 17, &z) != noErr || z.id == 0xfffffffdUL) break;	/* cscGetNextResolution */
			prev = z.id;
			for (d = 0x80; d <= z.depths; d++) {
				sw = was;
				sw.mode = d; sw.data = z.id; sw.page = 0;
				if (call(1, 10, &sw) != noErr) { refused++; continue; }		/* cscSwitchMode */
				tried++;
				n = ((z.w << (d - 0x80)) / 8 * z.h) / 4;
				if (n > most) most = n;
				for (k = 0; k < n; k++) sw.base[k] = k * 2654435761UL;
				for (diff = k = 0; k < n; k++) if (sw.base[k] != k * 2654435761UL) diff++;
				if (diff) {						/* (a few: Mac OS drew its clock or its pointer meanwhile) */
					bad++;
					sprintf(b, "  size %lx (%ldx%ld) depth %lx: %ld of %ld words differ\r", z.id, z.w, z.h, d, diff, n); say(b);
				}
				sprintf(b, "%ld", n);			/* (code run between two switches) */
			}
		}
		sw = was;
		err = call(1, 10, &sw);
		sprintf(b, "every size and depth: %ld shown, %ld refused, %ld with wrong memory, largest %ld KB, back: err %d\r",
			tried, refused, bad, most / 256, err); say(b);
	}
	err = SetDepth(gd, depth, 1, 1);
	sprintf(b, "SetDepth back to %d: %d\rend\r", depth, err); say(b);
	FSClose(out);
	FlushVol(0L, 0);
	return 0;
}
