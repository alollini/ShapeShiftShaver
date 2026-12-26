/* gammacheck.c - GammaCheck: the monitor's gamma table (r82; lab only). What
 * DrawSprocket's fades make of it, read back from the video driver; then a
 * table 1.4 times "brighter" than Mac OS's own is set and left there, for the
 * 3D programs opened after it (RaveCheck: the same points as with the setting
 * "3D brightness" at 140 %). Its name ending in "u": only what a game does
 * (fade out, its size, fade in, the end), for the profile's count of tables.
 * GammaCheck.txt, next to it. */
#include <Quickdraw.h>
#include <Windows.h>
#include <Events.h>
#include <Memory.h>
#include <Devices.h>
#include <OSUtils.h>
#include <Multiverse.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static FILE *f;
static short refnum;

static Ptr sym(const char *name)
{
	Str255 n, err;
	Ptr a = 0, m;
	SymClass c;
	ConnectionID id = 0;
	n[0] = strlen(name);
	memcpy(n + 1, name, n[0]);
	if (GetSharedLibrary((ConstStr63Param)"\pDrawSprocketLib", 'pwpc', 1, &id, &m, err) != noErr || FindSymbol(id, n, &a, &c) != noErr)
		return 0;
	return a;
}
#define F(name, args) long (*name) args = (long (*) args)sym(#name)

typedef struct { short version, type, formula, channels, count, width; unsigned char data[768]; } Table;

static Table *table(void)						/* the driver's, now */
{
	CntrlParam pb;
	Table *t = 0;
	memset(&pb, 0, sizeof pb);
	pb.ioCRefNum = refnum;
	pb.csCode = 8;
	*(void **)pb.csParam = &t;
	return PBStatusSync((ParmBlkPtr)&pb) == noErr ? t : 0;
}

static void show(const char *what, long e)
{
	static const unsigned char at[5] = { 32, 64, 128, 192, 255 };
	const Table *t = table();
	int c, i;
	fprintf(f, "%-22s %6ld  tick %8lu ", what, e, TickCount());
	if (t) {
		fprintf(f, " %d channel(s), %d values:", t->channels, t->count);
		for (c = 0; c < t->channels && t->count == 256; c++)
			for (i = 0; i < 5; i++)
				fprintf(f, "%s%d", i ? " " : " | ", t->data[t->formula + c * t->count + at[i]]);
	}
	fprintf(f, "\n");
	fflush(f);
}

static void fades(int game)
{
	F(DSpStartup, (void));
	F(DSpShutdown, (void));
	F(DSpFindBestContext, (void *, void **));
	F(DSpContext_Reserve, (void *, void *));
	F(DSpContext_Release, (void *));
	F(DSpContext_SetState, (void *, unsigned long));
	F(DSpContext_FadeGammaOut, (void *, void *));
	F(DSpContext_FadeGammaIn, (void *, void *));
	F(DSpContext_FadeGamma, (void *, long, void *));
	unsigned long a[64];						/* DrawSprocket.h's attributes, as in sprocketcheck.c */
	void *c = 0;
	static const short pc[] = { 0, 50, 100, 120, 150, 200, 100 };
	int i;
	if (!DSpStartup) { fprintf(f, "DrawSprocketLib: not there\n"); return; }
	show("DSpStartup", DSpStartup());
	memset(a, 0, sizeof a);
	a[1] = 1024; a[2] = 768; a[5] = 2;
	a[8] = a[9] = a[10] = a[11] = 32; a[12] = 1;
	show("FindBestContext", DSpFindBestContext(a, &c));
	if (c) {
		show("Reserve", DSpContext_Reserve(c, a));
		show("FadeGammaOut(all)", DSpContext_FadeGammaOut(0, 0));
		show("SetState active", DSpContext_SetState(c, 0));
		show("FadeGammaIn(all)", DSpContext_FadeGammaIn(0, 0));
		for (i = 0; i < 7 && !game; i++) {
			char n[32];
			sprintf(n, "FadeGamma %d %%", pc[i]);
			show(n, DSpContext_FadeGamma(0, pc[i], 0));
		}
		show("SetState inactive", DSpContext_SetState(c, 2));
		show("Release", DSpContext_Release(c));
	}
	show("DSpShutdown", DSpShutdown());
}

int main(void)
{
	static Table t;
	EventRecord ev;
	CntrlParam pb;
	void *p = &t;
	const Table *now;
	const unsigned char *name = (const unsigned char *)0x910;	/* CurApName */
	const int game = name[name[0]] == 'u';
	int c, i;
	InitGraf(&qd.thePort);
	InitFonts();
	InitWindows();
	InitCursor();
	f = fopen("GammaCheck.txt", "w");
	if (!f)
		return 1;
	refnum = (**GetMainDevice()).gdRefNum;
	WaitNextEvent(everyEvent, &ev, 30, 0);
	show("at first", 0);
	now = table();
	if (now && now->count == 256 && now->channels <= 3) {
		/* what Mac OS's table makes of a value made brighter: T(255 (i/255)^(1/1.4)) */
		t.channels = now->channels; t.count = 256; t.width = 8;
		for (c = 0; c < now->channels; c++)
			for (i = 0; i < 256; i++)
				t.data[c * 256 + i] = now->data[now->formula + c * 256 + (int)(255 * pow(i / 255.0, 1 / 1.4) + 0.5)];
	}
	fades(game);
	if (t.count && !game) {
		memset(&pb, 0, sizeof pb);
		pb.ioCRefNum = refnum;
		pb.csCode = 4;
		*(void **)pb.csParam = &p;
		show("1.4 set and left", PBControlSync((ParmBlkPtr)&pb));
	}
	fprintf(f, "done\n");
	fclose(f);
	SysBeep(1);
	return 0;
}
