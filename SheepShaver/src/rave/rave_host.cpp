// rave_host.cpp - the host's side of the RAVE engine: one OpenGL context that
// is never shown, and the way of a finished frame into the Mac's memory
// ShapeShiftShaver r72 (2026). SPDX-License-Identifier: GPL-2.0-or-later
//
// See rave_host.h for what this replaces in asvitkine's branch and why.
//
// The context. macOS: made with CGL, found in the system's OpenGL framework
// at run time (dlopen): no window, no header, nothing linked, so a macOS
// without OpenGL only loses this engine. Elsewhere (and on macOS if CGL
// fails): a hidden SDL window with an OpenGL context of its own. Either way
// every OpenGL function is looked up by name once (rave_gl.h) and the
// context is tried before the engine is offered to Mac OS: a frame buffer
// object is drawn into and read back, and the colours must be right.
//
// The thread. All of this runs on the emulator's thread, which is also where
// SDL draws the Mac's screen. Where SDL does that with OpenGL (Linux), each
// has its own context: ours is made current when a RAVE call needs it and,
// once no frame is open, SDL's is put back (RaveHostLeave).

#include "sysdeps.h"

// The CGL way is macOS's. (RAVE_HOST_CGL forced to 1 on another system tries
// its fall-back: the framework is not found there, and SDL's window is used.)
#ifndef RAVE_HOST_CGL
#ifdef __APPLE__
#define RAVE_HOST_CGL 1
#else
#define RAVE_HOST_CGL 0
#endif
#endif

// Every system header and SDL's, of this file and of the four built after
// it, BEFORE rave_gl.h: that one gives OpenGL's names to our own table
// (glBegin becomes rave_gl.Begin...), which no other header should meet.
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstring>
#include <new>
#include <vector>
#if RAVE_HOST_CGL
#include <dlfcn.h>
#endif
#include "my_sdl.h"

#include "cpu_emulation.h"
#include "main.h"
#include "macos_util.h"
#include "thunks.h"
#include "video.h"
#include "timer.h"
#include "prefs.h"
#include "rave_engine.h"
#include "rave_renderer.h"
#include "rave_gl.h"
#include "rave_host.h"

#if defined(SDL_VERSION_ATLEAST) && SDL_VERSION_ATLEAST(2, 0, 0) && !SDL_VERSION_ATLEAST(3, 0, 0)
#define RAVE_HOST_SDL2 1
extern uint32 sdl_aux_window_id;		// video_sdl2.cpp: a window whose events are not the screen's
#else
#define RAVE_HOST_SDL2 0
#endif

RaveGLCore rave_gl;
RaveHostStats rave_stats;
static int rave_log_level = -1;			// -1: SSS_RAVE_LOG not read yet

static GfxGLExt host_ext;
GfxGLExt &gfx_gl_ext(void)
{
	return host_ext;
}

// ---- log ----------------------------------------------------------------------

void rave_log(const char *format, ...)
{
	va_list args;
	va_start(args, format);
	fputs("RAVE: ", stderr);
	vfprintf(stderr, format, args);
	fputc('\n', stderr);
	va_end(args);
}

int rave_log_wanted(void)
{
	if (rave_log_level < 0) {
		const char *e = getenv("SSS_RAVE_LOG");
		rave_log_level = e ? atoi(e) : 0;
		if (rave_log_level < 0) {
			rave_log_level = 0;
		}
	}
	return rave_log_level;
}

// ---- the context ----------------------------------------------------------------

enum { kHostNone = 0, kHostCGL, kHostSDL };
static int host_kind = kHostNone;
static bool host_tried = false, host_ok = false;
static bool host_out = false;			// ours was made current in place of another's: to give back
static char host_report[320] = "not tried";
static void *(*host_lookup)(const char *name);
static std::vector<void *> host_guests;	// r87: contexts of Mac OS's own OpenGL programs (gl_guest.cpp)
static bool host_is_guest(void *ctx)
{
	return ctx && std::find(host_guests.begin(), host_guests.end(), ctx) != host_guests.end();
}

#if RAVE_HOST_CGL
static void *cgl_lib, *cgl_ctx, *cgl_prev, *cgl_pix;
static int (*cgl_set_current)(void *ctx);
static void *(*cgl_get_current)(void);

static void *cgl_lookup(const char *name)
{
	return dlsym(cgl_lib, name);
}

// CGLTypes.h, by value: kCGLPFAColorSize 8, kCGLPFAAccelerated 73,
// kCGLPFAOpenGLProfile 99 with kCGLOGLPVersion_Legacy 0x1000 (the profile
// that has the fixed pipeline the renderer draws with), and
// kCGLPFASupportsAutomaticGraphicsSwitching 101 (a portable Mac with two
// graphics cards is not made to switch its big one on for us)
static bool cgl_make(char *why, size_t n)
{
	static const char *const paths[] = {
		"/System/Library/Frameworks/OpenGL.framework/OpenGL",
		"/System/Library/Frameworks/OpenGL.framework/Versions/A/OpenGL",
		NULL
	};
	for (int i = 0; paths[i] && !cgl_lib; i++) {
		cgl_lib = dlopen(paths[i], RTLD_LAZY | RTLD_LOCAL);
	}
	if (!cgl_lib) {
		snprintf(why, n, "this macOS has no OpenGL framework");
		return false;
	}
	typedef int (*choose_t)(const int *attribs, void **pix, int *npix);
	typedef int (*create_t)(void *pix, void *share, void **ctx);
	choose_t choose = (choose_t)dlsym(cgl_lib, "CGLChoosePixelFormat");
	create_t create = (create_t)dlsym(cgl_lib, "CGLCreateContext");
	cgl_set_current = (int (*)(void *))dlsym(cgl_lib, "CGLSetCurrentContext");
	cgl_get_current = (void *(*)(void))dlsym(cgl_lib, "CGLGetCurrentContext");
	if (!choose || !create || !cgl_set_current || !cgl_get_current) {
		snprintf(why, n, "the OpenGL framework has no CGL");
		return false;
	}
	static const int switching[] = { 73, 101, 8, 24, 99, 0x1000, 0 };
	static const int accelerated[] = { 73, 8, 24, 99, 0x1000, 0 };
	static const int legacy[] = { 99, 0x1000, 0 };
	static const int any[] = { 0 };
	static const int *const tries[] = { switching, accelerated, legacy, any };
	void *pix = NULL;
	int npix = 0, err = 0;
	for (int i = 0; i < 4 && !pix; i++) {
		err = choose(tries[i], &pix, &npix);
		if (err != 0) {
			pix = NULL;
		}
	}
	if (!pix) {
		snprintf(why, n, "CGL has no pixel format for us (error %d)", err);
		return false;
	}
	err = create(pix, NULL, &cgl_ctx);
	cgl_pix = pix;							// (kept: r87 makes more contexts of its kind)
	if (err != 0 || !cgl_ctx) {
		cgl_ctx = NULL;
		snprintf(why, n, "CGL made no context (error %d)", err);
		return false;
	}
	cgl_prev = cgl_get_current();
	if (cgl_set_current(cgl_ctx) != 0) {
		snprintf(why, n, "the CGL context cannot be made current");
		return false;
	}
	host_out = cgl_prev != NULL && cgl_prev != cgl_ctx;
	host_lookup = cgl_lookup;
	return true;
}
#endif // RAVE_HOST_CGL

#if RAVE_HOST_SDL2
static SDL_Window *sdl_gl_win;
static SDL_GLContext sdl_gl_ctx;
static SDL_GLContext sdl_prev_ctx;
static Uint32 sdl_prev_win_id;

static void *sdl_lookup(const char *name)
{
	return SDL_GL_GetProcAddress(name);
}

static void sdl_note_previous(void)
{
	SDL_GLContext cur = SDL_GL_GetCurrentContext();
	SDL_Window *win = SDL_GL_GetCurrentWindow();
	if (cur && cur != sdl_gl_ctx && win && !host_is_guest(cur)) {
		sdl_prev_ctx = cur;
		sdl_prev_win_id = SDL_GetWindowID(win);
		host_out = true;
	}
}

// What we ask for is put back afterwards: SDL's own drawing of the screen
// reads these same settings when it makes its context
static void sdl_attributes(bool ours, int was[5], bool was_ok[5], int share)
{
	static const SDL_GLattr attrs[] = {
		SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_MAJOR_VERSION, SDL_GL_CONTEXT_MINOR_VERSION,
		SDL_GL_CONTEXT_FLAGS, SDL_GL_SHARE_WITH_CURRENT_CONTEXT
	};
	// (profile 0, version 2.1: the plain context of every desktop driver,
	// which gives its highest version with the fixed pipeline still there)
	const int wanted[] = { 0, 2, 1, 0, share };
	for (int i = 0; i < 5; i++) {
		if (ours) {
			was_ok[i] = SDL_GL_GetAttribute(attrs[i], &was[i]) == 0;
			SDL_GL_SetAttribute(attrs[i], wanted[i]);
		} else if (was_ok[i]) {
			SDL_GL_SetAttribute(attrs[i], was[i]);
		}
	}
}

static bool sdl_make(char *why, size_t n)
{
	if (!SDL_WasInit(SDL_INIT_VIDEO)) {
		snprintf(why, n, "SDL's video is not started");
		return false;
	}
	sdl_note_previous();
	int was[5];
	bool was_ok[5];
	sdl_attributes(true, was, was_ok, 0);
#ifdef __HAIKU__	// (ports round) SDL shows a "hidden" window there: made off the screen, hidden for good below
	const int at = -400;
#else
	const int at = SDL_WINDOWPOS_UNDEFINED;
#endif
	sdl_gl_win = SDL_CreateWindow("OpenGL for RAVE (never shown)", at, at,
								  32, 32, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
	if (sdl_gl_win) {
		sdl_aux_window_id = SDL_GetWindowID(sdl_gl_win);
		sdl_gl_ctx = SDL_GL_CreateContext(sdl_gl_win);		// (and makes it current)
	}
#ifdef __HAIKU__
	if (sdl_gl_win) {
		SDL_ShowWindow(sdl_gl_win);			// (SDL hides only what it believes shown)
		SDL_HideWindow(sdl_gl_win);			// the Mac's window has the keyboard again
	}
#endif
	if (!sdl_gl_win || !sdl_gl_ctx) {
		snprintf(why, n, "SDL made no OpenGL %s (%s)", sdl_gl_win ? "context" : "window", SDL_GetError());
	}
	sdl_attributes(false, was, was_ok, 0);
	if (!sdl_gl_win || !sdl_gl_ctx) {
		if (sdl_gl_win) {
			SDL_DestroyWindow(sdl_gl_win);
			sdl_gl_win = NULL;
			sdl_aux_window_id = 0;
		}
		return false;
	}
	host_lookup = sdl_lookup;
	return true;
}
#endif // RAVE_HOST_SDL2

static bool host_is_current(void)
{
#if RAVE_HOST_CGL
	if (host_kind == kHostCGL) {
		return cgl_get_current() == cgl_ctx;
	}
#endif
#if RAVE_HOST_SDL2
	if (host_kind == kHostSDL) {
		return SDL_GL_GetCurrentContext() == sdl_gl_ctx;
	}
#endif
	return false;
}

static bool host_make_current(void)
{
#if RAVE_HOST_CGL
	if (host_kind == kHostCGL) {
		void *cur = cgl_get_current();
		if (cur && cur != cgl_ctx && !host_is_guest(cur)) {
			cgl_prev = cur;
			host_out = true;
		}
		return cgl_set_current(cgl_ctx) == 0;
	}
#endif
#if RAVE_HOST_SDL2
	if (host_kind == kHostSDL) {
		sdl_note_previous();
		return SDL_GL_MakeCurrent(sdl_gl_win, sdl_gl_ctx) == 0;
	}
#endif
	return false;
}

// r87, for Mac OS's own OpenGL (gl_guest.cpp): more contexts beside ours, one
// for each of the programs' (their names and states must not meet), on the same
// hidden window
static void *host_base(void)
{
#if RAVE_HOST_CGL
	if (host_kind == kHostCGL) {
		return cgl_ctx;
	}
#endif
#if RAVE_HOST_SDL2
	if (host_kind == kHostSDL) {
		return sdl_gl_ctx;
	}
#endif
	return NULL;
}

static bool host_use(void *ctx)			// made the thread's, if it is not
{
	if (!host_ok || !ctx) {
		return false;
	}
#if RAVE_HOST_CGL
	if (host_kind == kHostCGL) {
		void *cur = cgl_get_current();
		if (cur == ctx) {
			return true;
		}
		if (cur && cur != cgl_ctx && !host_is_guest(cur)) {
			cgl_prev = cur;
			host_out = true;
		}
		rave_stats.context_switches++;
		return cgl_set_current(ctx) == 0;
	}
#endif
#if RAVE_HOST_SDL2
	if (host_kind == kHostSDL) {
		if (SDL_GL_GetCurrentContext() == ctx) {
			return true;
		}
		sdl_note_previous();
		rave_stats.context_switches++;
		return SDL_GL_MakeCurrent(sdl_gl_win, (SDL_GLContext)ctx) == 0;
	}
#endif
	return false;
}

static void *host_new(void *share)		// a new one, and the thread's; share: the one whose textures it sees too
{
	void *ctx = NULL;
	if (!host_use(share ? share : host_base())) {
		return NULL;
	}
#if RAVE_HOST_CGL
	if (host_kind == kHostCGL) {
		int (*create)(void *, void *, void **) = (int (*)(void *, void *, void **))dlsym(cgl_lib, "CGLCreateContext");
		if (create(cgl_pix, share, &ctx) != 0) {
			ctx = NULL;
		}
	}
#endif
#if RAVE_HOST_SDL2
	if (host_kind == kHostSDL) {
		int was[5];
		bool was_ok[5];
		sdl_attributes(true, was, was_ok, share != NULL);
		ctx = (void *)SDL_GL_CreateContext(sdl_gl_win);
		sdl_attributes(false, was, was_ok, 0);
	}
#endif
	if (ctx) {
		host_guests.push_back(ctx);
	}
	return host_use(ctx) ? ctx : NULL;
}

static void host_free(void *ctx)
{
	host_guests.erase(std::remove(host_guests.begin(), host_guests.end(), ctx), host_guests.end());
#if RAVE_HOST_CGL
	if (host_kind == kHostCGL) {
		if (cgl_get_current() == ctx) {
			cgl_set_current(cgl_ctx);
		}
		if (int (*destroy)(void *) = (int (*)(void *))dlsym(cgl_lib, "CGLDestroyContext")) {
			destroy(ctx);
		}
	}
#endif
#if RAVE_HOST_SDL2
	if (host_kind == kHostSDL) {
		if (SDL_GL_GetCurrentContext() == ctx) {
			SDL_GL_MakeCurrent(sdl_gl_win, sdl_gl_ctx);
		}
		SDL_GL_DeleteContext((SDL_GLContext)ctx);
	}
#endif
}

static void host_leave_guest(void)		// the end of a call: as RaveHostLeave, for CGL alone (SDL sees the change by itself)
{
#if RAVE_HOST_CGL
	if (host_kind == kHostCGL && host_out) {
		host_out = false;
		if (cgl_prev) {
			cgl_set_current(cgl_prev);
		}
		cgl_prev = NULL;
	}
#endif
}

// Start of a call from Mac OS. With a frame open, the thread's OpenGL must be
// ours before anything is drawn: SDL's drawing of the Mac's screen may have
// taken it back since the last call (it runs between two instructions of
// Mac OS, never inside a call).
bool RaveHostEnter(void)
{
	if (!host_ok || !RaveGLRenderPassActive() || host_is_current()) {
		return true;
	}
	if (!host_make_current()) {
		return false;
	}
	rave_stats.context_switches++;
	return true;
}

void RaveHostLeave(void)
{
	// With a frame open ours stays current from one call to the next (a
	// switch at every triangle would cost too much): SDL's drawing takes
	// the thread's OpenGL back by itself when it draws, since it sees the
	// change (it was made through SDL). A CGL context is made current behind
	// SDL's back: there the other's is put back at the end of every call.
	if (!host_out || (RaveGLRenderPassActive() && host_kind != kHostCGL)) {
		return;
	}
	host_out = false;
	if (!host_is_current()) {
		return;							// someone else has taken the thread's OpenGL already
	}
#if RAVE_HOST_CGL
	if (host_kind == kHostCGL) {
		if (cgl_prev) {
			cgl_set_current(cgl_prev);
		}
		cgl_prev = NULL;
		return;
	}
#endif
#if RAVE_HOST_SDL2
	if (host_kind == kHostSDL) {
		SDL_Window *win = sdl_prev_win_id ? SDL_GetWindowFromID(sdl_prev_win_id) : NULL;
		if (win && sdl_prev_ctx) {
			SDL_GL_MakeCurrent(win, sdl_prev_ctx);
		}
		sdl_prev_ctx = NULL;
		sdl_prev_win_id = 0;
	}
#endif
}

void *GfxSharedDevice(void)
{
	if (!host_ok) {
		return NULL;
	}
	if (!host_is_current()) {
		if (!host_make_current()) {
			return NULL;
		}
		rave_stats.context_switches++;
	}
	return (void *)&rave_stats;			// (any address: only NULL means no)
}

static bool has_extension(const char *all, const char *name)
{
	const size_t len = strlen(name);
	for (const char *p = all; p && (p = strstr(p, name)) != NULL; p += len) {
		if ((p == all || p[-1] == ' ') && (p[len] == ' ' || p[len] == 0)) {
			return true;
		}
	}
	return false;
}

/*
 *  r82: "3D brightness" by the card. With 256 levels a colour, made brighter
 *  afterwards, the dark ones stand apart: 0, 6, 9, 12 (Alex, 26 Dec: bands).
 *  So the picture is drawn with 65,536 levels and a program of the card
 *  makes it brighter on its way to 256. A card that cannot (tried here, once):
 *  as before, 256 levels and the processor (brighten, rave_gl_renderer.cpp).
 */
void gfx_gl_bright_pass(GLuint tex, int w, int h, float power)
{
	GfxGLExt &e = host_ext;
	gfx_gl_reset_2d_blit_state();
	glViewport(0, 0, w, h);
	glMatrixMode(GL_PROJECTION);
	glLoadIdentity();
	glMatrixMode(GL_MODELVIEW);
	glLoadIdentity();
	glBindTexture(GL_TEXTURE_2D, tex);
	e.UseProgram(e.bright);
	e.Uniform1f(e.bright_power, power);
	glBegin(GL_QUADS);
	for (int i = 0; i < 4; i++) {
		const float x = i == 1 || i == 2, y = i >= 2;
		glTexCoord2f(x, y);
		glVertex3f(2 * x - 1, 2 * y - 1, 0.f);
	}
	glEnd();
	e.UseProgram(0);
}

static void bright_make(GfxGLExt &e)
{
	if (!e.CreateShader || !e.ShaderSource || !e.CompileShader || !e.CreateProgram || !e.AttachShader || !e.LinkProgram
		|| !e.GetProgramiv || !e.UseProgram || !e.GetUniformLocation || !e.Uniform1f)
		return;
	const char *text = "uniform sampler2D picture; uniform float power;\n"
		"void main() { vec4 c = texture2D(picture, gl_TexCoord[0].st);\n"
		"gl_FragColor = vec4(pow(c.rgb, vec3(power)), c.a); }\n";
	const GLuint sh = e.CreateShader(GL_FRAGMENT_SHADER), pr = e.CreateProgram();
	GLint linked = 0;
	e.ShaderSource(sh, 1, &text, NULL);
	e.CompileShader(sh);
	e.AttachShader(pr, sh);
	e.LinkProgram(pr);
	e.GetProgramiv(pr, GL_LINK_STATUS, &linked);
	if (linked) {
		// The trial: 32 64 128 drawn with 16 bits, square roots taken
		GLuint t[2], fbo;
		uint8_t px[4 * 4 * 4] = { 0 };
		glGenTextures(2, t);
		e.GenFramebuffers(1, &fbo);
		e.BindFramebuffer(GL_FRAMEBUFFER, fbo);
		bool good = true;
		for (int i = 0; i < 2 && good; i++) {
			glBindTexture(GL_TEXTURE_2D, t[i]);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
			glTexImage2D(GL_TEXTURE_2D, 0, i ? GL_RGBA8 : GL_RGBA16, 4, 4, 0, GL_BGRA, GL_UNSIGNED_BYTE, NULL);
			e.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t[i], 0);
			glDrawBuffer(GL_COLOR_ATTACHMENT0);
			glReadBuffer(GL_COLOR_ATTACHMENT0);
			good = e.CheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
			if (good && i == 0) {
				glClearColor(32 / 255.f, 64 / 255.f, 128 / 255.f, 1.f);
				glClear(GL_COLOR_BUFFER_BIT);
			}
		}
		e.bright_power = e.GetUniformLocation(pr, "power");
		if (good) {
			e.bright = pr;
			gfx_gl_bright_pass(t[0], 4, 4, 0.5f);
			glPixelStorei(GL_PACK_ALIGNMENT, 1);
			glReadPixels(0, 0, 4, 4, GL_BGRA, GL_UNSIGNED_BYTE, px);
			glPixelStorei(GL_PACK_ALIGNMENT, 4);
			const uint8_t *p = px + 4 * 5;			// 90 128 181
			if (glGetError() != GL_NO_ERROR || p[2] < 89 || p[2] > 91 || p[1] < 127 || p[1] > 129 || p[0] < 180 || p[0] > 182)
				e.bright = 0;
		}
		e.BindFramebuffer(GL_FRAMEBUFFER, 0);
		e.DeleteFramebuffers(1, &fbo);
		glDeleteTextures(2, t);
	}
	gfx_gl_drain_errors();
}

// The functions, then a trial of the whole way a frame takes: drawn through
// the fixed pipeline into a frame buffer object, read back, colours checked.
static bool host_load_and_try(char *why, size_t n)
{
#define RAVE_GL_LOAD(name, ret, args) \
	rave_gl.name = (ret (RAVE_GLAPI *) args)host_lookup("gl" #name); \
	if (!rave_gl.name) { snprintf(why, n, "OpenGL has no gl" #name); return false; }
	RAVE_GL_CORE(RAVE_GL_LOAD)
#undef RAVE_GL_LOAD

	const char *version = (const char *)glGetString(GL_VERSION);
	const char *renderer = (const char *)glGetString(GL_RENDERER);
	const char *vendor = (const char *)glGetString(GL_VENDOR);
	const char *exts = (const char *)glGetString(GL_EXTENSIONS);
	if (!version) {
		snprintf(why, n, "the OpenGL context does not answer");
		return false;
	}
	int major = 0, minor = 0;
	if (sscanf(version, "%d.%d", &major, &minor) != 2 || major < 2) {
		snprintf(why, n, "OpenGL \"%.60s\" is too old or not the desktop kind (2.0 needed)", version);
		return false;
	}
	GfxGLExt &e = host_ext;
	memset(&e, 0, sizeof(e));
#define RAVE_GL_EXT(field, name) e.field = (decltype(e.field))host_lookup(name)
	const bool fbo_core = major >= 3 || has_extension(exts, "GL_ARB_framebuffer_object");
	const bool fbo_ext = has_extension(exts, "GL_EXT_framebuffer_object");
	if (fbo_core) {
		RAVE_GL_EXT(GenFramebuffers, "glGenFramebuffers");
		RAVE_GL_EXT(DeleteFramebuffers, "glDeleteFramebuffers");
		RAVE_GL_EXT(BindFramebuffer, "glBindFramebuffer");
		RAVE_GL_EXT(FramebufferTexture2D, "glFramebufferTexture2D");
		RAVE_GL_EXT(GenRenderbuffers, "glGenRenderbuffers");
		RAVE_GL_EXT(DeleteRenderbuffers, "glDeleteRenderbuffers");
		RAVE_GL_EXT(BindRenderbuffer, "glBindRenderbuffer");
		RAVE_GL_EXT(RenderbufferStorage, "glRenderbufferStorage");
		RAVE_GL_EXT(FramebufferRenderbuffer, "glFramebufferRenderbuffer");
		RAVE_GL_EXT(CheckFramebufferStatus, "glCheckFramebufferStatus");
		RAVE_GL_EXT(GenerateMipmap, "glGenerateMipmap");
	} else if (fbo_ext) {
		RAVE_GL_EXT(GenFramebuffers, "glGenFramebuffersEXT");
		RAVE_GL_EXT(DeleteFramebuffers, "glDeleteFramebuffersEXT");
		RAVE_GL_EXT(BindFramebuffer, "glBindFramebufferEXT");
		RAVE_GL_EXT(FramebufferTexture2D, "glFramebufferTexture2DEXT");
		RAVE_GL_EXT(GenRenderbuffers, "glGenRenderbuffersEXT");
		RAVE_GL_EXT(DeleteRenderbuffers, "glDeleteRenderbuffersEXT");
		RAVE_GL_EXT(BindRenderbuffer, "glBindRenderbufferEXT");
		RAVE_GL_EXT(RenderbufferStorage, "glRenderbufferStorageEXT");
		RAVE_GL_EXT(FramebufferRenderbuffer, "glFramebufferRenderbufferEXT");
		RAVE_GL_EXT(CheckFramebufferStatus, "glCheckFramebufferStatusEXT");
		RAVE_GL_EXT(GenerateMipmap, "glGenerateMipmapEXT");
	}
	// OpenGL 1.3 and 1.4, in every 2.0 context
	RAVE_GL_EXT(ActiveTexture, "glActiveTexture");
	RAVE_GL_EXT(MultiTexCoord2f, "glMultiTexCoord2f");
	RAVE_GL_EXT(MultiTexCoord4f, "glMultiTexCoord4f");
	RAVE_GL_EXT(SecondaryColor3f, "glSecondaryColor3f");
	RAVE_GL_EXT(BlendFuncSeparate, "glBlendFuncSeparate");
	RAVE_GL_EXT(FogCoordf, "glFogCoordf");
	RAVE_GL_EXT(CreateShader, "glCreateShader");			// 2.0
	RAVE_GL_EXT(ShaderSource, "glShaderSource");
	RAVE_GL_EXT(CompileShader, "glCompileShader");
	RAVE_GL_EXT(CreateProgram, "glCreateProgram");
	RAVE_GL_EXT(AttachShader, "glAttachShader");
	RAVE_GL_EXT(LinkProgram, "glLinkProgram");
	RAVE_GL_EXT(GetProgramiv, "glGetProgramiv");
	RAVE_GL_EXT(UseProgram, "glUseProgram");
	RAVE_GL_EXT(GetUniformLocation, "glGetUniformLocation");
	RAVE_GL_EXT(Uniform1f, "glUniform1f");
#undef RAVE_GL_EXT
	e.fbo = e.GenFramebuffers && e.DeleteFramebuffers && e.BindFramebuffer && e.FramebufferTexture2D
		&& e.GenRenderbuffers && e.DeleteRenderbuffers && e.BindRenderbuffer && e.RenderbufferStorage
		&& e.FramebufferRenderbuffer && e.CheckFramebufferStatus;
	e.multitex = e.ActiveTexture && (e.MultiTexCoord2f || e.MultiTexCoord4f);
	if (!e.fbo || !e.SecondaryColor3f || !e.BlendFuncSeparate || !e.FogCoordf || !e.multitex) {
		snprintf(why, n, "OpenGL %.40s on %.60s lacks %s", version, renderer ? renderer : "?",
				 e.fbo ? "a 1.4 function" : "frame buffer objects");
		return false;
	}

	// The trial: 32 x 32, cleared to one colour, half covered by a red triangle
	const int S = 32;
	GLuint tex = 0, fbo = 0, depth = 0;
	gfx_gl_drain_errors();
	glGenTextures(1, &tex);
	glBindTexture(GL_TEXTURE_2D, tex);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, S, S, 0, GL_BGRA, GL_UNSIGNED_BYTE, NULL);
	e.GenFramebuffers(1, &fbo);
	e.GenRenderbuffers(1, &depth);
	e.BindFramebuffer(GL_FRAMEBUFFER, fbo);
	e.BindRenderbuffer(GL_RENDERBUFFER, depth);
	e.RenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, S, S);
	e.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);
	e.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
	glDrawBuffer(GL_COLOR_ATTACHMENT0);
	glReadBuffer(GL_COLOR_ATTACHMENT0);
	const GLenum status = e.CheckFramebufferStatus(GL_FRAMEBUFFER);
	uint8_t px[32 * 32 * 4];
	memset(px, 0, sizeof(px));
	bool good = status == GL_FRAMEBUFFER_COMPLETE;
	if (good) {
		glViewport(0, 0, S, S);
		glMatrixMode(GL_PROJECTION);
		glLoadIdentity();
		glOrtho(0.0, (GLdouble)S, (GLdouble)S, 0.0, 0.0, -1.0);		// as the renderer: top-left origin
		glMatrixMode(GL_MODELVIEW);
		glLoadIdentity();
		gfx_gl_reset_2d_blit_state();
		glDisable(GL_TEXTURE_2D);
		glDepthMask(GL_TRUE);
		glClearDepth(1.0);
		glClearColor(0.25f, 0.5f, 0.75f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
		glBegin(GL_TRIANGLES);
		glColor4f(1.f, 0.f, 0.f, 1.f);
		glVertex3f(0.f, 0.f, 0.5f);
		glVertex3f(0.f, (float)S, 0.5f);
		glVertex3f((float)S, (float)S, 0.5f);
		glEnd();
		glFinish();
		glPixelStorei(GL_PACK_ALIGNMENT, 1);
		glReadPixels(0, 0, S, S, GL_BGRA, GL_UNSIGNED_BYTE, px);
		glPixelStorei(GL_PACK_ALIGNMENT, 4);
		// (4, 28) from the top-left is in the triangle, (28, 4) is not; rows come bottom first
		const uint8_t *in = px + ((S - 1 - 28) * S + 4) * 4, *out = px + ((S - 1 - 4) * S + 28) * 4;
		good = glGetError() == GL_NO_ERROR
			&& in[2] > 250 && in[1] < 5 && in[0] < 5
			&& out[2] > 60 && out[2] < 68 && out[1] > 124 && out[1] < 132 && out[0] > 187 && out[0] < 195;
		if (!good) {
			snprintf(why, n, "OpenGL %.40s on %.60s: the trial picture came back wrong "
					 "(in %02x%02x%02x, out %02x%02x%02x)", version, renderer ? renderer : "?",
					 in[2], in[1], in[0], out[2], out[1], out[0]);
		}
	} else {
		snprintf(why, n, "OpenGL %.40s on %.60s: frame buffer object not complete (%04x)",
				 version, renderer ? renderer : "?", (unsigned)status);
	}
	e.BindFramebuffer(GL_FRAMEBUFFER, 0);
	e.DeleteFramebuffers(1, &fbo);
	e.DeleteRenderbuffers(1, &depth);
	glDeleteTextures(1, &tex);
	gfx_gl_drain_errors();
	if (!good) {
		return false;
	}
	bright_make(e);
	snprintf(why, n, "OpenGL %.48s, %.80s (%.40s), %s", version, renderer ? renderer : "?", vendor ? vendor : "?",
			 host_kind == kHostCGL ? "CGL context without a window" : "context of a hidden SDL window");
	return true;
}

bool RaveHostStart(void)
{
	if (host_tried) {
		return host_ok;
	}
	host_tried = true;
	char why[280] = "no way to make an OpenGL context in this build";
	bool made = false;
#if RAVE_HOST_CGL
	host_kind = kHostCGL;
	made = cgl_make(why, sizeof(why)) && host_load_and_try(why, sizeof(why));
	if (!made) {
		char first[280];
		snprintf(first, sizeof(first), "%s", why);
		if (cgl_ctx && cgl_set_current) {
			cgl_set_current(cgl_prev);			// (a context that failed its trial is left alone, never used)
			host_out = false;
		}
#if RAVE_HOST_SDL2
		host_kind = kHostSDL;
		made = sdl_make(why, sizeof(why)) && host_load_and_try(why, sizeof(why));
		{
			char second[280];
			snprintf(second, sizeof(second), "%s", why);
			if (made) {
				snprintf(why, sizeof(why), "%.170s (CGL not used: %.90s)", second, first);
			} else {
				snprintf(why, sizeof(why), "%.130s; then %.130s", first, second);
			}
		}
#endif
	}
#elif RAVE_HOST_SDL2
	host_kind = kHostSDL;
	made = sdl_make(why, sizeof(why)) && host_load_and_try(why, sizeof(why));
#endif
	host_ok = made;
	snprintf(host_report, sizeof(host_report), "%s", why);
	if (!made) {
		// What may have been made stays as it is (a hidden window, a context):
		// never used again, and gone with the program
		RaveHostLeave();
		host_kind = kHostNone;
	}
	RAVE_LOG("host: %s%s", made ? "" : "no OpenGL: ", host_report);
	return host_ok;
}

const char *RaveHostReport(void)
{
	return host_report;
}

// ---- the Mac's screen as it is now ----------------------------------------------

static bool screen_now(uint32_t &base, int &w, int &h, int &row_bytes, int &bytes_pp)
{
	if (screen_base == 0 || cur_mode < 0) {
		return false;
	}
	const VideoInfo &m = VModes[cur_mode];
	bytes_pp = m.viAppleMode == APPLE_32_BIT ? 4 : m.viAppleMode == APPLE_16_BIT ? 2 : 0;
	base = screen_base;
	w = m.viXsize;
	h = m.viYsize;
	row_bytes = (int)m.viRowBytes;
	return bytes_pp != 0 && w > 0 && h > 0 && row_bytes >= w * bytes_pp;
}

const DMCModeSnapshot *dmc_current_snapshot(void)
{
	static DMCModeSnapshot snap;
	if (screen_base == 0 || cur_mode < 0) {
		return NULL;
	}
	const VideoInfo &m = VModes[cur_mode];
	snap.width = m.viXsize;
	snap.height = m.viYsize;
	snap.depth = m.viAppleMode == APPLE_32_BIT ? 32 : m.viAppleMode == APPLE_16_BIT ? 16 : 8;
	return &snap;
}

int GfxCompositorGetScreenSurface(struct GfxAccelScreenSurface *out)
{
	if (!out || screen_base == 0 || cur_mode < 0) {
		return 0;
	}
	const VideoInfo &m = VModes[cur_mode];
	out->mac_base = screen_base;
	out->host_base = Mac2HostAddr(screen_base);
	out->width = m.viXsize;
	out->height = m.viYsize;
	out->depth = (int)m.viAppleMode;
	out->row_bytes = (int)m.viRowBytes;
	return 1;
}

void GfxCompositorScreenPublishEnd(void)
{
	if (screen_base != 0 && cur_mode >= 0) {
		video_set_dirty_area(0, 0, VModes[cur_mode].viXsize, VModes[cur_mode].viYsize);
	}
}

// ---- where a context's picture goes ------------------------------------------------

struct RaveClipBand {
	int y0, y1;							// lines y0 .. y1 - 1
	std::vector<int> x;					// in from x[2k] to x[2k + 1] - 1
};

struct RaveHostTarget {
	bool memory;						// a memory device; else the Mac's screen
	uint32_t base, row_bytes, pixel_type;
	int width, height;
	bool clipped;
	std::vector<RaveClipBand> clip;		// in the device's coordinates
};

static bool host_present(const RaveHostTarget *t, int left, int top, const uint8_t *bgra, uint32_t w, uint32_t h);

static inline bool guest_ram(uint32_t a, uint64_t n)
{
	return a != 0 && a >= RAMBase && (uint64_t)(a - RAMBase) + n <= (uint64_t)RAMSize;
}

// Memory a picture may be written to: the Mac's RAM, or its screen (a
// program may hand the screen's own address as a "memory device")
static bool guest_pixels(uint32_t a, uint64_t n, bool *on_screen = NULL)
{
	if (on_screen) {
		*on_screen = false;
	}
	if (guest_ram(a, n)) {
		return true;
	}
	if (screen_base != 0 && cur_mode >= 0 && a >= screen_base) {
		const uint64_t len = (uint64_t)VModes[cur_mode].viRowBytes * VModes[cur_mode].viYsize;
		if ((uint64_t)(a - screen_base) + n <= len) {
			if (on_screen) {
				*on_screen = true;
			}
			return true;
		}
	}
	return false;
}

static bool memory_pixel_type_ok(uint32_t t)
{
	return t == kQAPixel_RGB32 || t == kQAPixel_ARGB32 || t == kQAPixel_RGB16 || t == kQAPixel_ARGB16;
}

// The GDevice of a TQADevice is the Mac's screen (the only one there is)
static bool device_is_screen(uint32_t deviceAddr)
{
	uint32_t gdh = 0;
	if (deviceAddr != 0) {
		gdh = ReadMacInt32(deviceAddr + kRaveDeviceOff_GDeviceHandle);
	}
	if (gdh == 0) {
		gdh = ReadMacInt32(0x8a4);		// MainDevice
	}
	if (!guest_ram(gdh, 4)) {
		return false;
	}
	const uint32_t gd = ReadMacInt32(gdh);
	if (!guest_ram(gd, 0x22 + 8)) {
		return false;
	}
	const uint32_t pmh = ReadMacInt32(gd + 0x16);		// gdPMap
	if (!guest_ram(pmh, 4)) {
		return false;
	}
	const uint32_t pm = ReadMacInt32(pmh);
	return guest_ram(pm, 50) && ReadMacInt32(pm) == screen_base;
}

bool RaveHostDeviceOK(uint32_t deviceAddr)
{
	uint32_t base;
	int w, h, rb, bpp;
	if (deviceAddr == 0) {
		return screen_now(base, w, h, rb, bpp);
	}
	if (!guest_ram(deviceAddr, 24)) {
		return false;
	}
	const uint32_t type = ReadMacInt32(deviceAddr + kRaveDeviceOff_Type);
	if (type == kRaveDeviceTypeMemory) {
		const uint32_t row_bytes = ReadMacInt32(deviceAddr + kRaveDeviceOff_MemoryRowBytes);
		const uint32_t pixel_type = ReadMacInt32(deviceAddr + kRaveDeviceOff_MemoryPixelType);
		const uint32_t width = ReadMacInt32(deviceAddr + kRaveDeviceOff_MemoryWidth);
		const uint32_t height = ReadMacInt32(deviceAddr + kRaveDeviceOff_MemoryHeight);
		const uint32_t mem = ReadMacInt32(deviceAddr + kRaveDeviceOff_MemoryBaseAddr);
		if (!memory_pixel_type_ok(pixel_type) || width == 0 || height == 0 || width > 16384 || height > 16384) {
			return false;
		}
		const uint32_t bytes_pp = (pixel_type == kQAPixel_RGB32 || pixel_type == kQAPixel_ARGB32) ? 4 : 2;
		return row_bytes >= width * bytes_pp && row_bytes <= 16384 * 4
			&& guest_pixels(mem, (uint64_t)row_bytes * (height - 1) + (uint64_t)width * bytes_pp);
	}
	if (type == kRaveDeviceTypeGDevice) {
		return device_is_screen(deviceAddr) && screen_now(base, w, h, rb, bpp);
	}
	return false;
}

// A QuickDraw region into bands of spans. The region's data: its size, its
// bounding box, then for each line where something changes the line's number
// and the points where "in" and "out" swap, each list ended by 0x7FFF.
static bool read_region(uint32_t rgn_handle, std::vector<RaveClipBand> &out)
{
	out.clear();
	if (!guest_ram(rgn_handle, 4)) {
		return false;
	}
	const uint32_t rgn = ReadMacInt32(rgn_handle);
	if (!guest_ram(rgn, 10)) {
		return false;
	}
	const uint32_t size = ReadMacInt16(rgn);
	const int top = (int16)ReadMacInt16(rgn + 2), left = (int16)ReadMacInt16(rgn + 4);
	const int bottom = (int16)ReadMacInt16(rgn + 6), right = (int16)ReadMacInt16(rgn + 8);
	if (size < 10 || (size & 1) || !guest_ram(rgn, size)) {
		return false;
	}
	if (size == 10) {					// a rectangle (or nothing)
		if (bottom > top && right > left) {
			RaveClipBand b;
			b.y0 = top;
			b.y1 = bottom;
			b.x.push_back(left);
			b.x.push_back(right);
			out.push_back(b);
		}
		return true;
	}
	std::vector<int> cur, line, next;
	uint32_t p = rgn + 10;
	const uint32_t end = rgn + size;
	int prev_y = 0;
	bool have = false;
	while (p + 2 <= end) {
		const int y = (int16)ReadMacInt16(p);
		p += 2;
		if (y == 0x7fff) {
			break;
		}
		line.clear();
		while (p + 2 <= end) {
			const int x = (int16)ReadMacInt16(p);
			p += 2;
			if (x == 0x7fff) {
				break;
			}
			line.push_back(x);
		}
		if (have && y < prev_y) {
			return false;				// not a region
		}
		if (have && y > prev_y && !cur.empty() && !(cur.size() & 1)) {
			RaveClipBand b;
			b.y0 = prev_y;
			b.y1 = y;
			b.x = cur;
			out.push_back(b);
			if (out.size() > 8192) {
				return false;
			}
		}
		// the points of this line swap in and out: those in both lists go
		next.clear();
		size_t i = 0, j = 0;
		while (i < cur.size() || j < line.size()) {
			if (j >= line.size() || (i < cur.size() && cur[i] < line[j])) {
				next.push_back(cur[i++]);
			} else if (i >= cur.size() || line[j] < cur[i]) {
				next.push_back(line[j++]);
			} else {
				i++;
				j++;
			}
		}
		cur.swap(next);
		prev_y = y;
		have = true;
	}
	return true;
}

bool RaveHostBindTarget(RaveDrawPrivate *priv, uint32_t deviceAddr, uint32_t clipAddr)
{
	if (!priv || !RaveHostDeviceOK(deviceAddr)) {
		return false;
	}
	RaveHostTarget *t = new RaveHostTarget();
	t->memory = deviceAddr != 0 && ReadMacInt32(deviceAddr + kRaveDeviceOff_Type) == kRaveDeviceTypeMemory;
	if (t->memory) {
		t->row_bytes = ReadMacInt32(deviceAddr + kRaveDeviceOff_MemoryRowBytes);
		t->pixel_type = ReadMacInt32(deviceAddr + kRaveDeviceOff_MemoryPixelType);
		t->width = (int)ReadMacInt32(deviceAddr + kRaveDeviceOff_MemoryWidth);
		t->height = (int)ReadMacInt32(deviceAddr + kRaveDeviceOff_MemoryHeight);
		t->base = ReadMacInt32(deviceAddr + kRaveDeviceOff_MemoryBaseAddr);
	}
	// TQAClip: its kind (0 = a QuickDraw region), then the RgnHandle
	t->clipped = false;
	if (clipAddr != 0) {
		if (!guest_ram(clipAddr, 8) || ReadMacInt32(clipAddr) != 0
			|| !read_region(ReadMacInt32(clipAddr + 4), t->clip)) {
			RAVE_LOG("clip at 0x%08x is not a region we can read: context refused", clipAddr);
			delete t;
			return false;
		}
		t->clipped = true;
	}
	priv->target = t;
	RAVE_LOG("target: %s%s", t->memory ? "memory device" : "the screen",
			 t->clipped ? (t->clip.empty() ? ", clip empty" : ", clipped") : "");
	if (rave_log_wanted() >= 1) {
		for (size_t i = 0; i < t->clip.size() && i < 12; i++) {
			const RaveClipBand &b = t->clip[i];
			char line[200];
			int n = snprintf(line, sizeof(line), "  clip lines %d to %d:", b.y0, b.y1 - 1);
			for (size_t k = 0; k + 1 < b.x.size() && n < 170; k += 2) {
				n += snprintf(line + n, sizeof(line) - n, " %d-%d", b.x[k], b.x[k + 1] - 1);
			}
			rave_log("%s", line);
		}
	}
	return true;
}

void RaveHostFreeTarget(RaveDrawPrivate *priv)
{
	if (priv && priv->target) {
		delete priv->target;
		priv->target = NULL;
	}
}

// One line of the picture, BGRA to the Mac's big-endian pixels: xRGB or ARGB
// (the first byte is 0 where the device has no alpha, as QuickDraw leaves
// it), or 1-5-5-5 in 16 bits
static void put_pixels(const uint8_t *src, uint8_t *dst, int count, int bytes_pp, bool alpha)
{
	if (bytes_pp == 4) {
#ifdef WORDS_BIGENDIAN
		for (int i = 0; i < count; i++, src += 4, dst += 4) {
			dst[0] = alpha ? src[3] : 0;
			dst[1] = src[2];
			dst[2] = src[1];
			dst[3] = src[0];
		}
#else
		// B G R A in memory is A R G B once the four bytes are turned round;
		// the first byte in memory is the word's low one here
		const uint32_t keep = alpha ? 0xffffffffu : 0xffffff00u;
		for (int i = 0; i < count; i++, src += 4, dst += 4) {
			uint32_t v;
			memcpy(&v, src, 4);
			v = ((v >> 24) | ((v >> 8) & 0xff00u) | ((v << 8) & 0xff0000u) | (v << 24)) & keep;
			memcpy(dst, &v, 4);
		}
#endif
	} else {
		for (int i = 0; i < count; i++, src += 4, dst += 2) {
			const unsigned v = ((unsigned)(src[2] >> 3) << 10) | ((unsigned)(src[1] >> 3) << 5) | (src[0] >> 3)
				| ((alpha && src[3] >= 128) ? 0x8000u : 0);
			dst[0] = (uint8_t)(v >> 8);
			dst[1] = (uint8_t)v;
		}
	}
}

// r84: the screen in 16 bits has 32 levels a colour. What a point loses goes to
// its neighbours (a fixed pattern of 4 x 4 points), as the cards of those years
// did; an exact level stays exact. Before, all was cut to the level below:
// bands, and dark places darker still (Unreal). x, y: the point on the screen
void RavePixels16(const uint8_t *bgra, uint8_t *dst, int count, int x, int y)
{
	static uint8_t level[16][256];
	if (!level[0][255]) {
		static const uint8_t order[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
		for (int p = 15; p >= 0; p--)
			for (int c = 0; c < 256; c++)
				level[p][c] = (uint8_t)(c * 31 / 255.0 + 1 / 12.0 + (order[p] + 0.5) / 16 * 10 / 12);
	}
	for (int i = 0; i < count; i++, bgra += 4, dst += 2) {
		const uint8_t *l = level[(y & 3) << 2 | ((x + i) & 3)];
		const unsigned v = (unsigned)l[bgra[2]] << 10 | (unsigned)l[bgra[1]] << 5 | l[bgra[0]];
		dst[0] = (uint8_t)(v >> 8);
		dst[1] = (uint8_t)v;
	}
}

bool RaveHostToScreen(const RaveDrawPrivate *priv)
{
	const RaveHostTarget *t = priv ? priv->target : NULL;
	bool on_screen = t && !t->memory;
	if (t && t->memory) {
		guest_pixels(t->base, 1, &on_screen);
	}
	return on_screen;
}

bool RaveHostPresent(RaveDrawPrivate *priv, const uint8_t *bgra, uint32_t w, uint32_t h)
{
	return priv && priv->target && host_present(priv->target, priv->left, priv->top, bgra, w, h);
}

static bool host_present(const RaveHostTarget *t, int left, int top, const uint8_t *bgra, uint32_t w, uint32_t h)
{
	if (!bgra || w == 0 || h == 0) {
		return false;
	}
	uint32_t base = 0;
	int dev_w = 0, dev_h = 0, row_bytes = 0, bytes_pp = 0;
	bool alpha = false, memory_on_screen = false;
	if (t->memory) {
		base = t->base;
		dev_w = t->width;
		dev_h = t->height;
		row_bytes = (int)t->row_bytes;
		bytes_pp = (t->pixel_type == kQAPixel_RGB32 || t->pixel_type == kQAPixel_ARGB32) ? 4 : 2;
		alpha = t->pixel_type == kQAPixel_ARGB32 || t->pixel_type == kQAPixel_ARGB16;
		if (!guest_pixels(base, (uint64_t)row_bytes * (dev_h - 1) + (uint64_t)dev_w * bytes_pp, &memory_on_screen)) {
			return false;
		}
	} else if (!screen_now(base, dev_w, dev_h, row_bytes, bytes_pp)) {
		return false;					// the screen is no longer in 32 or 16 bits
	}
	uint8_t *dst_base = Mac2HostAddr(base);
	if (!dst_base) {
		return false;
	}

	// The frame's place on the device, cut to the device (a context that
	// covers the screen exactly sits at its corner whatever its rect says,
	// as the compositor of asvitkine's branch places it)
	int x0 = left, y0 = top, sx = 0, sy = 0, cw = (int)w, ch = (int)h;
	if (!t->memory && cw == dev_w && ch == dev_h) {
		x0 = y0 = 0;
	}
	if (x0 < 0) { sx = -x0; cw += x0; x0 = 0; }
	if (y0 < 0) { sy = -y0; ch += y0; y0 = 0; }
	if (x0 + cw > dev_w) { cw = dev_w - x0; }
	if (y0 + ch > dev_h) { ch = dev_h - y0; }
	if (cw <= 0 || ch <= 0 || (t->clipped && t->clip.empty())) {
		rave_stats.frames_clipped_out++;
		return true;
	}

	// The Mac's pointer is drawn in the screen's memory too (unless the host
	// draws it: setting hardcursor): when it is on or near the picture it is
	// taken away for the time of the writing and put back (HideCursor,
	// ShowCursor), as a program drawing onto the screen must do. Nothing of
	// Mac OS runs during the writing, so the pointer cannot move meanwhile.
	bool hid = false;
	if (!t->memory && ReadMacInt8(0x8cc) && rave_hide_cursor_tvect && rave_show_cursor_tvect
		&& !(private_data && private_data->cursorHardware && private_data->cursorSet)) {	// CrsrVis
		const int my = (int16)ReadMacInt16(0x830), mx = (int16)ReadMacInt16(0x832);	// Mouse
		if (mx + 40 > x0 && mx - 40 < x0 + cw && my + 40 > y0 && my - 40 < y0 + ch) {
			CallMacOS(void, rave_hide_cursor_tvect);
			hid = true;
			rave_stats.cursor_hides++;
		}
	}

	const bool screen16 = bytes_pp == 2 && !alpha && (!t->memory || memory_on_screen);
	bool any = false;
	size_t band = 0;
	for (int y = 0; y < ch; y++) {
		const int gy = y0 + y;
		const uint8_t *s = bgra + ((size_t)(h - 1 - (uint32_t)(sy + y)) * w + (size_t)sx) * 4;	// bottom line first
		uint8_t *d = dst_base + (size_t)gy * row_bytes + (size_t)x0 * bytes_pp;
		if (!t->clipped) {
			if (screen16) {
				RavePixels16(s, d, cw, x0, gy);
			} else {
				put_pixels(s, d, cw, bytes_pp, alpha);
			}
			any = true;
			continue;
		}
		while (band < t->clip.size() && t->clip[band].y1 <= gy) {
			band++;
		}
		if (band >= t->clip.size()) {
			break;
		}
		if (t->clip[band].y0 > gy) {
			continue;
		}
		const std::vector<int> &xs = t->clip[band].x;
		for (size_t k = 0; k + 1 < xs.size(); k += 2) {
			const int a = xs[k] > x0 ? xs[k] : x0, b = xs[k + 1] < x0 + cw ? xs[k + 1] : x0 + cw;
			if (b > a) {
				const uint8_t *from = s + (size_t)(a - x0) * 4;
				uint8_t *to = d + (size_t)(a - x0) * bytes_pp;
				if (screen16) {
					RavePixels16(from, to, b - a, a, gy);
				} else {
					put_pixels(from, to, b - a, bytes_pp, alpha);
				}
				any = true;
			}
		}
	}

	if (hid) {
		CallMacOS(void, rave_show_cursor_tvect);
	}
	if (!any) {
		rave_stats.frames_clipped_out++;
		return true;
	}
	if (t->memory) {
		if (memory_on_screen) {
			GfxCompositorScreenPublishEnd();
		}
		rave_stats.frames_memory++;
	} else {
		video_set_dirty_area(x0, y0, cw, ch);
		rave_stats.frames_screen++;
	}
	rave_stats.present_bytes += (uint64_t)cw * ch * bytes_pp;
	rave_stats.last_w = w;
	rave_stats.last_h = h;
	return true;
}

// ---- for the profile ------------------------------------------------------------------

uint32 RaveFrames(void)			// r81: for the profile's timeline
{
	return (uint32)(rave_stats.frames_screen + rave_stats.frames_memory);
}

uint32 RaveLevels(void)			// r84: their mean levels (0-255), added up
{
	return rave_stats.levels;
}

void RaveProfile(FILE *f)
{
	if (!PrefsFindBool("raveaccel")) {
		return;							// off: not a word (the profile is r69's)
	}
	const RaveHostStats &s = rave_stats;
	fprintf(f, "RAVE (3D, setting raveaccel on): ");
	switch (s.registered) {
		case 1: fprintf(f, "our engine is offered to Mac OS's programs%s\n",
						PrefsFindBool("raveonly") ? ", alone (setting raveonly)" : ", before Apple's own"); break;
		case -2: fprintf(f, "Apple's RAVE library was not found in Mac OS: nothing done\n"); break;
		case -1: fprintf(f, "NOT offered: %s\n", rave_register_note); break;
		default: fprintf(f, "not offered yet (%d tries)\n", s.register_tries); break;
	}
	fprintf(f, "      host: %s\n", host_report);
	if (s.registered != 1 && !s.contexts_made) {
		return;
	}
	const uint64_t frames = s.frames_screen + s.frames_memory;
	fprintf(f, "      draw contexts made %u, refused %u; textures and bitmaps made %u\n",
			s.contexts_made, s.contexts_refused, s.textures_made);
	fprintf(f, "      frames written to the Mac's screen %llu, to a memory device %llu (last %u x %u);\n"
			   "      nothing in view %llu, lost %llu\n",
			(unsigned long long)s.frames_screen, (unsigned long long)s.frames_memory, s.last_w, s.last_h,
			(unsigned long long)s.frames_clipped_out, (unsigned long long)s.frames_lost);
	if (frames) {
		fprintf(f, "      read-back and writing: %.2f ms per frame, %.0f KB per frame\n",
				s.present_us / 1000.0 / (double)(frames + s.frames_clipped_out + s.frames_lost),
				s.present_bytes / 1024.0 / (double)frames);
	}
	fprintf(f, "      pointer taken off the picture %u time(s); OpenGL taken back from SDL's drawing %u time(s);\n"
			   "      calls passed on to Apple's own engine code %u; hooks installed again %u time(s)\n",
			s.cursor_hides, s.context_switches, s.hook_chains, s.hooks_lost);
	if (s.owners_ended || s.pixels_shown) {
		fprintf(f, "      programs that ended with things not deleted: %u (%u things let go for them);\n"
				   "      textures whose points a program asked to see (a block of the Mac's memory made): %u\n",
				s.owners_ended, s.orphans_freed, s.pixels_shown);
	}
	const int bright = (int)PrefsFindInt32("ravebright");
	fprintf(f, "      3D brightness (setting ravebright; on the screen only): %d %%%s\n", bright, bright <= 100 || bright > 400 ? "" :
			host_ext.bright ? ", by the card, from 16 bits a colour" : ", by the processor, from 8 bits a colour");
	RaveProfileLight(f);
	RaveProfileTags(f);
	RaveProfileCalls(f);
}
