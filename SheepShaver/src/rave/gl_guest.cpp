// gl_guest.cpp - Mac OS's OpenGL drawn by the host's graphics card (setting glaccel)
// ShapeShiftShaver r87 (2026). SPDX-License-Identifier: GPL-2.0-or-later
//
// Part of gfxaccel.cpp, after rave_host.cpp (its context, its way to the Mac's
// screen) and rave_engine.cpp (its hooks).
//
// Mac OS 9's OpenGL library passes every gl call through a table that begins
// each context: programs call the library, or that table directly
// (agl_macro.h), as the library of utilities (GLU) does. So a context keeps
// being made by Apple's library, and its table is filled with our routines:
// nothing is installed on the Mac's disk, and what we cannot serve (a drawing
// in memory, 256 colours) gets Apple's own table back and is drawn by Apple's
// software as before. The dozen agl calls that choose, make, attach and show a
// context are hooked as RAVE's are.
//
// The calls themselves need no imitation: the host has an OpenGL that still
// knows all of OpenGL 1.1. Each is handed on, its numbers turned to this
// processor's order. The picture is drawn off the screen and goes to the Mac's
// at aglSwapBuffers, through the window's visible region, as RAVE's does.
//
// Read before this was written: SheepRazor (Isaac Braud; a library of its own
// in place of Apple's, OpenGL redone on SDL's GPU interface): the table and its
// order come from there; PocketShaver (Sierra Burkhart; OpenGL redone on
// Metal). No code of either is here.

typedef signed char GLbyte;
typedef short GLshort;
typedef unsigned short GLushort;

#include "gl_calls.h"
#include <string>
#include <tuple>
#include <type_traits>

// ---- what the host's OpenGL must have for the calls done by hand ----------------------

#define GL_HAND(F) \
	F(BindTexture, void, (GLenum, GLuint)) \
	F(AreTexturesResident, GLboolean, (GLsizei, const GLuint *, GLboolean *)) \
	F(Bitmap, void, (GLsizei, GLsizei, GLfloat, GLfloat, GLfloat, GLfloat, const GLubyte *)) \
	F(CallLists, void, (GLsizei, GLenum, const GLvoid *)) \
	F(Color4f, void, (GLfloat, GLfloat, GLfloat, GLfloat)) \
	F(ColorPointer, void, (GLint, GLenum, GLsizei, const GLvoid *)) \
	F(DeleteTextures, void, (GLsizei, const GLuint *)) \
	F(DisableClientState, void, (GLenum)) \
	F(DrawArrays, void, (GLenum, GLint, GLsizei)) \
	F(DrawBuffer, void, (GLenum)) \
	F(DrawElements, void, (GLenum, GLsizei, GLenum, const GLvoid *)) \
	F(DrawPixels, void, (GLsizei, GLsizei, GLenum, GLenum, const GLvoid *)) \
	F(EdgeFlag, void, (GLboolean)) \
	F(EdgeFlagPointer, void, (GLsizei, const GLvoid *)) \
	F(EnableClientState, void, (GLenum)) \
	F(FeedbackBuffer, void, (GLsizei, GLenum, GLfloat *)) \
	F(Finish, void, (void)) \
	F(Flush, void, (void)) \
	F(GenTextures, void, (GLsizei, GLuint *)) \
	F(GetError, GLenum, (void)) \
	F(GetIntegerv, void, (GLenum, GLint *)) \
	F(GetPolygonStipple, void, (GLubyte *)) \
	F(GetTexImage, void, (GLenum, GLint, GLenum, GLenum, GLvoid *)) \
	F(GetTexLevelParameteriv, void, (GLenum, GLint, GLenum, GLint *)) \
	F(Indexd, void, (GLdouble)) \
	F(IndexPointer, void, (GLenum, GLsizei, const GLvoid *)) \
	F(Map1f, void, (GLenum, GLfloat, GLfloat, GLint, GLint, const GLfloat *)) \
	F(Map1d, void, (GLenum, GLdouble, GLdouble, GLint, GLint, const GLdouble *)) \
	F(Map2f, void, (GLenum, GLfloat, GLfloat, GLint, GLint, GLfloat, GLfloat, GLint, GLint, const GLfloat *)) \
	F(Map2d, void, (GLenum, GLdouble, GLdouble, GLint, GLint, GLdouble, GLdouble, GLint, GLint, const GLdouble *)) \
	F(Normal3f, void, (GLfloat, GLfloat, GLfloat)) \
	F(NormalPointer, void, (GLenum, GLsizei, const GLvoid *)) \
	F(PixelMapfv, void, (GLenum, GLsizei, const GLfloat *)) \
	F(PixelMapuiv, void, (GLenum, GLsizei, const GLuint *)) \
	F(PixelMapusv, void, (GLenum, GLsizei, const GLushort *)) \
	F(PixelStorei, void, (GLenum, GLint)) \
	F(PixelTransferf, void, (GLenum, GLfloat)) \
	F(PolygonStipple, void, (const GLubyte *)) \
	F(PopAttrib, void, (void)) \
	F(PrioritizeTextures, void, (GLsizei, const GLuint *, const GLfloat *)) \
	F(PushAttrib, void, (GLbitfield)) \
	F(ReadBuffer, void, (GLenum)) \
	F(ReadPixels, void, (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, GLvoid *)) \
	F(Rectd, void, (GLdouble, GLdouble, GLdouble, GLdouble)) \
	F(RenderMode, GLint, (GLenum)) \
	F(Scissor, void, (GLint, GLint, GLsizei, GLsizei)) \
	F(SelectBuffer, void, (GLsizei, GLuint *)) \
	F(TexCoord4f, void, (GLfloat, GLfloat, GLfloat, GLfloat)) \
	F(TexCoordPointer, void, (GLint, GLenum, GLsizei, const GLvoid *)) \
	F(TexImage1D, void, (GLenum, GLint, GLint, GLsizei, GLint, GLenum, GLenum, const GLvoid *)) \
	F(TexImage2D, void, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const GLvoid *)) \
	F(TexSubImage1D, void, (GLenum, GLint, GLint, GLsizei, GLenum, GLenum, const GLvoid *)) \
	F(TexSubImage2D, void, (GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const GLvoid *)) \
	F(Vertex4f, void, (GLfloat, GLfloat, GLfloat, GLfloat)) \
	F(VertexPointer, void, (GLint, GLenum, GLsizei, const GLvoid *)) \
	F(Viewport, void, (GLint, GLint, GLsizei, GLsizei)) \
	F(ClientActiveTextureARB, void, (GLenum))

static struct {
#define F(name, ret, args) ret (RAVE_GLAPI *name) args;
	GL_HAND(F)
#undef F
} hgl;

// ---- a context of a Mac program ------------------------------------------------------

enum { ARR_VERTEX, ARR_NORMAL, ARR_COLOR, ARR_INDEX, ARR_EDGE, ARR_TEX, ARR_COUNT = ARR_TEX + 8 };
enum { GL_SLOTS = 375, GL_STR = 4 };

struct GLStore { int32 swap, lsb, row, skip_rows, skip_pixels, align; };	// (in the order of their names, 0x0CF0 and 0x0D00)
struct GLArray { int32 size, stride; uint32 type, ptr; bool on; };
struct GLClient { GLStore unpack, pack; GLArray a[ARR_COUNT]; int unit; };

struct GLGuest {
	uint32 ctx, rend;				// the Mac's: its context, whose first word (rend) comes with each call
	void *host;						// ours
	uint32 apple[GL_SLOTS];			// Apple's table, to give back
	uint32 port;					// the window drawn in
	int w, h;						// the size drawn at
	bool attached, doubled;			// has had a window; draws in two buffers
	uint32 draw, read;				// glDrawBuffer, glReadBuffer as the program said them
	GLuint fbo, color, depth;
	GLClient c;
	std::vector<GLClient> stack;	// glPushClientAttrib
	int lock_first, lock_count;		// glLockArraysEXT: the arrays turned then need no more turning
	uint32 locked;					// (which)
	std::vector<uint8> buf[ARR_COUNT];
	std::vector<GLfloat> feedback; uint32 feedback_to;
	std::vector<GLuint> select; uint32 select_to;
	uint32 mode;					// glRenderMode
};

static std::vector<GLGuest *> gl_guests;
static GLGuest *gl_now;				// the context of the call being served
static uint32 gl_tvects, gl_mac_strings[GL_STR], gl_scratch;
static void *gl_host_calls[GL_SLOTS];
static struct { uint32 made, given_back, frames, too_far, ended, unknown; uint64 calls, us; int state; const char *note; } gl_stats;

// Mac memory a call names: the host's address, or NULL when it is not (all) in the Mac's memory
static uint8 *gl_mac(uint32 a, uint64 n)
{
	if (a && n && (guest_pixels(a, n) || (n <= 0x100000 && SheepMem::Contains(a) && SheepMem::Contains(a + (uint32)n - 1))))
		return Mac2HostAddr(a);
	if (a)
		gl_stats.too_far++;
	return NULL;
}

static inline void gl_turn(const uint8 *from, uint8 *to, size_t count, int size)	// Mac's order <-> the host's
{
#ifdef WORDS_BIGENDIAN
	memcpy(to, from, count * size);
#else
	uint16 h; uint32 w, v;
	switch (size) {
	case 1: memcpy(to, from, count); break;
	case 2: for (size_t i = 0; i < count; i++) { memcpy(&h, from + 2 * i, 2); h = (uint16)(h << 8 | h >> 8); memcpy(to + 2 * i, &h, 2); } break;
	case 4: for (size_t i = 0; i < count; i++) { memcpy(&w, from + 4 * i, 4); w = bswap_32(w); memcpy(to + 4 * i, &w, 4); } break;
	case 8: for (size_t i = 0; i < count; i++) {
			memcpy(&w, from + 8 * i, 4); memcpy(&v, from + 8 * i + 4, 4);
			w = bswap_32(w); v = bswap_32(v);
			memcpy(to + 8 * i, &v, 4); memcpy(to + 8 * i + 4, &w, 4);
		} break;
	}
#endif
}

// ---- a call's arguments -----------------------------------------------------------------
// PowerPC, Mac OS: each argument has its words in a list whose first eight are
// r3 to r10 and the rest on the stack; a number with a point is in f1, f2...
// and its words in the list are left empty. The first word is the context's.

struct GLRegs {
	uint32 *g; const double *f; uint32 sp;
	int word, nf, count;				// next word, next f, how many values a list has
	uint32 last;						// the last whole number read: before a list, the name that says its length
	double *room;						// a list, turned
};

static inline uint32 gl_word(GLRegs &r)
{
	const int w = r.word++;
	return r.last = w < 8 ? r.g[w] : ReadMacInt32(r.sp + 24 + 4 * w);
}
static inline GLfloat gl_float(GLRegs &r) { r.word++; return (GLfloat)r.f[r.nf++]; }
static inline GLdouble gl_double(GLRegs &r) { r.word += 2; return r.f[r.nf++]; }

static int gl_values_of(uint32 name)
{
	switch (name) {
	case 0x1200: case 0x1201: case 0x1202: case 0x1203: case 0x1600: case 0x1602:	// light, material colours; position
	case 0x0B66: case 0x0B53: case 0x2201: case 0x1004: case 0x2501: case 0x2502:	// fog, model, environment, border; planes
		return 4;
	case 0x1204: case 0x1603:														// spot direction, colour indexes
		return 3;
	}
	return 1;
}

template<class T> struct GLArg { static T get(GLRegs &r) { return (T)gl_word(r); } };
template<> struct GLArg<GLfloat> { static GLfloat get(GLRegs &r) { return gl_float(r); } };
template<> struct GLArg<GLdouble> { static GLdouble get(GLRegs &r) { return gl_double(r); } };
template<class T> struct GLArg<const T *> {
	static const T *get(GLRegs &r)
	{
		const int n = r.count ? r.count : gl_values_of(r.last);
		const uint8 *from = gl_mac(gl_word(r), n * sizeof(T));
		if (from)
			gl_turn(from, (uint8 *)r.room, n, sizeof(T));
		else
			memset(r.room, 0, n * sizeof(T));
		return (const T *)r.room;
	}
};
template<class T> struct GLArg<T *> { static T *get(GLRegs &r) { return (T *)r.room; } };

template<class F> struct GLServeOf;
template<int...> struct GLSeq {};
template<int N, int... S> struct GLMake : GLMake<N - 1, N - 1, S...> {};
template<int... S> struct GLMake<0, S...> { typedef GLSeq<S...> type; };

template<class F> struct GLHand;
template<class R, class... A> struct GLHand<R (A...)> {
	typedef R (RAVE_GLAPI *Host)(A...);
	typedef std::tuple<A...> Args;
	template<int... S> static R go(void *f, Args &t, GLSeq<S...>) { (void)t; return ((Host)f)(std::get<S>(t)...); }
	static R call(void *f, Args &t) { return go(f, t, typename GLMake<sizeof...(A)>::type()); }
	static uint32 pass(void *f, GLRegs &r) { Args t{ GLArg<A>::get(r)... }; return (uint32)call(f, t); }
	static uint32 tell(void *f, GLRegs &r) { Args t{ GLArg<A>::get(r)... }; call(f, t); return r.g[0]; }
	static uint32 ask(void *f, GLRegs &r);
};

// A list the host fills. How long it is, each name has its own answer to: asked
// twice, over two different fillings, what is the same both times was written
template<class R, class... A> uint32 GLHand<R (A...)>::ask(void *f, GLRegs &r)
{
	typedef typename std::remove_pointer<typename std::tuple_element<sizeof...(A) - 1, Args>::type>::type T;
	static double room[4096], first[4096];
	r.room = room;
	Args t{ GLArg<A>::get(r)... };
	const uint32 name = r.last;						// (the argument before the list)
	size_t most = 32;								// (doubles) enough for all but a map's points
	const bool pixels = name >= 0x0C70 && name <= 0x0C79;
	if (pixels || name == 0x0A00) {					// a pixel map; GL_COEFF, a map's points
		GLint size = 0;
		if (pixels)
			hgl.GetIntegerv(name + 0x40, &size);
		if (size > 4096)
			return r.g[0];
		most = 4096;
	}
	memset(room, 0x5a, most * sizeof(double));
	call(f, t);
	memcpy(first, room, most * sizeof(double));
	memset(room, 0xa5, most * sizeof(double));
	call(f, t);
	size_t n = 0;
	while (n < most * sizeof(double) / sizeof(T) && !memcmp((T *)first + n, (T *)room + n, sizeof(T)))
		n++;
	T *v = (T *)room;
	if (n && sizeof(T) >= 4 && sizeof...(A) == 2) {	// glGetIntegerv and its kin: what the program must not see of ours
		const GLGuest &c = *gl_now;
		switch (name) {
		case 0x0C01: *v = (T)c.draw; break;
		case 0x0C02: *v = (T)c.read; break;
		case 0x0C32: *v = (T)c.doubled; break;
		case 0x0CF0: *v = (T)c.c.unpack.swap; break;
		case 0x0D00: *v = (T)c.c.pack.swap; break;
		case 0x0D33: *v = std::min(*v, (T)2048); break;		// the largest texture: programs of then make tables of it
		case 0x84E2: *v = std::min(*v, (T)4); break;		// texture units
		}
	}
	uint32 to = r.word < 8 ? r.g[r.word] : ReadMacInt32(r.sp + 24 + 4 * r.word);
	if (n)
		if (uint8 *mac = gl_mac(to, n * sizeof(T)))
			gl_turn((const uint8 *)v, mac, n, sizeof(T));
	return r.g[0];
}

// ---- pictures and textures: read where they are, in the Mac's memory ---------------------

static uint64 gl_image_bytes(const GLStore &s, int w, int h, uint32 format, uint32 type)
{
	int parts = 0, size = 0;
	switch (format) {
	case 0x1900: case 0x1901: case 0x1902: case 0x1903: case 0x1904: case 0x1905: case 0x1906: case 0x1909: parts = 1; break;
	case 0x190A: parts = 2; break;							// GL_LUMINANCE_ALPHA
	case 0x1907: case 0x80E0: parts = 3; break;				// GL_RGB, GL_BGR
	case 0x1908: case 0x80E1: case 0x8000: parts = 4; break;	// GL_RGBA, GL_BGRA, GL_ABGR_EXT
	}
	switch (type) {
	case 0x1A00: break;										// GL_BITMAP
	case 0x1400: case 0x1401: size = parts; break;
	case 0x1402: case 0x1403: size = 2 * parts; break;
	case 0x1404: case 0x1405: case 0x1406: size = 4 * parts; break;
	case 0x8032: case 0x8362: size = 1; break;				// a whole point in one number
	case 0x8033: case 0x8034: case 0x8363: case 0x8364: case 0x8365: case 0x8366: size = 2; break;
	case 0x8035: case 0x8036: case 0x8367: case 0x8368: size = 4; break;
	default: parts = 0;
	}
	if (w <= 0 || h <= 0 || !parts || w > 16384 || h > 16384 || s.row < 0 || s.row > 65536 || s.skip_rows < 0 || s.skip_pixels < 0)
		return 0;
	const uint64 row = s.row ? s.row : w, a = s.align;
	const uint64 line = type == 0x1A00 ? (row + 7) / 8 : row * size;
	const uint64 step = (line + a - 1) / a * a;
	return (uint64)(s.skip_rows + h - 1) * step
		+ (type == 0x1A00 ? (uint64)(s.skip_pixels + w + 7) / 8 : (uint64)(s.skip_pixels + w) * size);
}

static void gl_store(const GLStore &s, uint32 base)			// ours to the host's; its numbers are the other way round here
{
#ifdef WORDS_BIGENDIAN
	hgl.PixelStorei(base, s.swap);
#else
	hgl.PixelStorei(base, !s.swap);
#endif
	hgl.PixelStorei(base + 1, s.lsb);
	hgl.PixelStorei(base + 2, s.row);
	hgl.PixelStorei(base + 3, s.skip_rows);
	hgl.PixelStorei(base + 4, s.skip_pixels);
	hgl.PixelStorei(base + 5, s.align);
}

static uint32 gl_pixel_store(GLRegs &r, uint32 name, int32 v)
{
	GLClient &c = gl_now->c;
	const bool pack = name >= 0x0D00 && name <= 0x0D05;
	if ((pack || (name >= 0x0CF0 && name <= 0x0CF5)) && v >= 0 && ((name & 15) != 5 || v == 1 || v == 2 || v == 4 || v == 8)) {
		GLStore &s = pack ? c.pack : c.unpack;
		(&s.swap)[name & 15] = (name & 15) < 2 ? v != 0 : v;
		gl_store(s, pack ? 0x0D00 : 0x0CF0);
	} else
		hgl.PixelStorei(name, v);							// (the host says what is wrong)
	return r.g[0];
}
static uint32 H_PixelStorei(void *, GLRegs &r) { const uint32 name = gl_word(r); return gl_pixel_store(r, name, (int32)gl_word(r)); }
static uint32 H_PixelStoref(void *, GLRegs &r) { const uint32 name = gl_word(r); return gl_pixel_store(r, name, (int32)(gl_float(r) + 0.5f)); }

// The picture a call reads or writes. False: it is not (all) in the Mac's memory, and the call is not made
static bool gl_picture(const GLStore &s, int w, int h, uint32 format, uint32 type, uint32 at, uint8 *&host)
{
	host = NULL;
	if (at == 0)
		return true;
	const uint64 n = gl_image_bytes(s, w, h, format, type);
	return n == 0 || (host = gl_mac(at, n)) != NULL;		// (n 0: nothing to read, or not for us to say)
}

static uint32 H_TexImage2D(void *, GLRegs &r)
{
	const uint32 target = gl_word(r), level = gl_word(r), inside = gl_word(r), w = gl_word(r), h = gl_word(r), border = gl_word(r),
		format = gl_word(r), type = gl_word(r), at = gl_word(r);
	uint8 *p;
	if (gl_picture(gl_now->c.unpack, w, h, format, type, at, p))
		hgl.TexImage2D(target, level, inside, w, h, border, format, type, p);
	return r.g[0];
}
static uint32 H_TexImage1D(void *, GLRegs &r)
{
	const uint32 target = gl_word(r), level = gl_word(r), inside = gl_word(r), w = gl_word(r), border = gl_word(r),
		format = gl_word(r), type = gl_word(r), at = gl_word(r);
	uint8 *p;
	if (gl_picture(gl_now->c.unpack, w, 1, format, type, at, p))
		hgl.TexImage1D(target, level, inside, w, border, format, type, p);
	return r.g[0];
}
static uint32 H_TexSubImage2D(void *, GLRegs &r)
{
	const uint32 target = gl_word(r), level = gl_word(r), x = gl_word(r), y = gl_word(r), w = gl_word(r), h = gl_word(r),
		format = gl_word(r), type = gl_word(r), at = gl_word(r);
	uint8 *p;
	if (gl_picture(gl_now->c.unpack, w, h, format, type, at, p) && p)
		hgl.TexSubImage2D(target, level, x, y, w, h, format, type, p);
	return r.g[0];
}
static uint32 H_TexSubImage1D(void *, GLRegs &r)
{
	const uint32 target = gl_word(r), level = gl_word(r), x = gl_word(r), w = gl_word(r), format = gl_word(r), type = gl_word(r), at = gl_word(r);
	uint8 *p;
	if (gl_picture(gl_now->c.unpack, w, 1, format, type, at, p) && p)
		hgl.TexSubImage1D(target, level, x, w, format, type, p);
	return r.g[0];
}
static uint32 H_DrawPixels(void *, GLRegs &r)
{
	const uint32 w = gl_word(r), h = gl_word(r), format = gl_word(r), type = gl_word(r), at = gl_word(r);
	uint8 *p;
	if (gl_picture(gl_now->c.unpack, w, h, format, type, at, p) && p)
		hgl.DrawPixels(w, h, format, type, p);
	return r.g[0];
}
static uint32 H_Bitmap(void *, GLRegs &r)
{
	const uint32 w = gl_word(r), h = gl_word(r);
	const GLfloat xo = gl_float(r), yo = gl_float(r), xm = gl_float(r), ym = gl_float(r);
	uint8 *p;
	if (gl_picture(gl_now->c.unpack, w, h, 0x1900, 0x1A00, gl_word(r), p))
		hgl.Bitmap(p ? w : 0, p ? h : 0, xo, yo, xm, ym, p);	// (no picture: the place still moves)
	return r.g[0];
}
static uint32 H_PolygonStipple(void *, GLRegs &r)
{
	uint8 *p;
	if (gl_picture(gl_now->c.unpack, 32, 32, 0x1900, 0x1A00, gl_word(r), p) && p)
		hgl.PolygonStipple(p);
	return r.g[0];
}
static uint32 H_GetPolygonStipple(void *, GLRegs &r)
{
	uint8 *p;
	if (gl_picture(gl_now->c.pack, 32, 32, 0x1900, 0x1A00, gl_word(r), p) && p)
		hgl.GetPolygonStipple(p);
	return r.g[0];
}
static uint32 H_ReadPixels(void *, GLRegs &r)
{
	const uint32 x = gl_word(r), y = gl_word(r), w = gl_word(r), h = gl_word(r), format = gl_word(r), type = gl_word(r), at = gl_word(r);
	uint8 *p;
	if (gl_picture(gl_now->c.pack, w, h, format, type, at, p) && p)
		hgl.ReadPixels(x, y, w, h, format, type, p);
	return r.g[0];
}
static uint32 H_GetTexImage(void *, GLRegs &r)
{
	const uint32 target = gl_word(r), level = gl_word(r), format = gl_word(r), type = gl_word(r), at = gl_word(r);
	GLint w = 0, h = 0;
	hgl.GetTexLevelParameteriv(target, level, 0x1000, &w);
	hgl.GetTexLevelParameteriv(target, level, 0x1001, &h);
	uint8 *p;
	if (gl_picture(gl_now->c.pack, w, h ? h : 1, format, type, at, p) && p)
		hgl.GetTexImage(target, level, format, type, p);
	return r.g[0];
}

// ---- lists of numbers -----------------------------------------------------------------------

template<class T> static bool gl_list(std::vector<T> &v, uint32 at, int32 n)	// n values of the Mac's, turned
{
	v.clear();
	const uint8 *from = n > 0 && n <= 0x100000 ? gl_mac(at, (uint64)n * sizeof(T)) : NULL;
	if (!from)
		return false;
	v.resize(n);
	gl_turn(from, (uint8 *)&v[0], n, sizeof(T));
	return true;
}
static uint32 H_DeleteTextures(void *, GLRegs &r)
{
	const int32 n = gl_word(r);
	std::vector<GLuint> v;
	if (gl_list(v, gl_word(r), n))
		hgl.DeleteTextures(n, &v[0]);
	return r.g[0];
}
static uint32 H_GenTextures(void *, GLRegs &r)
{
	const int32 n = gl_word(r);
	uint8 *to = n > 0 && n <= 0x10000 ? gl_mac(gl_word(r), 4 * (uint64)n) : NULL;
	if (to) {
		std::vector<GLuint> v(n);
		hgl.GenTextures(n, &v[0]);
		gl_turn((const uint8 *)&v[0], to, n, 4);
	}
	return r.g[0];
}
static uint32 H_AreTexturesResident(void *, GLRegs &r)
{
	const int32 n = gl_word(r);
	std::vector<GLuint> v;
	const bool good = gl_list(v, gl_word(r), n);
	uint8 *to = good ? gl_mac(gl_word(r), n) : NULL;
	return to ? hgl.AreTexturesResident(n, &v[0], to) : 0;
}
static uint32 H_PrioritizeTextures(void *, GLRegs &r)
{
	const int32 n = gl_word(r);
	std::vector<GLuint> v;
	std::vector<GLfloat> p;
	const uint32 names = gl_word(r), how = gl_word(r);
	if (gl_list(v, names, n) && gl_list(p, how, n))
		hgl.PrioritizeTextures(n, &v[0], &p[0]);
	return r.g[0];
}
template<class T, class F> static uint32 gl_pixel_map(F host, GLRegs &r)
{
	const uint32 map = gl_word(r);
	const int32 n = gl_word(r);
	std::vector<T> v;
	if (gl_list(v, gl_word(r), n))
		host(map, n, &v[0]);
	return r.g[0];
}
static uint32 H_PixelMapfv(void *, GLRegs &r) { return gl_pixel_map<GLfloat>(hgl.PixelMapfv, r); }
static uint32 H_PixelMapuiv(void *, GLRegs &r) { return gl_pixel_map<GLuint>(hgl.PixelMapuiv, r); }
static uint32 H_PixelMapusv(void *, GLRegs &r) { return gl_pixel_map<GLushort>(hgl.PixelMapusv, r); }

template<class T> static uint32 gl_rect(GLRegs &r)
{
	std::vector<T> a, b;
	const uint32 one = gl_word(r), two = gl_word(r);
	if (gl_list(a, one, 2) && gl_list(b, two, 2))
		hgl.Rectd(a[0], a[1], b[0], b[1]);
	return r.g[0];
}
static uint32 H_Rectdv(void *, GLRegs &r) { return gl_rect<GLdouble>(r); }
static uint32 H_Rectfv(void *, GLRegs &r) { return gl_rect<GLfloat>(r); }
static uint32 H_Rectiv(void *, GLRegs &r) { return gl_rect<GLint>(r); }
static uint32 H_Rectsv(void *, GLRegs &r) { return gl_rect<GLshort>(r); }

static uint32 H_CallLists(void *, GLRegs &r)				// all kinds of numbers -> GLuint
{
	const int32 n = gl_word(r);
	const uint32 type = gl_word(r) - 0x1400;
	static const uint8 size[10] = { 1, 1, 2, 2, 4, 4, 4, 2, 3, 4 };
	const uint8 *p = type < 10 && n > 0 && n <= 0x100000 ? gl_mac(gl_word(r), (uint64)n * size[type]) : NULL;
	if (!p)
		return r.g[0];
	std::vector<GLuint> v(n);
	for (int32 i = 0; i < n; i++, p += size[type]) {
		uint32 a = 0;
		for (int k = 0; k < size[type]; k++)
			a = a << 8 | p[k];
		if (type == 0) a = (uint32)(int32)(int8)a;
		if (type == 2) a = (uint32)(int32)(int16)a;
		if (type == 6) { float f; memcpy(&f, &a, 4); a = f > 0 && f < 4e9f ? (uint32)f : 0; }
		v[i] = a;
	}
	hgl.CallLists(n, 0x1405, &v[0]);
	return r.g[0];
}

static int gl_map_parts(uint32 target)						// GL_MAP1_COLOR_4... or GL_MAP2_COLOR_4...
{
	static const uint8 parts[9] = { 4, 1, 3, 1, 2, 3, 4, 3, 4 };
	const uint32 t = target >= 0x0DB0 ? target - 0x0DB0 : target - 0x0D90;
	return t < 9 ? parts[t] : 0;
}
template<class T, class F> static uint32 gl_map1(F host, GLRegs &r)
{
	const uint32 target = gl_word(r);
	const T u1 = GLArg<T>::get(r), u2 = GLArg<T>::get(r);
	const int32 stride = gl_word(r), order = gl_word(r), parts = gl_map_parts(target);
	std::vector<T> v;
	if (parts && stride >= parts && order > 0 && order <= 30 && stride < 0x10000
		&& gl_list(v, gl_word(r), (order - 1) * stride + parts))
		host(target, u1, u2, stride, order, &v[0]);
	return r.g[0];
}
template<class T, class F> static uint32 gl_map2(F host, GLRegs &r)
{
	const uint32 target = gl_word(r);
	const T u1 = GLArg<T>::get(r), u2 = GLArg<T>::get(r);
	const int32 us = gl_word(r), uo = gl_word(r);
	const T v1 = GLArg<T>::get(r), v2 = GLArg<T>::get(r);
	const int32 vs = gl_word(r), vo = gl_word(r), parts = gl_map_parts(target);
	std::vector<T> v;
	if (parts && us >= parts && vs >= parts && uo > 0 && vo > 0 && uo <= 30 && vo <= 30 && us < 0x4000 && vs < 0x4000
		&& gl_list(v, gl_word(r), (uo - 1) * us + (vo - 1) * vs + parts))
		host(target, u1, u2, us, uo, v1, v2, vs, vo, &v[0]);
	return r.g[0];
}
static uint32 H_Map1f(void *, GLRegs &r) { return gl_map1<GLfloat>(hgl.Map1f, r); }
static uint32 H_Map1d(void *, GLRegs &r) { return gl_map1<GLdouble>(hgl.Map1d, r); }
static uint32 H_Map2f(void *, GLRegs &r) { return gl_map2<GLfloat>(hgl.Map2f, r); }
static uint32 H_Map2d(void *, GLRegs &r) { return gl_map2<GLdouble>(hgl.Map2d, r); }

// Selection and feedback: the host fills lists of ours, copied when the mode ends
static uint32 H_FeedbackBuffer(void *, GLRegs &r)
{
	const int32 n = gl_word(r);
	const uint32 type = gl_word(r);
	gl_now->feedback_to = gl_word(r);
	gl_now->feedback.assign(n > 0 && n <= 0x100000 ? n : 1, 0);
	hgl.FeedbackBuffer((GLsizei)gl_now->feedback.size(), type, &gl_now->feedback[0]);
	return r.g[0];
}
static uint32 H_SelectBuffer(void *, GLRegs &r)
{
	const int32 n = gl_word(r);
	gl_now->select_to = gl_word(r);
	gl_now->select.assign(n > 0 && n <= 0x100000 ? n : 1, 0);
	hgl.SelectBuffer((GLsizei)gl_now->select.size(), &gl_now->select[0]);
	return r.g[0];
}
static uint32 H_RenderMode(void *, GLRegs &r)
{
	GLGuest &c = *gl_now;
	const uint32 was = c.mode, mode = gl_word(r);
	const GLint got = hgl.RenderMode(mode);
	if (mode >= 0x1C00 && mode <= 0x1C02)
		c.mode = mode;
	const uint32 *from = was == 0x1C01 && !c.feedback.empty() ? (const uint32 *)&c.feedback[0]
	                   : was == 0x1C02 && !c.select.empty() ? (const uint32 *)&c.select[0] : NULL;
	const size_t n = was == 0x1C01 ? c.feedback.size() : c.select.size();	// (all of it: hits have their own lengths)
	if (from && got)
		if (uint8 *to = gl_mac(was == 0x1C01 ? c.feedback_to : c.select_to, 4 * (uint64)n))
			gl_turn((const uint8 *)from, to, n, 4);
	return (uint32)got;
}

// ---- arrays of vertices --------------------------------------------------------------------------
// They stay in the Mac's memory, in its order: at each drawing the part it uses
// is turned into lists of ours, once for all drawings between a lock and its unlock.

static int gl_type_size(uint32 type)
{
	return type <= 0x1401 ? 1 : type <= 0x1403 ? 2 : type <= 0x1406 ? 4 : 8;	// GL_BYTE 0x1400 ... GL_DOUBLE 0x140A
}
static uint32 gl_array_name(int a) { static const uint32 n[] = { 0x8074, 0x8075, 0x8076, 0x8077, 0x8079 }; return a < ARR_TEX ? n[a] : 0x8078; }

static int gl_array_of(uint32 name)
{
	for (int a = 0; a < ARR_TEX; a++)
		if (gl_array_name(a) == name)
			return a;
	return name == 0x8078 ? ARR_TEX + gl_now->c.unit : -1;
}
static void gl_array_set(int a, int32 size, uint32 type, int32 stride, uint32 ptr)
{
	GLArray &x = gl_now->c.a[a];
	x.size = size, x.type = type, x.stride = stride, x.ptr = ptr;
	gl_now->locked &= ~(1u << a);
}
static uint32 H_VertexPointer(void *, GLRegs &r) { const uint32 n = gl_word(r), t = gl_word(r), s = gl_word(r); gl_array_set(ARR_VERTEX, n, t, s, gl_word(r)); return r.g[0]; }
static uint32 H_ColorPointer(void *, GLRegs &r) { const uint32 n = gl_word(r), t = gl_word(r), s = gl_word(r); gl_array_set(ARR_COLOR, n, t, s, gl_word(r)); return r.g[0]; }
static uint32 H_TexCoordPointer(void *, GLRegs &r) { const uint32 n = gl_word(r), t = gl_word(r), s = gl_word(r); gl_array_set(ARR_TEX + gl_now->c.unit, n, t, s, gl_word(r)); return r.g[0]; }
static uint32 H_NormalPointer(void *, GLRegs &r) { const uint32 t = gl_word(r), s = gl_word(r); gl_array_set(ARR_NORMAL, 3, t, s, gl_word(r)); return r.g[0]; }
static uint32 H_IndexPointer(void *, GLRegs &r) { const uint32 t = gl_word(r), s = gl_word(r); gl_array_set(ARR_INDEX, 1, t, s, gl_word(r)); return r.g[0]; }
static uint32 H_EdgeFlagPointer(void *, GLRegs &r) { const uint32 s = gl_word(r); gl_array_set(ARR_EDGE, 1, 0x1401, s, gl_word(r)); return r.g[0]; }

static void gl_array_on(int a, bool on)
{
	if (a >= ARR_TEX)
		hgl.ClientActiveTextureARB(0x84C0 + a - ARR_TEX);
	(on ? hgl.EnableClientState : hgl.DisableClientState)(gl_array_name(a));
	if (a >= ARR_TEX)
		hgl.ClientActiveTextureARB(0x84C0 + gl_now->c.unit);
	gl_now->c.a[a].on = on;
}
static uint32 H_EnableClientState(void *, GLRegs &r) { const int a = gl_array_of(gl_word(r)); if (a >= 0) gl_array_on(a, true); return r.g[0]; }
static uint32 H_DisableClientState(void *, GLRegs &r) { const int a = gl_array_of(gl_word(r)); if (a >= 0) gl_array_on(a, false); return r.g[0]; }
static uint32 H_ClientActiveTextureARB(void *, GLRegs &r)
{
	const uint32 u = gl_word(r) - 0x84C0;
	if (u < 8)
		hgl.ClientActiveTextureARB(0x84C0 + (gl_now->c.unit = u));
	return r.g[0];
}
static uint32 H_GetPointerv(void *, GLRegs &r)
{
	const uint32 name = gl_word(r), to = gl_word(r);		// GL_VERTEX_ARRAY_POINTER 0x808E ... GL_EDGE_FLAG_ARRAY_POINTER 0x8093
	static const int8 which[6] = { ARR_VERTEX, ARR_NORMAL, ARR_COLOR, ARR_INDEX, -1, ARR_EDGE };
	const uint32 i = name - 0x808E;
	const uint32 v = i < 6 ? gl_now->c.a[which[i] < 0 ? ARR_TEX + gl_now->c.unit : which[i]].ptr
	               : name == 0x0DF0 ? gl_now->feedback_to : name == 0x0DF3 ? gl_now->select_to : 0;
	if (gl_mac(to, 4))
		WriteMacInt32(to, v);
	return r.g[0];
}
static uint32 H_InterleavedArrays(void *, GLRegs &r)
{
	// texture's numbers, colour's (4 bytes: 14), normal, vertex's; where: colour, normal, vertex; the step
	static const uint8 T[14][8] = {
		{ 0, 0, 0, 2, 0, 0, 0, 8 }, { 0, 0, 0, 3, 0, 0, 0, 12 }, { 0, 14, 0, 2, 0, 0, 4, 12 }, { 0, 14, 0, 3, 0, 0, 4, 16 },
		{ 0, 3, 0, 3, 0, 0, 12, 24 }, { 0, 0, 1, 3, 0, 0, 12, 24 }, { 0, 4, 1, 3, 0, 16, 28, 40 }, { 2, 0, 0, 3, 0, 0, 8, 20 },
		{ 4, 0, 0, 4, 0, 0, 16, 32 }, { 2, 14, 0, 3, 8, 0, 12, 24 }, { 2, 3, 0, 3, 8, 0, 20, 32 }, { 2, 0, 1, 3, 0, 8, 20, 32 },
		{ 2, 4, 1, 3, 8, 24, 36, 48 }, { 4, 4, 1, 4, 16, 32, 44, 60 }
	};
	const uint32 f = gl_word(r) - 0x2A20;
	const int32 s = gl_word(r);
	const uint32 p = gl_word(r);
	if (f >= 14)
		return r.g[0];
	const uint8 *t = T[f];
	const int32 step = s ? s : t[7];
	gl_array_on(ARR_EDGE, false), gl_array_on(ARR_INDEX, false);
	const int tex = ARR_TEX + gl_now->c.unit;
	gl_array_on(tex, t[0]), gl_array_on(ARR_COLOR, t[1]), gl_array_on(ARR_NORMAL, t[2]), gl_array_on(ARR_VERTEX, true);
	if (t[0]) gl_array_set(tex, t[0], 0x1406, step, p);
	if (t[1]) gl_array_set(ARR_COLOR, t[1] == 14 ? 4 : t[1], t[1] == 14 ? 0x1401 : 0x1406, step, p + t[4]);
	if (t[2]) gl_array_set(ARR_NORMAL, 3, 0x1406, step, p + t[5]);
	gl_array_set(ARR_VERTEX, t[3], 0x1406, step, p + t[6]);
	return r.g[0];
}

// The part lo..hi of every array in use, turned and shown to the host
static bool gl_arrays_ready(int64 lo, int64 hi, bool lock)
{
	GLGuest &c = *gl_now;
	const bool in_lock = c.lock_count && lo >= c.lock_first && hi < (int64)c.lock_first + c.lock_count;
	for (int a = 0; a < ARR_COUNT; a++) {
		const GLArray &x = c.c.a[a];
		if (!x.on || (in_lock && (c.locked & 1u << a)))
			continue;
		c.locked &= ~(1u << a);								// (another part of it: the one turned at the lock is gone)
		const int size = gl_type_size(x.type), tight = x.size * size;
		const int64 step = x.stride ? x.stride : tight, n = hi - lo + 1;
		if (lo < 0 || n <= 0 || n > 0x1000000 || x.size < 1 || x.size > 4 || step < 0 || step > 0x10000 || x.type < 0x1400 || x.type > 0x140A)
			return false;
		const uint64 at = x.ptr + (uint64)(lo * step);
		const uint8 *from = at >> 32 || !x.ptr ? NULL : gl_mac((uint32)at, (uint64)(step * (n - 1) + tight));
		if (!from)
			return false;
		c.buf[a].resize((size_t)(n * tight));
		uint8 *to = &c.buf[a][0];
		if (step == tight)
			gl_turn(from, to, (size_t)n * x.size, size);
		else
			for (int64 i = 0; i < n; i++)
				gl_turn(from + i * step, to + i * tight, x.size, size);
		const GLvoid *base = (const GLvoid *)((uintptr)to - (uintptr)(lo * tight));
		switch (a) {
		case ARR_VERTEX: hgl.VertexPointer(x.size, x.type, 0, base); break;
		case ARR_NORMAL: hgl.NormalPointer(x.type, 0, base); break;
		case ARR_COLOR: hgl.ColorPointer(x.size, x.type, 0, base); break;
		case ARR_INDEX: hgl.IndexPointer(x.type, 0, base); break;
		case ARR_EDGE: hgl.EdgeFlagPointer(0, base); break;
		default:
			hgl.ClientActiveTextureARB(0x84C0 + a - ARR_TEX);
			hgl.TexCoordPointer(x.size, x.type, 0, base);
			hgl.ClientActiveTextureARB(0x84C0 + c.c.unit);
		}
		if (lock)
			c.locked |= 1u << a;
	}
	return true;
}
static uint32 H_LockArraysEXT(void *, GLRegs &r)
{
	const int32 first = gl_word(r), n = gl_word(r);
	gl_now->lock_count = 0, gl_now->locked = 0;
	if (first >= 0 && n > 0 && gl_arrays_ready(first, (int64)first + n - 1, true))
		gl_now->lock_first = first, gl_now->lock_count = n;
	else
		gl_now->locked = 0;
	return r.g[0];
}
static uint32 H_UnlockArraysEXT(void *, GLRegs &r) { gl_now->lock_count = 0, gl_now->locked = 0; return r.g[0]; }

static uint32 H_DrawArrays(void *, GLRegs &r)
{
	const uint32 mode = gl_word(r);
	const int32 first = gl_word(r), n = gl_word(r);
	if (n > 0 && gl_arrays_ready(first, (int64)first + n - 1, false))
		hgl.DrawArrays(mode, first, n);
	return r.g[0];
}
static uint32 H_DrawElements(void *, GLRegs &r)
{
	const uint32 mode = gl_word(r);
	const int32 n = gl_word(r);
	const uint32 type = gl_word(r), at = gl_word(r);
	const int size = type == 0x1401 ? 1 : type == 0x1403 ? 2 : type == 0x1405 ? 4 : 0;
	const uint8 *from = size && n > 0 && n <= 0x1000000 ? gl_mac(at, (uint64)n * size) : NULL;
	if (!from)
		return r.g[0];
	static std::vector<GLuint> list;
	list.resize(n);
	uint32 lo = 0xffffffffu, hi = 0;
	for (int32 i = 0; i < n; i++) {
		const uint32 v = size == 1 ? from[i] : size == 2 ? (uint32)from[2 * i] << 8 | from[2 * i + 1]
		               : (uint32)from[4 * i] << 24 | from[4 * i + 1] << 16 | from[4 * i + 2] << 8 | from[4 * i + 3];
		list[i] = v;
		lo = std::min(lo, v), hi = std::max(hi, v);
	}
	if (gl_arrays_ready(lo, hi, false))
		hgl.DrawElements(mode, n, 0x1405, &list[0]);
	return r.g[0];
}

// One element, between glBegin and glEnd: said number by number
static uint32 H_ArrayElement(void *, GLRegs &r)
{
	const int32 e = gl_word(r);
	GLGuest &c = *gl_now;
	for (int a = ARR_COUNT - 1; a >= 0; a--) {				// (the vertex last: it ends the element)
		const GLArray &x = c.c.a[a];
		if (!x.on || x.size < 1 || x.size > 4 || x.type < 0x1400 || x.type > 0x140A || e < 0)
			continue;
		const int size = gl_type_size(x.type);
		const uint64 at = x.ptr + (uint64)e * (x.stride ? x.stride : x.size * size);
		const uint8 *from = at >> 32 ? NULL : gl_mac((uint32)at, x.size * size);
		if (!from)
			continue;
		double raw[4], v[4] = { 0, 0, 0, 1 };
		gl_turn(from, (uint8 *)raw, x.size, size);
		const bool unit = a == ARR_COLOR || a == ARR_NORMAL;	// whole numbers are parts of 1 there
		for (int i = 0; i < x.size; i++)
			switch (x.type) {
			case 0x1400: v[i] = ((GLbyte *)raw)[i]; if (unit) v[i] = (2 * v[i] + 1) / 255; break;
			case 0x1401: v[i] = ((GLubyte *)raw)[i]; if (unit) v[i] /= 255; break;
			case 0x1402: v[i] = ((GLshort *)raw)[i]; if (unit) v[i] = (2 * v[i] + 1) / 65535; break;
			case 0x1403: v[i] = ((GLushort *)raw)[i]; if (unit) v[i] /= 65535; break;
			case 0x1404: v[i] = ((GLint *)raw)[i]; if (unit) v[i] = (2 * v[i] + 1) / 4294967295.0; break;
			case 0x1405: v[i] = ((GLuint *)raw)[i]; if (unit) v[i] /= 4294967295.0; break;
			case 0x1406: v[i] = ((GLfloat *)raw)[i]; break;
			default: v[i] = raw[i];
			}
		const GLfloat x0 = (GLfloat)v[0], y0 = (GLfloat)v[1], z0 = (GLfloat)v[2], w0 = (GLfloat)v[3];
		switch (a) {
		case ARR_VERTEX: hgl.Vertex4f(x0, y0, z0, w0); break;
		case ARR_NORMAL: hgl.Normal3f(x0, y0, z0); break;
		case ARR_COLOR: hgl.Color4f(x0, y0, z0, w0); break;
		case ARR_INDEX: hgl.Indexd(v[0]); break;
		case ARR_EDGE: hgl.EdgeFlag(v[0] != 0); break;
		case ARR_TEX: hgl.TexCoord4f(x0, y0, z0, w0); break;
		default: host_ext.MultiTexCoord4f(0x84C0 + a - ARR_TEX, x0, y0, z0, w0);
		}
	}
	return r.g[0];
}

static uint32 H_PushClientAttrib(void *, GLRegs &r)
{
	gl_word(r);												// (all of it is kept; what was not asked for is seldom missed)
	if (gl_now->stack.size() < 16)
		gl_now->stack.push_back(gl_now->c);
	return r.g[0];
}
static uint32 H_PopClientAttrib(void *, GLRegs &r)
{
	if (!gl_now->stack.empty()) {
		const GLClient was = gl_now->stack.back();
		gl_now->stack.pop_back();
		gl_now->c = was;
		gl_store(was.unpack, 0x0CF0), gl_store(was.pack, 0x0D00);
		for (int a = 0; a < ARR_COUNT; a++)
			gl_array_on(a, was.a[a].on);
		gl_now->locked = 0;
	}
	return r.g[0];
}

// ---- the drawing's place, and its way to the screen --------------------------------------------------

static uint32 gl_attachment(uint32 buffer) { return buffer ? 0x8CE0 : 0; }		// GL_NONE stays; every other is the one we have
static uint32 H_DrawBuffer(void *, GLRegs &r) { gl_now->draw = gl_word(r); hgl.DrawBuffer(gl_attachment(gl_now->draw)); return r.g[0]; }
static uint32 H_ReadBuffer(void *, GLRegs &r) { gl_now->read = gl_word(r); hgl.ReadBuffer(gl_attachment(gl_now->read)); return r.g[0]; }

static void gl_size(GLGuest &c, int w, int h)				// the place drawn in, off the screen
{
	GfxGLExt &e = host_ext;
	if (c.fbo && c.w == w && c.h == h)
		return;
	if (!c.fbo) {
		e.GenFramebuffers(1, &c.fbo);
		e.GenRenderbuffers(1, &c.color);
		e.GenRenderbuffers(1, &c.depth);
	}
	c.w = w, c.h = h;
	e.BindFramebuffer(GL_FRAMEBUFFER, c.fbo);
	e.BindRenderbuffer(GL_RENDERBUFFER, c.color);
	e.RenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, w, h);
	e.BindRenderbuffer(GL_RENDERBUFFER, c.depth);
	e.RenderbufferStorage(GL_RENDERBUFFER, 0x88F0, w, h);	// GL_DEPTH24_STENCIL8
	e.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, c.color);
	e.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, c.depth);
	e.FramebufferRenderbuffer(GL_FRAMEBUFFER, 0x8D20, GL_RENDERBUFFER, c.depth);	// GL_STENCIL_ATTACHMENT
	hgl.DrawBuffer(gl_attachment(c.draw));
	hgl.ReadBuffer(gl_attachment(c.read));
}

// The window of a port: its place on the screen, its size and what of it is in
// view. False: it is not (a window on) the screen in 16 or 32 bits
static bool gl_port(uint32 port, int &left, int &top, int &w, int &h, RaveHostTarget &t)
{
	uint32_t base;
	int sw, sh, rb, bpp;
	if (!guest_ram(port, 108) || (ReadMacInt16(port + 6) & 0xc000) != 0xc000 || !screen_now(base, sw, sh, rb, bpp))
		return false;
	const uint32 handle = ReadMacInt32(port + 2), map = guest_ram(handle, 4) ? ReadMacInt32(handle) : 0;
	if (!guest_ram(map, 50) || ReadMacInt32(map) != base)
		return false;
	const int by = (int16)ReadMacInt16(map + 6), bx = (int16)ReadMacInt16(map + 8);	// the port's own zero on the screen
	top = (int16)ReadMacInt16(port + 16) - by, left = (int16)ReadMacInt16(port + 18) - bx;
	h = (int16)ReadMacInt16(port + 20) - by - top, w = (int16)ReadMacInt16(port + 22) - bx - left;
	if (w > 8192 || h > 8192)
		return false;
	w = std::max(w, 1), h = std::max(h, 1);
	std::vector<RaveClipBand> seen, clip;
	if (!read_region(ReadMacInt32(port + 24), seen) || !read_region(ReadMacInt32(port + 28), clip))
		return false;
	t.memory = false, t.clipped = true, t.clip.clear();
	for (size_t i = 0; i < seen.size(); i++)				// both at once
		for (size_t j = 0; j < clip.size(); j++) {
			RaveClipBand b;
			b.y0 = std::max(seen[i].y0, clip[j].y0) - by, b.y1 = std::min(seen[i].y1, clip[j].y1) - by;
			if (b.y1 <= b.y0)
				continue;
			const std::vector<int> &p = seen[i].x, &q = clip[j].x;
			for (size_t m = 0; m + 1 < p.size(); m += 2)
				for (size_t n = 0; n + 1 < q.size(); n += 2) {
					const int a = std::max(p[m], q[n]), z = std::min(p[m + 1], q[n + 1]);
					if (z > a)
						b.x.push_back(a - bx), b.x.push_back(z - bx);
				}
			if (!b.x.empty())
				t.clip.push_back(b);
		}
	std::sort(t.clip.begin(), t.clip.end(), [](const RaveClipBand &a, const RaveClipBand &b) { return a.y0 < b.y0; });
	return true;
}

static void gl_show(GLGuest &c)
{
	int left, top, w, h;
	RaveHostTarget t;
	if (!c.fbo || !c.port || !gl_port(c.port, left, top, w, h, t))
		return;
	const uint64 start = GetTicks_usec();
	static std::vector<uint8> picture;
	picture.resize((size_t)c.w * c.h * 4);
	const GLStore plain = {
#ifdef WORDS_BIGENDIAN
		0,
#else
		1,													// (turned over in gl_store: the host's own order)
#endif
		0, 0, 0, 0, 4 };
	GLint deep = 0;
	hgl.GetIntegerv(0x0BB0, &deep);							// GL_ATTRIB_STACK_DEPTH: 16 are sure
	if (deep < 16)
		hgl.PushAttrib(0x20);								// GL_PIXEL_MODE_BIT: what changes points on their way
	static const GLenum scale[] = { 0x0D14, 0x0D18, 0x0D1A, 0x0D1C };	// red's, green's..., the next name is its bias
	for (int i = 0; i < 4; i++)
		hgl.PixelTransferf(scale[i], 1.f), hgl.PixelTransferf(scale[i] + 1, 0.f);
	hgl.PixelTransferf(0x0D10, 0.f);						// GL_MAP_COLOR
	hgl.ReadBuffer(GL_COLOR_ATTACHMENT0);
	gl_store(plain, 0x0D00);
	hgl.ReadPixels(0, 0, c.w, c.h, GL_BGRA, GL_UNSIGNED_BYTE, &picture[0]);
	gl_store(c.c.pack, 0x0D00);
	if (deep < 16)
		hgl.PopAttrib();
	hgl.ReadBuffer(gl_attachment(c.read));
	host_present(&t, left, top, &picture[0], c.w, c.h);
	gl_stats.frames++;
	gl_stats.us += GetTicks_usec() - start;
	gl_size(c, w, h);										// the window has another size: from the next picture on
}

static bool gl_in_front(const GLGuest &c) { return !c.doubled || c.draw == 0x0404 || c.draw == 0x0408 || c.draw == 0x0400 || c.draw == 0x0401; }
static uint32 H_Finish(void *, GLRegs &r) { hgl.Finish(); if (gl_in_front(*gl_now)) gl_show(*gl_now); return r.g[0]; }
static uint32 H_Flush(void *, GLRegs &r) { hgl.Flush(); if (gl_in_front(*gl_now)) gl_show(*gl_now); return r.g[0]; }

static uint32 H_GetString(void *, GLRegs &r)
{
	const uint32 i = gl_word(r) - 0x1F00;
	return i < GL_STR ? gl_mac_strings[i] : 0;
}

// ---- the table -----------------------------------------------------------------------------------------

typedef uint32 (*GLServe)(void *host, GLRegs &r);
template<class R, class... A> struct GLServeOf<R (A...)> { static GLServe get() { return GLHand<R (A...)>::pass; } };
template<class... A> struct GLServeOf<void (A...)> { static GLServe get() { return GLHand<void (A...)>::tell; } };
struct GLCall { const char *name; GLServe serve; int count; };
static GLCall gl_calls[GL_SLOTS];

static void gl_calls_make(void)
{
#define P(slot, name, ret, args) { const GLCall c = { "gl" #name, GLServeOf<ret args>::get(), 0 }; gl_calls[slot] = c; }
#define V(slot, name, args, n) { const GLCall c = { "gl" #name, GLHand<void args>::tell, n }; gl_calls[slot] = c; }
#define Q(slot, name, args) { const GLCall c = { "gl" #name, GLHand<void args>::ask, 0 }; gl_calls[slot] = c; }
#define H(slot, name) { const GLCall c = { NULL, H_##name, 0 }; gl_calls[slot] = c; }
	GL_CALLS(P, V, Q, H)
#undef P
#undef V
#undef Q
#undef H
}

// ---- the dozen agl calls ------------------------------------------------------------------------------

enum { AGL_CHOOSE, AGL_DESCRIBE, AGL_CREATE, AGL_DESTROY, AGL_CURRENT, AGL_DRAWABLE, AGL_UPDATE, AGL_OFFSCREEN, AGL_FULLSCREEN, AGL_SWAP,
	AGL_RENDERER, AGL_HOOKS };			// (the last one may be missing)
static const char *const agl_names[AGL_HOOKS] = { "aglChoosePixelFormat", "aglDescribePixelFormat", "aglCreateContext", "aglDestroyContext",
	"aglSetCurrentContext", "aglSetDrawable", "aglUpdateContext", "aglSetOffScreen", "aglSetFullScreen", "aglSwapBuffers", "aglDescribeRenderer" };
static RaveHookPatchInfo agl_hooks[AGL_HOOKS];
enum { GL_CALL_BASE = 0x800, GL_HOOK_BASE = 0xc00 };	// the numbers in r12 (RAVE's own are below)

static uint32 gl_tvect(int slot) { return gl_tvects + 20 * slot; }

static void gl_fill(const GLGuest &c)
{
	for (int i = 0; i < GL_SLOTS; i++)
		if (gl_calls[i].serve)
			WriteMacInt32(c.ctx + 4 + 4 * i, gl_tvect(i));
}

static GLGuest *gl_of(uint32 ctx)
{
	for (size_t i = 0; i < gl_guests.size(); i++)
		if (gl_guests[i]->ctx == ctx)
			return gl_guests[i];
	return NULL;
}

// Ours is let go; table: the Mac's context lives on, with Apple's own calls
static void gl_let_go(GLGuest *c, bool table)
{
	if (table)
		for (int i = 0; i < GL_SLOTS; i++)
			if (gl_calls[i].serve)
				WriteMacInt32(c->ctx + 4 + 4 * i, c->apple[i]);
	if (host_use(c->host) && c->fbo) {
		host_ext.BindFramebuffer(GL_FRAMEBUFFER, 0);
		host_ext.DeleteFramebuffers(1, &c->fbo);
		host_ext.DeleteRenderbuffers(1, &c->color);
		host_ext.DeleteRenderbuffers(1, &c->depth);
	}
	host_free(c->host);
	if (gl_now == c)
		gl_now = NULL;
	gl_guests.erase(std::find(gl_guests.begin(), gl_guests.end(), c));
	delete c;
}

static void gl_attach(GLGuest *c, uint32 port)
{
	int left, top, w, h;
	RaveHostTarget t;
	c->port = port;
	if (!port)
		return;
	if (!gl_port(port, left, top, w, h, t) || !host_use(c->host)) {	// a drawing in memory, 256 colours: Apple's
		gl_stats.given_back++;
		gl_let_go(c, true);
		return;
	}
	gl_size(*c, w, h);
	if (!c->attached) {
		c->attached = true;
		hgl.Viewport(0, 0, w, h);
		hgl.Scissor(0, 0, w, h);
	}
	gl_fill(*c);
}

static void gl_create(uint32 ctx, uint32 share, bool doubled)
{
	for (size_t i = gl_guests.size(); i-- > 0; )			// those of programs that ended without a word: their memory is another's now
		if (gl_guests[i]->ctx == ctx || ReadMacInt32(gl_guests[i]->ctx) != gl_guests[i]->rend
			|| ReadMacInt32(gl_guests[i]->ctx + 4) != gl_tvect(0))
			gl_stats.ended++, gl_let_go(gl_guests[i], false);
	GLGuest *const other = share ? gl_of(share) : NULL;
	if (!guest_ram(ctx, 4 + 4 * GL_SLOTS) || (share && !other) || gl_guests.size() >= 32)
		return;												// Apple's
	void *const host = host_new(other ? other->host : NULL);
	if (!host)
		return;
	GLGuest *c = new GLGuest();
	c->ctx = ctx, c->rend = ReadMacInt32(ctx), c->host = host;
	c->doubled = doubled, c->draw = c->read = doubled ? 0x0405 : 0x0404;	// GL_BACK, GL_FRONT
	c->mode = 0x1C00;
	c->c.unpack.align = c->c.pack.align = 4;
	for (int a = 0; a < ARR_COUNT; a++) {
		c->c.a[a].size = a == ARR_NORMAL ? 3 : a == ARR_INDEX || a == ARR_EDGE ? 1 : 4;
		c->c.a[a].type = a == ARR_EDGE ? 0x1401 : 0x1406;
	}
	for (int i = 0; i < GL_SLOTS; i++)
		c->apple[i] = ReadMacInt32(ctx + 4 + 4 * i);
	gl_guests.push_back(c);
	gl_store(c->c.unpack, 0x0CF0), gl_store(c->c.pack, 0x0D00);
	gl_size(*c, 16, 16);									// (a program may load its textures before it has a window)
	gl_fill(*c);
	gl_stats.made++;
}

static uint32 gl_hook(int hook, const uint32 *g, uint32 toc)
{
	uint32_t a[6] = { g[0], g[1], g[2], g[3], g[4], g[5] };	// (Apple's code uses the same registers)
	GLGuest *c = hook >= AGL_CREATE && hook <= AGL_SWAP ? gl_of(a[0]) : NULL;
	uint32 ret;
	switch (hook) {
	case AGL_CHOOSE: {										// what is asked, but for the card: ours is not one Apple knows
		uint32 n = 0;
		bool memory = false;
		for (uint32 p = a[2]; n < 60 && gl_mac(p, 8); p += 4) {
			const uint32 what = ReadMacInt32(p);
			if (what == 71 || what == 72 || what == 73)		// AGL_SINGLE_RENDERER, AGL_NO_RECOVERY, AGL_ACCELERATED
				continue;
			memory |= what == 53;							// AGL_OFFSCREEN
			WriteMacInt32(gl_scratch + 4 * n++, what);
			if (!what) {
				if (!memory)
					a[2] = gl_scratch;
				break;
			}
			if (what == 2 || what == 3 || (what >= 7 && what <= 17) || what == 50 || what == 70 || what == 82)	// (with a value)
				WriteMacInt32(gl_scratch + 4 * n++, ReadMacInt32(p += 4));
		}
		return HookChain(agl_hooks[hook], a, toc, 0);
	}
	case AGL_DESCRIBE: case AGL_RENDERER:
		ret = HookChain(agl_hooks[hook], a, toc, 0);
		if (ret && gl_mac(a[2], 4)) {
			if (a[1] == 73)									// AGL_ACCELERATED
				WriteMacInt32(a[2], 1);
			if (hook == AGL_RENDERER && (a[1] == 120 || a[1] == 121))	// AGL_VIDEO_MEMORY, AGL_TEXTURE_MEMORY
				WriteMacInt32(a[2], 64 << 20);
		}
		return ret;
	case AGL_CREATE: {
		ret = HookChain(agl_hooks[hook], a, toc, 0);
		if (ret) {
			uint32_t d[6] = { a[0], 5, gl_scratch, 0, 0, 0 };	// AGL_DOUBLEBUFFER
			WriteMacInt32(gl_scratch, 1);
			HookChain(agl_hooks[AGL_DESCRIBE], d, toc, 0);
			gl_create(ret, a[1], ReadMacInt32(gl_scratch) != 0);
		}
		return ret;
	}
	case AGL_DESTROY:
		if (c)
			gl_let_go(c, true);
		return HookChain(agl_hooks[hook], a, toc, 0);
	case AGL_OFFSCREEN: case AGL_FULLSCREEN:
		if (c)
			gl_stats.given_back++, gl_let_go(c, true);
		return HookChain(agl_hooks[hook], a, toc, 0);
	case AGL_CURRENT:
		ret = HookChain(agl_hooks[hook], a, toc, 0);
		if ((c = gl_of(a[0])) != NULL)
			gl_fill(*c);									// (Apple's may have written its own again)
		return ret;
	case AGL_DRAWABLE: case AGL_UPDATE:
		ret = HookChain(agl_hooks[hook], a, toc, 0);
		if ((c = gl_of(a[0])) != NULL)
			gl_attach(c, hook == AGL_DRAWABLE ? a[1] : c->port);
		return ret;
	case AGL_SWAP:
		if (!c)
			return HookChain(agl_hooks[hook], a, toc, 0);
		if (host_use(c->host))
			gl_show(*c);
		return 0;
	}
	return 0;
}

// From sheepshaver_glue.cpp: number (r12), r3..., f1..., the stack, r2
uint32 GLGuestCall(uint32 number, uint32 *g, const double *f, uint32 sp, uint32 toc)
{
	static double room[16];
	uint32 ret = g[0];
	if (number >= GL_HOOK_BASE)
		ret = gl_hook(number - GL_HOOK_BASE, g, toc);
	else {
		if (!gl_now || gl_now->rend != g[0]) {
			gl_now = NULL;
			for (size_t i = 0; i < gl_guests.size() && !gl_now; i++)
				if (gl_guests[i]->rend == g[0])
					gl_now = gl_guests[i];
		}
		const GLCall &call = gl_calls[(number - GL_CALL_BASE) % GL_SLOTS];
		if (gl_now && call.serve && host_use(gl_now->host)) {
			GLRegs r = { g, f, sp, 1, 0, call.count, 0, room };
			gl_stats.calls++;
			ret = call.serve(gl_host_calls[number - GL_CALL_BASE], r);
		} else
			gl_stats.unknown++;
	}
	host_leave_guest();
	return ret;
}

// ---- the beginning: with RAVE's, once the Finder runs (RaveRegisterEngine) ---------------------------------

static uint32 gl_mac_string(const char *s)
{
	const uint32 at = SheepMem::ReserveProc((uint32)strlen(s) + 1);
	Host2Mac_memcpy(at, s, strlen(s) + 1);
	return at;
}

static uint32 gl_symbol(const char *name)					// a routine of the library
{
	char s[64];
	s[0] = (char)strlen(name);
	memcpy(s + 1, name, strlen(name));
	return FindLibSymbol("\015OpenGLLibrary", s);
}

// Where a call of the library goes in the context's table: read in its code
// (lwz r12,place(context)); 0 = not found
static uint32 gl_place_of(const char *name)
{
	const uint32 tvect = gl_symbol(name);
	const uint32 code = tvect && RaveGuestRangeValid(tvect, 8) ? ReadMacInt32(tvect) : 0;
	if (!code || !RaveGuestRangeValid(code, 160))
		return 0;
	for (int i = 0; i < 40; i++) {
		const uint32 w = ReadMacInt32(code + 4 * i);
		if (w == 0x4E800020)
			break;
		if ((w & 0xffe00000) == 0x81800000 && ((w >> 16) & 31) > 2)
			return w & 0xffff;
	}
	return 0;
}

static void GLGuestStart(void)
{
	if (gl_stats.state || !PrefsFindBool("glaccel"))
		return;
	gl_stats.state = -1;
	if (!host_use(host_base())) {
		gl_stats.note = "no OpenGL on this computer";
		return;
	}
	const char *const have = (const char *)glGetString(GL_EXTENSIONS);
	gl_calls_make();
#define F(name, ret, args) \
	if ((hgl.name = (ret (RAVE_GLAPI *) args)host_lookup("gl" #name)) == NULL) { gl_stats.note = "this computer's OpenGL has no gl" #name; return; }
	GL_HAND(F)
#undef F
	for (int i = 0; i < GL_SLOTS; i++)
		if (gl_calls[i].name) {
			char plain[40];
			gl_host_calls[i] = host_lookup(gl_calls[i].name);
			snprintf(plain, sizeof(plain), "%s", gl_calls[i].name);
			const size_t n = strlen(plain);
			if (!gl_host_calls[i] && n > 3) {				// OpenGL's own since: without ARB, EXT
				plain[n - 3] = 0;
				gl_host_calls[i] = host_lookup(plain);
			}
			if (!gl_host_calls[i])
				gl_calls[i].serve = NULL;
		}
	std::string ours = "";									// what we serve of the host's, by the names of Mac OS's time
	static const char *const known[] = { "GL_ARB_multitexture", "GL_EXT_abgr", "GL_EXT_bgra", "GL_EXT_blend_color", "GL_EXT_blend_minmax",
		"GL_EXT_blend_subtract", "GL_APPLE_packed_pixels", "GL_EXT_texture_env_add", "GL_ARB_texture_env_add", "GL_EXT_texture_env_combine",
		"GL_EXT_texture_filter_anisotropic", "GL_EXT_texture_lod_bias", "GL_EXT_rescale_normal", "GL_SGIS_texture_edge_clamp", "GL_SGIS_generate_mipmap" };
	for (size_t i = 0; i < sizeof(known) / sizeof(known[0]); i++)
		if (has_extension(have, known[i]) || !strcmp(known[i], "GL_APPLE_packed_pixels") || !strcmp(known[i], "GL_EXT_bgra"))	// (in every 1.2)
			ours += std::string(known[i]) + " ";
	ours += "GL_EXT_compiled_vertex_array";

	// Apple's library, loaded for the Finder: its code is the same for every program
	uint32 tvect[AGL_HOOKS];
	for (int i = 0; i < AGL_HOOKS; i++) {
		tvect[i] = gl_symbol(agl_names[i]);
		if ((!tvect[i] || !HookPossible(agl_hooks[i], tvect[i])) && i != AGL_RENDERER) {
			gl_stats.state = tvect[i] ? -1 : -2;
			gl_stats.note = tvect[i] ? "this OpenGL library has a routine we cannot hook" : "Apple's OpenGL library was not found in Mac OS";
			return;
		}
	}
	if (gl_place_of("glAccum") != 4 || gl_place_of("glBegin") != 0x14 || gl_place_of("glVertex3f") != 0x504
		|| gl_place_of("glActiveTextureARB") != 0x55c || gl_place_of("glMultiTexCoord4svARB") != 0x5dc) {
		gl_stats.note = "this OpenGL library keeps its calls in another order";
		return;
	}
	if (!gl_tvects) {
		if (SheepMem::Free() < 20 * (GL_SLOTS + AGL_HOOKS) + 2048 + kRaveSheepMemReserve) {
			gl_stats.note = "no room for its routines";
			return;
		}
		gl_tvects = SheepMem::ReserveProc(20 * (GL_SLOTS + AGL_HOOKS));
		const uint32 op = NativeOpcode(NATIVE_RAVE_DISPATCH);
		for (int i = 0; i < GL_SLOTS + AGL_HOOKS; i++) {	// {code, 0}, li r12,number; the native call; blr
			const uint32 t = gl_tvect(i), n = i < GL_SLOTS ? GL_CALL_BASE + i : GL_HOOK_BASE + i - GL_SLOTS;
			WriteMacInt32(t, t + 8), WriteMacInt32(t + 4, 0);
			WriteMacInt32(t + 8, 0x39800000 | n), WriteMacInt32(t + 12, op), WriteMacInt32(t + 16, 0x4E800020);
		}
		gl_scratch = SheepMem::ReserveProc(256);
		const char *const r = (const char *)glGetString(GL_RENDERER);
		const std::string card = std::string(r ? r : "?").substr(0, 100);
		gl_mac_strings[0] = gl_mac_string("ShapeShiftShaver");
		gl_mac_strings[1] = gl_mac_string(("ShapeShiftShaver OpenGL on " + card).c_str());
		gl_mac_strings[2] = gl_mac_string("1.1.2 ShapeShiftShaver");
		gl_mac_strings[3] = gl_mac_string(ours.c_str());
	}
	for (int i = 0; i < AGL_HOOKS; i++)
		if (tvect[i] && HookPossible(agl_hooks[i], tvect[i]))
			HookMake(agl_hooks[i], tvect[i], gl_tvect(GL_SLOTS + i));
	gl_stats.state = 1;
	gl_stats.note = "";
}

static void GLGuestTick(void)										// every half second: is Apple's library still there?
{
	if (gl_stats.state == 1 && agl_hooks[0].active && ReadMacInt32(agl_hooks[0].orig_code) != agl_hooks[0].hook_instr[0]) {
		for (int i = 0; i < AGL_HOOKS; i++)
			agl_hooks[i].active = false;
		gl_stats.state = 0;									// made again with RAVE's, or at the Finder's return
	}
}

static void GLGuestReset(void)										// Mac OS starts again inside the emulator
{
	while (!gl_guests.empty())
		gl_let_go(gl_guests.back(), false);
	for (int i = 0; i < AGL_HOOKS; i++)
		agl_hooks[i].active = false;
	gl_stats.state = 0;
}

void GLGuestProfile(FILE *f)
{
	if (!PrefsFindBool("glaccel"))
		return;
	fprintf(f, "OpenGL of Mac OS by this computer's (setting glaccel on): ");
	if (gl_stats.state != 1) {
		fprintf(f, "%s%s\n", gl_stats.state ? "NOT offered: " : "not offered yet", gl_stats.state ? gl_stats.note : "");
		return;
	}
	fprintf(f, "offered\n      contexts made %u (now %u; left behind by programs that ended %u), given back to Apple's %u;\n"
			   "      calls %llu, of no context we know %u, naming memory that is not the Mac's %u\n",
			gl_stats.made, (unsigned)gl_guests.size(), gl_stats.ended, gl_stats.given_back, (unsigned long long)gl_stats.calls, gl_stats.unknown, gl_stats.too_far);
	if (gl_stats.frames)
		fprintf(f, "      pictures shown %u, %.2f ms each to read back and write\n", gl_stats.frames, gl_stats.us / 1000.0 / gl_stats.frames);
}
