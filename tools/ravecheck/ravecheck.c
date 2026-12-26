/* ravecheck.c - RaveCheck: the same small scenes drawn by every RAVE engine
 * ShapeShiftShaver r72 (2026), GPL 2 or later. Mac OS 9, PowerPC, built with
 * Retro68 (tools/ravecheck/README.txt).
 *
 * What for: ShapeShiftShaver offers Mac OS a RAVE engine of its own (3D by
 * the host's graphics card). This program draws a list of scenes with each
 * engine Mac OS lists for the main screen, reads the pixels back from the
 * screen's memory, and
 *   - compares every engine with Apple's software engine, scene by scene,
 *     where that one draws the scene at all (it has no blending, no coloured
 *     light on textures);
 *   - checks a few pixels against the value RAVE's documentation gives
 *     (flat colours, the blend formulas).
 * It writes RaveCheck.txt (ASCII, CR line ends) and each picture as a .ppm
 * file next to the application, then quits. At the very end it leaves one
 * draw context and one texture of the first engine undeleted, on purpose:
 * an engine must cope with a program that ends that way.
 *
 * RAVE's own header is not in Retro68: the few structures are described
 * here (same fields, same order as Apple's RAVE.h), and the functions are
 * looked up in the shared library when the program starts.
 */
#include <Quickdraw.h>
#include <Windows.h>
#include <Menus.h>
#include <Fonts.h>
#include <TextEdit.h>
#include <Dialogs.h>
#include <Events.h>
#include <Files.h>
#include <Processes.h>
#include <Memory.h>
#include <ToolUtils.h>
#include <OSUtils.h>
#include <Gestalt.h>
#include <math.h>
#include <stdlib.h>

#define VERSION "3"
#define W 256
#define H 256
#define ENGINES_MAX 6

/* ---- what is needed of RAVE.h */
typedef struct { long left, right, top, bottom; } QARect;
typedef struct { long type; long m[5]; } QADevice;		/* type 1: m[0] = GDHandle */
typedef struct { float x, y, z, invW, r, g, b, a; } QAVGouraud;
typedef struct { float x, y, z, invW, r, g, b, a, uOverW, vOverW, kd_r, kd_g, kd_b, ks_r, ks_g, ks_b; } QAVTexture;
typedef struct { long width, height, rowBytes; void *pixmap; } QAImage;
typedef struct QAContext QAContext;
struct QAContext {
	void *priv;
	long version;
	void (*setFloat)(QAContext *, long, float);
	void (*setInt)(QAContext *, long, unsigned long);
	void (*setPtr)(QAContext *, long, const void *);
	float (*getFloat)(const QAContext *, long);
	unsigned long (*getInt)(const QAContext *, long);
	void *(*getPtr)(const QAContext *, long);
	void (*drawPoint)(const QAContext *, const QAVGouraud *);
	void (*drawLine)(const QAContext *, const QAVGouraud *, const QAVGouraud *);
	void (*drawTriGouraud)(const QAContext *, const QAVGouraud *, const QAVGouraud *, const QAVGouraud *, unsigned long);
	void (*drawTriTexture)(const QAContext *, const QAVTexture *, const QAVTexture *, const QAVTexture *, unsigned long);
	void (*drawVGouraud)(const QAContext *, unsigned long, long, const QAVGouraud *, const unsigned long *);
	void (*drawVTexture)(const QAContext *, unsigned long, long, const QAVTexture *, const unsigned long *);
	void (*drawBitmap)(const QAContext *, const QAVGouraud *, void *);
	void (*renderStart)(const QAContext *, const QARect *, const QAContext *);
	long (*renderEnd)(const QAContext *, const QARect *);
	long (*renderAbort)(const QAContext *);
	long (*flush)(const QAContext *);
	long (*sync)(const QAContext *);
};
enum {	/* tags and values used here */
	kTagZFunction = 0, kTagBGa = 1, kTagBGr = 2, kTagBGg = 3, kTagBGb = 4, kTagWidth = 5,
	kTagBlend = 9, kTagTextureFilter = 11, kTagTextureOp = 12, kTagTexture = 13,
	kZNone = 0, kZLT = 1,
	kBlendPreMultiply = 0, kBlendInterpolate = 1,
	kOpNone = 0, kOpModulate = 1, kOpHighlight = 2, kOpDecal = 4,
	kPixRGB16 = 1, kPixARGB16 = 2, kPixRGB32 = 3, kPixARGB32 = 4, kPixCL8 = 6,
	kModeTri = 3, kModeStrip = 4, kModeFan = 5
};
static void *(*QAFirst)(const QADevice *);
static void *(*QANext)(const QADevice *, const void *);
static long (*QAGestalt)(const void *, long, void *);
static long (*QAContextNew)(const QADevice *, const QARect *, const void *, const void *, unsigned long, QAContext **);
static void (*QAContextDelete)(QAContext *);
static long (*QATextureNew)(const void *, unsigned long, long, const QAImage *, void **);
static long (*QATextureDetach)(const void *, void *);
static void (*QATextureDelete)(const void *, void *);
static long (*QABitmapNew)(const void *, unsigned long, long, const QAImage *, void **);
static long (*QABitmapDetach)(const void *, void *);
static void (*QABitmapDelete)(const void *, void *);
static long (*QAColorTableNew)(const void *, long, void *, long, void **);
static void (*QAColorTableDelete)(const void *, void *);
static long (*QATextureBindColorTable)(const void *, void *, void *);

/* ---- state */
static WindowPtr win;
static QADevice dev;
static QARect place;					/* the window's inside, on the screen */
static struct { void *e; char name[64]; long optional, fast, vendor, id, revision; } eng[ENGINES_MAX];
static int nEng, apple = -1;				/* Apple's software engine among them, or -1 */
static unsigned char pic[ENGINES_MAX][W * H * 3];	/* a scene as each engine drew it */
static unsigned char drawn[ENGINES_MAX];
static const float BG[3] = { 0.125f, 0.25f, 0.5f };	/* 32, 64, 128 */
static char journal[24000];
static long nJournal;
static short volApp;
static long dirApp;

/* ---- text: plain ASCII, no C library */
static void j_txt(const char *s) { while (*s && nJournal < (long)sizeof journal - 2) journal[nJournal++] = *s++; }
static void j_nb(long v)
{
	char c[14]; int n = 0; unsigned long u = v < 0 ? (unsigned long)(-v) : (unsigned long)v;
	if (v < 0) j_txt("-");
	do { c[n++] = (char)('0' + u % 10); u /= 10; } while (u);
	while (n && nJournal < (long)sizeof journal - 2) journal[nJournal++] = c[--n];
}
static void j_hex(unsigned long v)
{
	int i;
	for (i = 28; i >= 0 && nJournal < (long)sizeof journal - 2; i -= 4) journal[nJournal++] = "0123456789abcdef"[(v >> i) & 15];
}
static void j_end(void) { if (nJournal < (long)sizeof journal - 1) journal[nJournal++] = '\r'; }
static void to_pascal(const char *s, Str255 p) { int n = 0; while (s[n] && n < 255) { p[n + 1] = (unsigned char)s[n]; n++; } p[0] = (unsigned char)n; }

static void file_write(const char *name, OSType type, const void *a, long na, const void *b, long nb)
{
	FSSpec f; Str255 pn; short ref;
	to_pascal(name, pn);
	if (FSMakeFSSpec(volApp, dirApp, pn, &f) == fnfErr) FSpCreate(&f, 'ttxt', type, 0);
	if (FSpOpenDF(&f, fsWrPerm, &ref) != noErr) return;
	SetEOF(ref, 0);
	if (na) FSWrite(ref, &na, a);
	if (nb) FSWrite(ref, &nb, b);
	FSClose(ref);
}
static void journal_write(void) { file_write("RaveCheck.txt", 'TEXT', journal, nJournal, 0, 0); FlushVol(0, volApp); }

/* ---- RAVE: the library */
static Ptr symbol(const char *name)
{
	Str255 n, err; Ptr address = 0, mainAddr; SymClass cls; ConnectionID c = 0;
	to_pascal(name, n);
	if (GetSharedLibrary((ConstStr63Param)"\pQuickDraw\252 3D Accelerator", 'pwpc', 1 /* kReferenceCFrag */, &c, &mainAddr, err) != noErr) return 0;
	if (FindSymbol(c, n, &address, &cls) != noErr) return 0;
	return address;
}
static int bind_rave(void)
{
	QAFirst = (void *(*)(const QADevice *))symbol("QADeviceGetFirstEngine");
	QANext = (void *(*)(const QADevice *, const void *))symbol("QADeviceGetNextEngine");
	QAGestalt = (long (*)(const void *, long, void *))symbol("QAEngineGestalt");
	QAContextNew = (long (*)(const QADevice *, const QARect *, const void *, const void *, unsigned long, QAContext **))symbol("QADrawContextNew");
	QAContextDelete = (void (*)(QAContext *))symbol("QADrawContextDelete");
	QATextureNew = (long (*)(const void *, unsigned long, long, const QAImage *, void **))symbol("QATextureNew");
	QATextureDetach = (long (*)(const void *, void *))symbol("QATextureDetach");
	QATextureDelete = (void (*)(const void *, void *))symbol("QATextureDelete");
	QABitmapNew = (long (*)(const void *, unsigned long, long, const QAImage *, void **))symbol("QABitmapNew");
	QABitmapDetach = (long (*)(const void *, void *))symbol("QABitmapDetach");
	QABitmapDelete = (void (*)(const void *, void *))symbol("QABitmapDelete");
	QAColorTableNew = (long (*)(const void *, long, void *, long, void **))symbol("QAColorTableNew");
	QAColorTableDelete = (void (*)(const void *, void *))symbol("QAColorTableDelete");
	QATextureBindColorTable = (long (*)(const void *, void *, void *))symbol("QATextureBindColorTable");
	return QAFirst && QANext && QAGestalt && QAContextNew && QAContextDelete && QATextureNew && QATextureDelete;
}
static void list_engines(void)
{
	void *e;
	int k;
	for (e = QAFirst(&dev); e && nEng < ENGINES_MAX; e = QANext(&dev, e)) {
		long n = 0;
		eng[nEng].e = e;
		QAGestalt(e, 0, &eng[nEng].optional);
		QAGestalt(e, 1, &eng[nEng].fast);
		QAGestalt(e, 2, &eng[nEng].vendor);
		QAGestalt(e, 3, &eng[nEng].id);
		QAGestalt(e, 4, &eng[nEng].revision);
		eng[nEng].name[0] = 0;
		if (QAGestalt(e, 5, &n) == 0 && n > 0 && n < (long)sizeof eng[0].name) QAGestalt(e, 6, eng[nEng].name);
		for (k = 0; k < (int)sizeof eng[0].name - 1 && eng[nEng].name[k] >= ' ' && eng[nEng].name[k] < 127; k++) {}
		eng[nEng].name[k] = 0;
		if (eng[nEng].vendor == 0 && apple < 0) apple = nEng;		/* kQAVendor_Apple, its software engine first */
		j_txt("ENGINE "); j_nb(nEng + 1); j_txt(" : "); j_txt(eng[nEng].name); j_txt(" ; vendor "); j_nb(eng[nEng].vendor);
		j_txt(", id "); j_nb(eng[nEng].id); j_txt(", revision "); j_nb(eng[nEng].revision);
		j_txt(" ; optional "); j_hex((unsigned long)eng[nEng].optional); j_txt(", fast "); j_hex((unsigned long)eng[nEng].fast); j_end();
		nEng++;
	}
}

/* ---- the pixels of the window's inside, from the screen's memory, as R G B */
static void grab(unsigned char *rgb)
{
	PixMapHandle pm = (**GetMainDevice()).gdPMap;
	const unsigned char *base = (const unsigned char *)(**pm).baseAddr;
	long rb = (**pm).rowBytes & 0x3fff;
	int depth = (**pm).pixelSize, x, y;
	for (y = 0; y < H; y++) {
		const unsigned char *s = base + (place.top + y) * rb + place.left * (depth / 8);
		for (x = 0; x < W; x++, rgb += 3) {
			if (depth == 32) { rgb[0] = s[1]; rgb[1] = s[2]; rgb[2] = s[3]; s += 4; }
			else if (depth == 16) {
				unsigned v = ((unsigned)s[0] << 8) | s[1];
				unsigned r = (v >> 10) & 31, g = (v >> 5) & 31, b = v & 31;
				rgb[0] = (unsigned char)((r << 3) | (r >> 2)); rgb[1] = (unsigned char)((g << 3) | (g >> 2)); rgb[2] = (unsigned char)((b << 3) | (b >> 2));
				s += 2;
			} else { rgb[0] = rgb[1] = rgb[2] = 0; }
		}
	}
}

/* ---- textures made here: 8 x 8, every texel its own colour, no symmetry */
static unsigned long tex32[64], texA32[64];
static unsigned short tex16[64], texA16[64];
static unsigned char tex8[64];
static unsigned long clut[256];
static unsigned long bmp32[16 * 16];
static void make_textures(void)
{
	int i, x, y;
	for (y = 0; y < 8; y++) for (x = 0; x < 8; x++) {
		unsigned long r = (unsigned long)(x * 36), g = (unsigned long)(y * 36), b = (unsigned long)(((x + 2 * y) & 7) * 36);
		if (x == 0 && y == 0) { r = 255; g = 0; b = 0; }			/* top left red */
		if (x == 7 && y == 0) { r = 0; g = 255; b = 0; }			/* top right green */
		if (x == 0 && y == 7) { r = 0; g = 0; b = 255; }			/* bottom left blue */
		if (x == 7 && y == 7) { r = 255; g = 255; b = 0; }			/* bottom right yellow */
		tex32[y * 8 + x] = (r << 16) | (g << 8) | b;
		texA32[y * 8 + x] = ((unsigned long)(x < 4 ? 255 : (y < 4 ? 128 : 0)) << 24) | (r << 16) | (g << 8) | b;
		tex16[y * 8 + x] = (unsigned short)(((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3));
		texA16[y * 8 + x] = (unsigned short)((((x + y) & 1) ? 0x8000 : 0) | ((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3));
		tex8[y * 8 + x] = (unsigned char)(y * 8 + x);
	}
	for (i = 0; i < 256; i++) clut[i] = i < 64 ? tex32[i] : 0x00ff00ffUL;
	for (y = 0; y < 16; y++) for (x = 0; x < 16; x++)
		bmp32[y * 16 + x] = (x == y) ? 0x00ffffffUL : ((unsigned long)(x * 17) << 16) | ((unsigned long)(y * 17) << 8) | 0x40;
}

/* ---- drawing helpers */
static QAVGouraud vg(float x, float y, float z, float r, float g, float b, float a)
{
	QAVGouraud v; v.x = x; v.y = y; v.z = z; v.invW = 1.0f; v.r = r; v.g = g; v.b = b; v.a = a; return v;
}
static QAVTexture vt(float x, float y, float u, float v_, float invW)
{
	QAVTexture v; v.x = x; v.y = y; v.z = 0.5f; v.invW = invW; v.r = v.g = v.b = 1.0f; v.a = 1.0f;
	v.uOverW = u * invW; v.vOverW = v_ * invW; v.kd_r = v.kd_g = v.kd_b = 1.0f; v.ks_r = v.ks_g = v.ks_b = 0.0f; return v;
}
static void quad_g(QAContext *c, float x0, float y0, float x1, float y1, float z, float r, float g, float b, float a)
{
	QAVGouraud p = vg(x0, y0, z, r, g, b, a), q = vg(x1, y0, z, r, g, b, a), s = vg(x1, y1, z, r, g, b, a), t = vg(x0, y1, z, r, g, b, a);
	c->drawTriGouraud(c, &p, &q, &s, 0);
	c->drawTriGouraud(c, &p, &s, &t, 0);
}
/* a texture over the square 32..224, its 8 texels 24 points each; kd, ks: the light on it */
static void quad_t(QAContext *c, float kd_r, float kd_g, float kd_b, float ks, float invWright)
{
	QAVTexture p = vt(32, 32, 0, 0, 1.0f), q = vt(224, 32, 1, 0, invWright), s = vt(224, 224, 1, 1, invWright), t = vt(32, 224, 0, 1, 1.0f);
	QAVTexture *all[4]; int i;
	all[0] = &p; all[1] = &q; all[2] = &s; all[3] = &t;
	for (i = 0; i < 4; i++) { all[i]->kd_r = kd_r; all[i]->kd_g = kd_g; all[i]->kd_b = kd_b; all[i]->ks_r = all[i]->ks_g = all[i]->ks_b = ks; }
	c->drawTriTexture(c, &p, &q, &s, 0);
	c->drawTriTexture(c, &p, &s, &t, 0);
}
static void *texture(int e, long type, void *pixels, long rowBytes)
{
	QAImage im; void *t = 0;
	im.width = 8; im.height = 8; im.rowBytes = rowBytes; im.pixmap = pixels;
	if (QATextureNew(eng[e].e, 0, type, &im, &t) != 0) return 0;
	if (t && QATextureDetach) QATextureDetach(eng[e].e, t);
	return t;
}

/* ---- the scenes. Each returns 0 when the engine cannot draw it. */
typedef int (*Scene)(int e, QAContext *c);

static int s_gouraud(int e, QAContext *c)
{
	QAVGouraud a = vg(128, 16, 0.5f, 1, 0, 0, 1), b = vg(240, 240, 0.5f, 0, 1, 0, 1), d = vg(16, 240, 0.5f, 0, 0, 1, 1);
	(void)e;
	c->setInt(c, kTagZFunction, kZNone);
	c->drawTriGouraud(c, &a, &b, &d, 0);
	quad_g(c, 8, 8, 40, 40, 0.5f, 1, 1, 1, 1);			/* a white square, top left */
	return 1;
}
static int s_depth(int e, QAContext *c)
{
	(void)e;
	c->setInt(c, kTagZFunction, kZLT);
	quad_g(c, 32, 32, 160, 160, 0.25f, 0, 1, 0, 1);		/* near, green, first */
	quad_g(c, 96, 96, 224, 224, 0.75f, 1, 0, 0, 1);		/* far, red, after: must stay behind */
	quad_g(c, 160, 16, 240, 64, 0.75f, 0, 0, 1, 1);		/* far, blue, first */
	quad_g(c, 200, 32, 250, 110, 0.25f, 1, 1, 0, 1);	/* near, yellow, after: in front */
	return 1;
}
static int tex_scene(int e, QAContext *c, long type, void *pixels, long rowBytes, long op, long filter,
					 float kd_r, float kd_g, float kd_b, float ks, float invWright, long blend)
{
	void *t;
	if (!(eng[e].optional & 2) || !c->drawTriTexture) return 0;
	t = texture(e, type, pixels, rowBytes);
	if (!t) return 0;
	c->setInt(c, kTagZFunction, kZNone);
	c->setInt(c, kTagTextureFilter, (unsigned long)filter);
	c->setInt(c, kTagTextureOp, (unsigned long)op);
	if (blend >= 0) c->setInt(c, kTagBlend, (unsigned long)blend);
	c->setPtr(c, kTagTexture, t);
	quad_t(c, kd_r, kd_g, kd_b, ks, invWright);
	c->renderEnd(c, 0);									/* (the texture must live until the frame is out) */
	c->setPtr(c, kTagTexture, 0);
	QATextureDelete(eng[e].e, t);
	return 2;											/* frame already ended */
}
static int s_tex32(int e, QAContext *c) { return tex_scene(e, c, kPixRGB32, tex32, 32, kOpNone, 0, 1, 1, 1, 0, 1.0f, -1); }
static int s_tex32_best(int e, QAContext *c) { return tex_scene(e, c, kPixRGB32, tex32, 32, kOpNone, 2, 1, 1, 1, 0, 1.0f, -1); }
static int s_tex16(int e, QAContext *c) { return tex_scene(e, c, kPixRGB16, tex16, 16, kOpNone, 0, 1, 1, 1, 0, 1.0f, -1); }
static int s_texA16(int e, QAContext *c) { return tex_scene(e, c, kPixARGB16, texA16, 16, kOpNone, 0, 1, 1, 1, 0, 1.0f, kBlendInterpolate); }
static int s_texA32(int e, QAContext *c) { return tex_scene(e, c, kPixARGB32, texA32, 32, kOpNone, 0, 1, 1, 1, 0, 1.0f, kBlendInterpolate); }
static int s_tex_mod(int e, QAContext *c) { return tex_scene(e, c, kPixRGB32, tex32, 32, kOpModulate, 0, 0.5f, 0.5f, 0.5f, 0, 1.0f, -1); }
static int s_tex_modc(int e, QAContext *c) { return tex_scene(e, c, kPixRGB32, tex32, 32, kOpModulate, 0, 1.0f, 0.5f, 0.25f, 0, 1.0f, -1); }
/* r81: light above 1 makes a texture brighter (RAVE's documentation) */
static int s_tex_over(int e, QAContext *c) { return tex_scene(e, c, kPixRGB32, tex32, 32, kOpModulate, 0, 2.0f, 2.0f, 2.0f, 0, 1.0f, -1); }
static int s_tex_overc(int e, QAContext *c) { return tex_scene(e, c, kPixRGB32, tex32, 32, kOpModulate, 0, 1.5f, 1.0f, 0.25f, 0, 1.0f, -1); }
static int s_tex_hi(int e, QAContext *c) { return tex_scene(e, c, kPixRGB32, tex32, 32, kOpModulate | kOpHighlight, 0, 0.5f, 0.5f, 0.5f, 0.25f, 1.0f, -1); }
static int s_tex_decal(int e, QAContext *c) { return tex_scene(e, c, kPixARGB32, texA32, 32, kOpDecal, 0, 1, 1, 1, 0, 1.0f, -1); }
static int s_tex_persp(int e, QAContext *c) { return tex_scene(e, c, kPixRGB32, tex32, 32, kOpNone, 0, 1, 1, 1, 0, 0.25f, -1); }
static int s_tex8(int e, QAContext *c)
{
	void *t, *table = 0;
	if (!(eng[e].optional & 2) || !(eng[e].optional & (1L << 14)) || !QAColorTableNew || !QATextureBindColorTable) return 0;
	if (QAColorTableNew(eng[e].e, 0 /* CL8_RGB32 */, clut, 0, &table) != 0 || !table) return 0;
	t = texture(e, kPixCL8, tex8, 8);
	if (!t) { QAColorTableDelete(eng[e].e, table); return 0; }
	QATextureBindColorTable(eng[e].e, t, table);
	c->setInt(c, kTagZFunction, kZNone);
	c->setInt(c, kTagTextureFilter, 0);
	c->setInt(c, kTagTextureOp, kOpNone);
	c->setPtr(c, kTagTexture, t);
	quad_t(c, 1, 1, 1, 0, 1.0f);
	c->renderEnd(c, 0);
	c->setPtr(c, kTagTexture, 0);
	QATextureDelete(eng[e].e, t);
	QAColorTableDelete(eng[e].e, table);
	return 2;
}
static int s_blend_interp(int e, QAContext *c)
{
	if (!(eng[e].optional & (1L << 4))) return 0;			/* kQAOptional_Blend */
	c->setInt(c, kTagZFunction, kZNone);
	c->setInt(c, kTagBlend, kBlendInterpolate);
	quad_g(c, 32, 32, 224, 224, 0.5f, 1, 1, 1, 0.5f);		/* white at half over the background */
	quad_g(c, 96, 96, 160, 160, 0.5f, 1, 0, 0, 0.25f);		/* red at a quarter over that */
	return 1;
}
static int s_blend_premul(int e, QAContext *c)
{
	if (!(eng[e].optional & (1L << 4))) return 0;
	c->setInt(c, kTagZFunction, kZNone);
	c->setInt(c, kTagBlend, kBlendPreMultiply);
	quad_g(c, 32, 32, 224, 224, 0.5f, 0.25f, 0.25f, 0.25f, 0.5f);	/* colour already times alpha */
	return 1;
}
static int s_lines(int e, QAContext *c)
{
	/* (ends at the middle of a point: no engine has to choose between two rows) */
	QAVGouraud a = vg(16.5f, 16.5f, 0.5f, 1, 1, 1, 1), b = vg(240.5f, 16.5f, 0.5f, 1, 1, 1, 1), d = vg(240.5f, 200.5f, 0.5f, 1, 0, 0, 1);
	QAVGouraud p = vg(64, 128, 0.5f, 0, 1, 0, 1), q = vg(128.5f, 128.5f, 0.5f, 1, 1, 0, 1);
	(void)e;
	if (!c->drawLine || !c->drawPoint) return 0;
	c->setInt(c, kTagZFunction, kZNone);
	c->setFloat(c, kTagWidth, 1.0f);
	c->drawLine(c, &a, &b);								/* level */
	c->drawLine(c, &b, &d);								/* upright, white to red */
	c->drawLine(c, &a, &d);								/* slanted */
	c->setFloat(c, kTagWidth, 8.0f);
	c->drawPoint(c, &p);								/* a point 8 wide */
	c->setFloat(c, kTagWidth, 1.0f);
	c->drawPoint(c, &q);
	return 1;
}
static int s_strip_fan(int e, QAContext *c)
{
	QAVGouraud s[6], f[5];
	(void)e;
	if (!c->drawVGouraud) return 0;
	c->setInt(c, kTagZFunction, kZNone);
	s[0] = vg(16, 16, 0.5f, 1, 0, 0, 1); s[1] = vg(16, 96, 0.5f, 0, 1, 0, 1); s[2] = vg(96, 16, 0.5f, 0, 0, 1, 1);
	s[3] = vg(96, 96, 0.5f, 1, 1, 0, 1); s[4] = vg(176, 16, 0.5f, 0, 1, 1, 1); s[5] = vg(176, 96, 0.5f, 1, 0, 1, 1);
	c->drawVGouraud(c, 6, kModeStrip, s, 0);
	f[0] = vg(128, 180, 0.5f, 1, 1, 1, 1); f[1] = vg(48, 240, 0.5f, 1, 0, 0, 1); f[2] = vg(48, 130, 0.5f, 0, 1, 0, 1);
	f[3] = vg(208, 130, 0.5f, 0, 0, 1, 1); f[4] = vg(208, 240, 0.5f, 1, 1, 0, 1);
	c->drawVGouraud(c, 5, kModeFan, f, 0);
	return 1;
}
static int s_bitmap(int e, QAContext *c)
{
	QAImage im; void *b = 0; QAVGouraud at = vg(100, 60, 0.5f, 1, 1, 1, 1);
	if (!QABitmapNew || !QABitmapDelete || !c->drawBitmap) return 0;
	im.width = 16; im.height = 16; im.rowBytes = 64; im.pixmap = bmp32;
	if (QABitmapNew(eng[e].e, 0, kPixRGB32, &im, &b) != 0 || !b) return 0;
	if (QABitmapDetach) QABitmapDetach(eng[e].e, b);
	c->setInt(c, kTagZFunction, kZNone);
	c->drawBitmap(c, &at, b);
	c->renderEnd(c, 0);
	QABitmapDelete(eng[e].e, b);
	return 2;
}

static const struct { const char *name; Scene draw; } scenes[] = {
	{ "gouraud", s_gouraud }, { "depth", s_depth }, { "tex32", s_tex32 }, { "tex32best", s_tex32_best },
	{ "tex16", s_tex16 }, { "texa16", s_texA16 }, { "texa32", s_texA32 }, { "tex8", s_tex8 },
	{ "texmod", s_tex_mod }, { "texmodc", s_tex_modc }, { "texover", s_tex_over }, { "texoverc", s_tex_overc },
	{ "texhi", s_tex_hi }, { "texdecal", s_tex_decal },
	{ "texpersp", s_tex_persp }, { "blendint", s_blend_interp }, { "blendpre", s_blend_premul },
	{ "lines", s_lines }, { "stripfan", s_strip_fan }, { "bitmap", s_bitmap }
};
#define SCENES ((int)(sizeof scenes / sizeof scenes[0]))

/* What some points must be: scene, x, y, red, green, blue. From RAVE's
   documentation (flat colours, depth, interpolated blending, light on a
   texture), and from what Apple's software engine and ours both do where the
   documentation leaves room: a texture's v runs upward (v = 0 is the LAST row
   of the image). The textured square shows the texture's 8 x 8 points 24
   screen points each, texel (0,0) of the image at the bottom left. */
static const struct { const char *scene; short x, y; unsigned char r, g, b; } expected[] = {
	{ "gouraud", 250, 8, 32, 64, 128 },			/* the background */
	{ "gouraud", 24, 24, 255, 255, 255 },		/* the white square */
	{ "gouraud", 128, 24, 246, 5, 5 },			/* 8 points under the red corner */
	{ "depth", 128, 128, 0, 255, 0 },			/* near green stays over far red */
	{ "depth", 200, 200, 255, 0, 0 },
	{ "depth", 220, 48, 255, 255, 0 },			/* near yellow goes over far blue */
	{ "depth", 180, 40, 0, 0, 255 },
	{ "tex32", 44, 44, 0, 0, 255 },				/* u 0, v 0: the image's point 0,7 (blue) */
	{ "tex32", 212, 44, 255, 255, 0 },			/* u 1, v 0: 7,7 (yellow) */
	{ "tex32", 44, 212, 255, 0, 0 },			/* u 0, v 1: 0,0 (red) */
	{ "tex32", 212, 212, 0, 255, 0 },			/* u 1, v 1: 7,0 (green) */
	{ "tex32", 116, 68, 108, 216, 252 },		/* the image's point 3,6 */
	{ "tex16", 44, 44, 0, 0, 255 },
	{ "tex16", 212, 212, 0, 255, 0 },
	{ "tex16", 116, 68, 107, 222, 255 },		/* 3,6 through 5 bits a colour */
	{ "tex8", 212, 44, 255, 255, 0 },
	{ "tex8", 44, 212, 255, 0, 0 },
	{ "texmod", 212, 212, 0, 128, 0 },			/* green at half light */
	{ "texmodc", 212, 44, 255, 128, 0 },		/* yellow under light 1, 0.5, 0.25 */
	{ "texover", 116, 68, 216, 255, 255 },		/* 108, 216, 252 under light 2 */
	{ "texoverc", 116, 68, 162, 216, 63 },		/* under light 1.5, 1, 0.25 */
	{ "texhi", 212, 212, 64, 191, 64 },			/* green at half light plus a quarter of white */
	{ "texa32", 44, 44, 0, 0, 255 },			/* alpha 1 */
	{ "texa32", 212, 212, 16, 160, 64 },		/* green at alpha 128/255 over the background */
	{ "texa32", 212, 44, 32, 64, 128 },			/* alpha 0: the background */
	{ "texdecal", 212, 44, 255, 255, 255 },		/* alpha 0: the vertex's colour, white */
	{ "texdecal", 212, 212, 127, 255, 127 },	/* alpha 128/255: half green, half white */
	{ "blendint", 48, 48, 144, 160, 192 },		/* half white over 32, 64, 128 */
	{ "blendint", 128, 128, 172, 120, 144 },	/* a quarter of red over that */
	/* kQABlend_PreMultiply: the engine's author (both his renderers) has the
	   colour multiplied by alpha by the engine: 0.25 x 0.5 + half the
	   background. Read as "the colour comes already multiplied", the
	   documentation would give 80 96 128: to settle on a real card. */
	{ "blendpre", 128, 128, 48, 64, 96 },
	{ "lines", 128, 16, 255, 255, 255 },		/* on the level line */
	{ "lines", 240, 60, 255, 201, 201 },		/* on the upright one, a quarter of the way to red */
	{ "bitmap", 100, 60, 255, 255, 255 },		/* the bitmap's first point, where the vertex says */
	{ "bitmap", 115, 60, 255, 0, 64 }			/* its last point of the first line */
};
#define EXPECTED ((int)(sizeof expected / sizeof expected[0]))

/* ShapeShiftShaver shows its engine's pictures brighter, as a Mac's monitor did
   (r82: 145 %, a setting that Gestalt 'SSSi' tells): undone here, since what is
   compared is what the engine draws. 0: nothing to undo. */
static unsigned char undo[256];
static int brightness(void)
{
	static const char key[] = "3D brightness ";
	long v = 0; const char *p; int i, n = 0;
	if (Gestalt('SSSi', &v) != noErr || !v) return 0;
	for (p = (const char *)v; *p; p++) {
		for (i = 0; key[i] && p[i] == key[i]; i++) ;
		if (key[i]) continue;
		for (p += i; *p >= '0' && *p <= '9'; p++) n = n * 10 + *p - '0';
		break;
	}
	if (n <= 100 || n > 400) return 0;
	for (i = 0; i < 256; i++) undo[i] = (unsigned char)(255 * pow(i / 255.0, n / 100.0) + 0.5);
	return n;
}

static int same_name(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }

static void run_scene(int s, int e)
{
	QAContext *c = 0;
	int how = 0;
	drawn[e] = 0;
	if (QAContextNew(&dev, &place, 0, eng[e].e, 4 /* kQAContext_DoubleBuffer */, &c) != 0 || !c) {
		j_txt("SCENE "); j_txt(scenes[s].name); j_txt(" ; engine "); j_nb(e + 1); j_txt(" ; NO DRAW CONTEXT"); j_end();
		return;
	}
	c->setFloat(c, kTagBGa, 1.0f); c->setFloat(c, kTagBGr, BG[0]); c->setFloat(c, kTagBGg, BG[1]); c->setFloat(c, kTagBGb, BG[2]);
	c->renderStart(c, 0, 0);
	how = scenes[s].draw(e, c);
	if (how == 0) { if (c->renderAbort) c->renderAbort(c); else c->renderEnd(c, 0); }
	else if (how == 1) c->renderEnd(c, 0);
	if (how && c->sync) c->sync(c);
	if (how) { grab(pic[e]); drawn[e] = 1; }
	if (how && undo[255] && same_name(eng[e].name, "ShapeShiftShaver OpenGL")) {
		long i;
		for (i = 0; i < (long)W * H * 3; i++) pic[e][i] = undo[pic[e][i]];
	}
	QAContextDelete(c);
	j_txt("SCENE "); j_txt(scenes[s].name); j_txt(" ; engine "); j_nb(e + 1);
	if (!how) j_txt(" ; not drawn (the engine does not say it can)");
	else {
		unsigned long sum = 0; long i;
		for (i = 0; i < (long)W * H * 3; i++) sum = sum * 31 + pic[e][i];
		j_txt(" ; drawn ; sum "); j_hex(sum);
	}
	j_end();
}

static void save_picture(int s, int e)
{
	char name[32]; const char *h = "P6\n256 256\n255\n"; char *o = name; const char *p = scenes[s].name;
	*o++ = (char)('0' + (s + 1) / 10); *o++ = (char)('0' + (s + 1) % 10); *o++ = '-';
	while (*p) *o++ = *p++;
	*o++ = '-'; *o++ = 'e'; *o++ = (char)('1' + e);
	p = ".ppm"; while (*p) *o++ = *p++;
	*o = 0;
	file_write(name, 'PPM ', h, 15, pic[e], (long)W * H * 3);
}

static void compare(int s, int e)
{
	long i, far8 = 0, far32 = 0, sum = 0; int big = 0;
	const unsigned char *a = pic[e], *b = pic[apple];
	for (i = 0; i < (long)W * H; i++, a += 3, b += 3) {
		int d0 = a[0] - b[0], d1 = a[1] - b[1], d2 = a[2] - b[2], d;
		if (d0 < 0) d0 = -d0;
		if (d1 < 0) d1 = -d1;
		if (d2 < 0) d2 = -d2;
		d = d0 > d1 ? d0 : d1;
		if (d2 > d) d = d2;
		if (d > 8) far8++;
		if (d > 32) far32++;
		if (d > big) big = d;
		sum += d;
	}
	j_txt("COMPARE "); j_txt(scenes[s].name); j_txt(" ; engine "); j_nb(e + 1); j_txt(" against "); j_txt(eng[apple].name);
	j_txt(" ; points more than 8 apart: "); j_nb(far8); j_txt(" ; more than 32: "); j_nb(far32);
	j_txt(" (of 65536) ; largest "); j_nb(big); j_txt(" ; mean x100 "); j_nb(sum * 100 / ((long)W * H)); j_end();
}

static void check_expected(int s, int e)
{
	int k;
	for (k = 0; k < EXPECTED; k++) {
		const unsigned char *p;
		int d0, d1, d2;
		if (!same_name(expected[k].scene, scenes[s].name)) continue;
		p = pic[e] + ((long)expected[k].y * W + expected[k].x) * 3;
		d0 = p[0] - expected[k].r; d1 = p[1] - expected[k].g; d2 = p[2] - expected[k].b;
		if (d0 < 0) d0 = -d0;
		if (d1 < 0) d1 = -d1;
		if (d2 < 0) d2 = -d2;
		j_txt("EXPECT "); j_txt(scenes[s].name); j_txt(" ; engine "); j_nb(e + 1); j_txt(" ; point "); j_nb(expected[k].x); j_txt(","); j_nb(expected[k].y);
		j_txt(" ; got "); j_nb(p[0]); j_txt(" "); j_nb(p[1]); j_txt(" "); j_nb(p[2]);
		j_txt(" ; wanted "); j_nb(expected[k].r); j_txt(" "); j_nb(expected[k].g); j_txt(" "); j_nb(expected[k].b);
		j_txt((d0 <= 9 && d1 <= 9 && d2 <= 9) ? " ; ok" : " ; DIFFERENT"); j_end();	/* 9: a screen in thousands rounds to 8 */
	}
}

/* A picture drawn in memory (a program may keep it in a file): the colours as
   they are, whatever the 3D brightness of the screen. */
static void check_memory(int e)
{
	static unsigned long pix[64 * 64];
	QADevice d; QARect r; QAContext *c = 0; unsigned long v; int i;
	d.type = 0; d.m[0] = 64 * 4; d.m[1] = kPixRGB32; d.m[2] = 64; d.m[3] = 64; d.m[4] = (long)pix;
	r.left = r.top = 0; r.right = r.bottom = 64;
	for (i = 0; i < 64 * 64; i++) pix[i] = 0x00ff00ffUL;
	j_txt("MEMORY ; engine "); j_nb(e + 1);
	if (QAContextNew(&d, &r, 0, eng[e].e, 0, &c) != 0 || !c) { j_txt(" ; no draw context in memory"); j_end(); return; }
	c->setFloat(c, kTagBGa, 1.0f); c->setFloat(c, kTagBGr, BG[0]); c->setFloat(c, kTagBGg, BG[1]); c->setFloat(c, kTagBGb, BG[2]);
	c->renderStart(c, 0, 0); c->renderEnd(c, 0);
	if (c->sync) c->sync(c);
	QAContextDelete(c);
	v = pix[32 * 64 + 32];
	j_txt(" ; got "); j_nb((v >> 16) & 255); j_txt(" "); j_nb((v >> 8) & 255); j_txt(" "); j_nb(v & 255);
	j_txt(" ; wanted 32 64 128"); 
	i = labs((long)((v >> 16) & 255) - 32) <= 1 && labs((long)((v >> 8) & 255) - 64) <= 1 && labs((long)(v & 255) - 128) <= 1;	/* 1: rounding */
	j_txt(i ? " ; ok" : " ; DIFFERENT"); j_end();
}

/* Bands (r82): a slope from black to a dark grey (0.15), 256 pixels wide; how
   many different greys reach the screen, and the widest step between two
   neighbours. Made brighter from 256 levels: about 38, steps of 3 to 6. */
static void check_levels(int e)
{
	QAContext *c = 0; QAVGouraud a, b, p, q; int x, n = 0, step = 0;
	unsigned char seen[256];
	if (QAContextNew(&dev, &place, 0, eng[e].e, 4, &c) != 0 || !c) return;
	c->setFloat(c, kTagBGa, 1.0f); c->setFloat(c, kTagBGr, 0); c->setFloat(c, kTagBGg, 0); c->setFloat(c, kTagBGb, 0);
	a = vg(0, 0, 0.5f, 0, 0, 0, 1); b = vg(W, 0, 0.5f, 0.15f, 0.15f, 0.15f, 1); p = vg(W, H, 0.5f, 0.15f, 0.15f, 0.15f, 1); q = vg(0, H, 0.5f, 0, 0, 0, 1);
	c->renderStart(c, 0, 0);
	c->drawTriGouraud(c, &a, &b, &p, 0); c->drawTriGouraud(c, &a, &p, &q, 0);
	c->renderEnd(c, 0);
	if (c->sync) c->sync(c);
	grab(pic[e]);
	QAContextDelete(c);
	for (x = 0; x < 256; x++) seen[x] = 0;
	for (x = 0; x < W; x++) {
		const unsigned char *g = pic[e] + ((long)128 * W + x) * 3;
		if (!seen[*g]) { seen[*g] = 1; n++; }
		if (x && *g - g[-3] > step) step = *g - g[-3];
	}
	j_txt("LEVELS ; engine "); j_nb(e + 1); j_txt(" ; dark slope: "); j_nb(n); j_txt(" greys, widest step "); j_nb(step); j_end();
}

int main(void)
{
	Rect r; ProcessSerialNumber psn; ProcessInfoRec info; FSSpec app; Point p; int s, e;
	MaxApplZone(); MoreMasters(); MoreMasters();
	InitGraf(&qd.thePort); InitFonts(); InitWindows(); InitMenus(); TEInit(); InitDialogs(0); InitCursor();
	FlushEvents(everyEvent, 0);
	volApp = 0; dirApp = 0;
	psn.highLongOfPSN = 0; psn.lowLongOfPSN = kCurrentProcess;
	info.processInfoLength = sizeof info; info.processName = 0; info.processAppSpec = &app;
	if (GetProcessInformation(&psn, &info) == noErr) { volApp = app.vRefNum; dirApp = app.parID; }
	j_txt("RaveCheck " VERSION " - the same scenes by every RAVE engine (ShapeShiftShaver)"); j_end();

	SetRect(&r, 48, 64, 48 + W, 64 + H);
	win = NewCWindow(0, &r, (ConstStr255Param)"\pRaveCheck", true, plainDBox, (WindowPtr)-1, false, 0);
	if (!win) return 1;
	SetPort((GrafPtr)win);
	p.h = 0; p.v = 0; LocalToGlobal(&p);
	dev.type = 1; dev.m[0] = (long)GetMainDevice(); dev.m[1] = dev.m[2] = dev.m[3] = dev.m[4] = 0;
	place.left = p.h - (**GetMainDevice()).gdRect.left; place.top = p.v - (**GetMainDevice()).gdRect.top;
	place.right = place.left + W; place.bottom = place.top + H;
	j_txt("Screen: "); j_nb((**(**GetMainDevice()).gdPMap).pixelSize); j_txt(" bits per point ; scenes of 256 x 256 at "); j_nb(place.left); j_txt(","); j_nb(place.top); j_end();
	if (!bind_rave()) { j_txt("No RAVE library (QuickDraw 3D Accelerator) in this Mac OS."); j_end(); journal_write(); return 0; }
	make_textures();
	list_engines();
	e = brightness();
	if (e) { j_txt("ShapeShiftShaver's 3D brightness, undone for the comparison: "); j_nb(e); j_txt(" %"); j_end(); }
	if (nEng == 0) { j_txt("No RAVE engine for the main screen."); j_end(); journal_write(); return 0; }
	if (apple < 0) { j_txt("Apple's software engine is not among them: no comparison, only the expected points."); j_end(); }
	journal_write();

	HideCursor();									/* the pointer must not be in the pictures */
	for (s = 0; s < SCENES; s++) {
		for (e = 0; e < nEng; e++) {
			run_scene(s, e);
			if (drawn[e]) { save_picture(s, e); check_expected(s, e); }
		}
		for (e = 0; e < nEng; e++)
			if (apple >= 0 && e != apple && drawn[e] && drawn[apple]) compare(s, e);
		journal_write();
		{ EventRecord ev; if (WaitNextEvent(everyEvent, &ev, 1, 0) && ev.what == keyDown) break; }	/* a key stops it */
	}
	for (e = 0; e < nEng; e++) check_levels(e);
	ShowCursor();
	for (e = 0; e < nEng; e++) check_memory(e);

	/* On purpose: a draw context and a texture of the first engine are left
	   behind when the program ends. The engine must let them go by itself. */
	{
		QAContext *c = 0;
		if (QAContextNew(&dev, &place, 0, eng[0].e, 4, &c) == 0 && c) {
			void *t = texture(0, kPixRGB32, tex32, 32);
			j_txt("Left undeleted on purpose: one draw context"); j_txt(t ? " and one texture" : ""); j_txt(" of engine 1."); j_end();
		}
	}
	j_txt("Normal end."); j_end();
	journal_write();
	return 0;
}
