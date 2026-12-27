// rave_host.h - what the RAVE engine and its renderer need from ShapeShiftShaver
// ShapeShiftShaver r72 (2026). SPDX-License-Identifier: GPL-2.0-or-later
//
// The engine (Sierra Burkhart) and its OpenGL renderer (RandoOnSteam) come
// from asvitkine/macemu, branch feat/gfxaccel-rave-sdl2 (commit 470287b4,
// 12 Dec 2026). There they live with a compositor that draws the whole Mac
// screen through OpenGL, a display mode controller and a VBL source. None of
// the three is taken here (Alex: nothing new in the display's plumbing, the
// Mac's 60 ticks stay the only time grid). Instead:
//   - one OpenGL context that is never shown (rave_host.cpp);
//   - at the end of each RAVE frame the picture is read back and written
//     where the draw context said: the Mac's screen memory or a memory
//     device (a GWorld), in its rect, through its clip region. From there on
//     it is Mac memory like any other: the display shows it as it shows
//     QuickDraw's drawing.
// This header gives the renderer the few names it used from the parts left
// out (same names, so the two files stay close to their source).

#ifndef RAVE_HOST_H
#define RAVE_HOST_H

#include <stdint.h>
#include <stdio.h>

struct RaveDrawPrivate;

// ---- the OpenGL context ----------------------------------------------------

// Makes the context (first call) and tries it: a frame buffer object is drawn
// and read back. False: no usable OpenGL, the engine is not offered to Mac OS.
bool RaveHostStart(void);
// Our context current on this thread, or NULL. (The name is the compositor's
// in asvitkine's branch: the renderer calls it before any OpenGL work.)
void *GfxSharedDevice(void);
// Start of a call from Mac OS: with a frame open, our context is made the
// thread's again if SDL's drawing took it meanwhile. False: it cannot be.
bool RaveHostEnter(void);
// End of a call from Mac OS: with no frame open, the thread's OpenGL goes
// back to who had it before us (SDL's own drawing of the window, on Linux).
void RaveHostLeave(void);
// One line for the log and the profile: the context we have, or why none.
const char *RaveHostReport(void);
int RaveGLRenderPassActive(void);			// rave_gl_renderer.cpp

// ---- where the picture goes -------------------------------------------------

// A device we can draw to: the Mac's screen in 32 or 16 bits, or a memory
// device in RGB32, ARGB32, RGB16 or ARGB16. NULL = the main screen.
bool RaveHostDeviceOK(uint32_t deviceAddr);
// At the creation of a draw context: its device and its clip are copied (a
// program may give them on its stack).
bool RaveHostBindTarget(RaveDrawPrivate *priv, uint32_t deviceAddr, uint32_t clipAddr);
void RaveHostFreeTarget(RaveDrawPrivate *priv);
// The finished frame (BGRA, 8 bits each, bottom line first, w x h) goes to
// the context's device. False: nothing could be written.
bool RaveHostToScreen(const RaveDrawPrivate *priv);	// r82: that device is the Mac's screen, or lies in its memory
bool RaveHostPresent(RaveDrawPrivate *priv, const uint8_t *bgra, uint32_t w, uint32_t h);

// ---- for the profile ---------------------------------------------------------

struct RaveHostStats {
	uint32_t contexts_made, contexts_refused;	// draw contexts
	uint32_t textures_made;
	uint32_t pixels_shown;						// textures whose pixels a program asked to see (a Mac block made)
	uint32_t owners_ended;						// programs that ended with things not deleted: let go for them
	uint32_t orphans_freed;						// those things
	uint64_t frames_screen, frames_memory;		// frames written to the screen, to a memory device
	uint64_t frames_lost;						// read-back or target failed
	uint64_t frames_clipped_out;				// nothing of the frame was in view
	uint64_t present_us;						// time in read-back and writing
	uint64_t present_bytes;
	uint32_t cursor_hides;						// the Mac's pointer taken off the picture for a frame
	uint32_t context_switches;					// OpenGL given back to SDL's drawing and taken again
	uint32_t hook_chains;						// calls passed on to Apple's own RAVE code
	uint32_t hooks_lost;						// the library was unloaded: hooks installed again
	uint32_t last_w, last_h;
	uint32_t levels;							// r84: each picture's mean level (0-255), added up
	int      registered;						// 0 not tried, 1 offered to Mac OS, -1 could not, -2 RAVE not installed
	int      register_tries;
};
extern RaveHostStats rave_stats;
extern const char *rave_register_note;			// why the engine is not offered (rave_engine.cpp)
void RaveProfile(FILE *f);						// the profile's lines (nothing when the setting is off)
void RavePixels16(const uint8_t *bgra, uint8_t *dst, int count, int x, int y);	// r84: a line for a 16-bit screen
void RaveProfileTags(FILE *f);					// r82: the settings a game gives (rave_draw_context.cpp)
void RaveProfileLight(FILE *f);					// r81: light above 1, glow, blending (rave_gl_renderer.cpp)
void RaveProfileCalls(FILE *f);					// its count of calls and of error answers (rave_dispatch.cpp)

// ---- stand-ins for what was left out of asvitkine's branch -------------------

// display_mode_controller.h: the Mac's screen as it is now
struct DMCModeSnapshot {
	uint32_t width, height, depth;			// depth in bits
	uint32_t generation;
	uint32_t active_owner;
};
enum { kDMCOwnerQuickDraw = 0, kDMCOwnerRAVE = 1 };
const DMCModeSnapshot *dmc_current_snapshot(void);
static inline int32_t dmc_set_active_owner(uint32_t) { return 0; }

// gfx_compositor.h: the screen is always shown from the Mac's memory here
static inline void GfxCompositorFlushDeferredPresent(void) {}
static inline void GfxCompositorScreenPublishBegin(void) {}
void GfxCompositorScreenPublishEnd(void);		// the whole screen was written
struct GfxAccelScreenSurface {
	uint32_t mac_base;
	void    *host_base;
	int      width, height;
	int      depth;								// APPLE_16_BIT, APPLE_32_BIT... (video.h)
	int      row_bytes;
};
int GfxCompositorGetScreenSurface(struct GfxAccelScreenSurface *out_surface);

// gfx_log.h: one switch, the environment variable SSS_RAVE_LOG (1, or 2 for
// every call); nothing is written otherwise
int rave_log_wanted(void);					// SSS_RAVE_LOG, read once
void rave_log(const char *format, ...)
#if defined(__GNUC__)
	__attribute__((format(printf, 1, 2)))
#endif
	;
#define RAVE_LOG(...)  do { if (rave_log_wanted() >= 1) rave_log(__VA_ARGS__); } while (0)
#define RAVE_VLOG(...) do { if (rave_log_wanted() >= 2) rave_log(__VA_ARGS__); } while (0)

#endif // RAVE_HOST_H
