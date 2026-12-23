/* ovlcheck.c - OvlCheck: a window dragged as UX fixer does it, through
 * Gestalt 'SSSw', under a colour pointer (r78; lab only). It leads the drag
 * itself, by the clock; tools/lab/shot.sh takes the screen meanwhile. The
 * pointer stays where the lab's mouse is. OvlCheck.txt, next to it, says
 * what each call answered. D10 (0: as d9): the pointer put away by the
 * program itself around DEBUT and COPIE, as UX fixer d10 does (r79). Right: the pointer green over the picture too, and
 * the window after the drag the same as before it, point by point. */
#include <Quickdraw.h>
#include <Windows.h>
#include <Dialogs.h>
#include <Events.h>
#include <Gestalt.h>
#include <Memory.h>
#include <OSUtils.h>
#include <stdio.h>
#include <string.h>

typedef long (*SSSw)(long op, long a, long b, long c, long d);
enum { VERSION, DEBUT, BOUGE, COPIE, FIN, ATTEND };
static FILE *f;
#ifndef D10
#define D10 1
#endif

/* an arrow, green inside, black around: 8 bits a point, its own colours */
static CCrsrHandle pointer(void)
{
	static const char *shape[16] = {
		"##              ", "#G#             ", "#GG#            ", "#GGG#           ",
		"#GGGG#          ", "#GGGGG#         ", "#GGGGGG#        ", "#GGGGGGG#       ",
		"#GGGGGGGG#      ", "#GGGGG####      ", "#GG#GG#         ", "#G# #GG#        ",
		"##  #GG#        ", "     ##         ", "                ", "                " };
	CCrsrHandle c = (CCrsrHandle)NewHandleClear(sizeof(CCrsr));
	PixMapHandle pm = NewPixMap();
	Handle data = NewHandleClear(16 * 16);
	CTabHandle ct = (CTabHandle)NewHandleClear(sizeof(ColorTable) + 2 * sizeof(ColorSpec));
	int x, y;
	(*ct)->ctSeed = GetCTSeed();
	(*ct)->ctSize = 2;
	(*ct)->ctTable[0].value = 0; (*ct)->ctTable[0].rgb.red = (*ct)->ctTable[0].rgb.green = (*ct)->ctTable[0].rgb.blue = 0xffff;
	(*ct)->ctTable[1].value = 1; (*ct)->ctTable[1].rgb.green = 0xcccc;
	(*ct)->ctTable[2].value = 2;
	(*pm)->rowBytes = (short)(0x8000 | 16);
	SetRect(&(*pm)->bounds, 0, 0, 16, 16);
	(*pm)->pixelType = 0; (*pm)->pixelSize = 8; (*pm)->cmpCount = 1; (*pm)->cmpSize = 8;
	(*pm)->pmTable = ct;
	(*c)->crsrType = (short)0x8001;
	(*c)->crsrMap = pm;
	(*c)->crsrData = data;
	(*c)->crsrID = GetCTSeed();
	for (y = 0; y < 16; y++) {
		unsigned short d = 0, m = 0;
		for (x = 0; x < 16; x++) {
			const char s = shape[y][x];
			(*data)[y * 16 + x] = s == 'G' ? 1 : s == '#' ? 2 : 0;
			if (s != ' ') { m |= 0x8000 >> x; d |= 0x8000 >> x; }
		}
		(*c)->crsr1Data[y] = d;
		(*c)->crsrMask[y] = m;
	}
	(*c)->crsrHotSpot.h = (*c)->crsrHotSpot.v = 1;
	return c;
}

static void pause_ticks(SSSw w, long n)
{
	const long t = TickCount() + n;
	while (TickCount() < t)
		if (w) w(ATTEND, 0, 0, 0, 0);
}

int main(void)
{
	WindowPtr win;
	Rect r, all;
	RgnHandle g = NewRgn();
	long v = 0, dx = 0, i;
	SSSw w;
	InitGraf(&qd.thePort); InitFonts(); InitWindows(); InitMenus(); TEInit(); InitDialogs(nil);
	f = fopen("OvlCheck.txt", "w");
	SetRect(&r, 60, 120, 360, 320);
	win = NewCWindow(nil, &r, (ConstStr255Param)"\pOvlCheck", true, documentProc, (WindowPtr)-1L, false, 0);
	SetPort(win);
	for (i = 0; i < 300; i++) {					/* no two places alike: a square put back shows */
		RGBColor c;
		c.red = (unsigned short)(i * 200); c.green = (unsigned short)(65535 - i * 150); c.blue = (unsigned short)(i * i);
		RGBForeColor(&c); MoveTo((short)i, 0); LineTo((short)(299 - i), 199);
	}
	ForeColor(blackColor);
	SetCCursor(pointer());
	if (Gestalt('SSSw', &v) != noErr) { fprintf(f, "no SSSw\r"); fclose(f); return 1; }
	w = (SSSw)v;
	pause_ticks(nil, 240);						/* shot 1: the pointer as Mac OS shows it */
	all = (**((WindowPeek)win)->strucRgn).rgnBBox;
	if (D10) HideCursor();
	i = w(DEBUT, 1, (long)&all, 0, 0);
	if (D10) ShowCursor();
	fprintf(f, "version %ld debut %ld%s\r", w(VERSION, 0, 0, 0, 0), i, D10 ? " (as d10)" : "");
	MoveWindow(win, 3000, 3000, false);			/* as UX fixer: the screen under it is free meanwhile */
	for (dx = 0; dx <= 60; dx += 4) { w(BOUGE, dx, dx / 2, 0, 0); pause_ticks(w, 2); }
	dx = 60;
	for (i = 0; i < 20; i++) { w(BOUGE, dx, dx / 2, 0, 0); pause_ticks(w, 15); }	/* shot 2: over the picture */
	MoveWindow(win, r.left + dx, r.top + dx / 2, false);
	if (D10) HideCursor();
	i = w(COPIE, dx, dx / 2, 1, (long)&all);
	if (D10) ShowCursor();
	fprintf(f, "copie %ld\r", i);
	ValidRgn(win->visRgn);
	fprintf(f, "fin %ld\r", w(FIN, 0, 0, 0, 0));
	fclose(f);
	pause_ticks(nil, 420);						/* the lab moves the mouse; shot 3: no block left behind */
	DisposeRgn(g);
	return 0;
}
