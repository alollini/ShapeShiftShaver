/* expocheck.c - ExpoCheck: windows shown small through Gestalt 'SSSw'
 * version 2, as UX fixer's Expose does (r80; lab only). The bare desktop, then
 * six windows are photographed, each while it is in front; then the show:
 * the desktop under the veil (the true windows do not show through), every
 * tick each picture a little nearer its small place, five seconds at rest (the
 * lab moves the mouse and takes the screen), and back. More sheets at rest: a
 * number nobody gave (grey), a picture made in memory (IMAGE), a frame partly
 * out of the screen (grey there), a window seen in three parts (two at first,
 * the middle later; grey elsewhere). ExpoCheck.txt says what each call
 * answered and how long it took. Right: every picture sharp, the last on top,
 * the pointer over them; after FIN the Mac's screen as it was. */
#include <Quickdraw.h>
#include <Windows.h>
#include <Dialogs.h>
#include <Events.h>
#include <Fonts.h>
#include <Gestalt.h>
#include <Memory.h>
#include <OSUtils.h>
#include <Timer.h>
#include <stdio.h>
#include <string.h>

typedef long (*SSSw)(long op, long a, long b, long c, long d);
enum { VERSION, DEBUT, BOUGE, COPIE, FIN, ATTEND, PHOTO, OUBLIE, MONTRE, IMAGE };
typedef struct { long id; Rect to; } Sheet;
#define N 6
static FILE *f;
static SSSw w;

static long us(void)						/* ShapeShiftShaver's time base: 25 MHz */
{
	unsigned long t;
	asm volatile("mftb %0" : "=r"(t));
	return (long)(t / 25);
}

static void events(long ticks)
{
	EventRecord e;
	const long end = TickCount() + ticks;
	do {
		if (WaitNextEvent(updateMask, &e, 1, nil)) {
			BeginUpdate((WindowPtr)e.message);
			EndUpdate((WindowPtr)e.message);
		}
	} while (TickCount() < end);
}

static void fill_in(WindowPtr win, int k)
{
	Rect r = win->portRect;
	int i;
	char s[32];
	RGBColor c;
	SetPort(win);
	for (i = 0; i < r.right; i++) {
		c.red = (unsigned short)(65535 - i * (20 + 13 * k)); c.green = (unsigned short)(i * (40 + 9 * k)); c.blue = (unsigned short)(k * 10000);
		RGBForeColor(&c); MoveTo((short)i, 0); LineTo((short)i, r.bottom);
	}
	ForeColor(blackColor);
	TextFont(kFontIDGeneva); TextSize(12);
	for (i = 1; i * 16 < r.bottom; i++) {
		MoveTo(8, (short)(i * 16));
		sprintf(s, "Window %d, line %d", k, i);
		DrawText(s, 0, (short)strlen(s));
	}
	FrameRect(&r);
}

int main(void)
{
	static const Rect place[N] = { { 60, 20, 300, 420 }, { 90, 300, 500, 800 }, { 200, 80, 420, 330 },
		{ 320, 500, 620, 980 }, { 260, 200, 700, 640 }, { 440, 60, 740, 700 } };
	static const Rect small[N] = { { 90, 30, 170, 163 }, { 80, 190, 244, 390 }, { 280, 40, 390, 165 },
		{ 270, 200, 420, 440 }, { 100, 480, 430, 810 }, { 460, 380, 760, 1020 } };
	WindowPtr win[N];
	Sheet sheet[N + 5];								/* the desktop first */
	Rect box, gr, part[3], out;
	long *own;
	long v = 0, i, k, t, t0, worst = 0, n = 0, err = 0;
	InitGraf(&qd.thePort); InitFonts(); InitWindows(); InitMenus(); TEInit(); InitDialogs(nil); InitCursor();
	f = fopen("ExpoCheck.txt", "w");
	if (Gestalt('SSSw', &v) != noErr) { fprintf(f, "no SSSw\r"); fclose(f); return 1; }
	w = (SSSw)v;
	fprintf(f, "version %ld\r", w(VERSION, 0, 0, 0, 0));
	sheet[0].id = 1;
	sheet[0].to = qd.screenBits.bounds;
	t = us();
	i = w(PHOTO, 1, (long)&sheet[0].to, 0, 0);
	fprintf(f, "photo 1, the desktop: %ld, %ld us\r", i, us() - t);
	for (k = 0; k < N; k++) {
		win[k] = NewCWindow(nil, &place[k], (ConstStr255Param)"\pExpoCheck", true, documentProc, (WindowPtr)-1L, false, 0);
		fill_in(win[k], (int)k);
		events(2);
		box = (**((WindowPeek)win[k])->strucRgn).rgnBBox;
		sheet[k + 1].id = 100 + k;
		sheet[k + 1].to = box;
		t = us();
		i = w(PHOTO, 100 + k, (long)&box, 0, 0);
		t = us() - t;
		fprintf(f, "photo %ld: %ld, %d x %d, %ld us\r", 100 + k, i, box.right - box.left, box.bottom - box.top, t);
	}
	t = us();
	i = w(PHOTO, 103, (long)&sheet[4].to, 0, 0);	/* covered now: the last one shows in it; then put right below */
	fprintf(f, "photo 103 again: %ld, %ld us\r", i, us() - t);
	SelectWindow(win[3]); events(2); fill_in(win[3], 3);
	i = w(PHOTO, 103, (long)&sheet[4].to, 0, 0);
	fprintf(f, "photo 103 in front: %ld\r", i);

	box = sheet[4].to;								/* the same window in three parts, in two times */
	part[0] = part[1] = part[2] = box;
	part[0].right = (short)(box.left + 60);
	part[1].top = (short)(box.bottom - 40);
	i = w(PHOTO, 8, (long)&box, 2, (long)part);
	part[2].left += 200; part[2].right -= 100; part[2].top += 60; part[2].bottom -= 90;
	t = us();
	k = w(PHOTO, 8, (long)&box, 1, (long)&part[2]);
	fprintf(f, "in parts: %ld, %ld, %ld us\r", i, k, us() - t);
	SetRect(&out, 624, 568, 1224, 968);				/* half out of a 1024 x 768 screen, both ways */
	fprintf(f, "partly out of the screen: %ld\r", w(PHOTO, 9, (long)&out, 0, 0));

	SetRect(&gr, 0, 0, 200, 60);
	own = (long *)NewPtr(200 * 60 * 4L);			/* a picture made here: grey, framed, a diagonal */
	for (i = 0; own && i < 200 * 60L; i++) {
		const long x = i % 200, y = i / 200;
		own[i] = x == 0 || y == 0 || x == 199 || y == 59 ? 0 : x / 4 == y ? 0x00cc0000 : 0x00ccccff;
	}
	i = w(IMAGE, 7, (long)own, 800, (long)&gr);
	fprintf(f, "image: %ld\r", i);
	SetRect(&gr, 0, 0, 8000, 8000);
	fprintf(f, "wrong: image too long %ld, 33 rectangles %ld, 65 sheets %ld, 3 under of 2 %ld, no number %ld",
		w(IMAGE, 7, (long)own, 0x8000, (long)&gr), w(PHOTO, 7, (long)&box, 33, (long)part),
		w(MONTRE, 65, (long)sheet, 50, 0), w(MONTRE, 2, (long)sheet, 50, 3), w(PHOTO, 0, (long)&box, 0, 0));
	SetRect(&gr, 10, 10, 10, 20);
	fprintf(f, ", empty frame %ld\r", w(PHOTO, 7, (long)&gr, 0, 0));
	sheet[N + 1].id = 999; SetRect(&sheet[N + 1].to, 900, 60, 1000, 100);	/* nobody's */
	sheet[N + 2].id = 7; SetRect(&sheet[N + 2].to, 820, 110, 1020, 170);
	sheet[N + 3].id = 8; SetRect(&sheet[N + 3].to, 40, 420, 280, 570);
	sheet[N + 4].id = 9; SetRect(&sheet[N + 4].to, 40, 600, 280, 760);

	t0 = TickCount();
	for (i = 0; i <= 380; i++) {						/* 20 ticks there, 340 at rest, 20 back */
		const long p = i < 20 ? i : i > 360 ? 380 - i : 20;
		for (k = 0; k < N; k++) {
			const Rect a = (**((WindowPeek)win[k])->strucRgn).rgnBBox, b = small[k];
			Rect *to = &sheet[k + 1].to;
			to->top = (short)(a.top + (b.top - a.top) * p / 20);
			to->left = (short)(a.left + (b.left - a.left) * p / 20);
			to->bottom = (short)(a.bottom + (b.bottom - a.bottom) * p / 20);
			to->right = (short)(a.right + (b.right - a.right) * p / 20);
		}
		t = us();
		if (w(MONTRE, p == 20 ? N + 5 : N + 1, (long)sheet, p * 9 / 4, 1) != 0) err++;
		t = us() - t;
		if (t > worst) worst = t;
		n++;
		while (TickCount() <= t0 + i) w(ATTEND, 0, 0, 0, 0);
	}
	fprintf(f, "montre: %ld calls, %ld refused, the longest %ld us, %ld ticks\r", n, err, worst, TickCount() - t0);
	fprintf(f, "fin in 60 ticks, then now: %ld", w(FIN, 60, 0, 0, 0));
	fprintf(f, ", %ld\r", w(FIN, 0, 0, 0, 0));
	events(60);
	t = us();										/* more than there is room for (128 MB): the oldest go */
	for (i = 0, err = 0; i < 200; i++)
		if (w(PHOTO, 200 + i, (long)&sheet[4].to, 0, 0) != 0) err++;
	fprintf(f, "200 photos: %ld refused, %ld us\r", err, us() - t);
	for (i = 0; i < 8; i++) {						/* 100 to 103 are gone (grey), 392 to 395 are there */
		sheet[i].id = i < 4 ? 100 + i : 388 + i;
		SetRect(&sheet[i].to, (short)(20 + 250 * (i % 4)), (short)(120 + 300 * (i / 4)), (short)(250 + 250 * (i % 4)), (short)(280 + 300 * (i / 4)));
	}
	fprintf(f, "montre %ld, then silence\r", w(MONTRE, 8, (long)sheet, 60, 0));
	events(300);									/* the watchdog takes it away after 2 s */
	fprintf(f, "oublie %ld\r", w(OUBLIE, 0, 0, 0, 0));
	fclose(f);
	events(120);
	return 0;
}
