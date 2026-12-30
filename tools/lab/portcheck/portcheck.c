/* portcheck.c - PortCheck (lab program, Mac OS 9, PowerPC; r90): a CopyBits that
 * QuickDraw does not simply draw: recorded in a picture, given to the port's own
 * routines (grafProcs), with the pen hidden, printed. The same copy twice:
 * plainly (ShapeShiftShaver's, setting gfxstretch) and with a mask region larger
 * than it (QuickDraw's). PortCheck.txt, next to it: "wrong 0" is right. Millions
 * of colours, a LaserWriter chosen: two pages are printed, the first ours, the
 * second QuickDraw's: the same. */
#include <Quickdraw.h>
#include <Windows.h>
#include <Dialogs.h>
#include <Fonts.h>
#include <Events.h>
#include <Memory.h>
#include <stdio.h>
#include <string.h>

static FILE *f;
static long wrong, calls;
static RgnHandle all, oval, wide;
static GWorldPtr src;
static Rect sr, twice, once;

static pascal void bits(const BitMap *a, const Rect *r, const Rect *d, short mode, RgnHandle m) { calls++; }

/* the two copies ShapeShiftShaver takes: x2; point for point through an oval */
static void copy(short which, RgnHandle mask)
{
	SetClip(which ? oval : wide);
	CopyBits((BitMap *)*GetGWorldPixMap(src), &qd.thePort->portBits, &sr, which ? &once : &twice, srcCopy, mask);
	SetClip(wide);
}

static void result(const char *what, long ours, long theirs)
{
	const Boolean bad = ours != theirs;
	wrong += bad;
	fprintf(f, "%s: ours %ld, QuickDraw's %ld%s\r", what, ours, theirs, bad ? "   WRONG" : "");
}

static void picture(WindowPtr w, short which, const char *what)
{
	long size[2], t;
	for (t = 0; t < 2; t++) {
		PicHandle p = OpenPicture(&w->portRect);
		copy(which, t ? all : NULL);
		ClosePicture();
		size[t] = GetHandleSize((Handle)p) > 1000;		/* the picture holds the image, or not */
		KillPicture(p);
	}
	result(what, size[0], size[1]);
}

int main(void)
{
	Rect r;
	WindowPtr w;
	CQDProcs own;
	short x, y, t;
	static const char *pic[] = { "picture, x2 (1 = the image is in it)", "picture, x1 in an oval" };
	static const char *proc[] = { "the port's own routine, x2 (times called)", "the port's own routine, x1 in an oval" };

	static const char *hidden[] = { "the pen hidden, x2 (1 = nothing drawn)", "the pen hidden, x1 in an oval" };

	InitGraf(&qd.thePort); InitFonts(); InitWindows(); InitMenus(); TEInit(); InitDialogs(NULL); InitCursor();
	f = fopen("PortCheck.txt", "w");
	if (!f) { SysBeep(1); return 1; }
	SetRect(&r, 60, 60, 460, 360);
	w = NewCWindow(NULL, &r, (ConstStringPtr)"\pPortCheck", true, noGrowDocProc, (WindowPtr)-1, false, 0);
	SetPort(w);
	all = NewRgn(); oval = NewRgn(); wide = NewRgn();
	SetRect(&r, -2000, -2000, 4000, 4000); RectRgn(all, &r);
	SetRect(&r, 0, 0, 3000, 3000); RectRgn(wide, &r);
	SetRect(&sr, 0, 0, 80, 60);
	SetRect(&twice, 20, 20, 180, 140);
	SetRect(&once, 220, 40, 300, 100);
	OpenRgn(); FrameOval(&once); CloseRgn(oval);
	if (NewGWorld(&src, 32, &sr, NULL, NULL, 0)) { fprintf(f, "no memory\r"); return 1; }
	LockPixels(GetGWorldPixMap(src));
	{
		PixMapHandle p = GetGWorldPixMap(src);
		for (y = 0; y < 60; y++) {
			unsigned long *a = (unsigned long *)(GetPixBaseAddr(p) + y * (long)((*p)->rowBytes & 0x3fff));
			for (x = 0; x < 80; x++)
				a[x] = ((unsigned long)x * 3 << 16) | ((unsigned long)y * 4 << 8) | ((x * 7 + y * 13) & 255);
		}
	}
	HideCursor();
	for (t = 0; t < 2; t++)
		picture(w, t, pic[t]);
	SetStdCProcs(&own);
	own.bitsProc = NewQDBitsUPP(bits);
	for (t = 0; t < 2; t++) {
		long n;
		((CGrafPtr)w)->grafProcs = (void *)&own;
		calls = 0; copy(t, NULL); n = calls;
		calls = 0; copy(t, all);
		((CGrafPtr)w)->grafProcs = NULL;
		result(proc[t], n, calls);
	}
	for (t = 0; t < 2; t++) {
		RGBColor c[2];
		short m;
		for (m = 0; m < 2; m++) {
			EraseRect(&w->portRect);
			HidePen(); copy(t, m ? all : NULL); ShowPen();
			GetCPixel(t ? 260 : 100, 70, &c[m]);
		}
		result(hidden[t], c[0].red == 0xffff, c[1].red == 0xffff);
	}
	fprintf(f, "wrong %ld\r", wrong);
	fflush(f);
	ShowCursor();

	/* page 1: ours; page 2: QuickDraw's. What the printer gets tells the rest */
	{
		THPrint h = (THPrint)NewHandleClear(120);
		TPPrPort p;
		PrOpen();
		if (PrError() == noErr) {
			PrintDefault(h);
			p = PrOpenDoc(h, NULL, NULL);
			for (t = 0; t < 2 && PrError() == noErr; t++) {
				PrOpenPage(p, NULL);
				if (PrError() == noErr) {
					CGrafPtr c = (CGrafPtr)qd.thePort;
					fprintf(f, "printer's port: colour %d, its own routines %d, 32 bits on the screen's memory %d, %d x %d\r", (c->portVersion & 0xc000) == 0xc000,
							c->grafProcs != NULL, (c->portVersion & 0xc000) == 0xc000 && (*c->portPixMap)->baseAddr == qd.screenBits.baseAddr && (*c->portPixMap)->pixelSize == 32,
							c->portRect.right, c->portRect.bottom);
					copy(0, t ? all : NULL);
					copy(1, t ? all : NULL);
				}
				PrClosePage(p);
			}
			PrCloseDoc(p);
		}
		fprintf(f, "printed, error %d\r", PrError());
		PrClose();
	}
	fprintf(f, "END\r");
	fclose(f);
	return 0;
}
