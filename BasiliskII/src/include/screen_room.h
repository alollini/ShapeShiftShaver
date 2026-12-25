/*
 *  screen_room.h - sizes of the Mac's screen that the program finds by
 *  itself, at each start (r80, Alex):
 *
 *    screen win/0/0   "Room available": what taskbar, Dock and menu bar
 *                     leave free, less the frame of our window
 *    screen dga/0/0   "Full screen": the computer's screen, or exactly half
 *                     of it when it has more than 1600 lines
 *
 *  Used by the display code and by the settings window, so that the figures
 *  shown are those used. This file alone is enough for another program
 *  (Ptolemy-Ports): it needs SDL 2, nothing of ours.
 *
 *  Everything is in the units of the host's windows: points on macOS, the
 *  pixels Windows shows a program that it enlarges by itself, pixels on X11.
 */

#ifndef SCREEN_ROOM_H
#define SCREEN_ROOM_H

#include <SDL.h>
#if defined(_WIN32)
#include <windows.h>
#elif defined(__APPLE__)
#include <objc/runtime.h>
#include <objc/message.h>
struct HostRect { double x, y, w, h; };		// CGRect: its header brings MacTypes.h, whose names are our macos_util.h's too
#endif

struct ScreenRoom {
	int sw, sh;		// the whole screen (the first one)
	int uw, uh;		// its part without taskbar, Dock, menu bar
	int fw, fh;		// what a window's frame adds: borders, title bar
	float k;		// real pixels to a unit (2 on a Retina screen)
};

// The two sizes. A width is a multiple of 8: whole bytes in black and white
static inline void screen_room_size(const ScreenRoom &r, float scale, int &w, int &h)
{
	if (scale < 1)
		scale = 1;
	w = (int)((r.uw - r.fw) / scale) & ~7;
	h = (int)((r.uh - r.fh) / scale);
	if (w < 512)			// a scale too big for this screen: still a Mac's
		w = 512;
	if (h < 342)
		h = 342;
}

static inline void screen_full_size(const ScreenRoom &r, int &w, int &h)
{
	// More than 1600 real lines: Mac OS 9 would be too small to read. A
	// system that enlarges by itself (Retina) has done it already
	const bool half = r.sh * r.k > 1600 && r.k < 1.25f;
	w = (half ? r.sw / 2 : r.sw) & ~7;
	h = half ? r.sh / 2 : r.sh;
}

// Asks the host. win: a window of ours that is on the screen, or NULL. Only
// X11 needs one (the frame is its window manager's); without it fw = fh = 0
static inline bool screen_room_ask(SDL_Window *win, ScreenRoom &r)
{
	SDL_Rect b, u;
	SDL_DisplayMode dm;
	if (SDL_GetDisplayBounds(0, &b) != 0 || b.w <= 0 || b.h <= 0)
		return false;
	if (SDL_GetDisplayUsableBounds(0, &u) != 0 || u.w <= 0 || u.h <= 0)
		u = b;
	r.sw = b.w, r.sh = b.h;
	r.uw = u.w, r.uh = u.h;
	r.fw = r.fh = 0;
	r.k = 1;
	if (SDL_GetDesktopDisplayMode(0, &dm) == 0 && dm.w > b.w)	// Windows' own scale (125 %...)
		r.k = (float)dm.w / b.w;
#if defined(_WIN32)
	(void)win;
	RECT f = { 0, 0, 100, 100 };		// the style SDL gives a window that keeps its size
	if (AdjustWindowRectEx(&f, WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, FALSE, 0)) {
		r.fw = f.right - f.left - 100;
		r.fh = f.bottom - f.top - 100;
	}
#elif defined(__APPLE__)
	// [NSWindow frameRectForContentRect:styleMask:], a window with a title;
	// [[NSScreen screens][0] backingScaleFactor]. Written for C++
	(void)win;
	id (*const get)(id, SEL) = (id (*)(id, SEL))objc_msgSend;
	if (const id window = (id)objc_getClass("NSWindow")) {
		const HostRect in = { 0, 0, 100, 100 };
		HostRect out = in;
		const SEL sel = sel_registerName("frameRectForContentRect:styleMask:");
#ifdef __x86_64__
		((void (*)(HostRect *, id, SEL, HostRect, unsigned long))objc_msgSend_stret)(&out, window, sel, in, 7);
#else
		out = ((HostRect (*)(id, SEL, HostRect, unsigned long))objc_msgSend)(window, sel, in, 7);
#endif
		r.fw = (int)(out.w - 100);
		r.fh = (int)(out.h - 100);
	}
	if (const id screens = (id)objc_getClass("NSScreen"))
		if (const id first = get(get(screens, sel_registerName("screens")), sel_registerName("firstObject")))
			r.k = (float)((double (*)(id, SEL))objc_msgSend)(first, sel_registerName("backingScaleFactor"));
#else
	int top, left, bottom, right;
	if (win && SDL_GetWindowBordersSize(win, &top, &left, &bottom, &right) == 0) {
		r.fw = left + right;
		r.fh = top + bottom;
	}
#endif
	return true;
}

#endif
