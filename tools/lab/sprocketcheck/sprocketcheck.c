/* sprocketcheck.c - SprocketCheck: what a game gets from Apple's Game
 * Sprockets in ShapeShiftShaver (r80; lab only). DrawSprocket: every context
 * it knows for the main screen, then the best one for the sizes games ask,
 * reserved, shown, left. InputSprocket: the mouse, read for 40 s as a game
 * does; move it meanwhile, with and without the capture. The libraries are
 * opened by name, as weak imports are. SprocketCheck.txt, next to it. */
#include <Quickdraw.h>
#include <Windows.h>
#include <Dialogs.h>
#include <Events.h>
#include <Memory.h>
#include <OSUtils.h>
#include <Multiverse.h>
#include <stdio.h>
#include <string.h>

static FILE *f;

static Ptr sym(ConstStr63Param lib, const char *name)
{
	Str255 n, err;
	Ptr a = 0, m;
	SymClass c;
	ConnectionID id = 0;
	n[0] = strlen(name);
	memcpy(n + 1, name, n[0]);
	if (GetSharedLibrary(lib, 'pwpc', 1, &id, &m, err) != noErr || FindSymbol(id, n, &a, &c) != noErr)
		return 0;
	return a;
}
#define F(lib, ret, name, args) ret (*name) args = (ret (*) args)sym(lib, #name)

/* DrawSprocket.h's attributes (72 bytes) */
typedef struct {
	unsigned long frequency, width, height, r1, r2, colorNeeds;
	CTabHandle colorTable;
	unsigned long options, backMask, displayMask, backBest, displayBest, pages;
	char filler[3];
	Boolean confirm;
	unsigned long r3[4], more[16];
} Attr;

typedef struct { unsigned char major, minor, stage, rev; } Version;	/* given back in memory, as Apple's compilers do */

static void show(const char *what, const Attr *a)
{
	fprintf(f, "%s %4lu x %-4lu %5.1f Hz  colours %lu  options %lx  back %02lx/%lu  display %02lx/%lu  pages %lu\n", what,
	        a->width, a->height, a->frequency / 65536.0, a->colorNeeds, a->options, a->backMask, a->backBest,
	        a->displayMask, a->displayBest, a->pages);
}

static void draw_sprocket(void)
{
	static const struct { short w, h, back, disp, pages, colour; unsigned long opt; } ask[] = {
		{ 640, 480, 16, 16, 1, 2, 0 }, { 640, 480, 16, 16, 2, 2, 0 }, { 640, 480, 16, 16, 1, 0, 0 }, { 640, 480, 16, 16, 1, 1, 0 },
		{ 640, 480, 32, 32, 1, 2, 0 }, { 640, 480, 8, 8, 1, 2, 0 }, { 640, 480, 16, 16, 2, 2, 2 }, { 640, 480, 16, 16, 1, 2, 4 },
		{ 800, 600, 16, 16, 1, 2, 0 }, { 1024, 768, 16, 16, 1, 2, 0 }, { 1024, 768, 32, 32, 2, 2, 0 }, { 960, 540, 32, 32, 1, 2, 0 },
		{ 512, 384, 16, 16, 1, 2, 0 },
		{ 1920, 1080, 16, 16, 1, 2, 0 }, { 1920, 1080, 32, 32, 1, 2, 0 }, { 1920, 1080, 16, 16, 2, 2, 0 }, { 1920, 1200, 16, 16, 1, 2, 0 },
		{ 2560, 1440, 16, 16, 1, 2, 0 }, { 0, 0, 0, 0, 0, 0, 0 } };
	ConstStr63Param L = (ConstStr63Param)"\pDrawSprocketLib";
	F(L, long, DSpStartup, (void));
	F(L, long, DSpShutdown, (void));
	F(L, Version, DSpGetVersion, (void));
	F(L, long, DSpGetFirstContext, (unsigned long, void **));
	F(L, long, DSpGetNextContext, (void *, void **));
	F(L, long, DSpContext_GetAttributes, (void *, Attr *));
	F(L, long, DSpFindBestContext, (Attr *, void **));
	F(L, long, DSpContext_Reserve, (void *, Attr *));
	F(L, long, DSpContext_Release, (void *));
	F(L, long, DSpContext_SetState, (void *, unsigned long));
	F(L, long, DSpContext_GetBackBuffer, (void *, unsigned long, CGrafPtr *));
	F(L, long, DSpContext_SwapBuffers, (void *, void *, void *));
	F((ConstStr63Param)"\pInterfaceLib", short, DMGetDisplayIDByGDevice, (GDHandle, unsigned long *, Boolean));
	unsigned long id = 0;
	void *c = 0;
	Attr a;
	long e, n = 0;
	int i;

	if (!DSpStartup) { fprintf(f, "DrawSprocketLib: not there\n"); return; }
	if (DSpGetVersion) {
		Version v = DSpGetVersion();
		fprintf(f, "DrawSprocketLib %x.%x.%x\n", v.major, v.minor >> 4, v.minor & 15);
	}
	fprintf(f, "DSpStartup %ld\n", e = DSpStartup());
	if (e)
		return;
	if (DMGetDisplayIDByGDevice)
		fprintf(f, "display ID: %d", DMGetDisplayIDByGDevice(GetMainDevice(), &id, false));
	fprintf(f, " %08lx\n", id);
	for (e = DSpGetFirstContext(id, &c); !e && c && n < 200; e = DSpGetNextContext(c, &c), n++) {
		memset(&a, 0, sizeof a);
		if ((e = DSpContext_GetAttributes(c, &a))) { fprintf(f, "  attributes: %ld\n", e); break; }
		show("  has", &a);
	}
	fprintf(f, "%ld context(s), last answer %ld\n", n, e);
	for (i = 0; ask[i].w; i++) {
		CGrafPtr p = 0;
		memset(&a, 0, sizeof a);
		a.width = ask[i].w; a.height = ask[i].h; a.colorNeeds = ask[i].colour; a.options = ask[i].opt;
		a.backMask = a.backBest = ask[i].back; a.displayMask = a.displayBest = ask[i].disp;
		a.pages = ask[i].pages;
		show("ask  ", &a);
		c = 0;
		e = DSpFindBestContext(&a, &c);
		fprintf(f, "      FindBestContext %ld", e);
		if (!e && c) {
			Attr b;
			memset(&b, 0, sizeof b);
			DSpContext_GetAttributes(c, &b);
			fprintf(f, "; Reserve %ld", e = DSpContext_Reserve(c, &a));
			if (!e) {
				fprintf(f, "; SetState %ld", e = DSpContext_SetState(c, 0));
				if (!e) {
					e = DSpContext_GetBackBuffer(c, 0, &p);
					fprintf(f, "; BackBuffer %ld", e);
					if (!e && p) {
						Rect r;
						GDHandle g = GetMainDevice();
						SetPort((GrafPtr)p);
						r = p->portRect;
						PaintRect(&r);
						fprintf(f, " %d x %d, screen %d x %d x %d", r.right - r.left, r.bottom - r.top,
						        (**g).gdRect.right - (**g).gdRect.left, (**g).gdRect.bottom - (**g).gdRect.top,
						        (**(**g).gdPMap).pixelSize);
						fprintf(f, "; Swap %ld", DSpContext_SwapBuffers(c, 0, 0));
					}
				}
				DSpContext_SetState(c, 2);
				DSpContext_Release(c);
			}
			fprintf(f, "\n");
			show("      got", &b);
		} else
			fprintf(f, "\n");
		fflush(f);
	}
	fprintf(f, "DSpShutdown %ld\n", DSpShutdown());
	SetPort(LMGetWMgrPort());
}

typedef struct { unsigned long label, kind; Str63 name; unsigned long r[2]; } Info;
typedef struct { unsigned long hi, lo; void *element; unsigned long refCon, data; } Evt;

/* r81: as Unreal does, the mouse taken first, then another size of the screen; and back */
static void other_size(int on)
{
	ConstStr63Param L = (ConstStr63Param)"\pDrawSprocketLib";
	F(L, long, DSpStartup, (void));
	F(L, long, DSpShutdown, (void));
	F(L, long, DSpFindBestContext, (Attr *, void **));
	F(L, long, DSpContext_Reserve, (void *, Attr *));
	F(L, long, DSpContext_Release, (void *));
	F(L, long, DSpContext_SetState, (void *, unsigned long));
	static void *c = 0;
	Attr a;
	if (!DSpStartup)
		return;
	if (on) {
		memset(&a, 0, sizeof a);
		a.width = 800; a.height = 600; a.colorNeeds = 2; a.pages = 1;
		a.backMask = a.backBest = a.displayMask = a.displayBest = 16;
		if (DSpStartup() == 0 && DSpFindBestContext(&a, &c) == 0 && DSpContext_Reserve(c, &a) == 0)
			fprintf(f, "800 x 600: %ld\n", DSpContext_SetState(c, 0));
	} else if (c) {
		DSpContext_SetState(c, 2);
		DSpContext_Release(c);
		fprintf(f, "back: %ld\n", DSpShutdown());
		c = 0;
	}
}

static void input_sprocket(void)
{
	ConstStr63Param L = (ConstStr63Param)"\pInputSprocketLib";
	F(L, long, ISpStartup, (void));
	F(L, long, ISpShutdown, (void));
	F(L, long, ISpTickle, (void));
	F(L, long, ISpDevices_Extract, (unsigned long, unsigned long *, void **));
	F(L, long, ISpDevices_ExtractByClass, (OSType, unsigned long, unsigned long *, void **));
	F(L, long, ISpDevice_GetDefinition, (void *, unsigned long, void *));
	F(L, long, ISpDevices_Activate, (unsigned long, void **));
	F(L, long, ISpDevices_Deactivate, (unsigned long, void **));
	F(L, long, ISpDevice_GetElementList, (void *, void **));
	F(L, long, ISpElementList_Extract, (void *, unsigned long, unsigned long *, void **));
	F(L, long, ISpElement_GetInfo, (void *, Info *));
	F(L, long, ISpElement_GetNextEvent, (void *, unsigned long, Evt *, Boolean *));
	void *dev[16], *el[16], *list = 0;
	unsigned long nd = 0, ne = 0, i, start, next;
	long e, sum[16] = { 0 }, cnt[16] = { 0 };
	int changed = 0;

	if (!ISpStartup) { fprintf(f, "InputSprocketLib: not there\n"); return; }
	fprintf(f, "ISpStartup %ld\n", e = ISpStartup());
	if (e)
		return;
	e = ISpDevices_Extract(16, &nd, dev);
	fprintf(f, "devices: %ld, %lu\n", e, nd);
	for (i = 0; i < nd && i < 16; i++) {
		struct { Str63 name; OSType cls, id; unsigned long perm, flags, r[3]; } d;
		memset(&d, 0, sizeof d);
		e = ISpDevice_GetDefinition(dev[i], sizeof d, &d);
		fprintf(f, "  %ld \"%.*s\" %.4s %.4s\n", e, d.name[0], d.name + 1, (char *)&d.cls, (char *)&d.id);
	}
	e = ISpDevices_ExtractByClass('mous', 16, &nd, dev);
	fprintf(f, "mice: %ld, %lu\n", e, nd);
	if (e || !nd) { ISpShutdown(); return; }
	fprintf(f, "Activate %ld\n", ISpDevices_Activate(nd, dev));
	ISpDevice_GetElementList(dev[0], &list);
	e = ISpElementList_Extract(list, 16, &ne, el);
	fprintf(f, "elements: %ld, %lu\n", e, ne);
	if (ne > 16)
		ne = 16;
	for (i = 0; i < ne; i++) {
		Info n;
		memset(&n, 0, sizeof n);
		ISpElement_GetInfo(el[i], &n);
		fprintf(f, "  %lu \"%.*s\" %.4s %.4s\n", i, n.name[0], n.name + 1, (char *)&n.kind, (char *)&n.label);
	}
	fflush(f);
	start = next = TickCount();
	while (TickCount() < start + 40 * 60) {
		for (i = 0; i < ne; i++) {
			Evt v;
			Boolean was = true;
			while (ISpElement_GetNextEvent(el[i], sizeof v, &v, &was) == 0 && was) {
				sum[i] += (long)v.data;
				cnt[i]++;
			}
		}
		if (ISpTickle)
			ISpTickle();
		if (TickCount() >= next) {
			Point p;
			next += 60;
			if (TickCount() - start >= 10 * 60 && !changed)
				other_size(changed = 1);
			else if (TickCount() - start >= 20 * 60 && changed == 1)
				other_size((changed = 2) & 1);
			p = LMGetMouseLocation();
			fprintf(f, "%2lu s  pointer %d,%d button %d ", (TickCount() - start) / 60, p.h, p.v, Button());
			for (i = 0; i < ne && i < 5; i++)
				fprintf(f, "| %lu: %ld ev, %.3f ", i, cnt[i], sum[i] / 65536.0);
			fprintf(f, "\n");
			fflush(f);
		}
	}
	fprintf(f, "Deactivate %ld\n", ISpDevices_Deactivate(nd, dev));
	fprintf(f, "ISpShutdown %ld\n", ISpShutdown());
}

int main(void)
{
	EventRecord ev;
	InitGraf(&qd.thePort);
	InitFonts();
	InitWindows();
	InitCursor();
	f = fopen("SprocketCheck.txt", "w");
	if (!f)
		return 1;
	fprintf(f, "SprocketCheck\n");
	WaitNextEvent(everyEvent, &ev, 30, 0);
	draw_sprocket();
	fflush(f);
	WaitNextEvent(everyEvent, &ev, 30, 0);
	input_sprocket();
	fprintf(f, "done\n");
	fclose(f);
	SysBeep(1);
	return 0;
}
