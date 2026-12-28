/* stretchcheck.c - StretchCheck: CopyBits stretched by a whole factor (r86: or
 * point for point, factor 1, which ShapeShiftShaver takes when a region cuts
 * the picture), by
 * ShapeShiftShaver (setting gfxstretch) and by QuickDraw itself, into what
 * regions of every shape let through (r79; lab only). The same copy is made
 * twice over the same background: once plainly (taken by ShapeShiftShaver),
 * once with a mask region larger than the picture (left to QuickDraw, same
 * drawing). Then point by point. StretchCheck.txt, next to it, and a line per
 * family of cases; "different 0" everywhere is right. Millions of colours. */
#include <Quickdraw.h>
#include <Windows.h>
#include <Dialogs.h>
#include <Events.h>
#include <Memory.h>
#include <OSUtils.h>
#include <stdio.h>
#include <string.h>

enum { W = 640, H = 480 };
static FILE *f;
static unsigned long seed = 12345;
static short rnd(short n) { seed = seed * 1103515245UL + 12345; return (short)((seed >> 16) % n); }

static void rndrect(Rect *r, short w, short h)
{
	short x = rnd(w), y = rnd(h);
	SetRect(r, x, y, x + 1 + rnd(w / 2), y + 1 + rnd(h / 2));
}

/* rectangles, ovals and round corners, added, removed, swapped */
static void shape(RgnHandle r, short w, short h, short parts)
{
	RgnHandle one = NewRgn();
	SetEmptyRgn(r);
	while (parts--) {
		Rect b;
		rndrect(&b, w, h);
		OpenRgn();
		switch (rnd(3)) {
			case 0: FrameRect(&b); break;
			case 1: FrameOval(&b); break;
			default: FrameRoundRect(&b, 30, 20);
		}
		CloseRgn(one);
		switch (rnd(4)) {
			case 0: DiffRgn(r, one, r); break;
			case 1: XorRgn(r, one, r); break;
			default: UnionRgn(r, one, r);
		}
	}
	DisposeRgn(one);
}

/* the window's points that differ from the copy kept in g */
static long differ(WindowPtr w, GWorldPtr g, Boolean keep)
{
	PixMapHandle s = (*(CGrafPtr)w).portPixMap, k = GetGWorldPixMap(g);
	const long srb = (*s)->rowBytes & 0x3fff, krb = (*k)->rowBytes & 0x3fff;
	char *kb = GetPixBaseAddr(k), *sb = (*s)->baseAddr - (long)(*s)->bounds.top * srb - (long)(*s)->bounds.left * 4;
	long n = 0;
	short x, y;
	for (y = 0; y < H; y++) {
		unsigned long *a = (unsigned long *)(sb + y * srb), *b = (unsigned long *)(kb + y * krb);
		if (keep)
			memcpy(b, a, W * 4L);
		else
			for (x = 0; x < W; x++)
				if ((a[x] ^ b[x]) & 0xffffffUL)
					n++;
	}
	return n;
}

static void background(void)
{
	Rect r;
	RGBColor c = { 0x2222, 0x8888, 0xcccc }, k = { 0, 0, 0 };
	RgnHandle old = NewRgn();
	GetClip(old);
	SetRect(&r, 0, 0, W, H);
	ClipRect(&r);
	RGBForeColor(&c);
	PaintRect(&r);
	RGBForeColor(&k);
	SetClip(old);
	DisposeRgn(old);
}

int main(void)
{
	Rect r, sr, dr;
	WindowPtr w, front = NULL;
	GWorldPtr src, keep;
	CGrafPtr port;
	GDHandle gd;
	RgnHandle all = NewRgn(), clip;
	long family, i, total = 0;
	short x, y;
	static const char *what[] = { "a plain rectangle holds it", "clip: a rectangle cuts it", "clip: 3 shapes", "clip: 40 shapes",
								  "a window in front", "a window in front and 12 shapes", "nothing shown" };

	InitGraf(&qd.thePort); InitFonts(); InitWindows(); InitMenus(); TEInit(); InitDialogs(NULL); InitCursor();
	f = fopen("StretchCheck.txt", "w");
	if (!f) { SysBeep(1); return 1; }
	SetRect(&r, 60, 60, 60 + W, 60 + H);
	w = NewCWindow(NULL, &r, (ConstStringPtr)"\pStretchCheck", true, noGrowDocProc, (WindowPtr)-1, false, 0);
	SetPort(w);
	clip = NewRgn();
	SetRect(&r, 0, 0, 160, 120);
	if (NewGWorld(&src, 32, &r, NULL, NULL, 4) || NewGWorld(&keep, 32, &w->portRect, NULL, NULL, 4)) { fprintf(f, "no memory\r"); return 1; }	/* 4: useTempMem */
	LockPixels(GetGWorldPixMap(src)); LockPixels(GetGWorldPixMap(keep));
	GetGWorld(&port, &gd);
	{
		PixMapHandle p = GetGWorldPixMap(src);
		for (y = 0; y < 120; y++) {
			unsigned long *a = (unsigned long *)(GetPixBaseAddr(p) + y * (long)((*p)->rowBytes & 0x3fff));
			for (x = 0; x < 160; x++)
				a[x] = ((unsigned long)rnd(32767) << 9 ^ rnd(32767)) & 0xffffffUL;
		}
	}
	SetRect(&r, -2000, -2000, 4000, 4000);
	RectRgn(all, &r);
	HideCursor();
	for (family = 0; family < 7; family++) {
		long bad = 0, points = 0;
		if (family == 4) {
			SetRect(&r, 250, 200, 520, 420);
			front = NewCWindow(NULL, &r, (ConstStringPtr)"\pin front", true, documentProc, (WindowPtr)-1, false, 0);
		}
		if (family == 6) DisposeWindow(front);
		for (i = 0; i < (family == 3 ? 60 : 150); i++) {
			long n;
			short fx = 1 + rnd(5), fy = 1 + rnd(5), sw = 1 + rnd(120), sh = 1 + rnd(90);
			if (i % 3 == 0) { fx = fy = 1; sw = 40 + rnd(120); sh = 30 + rnd(90); }
			SetPort(w);
			SetRect(&sr, 0, 0, sw, sh);
			OffsetRect(&sr, rnd(160 - sw + 1), rnd(120 - sh + 1));
			while (sw * fx > W) fx--;
			while (sh * fy > H) fy--;
			SetRect(&dr, 0, 0, sw * fx, sh * fy);
			OffsetRect(&dr, rnd(W - sw * fx + 1), rnd(H - sh * fy + 1));
			SetRect(&r, 0, 0, W, H);
			RectRgn(clip, &r);
			switch (family) {
				case 1: rndrect(&r, W, H); RectRgn(clip, &r); break;
				case 2: shape(clip, W, H, 3); break;
				case 3: shape(clip, W, H, 40); break;
				case 5: shape(clip, W, H, 12); break;
				case 6: SetEmptyRgn(clip);
			}
			background();
			SetClip(clip);
			CopyBits((BitMap *)*GetGWorldPixMap(src), &w->portBits, &sr, &dr, srcCopy, NULL);
			differ(w, keep, true);
			SetRect(&r, 0, 0, W, H);
			ClipRect(&r);
			background();
			SetClip(clip);
			CopyBits((BitMap *)*GetGWorldPixMap(src), &w->portBits, &sr, &dr, srcCopy, all);
			n = differ(w, keep, false);
			ClipRect(&w->portRect);
			if (n) {
				bad++;
				points += n;
				if (bad < 4)
					fprintf(f, "  case %ld: %ld points; %dx%d x%d,%d to %d,%d; region %d bytes\r", i, n, sw, sh, fx, fy, dr.left, dr.top, (*clip)->rgnSize);
			}
		}
		fprintf(f, "%s: different %ld (%ld points)\r", what[family], bad, points);
		total += bad;
	}
	/* a window over the whole screen, whose corners Mac OS rounds */
	{
		WindowPtr full;
		Rect s = qd.screenBits.bounds;
		long t0, t1, t2;
		RgnHandle grey = NewRgn();
		GWorldPtr half;
		Rect h;
		SetRect(&h, 0, 0, (s.right - s.left) / 2, (s.bottom - s.top) / 2);
		full = NewCWindow(NULL, &s, (ConstStringPtr)"\p", true, plainDBox, (WindowPtr)-1, false, 0);
		SetPort(full);
		if (NewGWorld(&half, 32, &h, NULL, NULL, 4) == noErr) {
			LockPixels(GetGWorldPixMap(half));
			SetRect(&dr, 0, 0, h.right * 2, h.bottom * 2);
			CopyRgn(full->visRgn, grey);
			t0 = TickCount();
			for (i = 0; i < 100; i++) CopyBits((BitMap *)*GetGWorldPixMap(half), &full->portBits, &h, &dr, srcCopy, NULL);
			t1 = TickCount();
			for (i = 0; i < 100; i++) CopyBits((BitMap *)*GetGWorldPixMap(half), &full->portBits, &h, &dr, srcCopy, all);
			t2 = TickCount();
			fprintf(f, "the whole screen (%d x %d), doubled: its region has %d bytes; ours %.2f ms, QuickDraw's %.2f ms\r",
					dr.right, dr.bottom, (*grey)->rgnSize, (t1 - t0) / 6.0147, (t2 - t1) / 6.0147);
		}
		DisposeGWorld(half);
		OffsetRect(&s, -s.left, -s.top);
		if (NewGWorld(&half, 32, &s, NULL, NULL, 4) == noErr) {
			LockPixels(GetGWorldPixMap(half));
			t0 = TickCount();
			for (i = 0; i < 100; i++) CopyBits((BitMap *)*GetGWorldPixMap(half), &full->portBits, &s, &s, srcCopy, NULL);
			t1 = TickCount();
			for (i = 0; i < 100; i++) CopyBits((BitMap *)*GetGWorldPixMap(half), &full->portBits, &s, &s, srcCopy, all);
			t2 = TickCount();
			fprintf(f, "the whole screen, point for point: ours %.2f ms, QuickDraw's %.2f ms\r", (t1 - t0) / 6.0147, (t2 - t1) / 6.0147);
			DisposeGWorld(half);
		}
		DisposeWindow(full);
	}
	ShowCursor();
	fprintf(f, "END: %ld cases different\r", total);
	fclose(f);
	return 0;
}
