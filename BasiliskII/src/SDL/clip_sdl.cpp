/*
 *  clip_sdl.cpp - clipboard text through SDL (Linux)
 *
 *  ShapeShiftShaver (C) 2026 Alexandre Lollini (alollini) and contributors
 *  Part of Basilisk II / SheepShaver (C) 1997-2008 Christian Bauer et al.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 */

/*
 *  0.1.58: Linux builds with SDL video used clip_dummy.cpp, so no text passed
 *  between Mac OS and the host. SDL speaks X11 or Wayland for us. All calls
 *  come from the emulator thread, which is the window's thread on Linux,
 *  where SDL wants clipboard calls. Text only, both ways, converted by
 *  clip_text.h like on Windows.
 */

#include "sysdeps.h"

#ifdef USE_SDL3
#include <SDL3/SDL.h>
#else
#include <SDL.h>
#endif

#include "cpu_emulation.h"
#include "main.h"
#include "emul_op.h"
#include "clip.h"
#include "clip_text.h"

#define DEBUG 0
#include "debug.h"

// Set by the window's event watch on SDL_CLIPBOARDUPDATE (video_sdl2.cpp);
// true at start: the host may hold text from before
extern volatile bool clip_host_changed;

static bool we_put_this_data = false;	// PutScrap from our own import: no echo
static std::string host_text_seen;		// last text given out or taken in
// For the profile (r88; ShapeShiftShaver's sheepshaver_glue.cpp): the host's
// clipboard seen changed, its text taken into Mac OS, the same as the last
// (not taken again), none readable, texts given to the host
uint32 clip_stats[5];


void ClipInit(void)
{
}

void ClipExit(void)
{
}

void ZeroScrap()
{
}


/*
 *  Mac program wrote to the clipboard
 */

void PutScrap(uint32 type, void *scrap, int32 length)
{
	D(bug("PutScrap type %08x, length %d\n", type, length));
	if (we_put_this_data) {
		we_put_this_data = false;
		return;
	}
	if (type != FOURCC('T','E','X','T') || length <= 0)
		return;
	const std::string t = clip_mac_to_utf8((const uint8 *)scrap, length, false);
#ifdef USE_SDL3
	const bool ok = SDL_SetClipboardText(t.c_str());
#else
	const bool ok = SDL_SetClipboardText(t.c_str()) == 0;
#endif
	if (ok) {
		host_text_seen = t;
		clip_stats[4]++;
	}
}


/*
 *  Host text -> Mac scrap: ZeroScrap + PutScrap by a little 68k routine in Mac
 *  memory (the host's own memory may be out of Mac OS's reach, see
 *  clip_windows.cpp). Text Mac OS already has (ours, or taken in before) is
 *  left alone, so a scrap with more than text (styles, pictures) stays whole.
 */

static void import_host_text(void)
{
	if (!SDL_HasClipboardText()) {
		clip_stats[3]++;
		return;
	}
	char *t = SDL_GetClipboardText();
	if (t == NULL) {
		clip_stats[3]++;
		return;
	}
	if (host_text_seen == t) {
		clip_stats[2]++;
		SDL_free(t);
		return;
	}
	host_text_seen = t;
	clip_stats[1]++;
	const std::vector<uint8> mac = clip_utf8_to_mac(t, CLIP_TEXT_MAX);
	SDL_free(t);
	if (mac.empty())
		return;

	M68kRegisters r;
	r.d[0] = (uint32)mac.size();
	Execute68kTrap(0xa71e, &r);			// NewPtrSysClear()
	const uint32 scrap_area = r.a[0];
	if (scrap_area == 0)
		return;
	Host2Mac_memcpy(scrap_area, &mac[0], mac.size());

	static const uint8 proc[] = {
		0x59, 0x8f,						// subq.l	#4,sp
		0xa9, 0xfc,						// ZeroScrap()
		0x2f, 0x3c, 0, 0, 0, 0,			// move.l	#length,-(sp)
		0x2f, 0x3c, 0, 0, 0, 0,			// move.l	#type,-(sp)
		0x2f, 0x3c, 0, 0, 0, 0,			// move.l	#outbuf,-(sp)
		0xa9, 0xfe,						// PutScrap()
		0x58, 0x8f,						// addq.l	#4,sp
		uint8(M68K_RTS >> 8), uint8(M68K_RTS)
	};
	r.d[0] = sizeof(proc);
	Execute68kTrap(0xa71e, &r);			// NewPtrSysClear()
	const uint32 proc_area = r.a[0];
	if (proc_area) {
		Host2Mac_memcpy(proc_area, proc, sizeof(proc));
		WriteMacInt32(proc_area +  6, (uint32)mac.size());
		WriteMacInt32(proc_area + 12, FOURCC('T','E','X','T'));
		WriteMacInt32(proc_area + 18, scrap_area);
		we_put_this_data = true;
		Execute68k(proc_area, &r);
		we_put_this_data = false;
		r.a[0] = proc_area;
		Execute68kTrap(0xa01f, &r);		// DisposePtr()
	}
	r.a[0] = scrap_area;
	Execute68kTrap(0xa01f, &r);			// DisposePtr()
}


/*
 *  Mac program reads the clipboard
 */

void GetScrap(void **handle, uint32 type, int32 offset)
{
	D(bug("GetScrap type %08x, offset %d\n", type, offset));
	if (type == FOURCC('T','E','X','T'))
		import_host_text();
}


/*
 *  Task level, every half second (sony.cpp): text copied on the host since,
 *  into the Mac scrap now, so that the first paste already gets it (programs
 *  with their own scrap take it in when they come to the front)
 */

void ClipHostCheck(void)
{
	if (!clip_host_changed)
		return;
	clip_host_changed = false;
	clip_stats[0]++;
	import_host_text();
}
