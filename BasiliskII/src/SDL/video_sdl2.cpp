/*
 *  video_sdl2.cpp - Video/graphics emulation, SDL 2.x specific stuff
 *
 *  Basilisk II (C) 1997-2008 Christian Bauer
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
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

/*
 *  NOTES:
 *    The Ctrl key works like a qualifier for special actions:
 *      Ctrl-Alt-Esc = emergency quit
 *      Ctrl-F1 = mount floppy
 *      Ctrl-F5 = grab mouse (in windowed mode)
 *
 *  FIXMEs and TODOs:
 *  - Windows requires an extra mouse event to update the actual cursor image?
 *  - Ctrl-Fn doesn't generate SDL_KEYDOWN events (SDL bug?)
 *  - Mouse acceleration, there is no API in SDL yet for that
 *  - Gamma tables support is likely to be broken here
 *  - Events processing is bound to the general emulation thread as SDL requires
 *    to PumpEvents() within the same thread as the one that called SetVideoMode().
 *    Besides, there can't seem to be a way to call SetVideoMode() from a child thread.
 *  - Backport hw cursor acceleration to Basilisk II?
 *  - Factor out code
 */

#include "sysdeps.h"

#include "my_sdl.h"
#if SDL_VERSION_ATLEAST(2, 0, 0) && !SDL_VERSION_ATLEAST(3, 0, 0)

#include <SDL_mutex.h>
#include <SDL_thread.h>
#include <errno.h>
#ifndef WIN32
#include <dlfcn.h>			// boot_keys_poll: libX11 without its headers; keyboard_care
#endif
#include <vector>
#include <new>
#include <string>
#include <math.h>

#include <sys/stat.h>

#ifdef __MACOSX__
#include "utils_macosx.h"
#endif

#ifdef WIN32
#include <malloc.h> /* alloca() */
#endif

#include <cpu_emulation.h>
#include "main.h"
#include "adb.h"
#include "audio.h"				// sound_key
#include "host_hud.h"				// the sign of the light and sound keys
#include "macos_util.h"
#include "prefs.h"
#include "user_strings.h"
#include "video.h"
#include "video_defs.h"
#include "video_blit.h"
#include "vm_alloc.h"
#include "cdrom.h"
#include "host_drop.h"
#include "sys.h"				// SysDiskNotice (USB disk, 0.1.61)
#include "disk.h"				// DiskNotice
#include "screen_room.h"		// sizes found by the program (r80)
#if defined(WIN32) || defined(__linux__)
#include "host_keyboard.h"		// the Windows keys' hook, an Apple keyboard (r84; Linux r91)
#endif

#define DEBUG 0
#include "debug.h"

#define CODE_INVALID -1
#define CODE_HOTKEY  -2

// Supported video modes
using std::vector;
static vector<VIDEO_MODE> VideoModes;

// Display types
#ifdef SHEEPSHAVER
enum {
	DISPLAY_WINDOW = DIS_WINDOW,					// windowed display
	DISPLAY_SCREEN = DIS_SCREEN						// fullscreen display
};
extern int display_type;							// See enum above
#else
enum {
	DISPLAY_WINDOW,									// windowed display
	DISPLAY_SCREEN									// fullscreen display
};
static int display_type = DISPLAY_WINDOW;			// See enum above
#endif

// Constants
#if defined(__MACOSX__) || defined(WIN32)
const char KEYCODE_FILE_NAME[] = "keycodes";
const char KEYCODE_FILE_NAME2[] = "BasiliskII_keycodes";
#else
const char KEYCODE_FILE_NAME[] = DATADIR "/keycodes";
const char KEYCODE_FILE_NAME2[] = DATADIR "/BasiliskII_keycodes";
#endif


// Global variables
static uint32 frame_skip;							// Prefs items
static int16 mouse_wheel_mode;
static int16 mouse_wheel_lines;
static bool mouse_wheel_reverse;
static int right_button_adb = 1;			// ADB code for the right button (setting rightbutton)
static bool middle_f13 = false;			// middle button = the F13 key (setting middlebutton, 0.1.25)
static bool middle_f13_held = false;	// F13 down in Mac OS for the held middle button
const int MAC_KEY_F13 = 0x69;			// Apple Extended Keyboard F13

// Middle button as F13: F13 never stays down in Mac OS (button up, focus
// lost, mouse grabbed or released while it is held)
static void middle_f13_release(void)
{
	if (!middle_f13_held)
		return;
	middle_f13_held = false;
	if (ADBKeyIsDown(MAC_KEY_F13))		// a real F13 key may have released it already
		ADBKeyUp(MAC_KEY_F13);
}

static uint8 *the_buffer = NULL;					// Mac frame buffer (where MacOS draws into)
static uint8 *the_buffer_copy = NULL;				// Copy of Mac frame buffer (for refreshed modes)
static uint32 the_buffer_size;						// Size of allocated the_buffer

static bool redraw_thread_active = false;			// Flag: Redraw thread installed
#ifndef USE_CPU_EMUL_SERVICES
static volatile bool redraw_thread_cancel;			// Flag: Cancel Redraw thread
static SDL_Thread *redraw_thread = NULL;			// Redraw thread
static volatile bool thread_stop_req = false;
static volatile bool thread_stop_ack = false;		// Acknowledge for thread_stop_req
#endif

#ifdef ENABLE_VOSF
static bool use_vosf = false;						// Flag: VOSF enabled
#else
static const bool use_vosf = false;					// VOSF not possible
#endif

static SDL_Keycode hotkey_key = 0;					// key pressed with the hot key, until it comes up
static uint32 prof_keys[4];							// profile: keys pressed, given to Mac OS; Tab pressed, given
static void keys_forgotten(void);
#ifdef WIN32
static int winkeys_held = 0;						// Windows keys down, by the events of the hook (hotkey_track)
#endif
static bool quit_full_screen = false;				// Flag: DGA close requested from redraw thread
static bool emerg_quit = false;						// Flag: Ctrl-Alt-Esc pressed, emergency quit requested from MacOS thread

static bool classic_mode = false;					// Flag: Classic Mac video mode

static bool use_keycodes = false;					// Flag: Use keycodes rather than keysyms
static int keycode_table[256];						// X keycode -> Mac keycode translation table
// A key beyond it (SDL's numbers from 256: the light keys, "play", "mail"...) has
// no Mac key. Cut to 8 bits until r94: the screen's light keys typed P and Q, and
// the Finder chose other icons (Alex, MacBook Air, 1 Jan 2027)
static inline int keycode_of(int scancode)
{
	return scancode >= 0 && scancode < 256 ? keycode_table[scancode] : CODE_INVALID;
}

// SDL variables
SDL_Window * sdl_window = NULL;				        // Wraps an OS-native window
// A second SDL window that is never shown and is not the Mac's screen: the
// RAVE engine's OpenGL window (SheepShaver/src/rave/rave_host.cpp, r72, only
// with the setting raveaccel). Its events are not ours; and while it lives,
// SDL 2 no longer turns the close of our window into SDL_QUIT (handle_events).
uint32 sdl_aux_window_id = 0;
static SDL_Surface * host_surface = NULL;			// Surface in host-OS display format
static SDL_Surface * guest_surface = NULL;			// Surface in guest-OS display format
static SDL_Renderer * sdl_renderer = NULL;			// Handle to SDL2 renderer
static SDL_threadID sdl_renderer_thread_id = 0;		// Thread ID where the SDL_renderer was created, and SDL_renderer ops should run (for compatibility w/ d3d9)
static SDL_Texture * sdl_texture = NULL;			// Handle to a GPU texture, with which to draw guest_surface to
static SDL_Rect sdl_update_video_rect = {0,0,0,0};  // Union of all rects to update, when updating sdl_texture
static SDL_mutex * sdl_update_video_mutex = NULL;   // Mutex to protect sdl_update_video_rect
// Changed parts by bands of 64 rows (0.1.66): the boxes the comparison found
// changed, so that only they go to the display, not the rectangle around all
// of them (an image in the middle and a status line below it: the black
// between and beside them was sent too). Any other update (whole screen, the
// 1-4 bit comparison) sends the union as before. Under sdl_update_video_mutex.
enum { BAND_ROWS = 64, MAX_BANDS = 128 };			// 8192 rows
static SDL_Rect band_rect[MAX_BANDS];
static bool band_any = false, union_only = false;
static int screen_depth;							// Depth of current screen
#ifdef SHEEPSHAVER
static SDL_Cursor *sdl_cursor = NULL;				// Copy of Mac cursor
#endif
static SDL_Palette *sdl_palette = NULL;				// Color palette to be used as CLUT and gamma table
static bool sdl_palette_changed = false;			// Flag: Palette changed, redraw thread must set new colors
static bool toggle_fullscreen = false;
static bool did_add_event_watch = false;

static bool mouse_grabbed = false;
static void update_mouse_grab();

// Mutex to protect SDL events
static SDL_mutex *sdl_events_lock = NULL;
#define LOCK_EVENTS SDL_LockMutex(sdl_events_lock)
#define UNLOCK_EVENTS SDL_UnlockMutex(sdl_events_lock)

// Mutex to protect palette
static SDL_mutex *sdl_palette_lock = NULL;
#define LOCK_PALETTE SDL_LockMutex(sdl_palette_lock)
#define UNLOCK_PALETTE SDL_UnlockMutex(sdl_palette_lock)

// Mutex to protect frame buffer
static SDL_mutex *frame_buffer_lock = NULL;
#define LOCK_FRAME_BUFFER SDL_LockMutex(frame_buffer_lock)
#define UNLOCK_FRAME_BUFFER SDL_UnlockMutex(frame_buffer_lock)

// Initially set gamma tables
static uint16 init_gamma_red[256];
static uint16 init_gamma_green[256];
static uint16 init_gamma_blue[256];
static bool init_gamma_valid;

// Previously set gamma tables
static uint16 last_gamma_red[256];
static uint16 last_gamma_green[256];
static uint16 last_gamma_blue[256];

// Video refresh function
static void VideoRefreshInit(void);
static void (*video_refresh)(void);


// Prototypes
static int redraw_func(void *arg);
static int present_sdl_video();
volatile uint32 prof_frames = 0;	// screen updates shown (ShapeShiftShaver profiler)
// 0.1.26: intervals between screen updates in a run (< 100 ms apart) and
// between Mac OS VBLs: < 12 ms, 1 tick, 2 ticks, 3+ ticks (profiles)
volatile uint32 prof_present_gaps[4], prof_vbl_gaps[4];
// Dragging (left button held, mouse moving) for profiles: frames in which
// the mouse moved, and how many of them showed a change (0.1.28). Tells a
// window drag's real frame rate apart from still screens.
volatile uint32 prof_drag_vbls, prof_drag_updates;
static volatile bool left_held, drag_moved, drag_in_vbl;
// macOS: times the host arrow was found over the window while it should be
// hidden, and put away (0.1.50, host_cursor_keep_hidden in utils_macosx.mm)
volatile uint32 prof_host_arrow_fixes;
// Full screen (r78): clicks received on the first line of points, and the
// window macOS had over it (host_fullscreen_top); presses against an edge that
// macOS kept, told to Mac OS from here, and where the last one was (r79)
volatile uint32 prof_top_clicks, prof_kept_presses;
double prof_kept_x, prof_kept_y;
char video_top_note[192];

// The mouse goes to Mac OS only while our window is the active one (r71,
// Alex): no pointer following under another program's window, and the click
// that activates the window is not a click for Mac OS. In relative mode
// (games) the window is the active one anyway.
static bool opt_tab_cmd;				// Command is held for Mac OS in Option's place (Option-Tab)
static Uint32 click_swallowed;			// buttons whose press was not passed: nor is their release
static Uint32 focus_click;				// buttons held when the window became active...
static uint64 focus_click_us;			// ...then: their press may still be on its way
volatile uint32 prof_unseen_updates;	// updates not drawn: window minimized, hidden or covered
static inline bool mouse_to_mac(void)
{
	return mouse_grabbed || (sdl_window && (SDL_GetWindowFlags(sdl_window) & SDL_WINDOW_INPUT_FOCUS));
}
// The host's pointer over our window (r76, Alex): hidden while the window is
// the active one (Mac OS draws its own), shown while it is not, so that it
// does not vanish over a window that does not follow it (Linux, Windows;
// macOS does this by itself and has its own care below).
static inline int host_pointer(int wanted)
{
#ifndef __MACOSX__
	if (!mouse_to_mac())
		return SDL_ENABLE;
#endif
	return wanted ? SDL_ENABLE : SDL_DISABLE;
}
static int host_pointer_wanted = SDL_DISABLE;	// what the active window asked for
static inline void host_pointer_show(int wanted)
{
	host_pointer_wanted = wanted ? SDL_ENABLE : SDL_DISABLE;
	SDL_ShowCursor(host_pointer(wanted));
}
// 0.1.26: screen updates in step with Mac OS (setting framesync, default on).
// The redraw thread looks for changed boxes right after each Mac VBL, so the
// next VBL always has them to show. Before, it ran on its own 60 Hz clock:
// some VBLs found no new boxes (a frame skipped), others two, and more often
// when Mac OS was busy and its VBLs came late: uneven motion.
static bool frame_sync = false;
static SDL_sem *vbl_sem = NULL;			// posted by VideoVBL, taken by the redraw thread
static SDL_threadID video_tid;			// the thread that made the window (VideoInit)
// The settings window open during a session (0.1.47): it takes SDL's
// events itself, so the redraw thread and the event watch leave them alone
// (else clicks and keys meant for it went to Mac OS, a file dropped on it
// became a CD)
static volatile bool video_events_held = false;
bool fusion_session = false;				// --fusion (r91, as Ptolemy-Ports): the whole screen at its
											// size, whatever the settings say; our keys take Ctrl+Alt
volatile bool video_grab_ask = false;		// Ctrl+Alt+G (redraw thread): VideoGrabAsked
#ifndef SHEEPSHAVER
// Basilisk II (r75): hotkey + comma asks for the settings window on every
// system, and since r78 its Mac app's Settings... menu item; VideoInterrupt
// opens it
static volatile bool video_settings_ask = false;
void VideoAskSettings(void)
{
	if (!video_events_held)				// (open already)
		video_settings_ask = true;
}
#endif
#ifdef SHEEPSHAVER
// Window closed while Mac OS does not answer (0.1.27). The Power key alone does
// nothing then, and Ctrl+Esc, the old way out, is taken by some desktops
// (TDE's process table, the Start menu on Windows). The redraw thread sets
// video_quit_ask; the emulator's thread asks (VideoQuitAsk, from
// HandleInterrupt: it runs even when Mac OS takes no VBL).
volatile bool video_quit_ask = false;
// r74 (Cat_7, 21 Dec: with "Show this window at start" off, Windows and
// Linux had no way back to the settings window): hotkey + comma asks for
// it; the emulator's thread opens it (VideoSettingsWindow, as macOS's menu)
volatile bool video_settings_ask = false;
static uint64 close_last_us = 0;			// last close request (redraw thread)
static volatile uint64 vbl_last_us = 0;		// last Mac OS VBL
extern volatile bool prof_settings_open;		// sheepshaver_glue.cpp: macOS Settings window open
extern volatile bool prof_box_open;			// sheepshaver_glue.cpp: one of our message boxes open (0.1.47)
volatile uint64 video_settings_closed_us = 0;	// prefs_macosx.mm: when it closed (0.1.39)
static volatile uint32 input_wait_ticks = 0;	// age of a click or key Mac OS has not taken
static volatile bool close_asked = false;	// window closed: close_care() sees whether Mac OS can follow (r81)
static bool close_dialog = false;			// it cannot: a dialog waits for its button
#endif
static volatile bool full_refresh_pending = false;	// next comparison copies every box
// Screen at rest (0.1.57, with frame sync): comparing the whole Mac screen at
// each VBL costs the redraw thread as much as Mac OS itself at rest (lab, 1024
// x 768 in millions of colors: 3.5 % of a core). After 1 s without a change it
// is compared at every 3rd VBL, after 10 s at every 6th; at every VBL again for
// 0.5 s after any input (a menu opened by a click is never late) and from the
// first change on. Only a change nobody asked for (the menu bar clock, a
// blinking caret) can show 2 or 5 VBLs late. ShapeShiftShaver: setting
// "idlenaps" (with the naps of emul_op.cpp); Basilisk II: always.
static bool screen_rest = false;
// Boxes at rest (0.1.66): the same rule box by box, so that the parts of the
// screen that do not change (a black screen around an animation) are compared
// at every 3rd VBL after 1 s still, every 6th after 10 s, while the moving part
// is compared at every VBL. All boxes at every VBL for 0.5 s after any input.
static volatile uint32 vbl_ticks = 0;		// Mac OS VBLs seen by the redraw thread
static volatile bool compare_all_boxes = true;
static std::vector<uint32> box_changed, box_compared;	// VBL of the last change, of the last comparison
static volatile uint32 input_events = 0;	// SDL events handled (handle_events)
static bool refresh_changed = false;		// the last comparison found a change
uint32 video_compares_done = 0, video_compares_skipped = 0;	// for the profile
// Profile (0.1.66): the redraw thread's comparisons, and what goes to the display
uint64 video_compare_us = 0, video_compare_bytes = 0, video_boxes_compared = 0, video_boxes_rested = 0;
uint64 video_upload_us = 0, video_upload_bytes = 0, video_upload_rects = 0, video_uploads = 0;
volatile uint64 prof_present_us = 0;	// time spent showing them, on the emulator thread
// Pictures really shown by this computer, second by second (0.1.67, asked by
// the GaiaVoyage thread, whose probe counts those Mac OS draws): seconds
// with 1-5, 6-12, 13-20, 21-40, 41 or more of them, and the most in one
uint32 video_pic_secs[5] = { 0, 0, 0, 0, 0 }, video_pic_most = 0;
static uint32 pic_sec = 0, pic_now = 0;
char video_renderer_desc[200];		// profile header: renderer, GL chip, vsync (0.1.14)
char video_scale_desc[160];			// last way the Mac screen was scaled
char video_scale_full_desc[160];	// the same, last time in full screen (0.1.40)
char video_scaling_setting[160];	// "scaling" and older scaling lines, as read (0.1.40)
static int SDLCALL on_sdl_event_generated(void *userdata, SDL_Event * event);

// Host clipboard changed since clip_sdl.cpp last looked (Linux; other hosts
// have their own way to tell, and leave it alone). True at start. (0.1.58)
volatile bool clip_host_changed = true;

#ifdef __APPLE__
extern const char *EtherLanNotice(void);	// Unix/ether_unix.cpp (0.1.59)
#endif
static bool is_fullscreen(SDL_Window *);
static void mouse_keep(bool on);

// From sys_unix.cpp
extern void SysMountFirstFloppy(void);


/*
 *  SDL surface locking glue
 */

#ifdef ENABLE_VOSF
#define SDL_VIDEO_LOCK_VOSF_SURFACE(SURFACE) do {				\
	if (sdl_window && SDL_GetWindowFlags(sdl_window) & (SDL_WINDOW_FULLSCREEN))	\
		the_host_buffer = (uint8 *)(SURFACE)->pixels;			\
} while (0)
#else
#define SDL_VIDEO_LOCK_VOSF_SURFACE(SURFACE)
#endif

#define SDL_VIDEO_LOCK_SURFACE(SURFACE) do {	\
	if (SDL_MUSTLOCK(SURFACE)) {				\
		SDL_LockSurface(SURFACE);				\
		SDL_VIDEO_LOCK_VOSF_SURFACE(SURFACE);	\
	}											\
} while (0)

#define SDL_VIDEO_UNLOCK_SURFACE(SURFACE) do {	\
	if (SDL_MUSTLOCK(SURFACE))					\
		SDL_UnlockSurface(SURFACE);				\
} while (0)


/*
 *  Framebuffer allocation routines
 */

// The screen lives in one fixed area set up at start (vm_init_reserved): macOS,
// Apple silicon Linux, and SheepShaver on Windows (MEM_BULK: Mac memory is one
// block given out in order, so an old address cannot be taken again; 0.1.49)
#if defined(HAVE_MACH_VM) || defined(HAVE_MMAP_VM) && defined(__aarch64__) || defined(MEM_BULK) && defined(SHEEPSHAVER)
#define FRAMEBUFFER_RESERVED 1
#endif

static void *vm_acquire_framebuffer(uint32 size)
{
#ifdef FRAMEBUFFER_RESERVED
	return vm_acquire_reserved(size);
#else
	// Always the same address: room for the largest screen of the list, taken
	// once and kept. (r77: the first screen took its own size only, a larger
	// one was then mapped over whatever lay after it: the CPU's tables, and
	// its compiled code from about 19 MB on, a 4K screen)
	static void *fb = VM_MAP_FAILED;
	static uint32 room = 0;
	if (size > room) {
		room = size;
		for (size_t i = 0; i < VideoModes.size(); i++) {
			const VIDEO_MODE & mode = VideoModes[i];
			const uint32 most = ((uint32)VIDEO_MODE_Y + 17) * SDL_max((uint32)VIDEO_MODE_X, (uint32)VIDEO_MODE_ROW_BYTES);	// as init()
			if (most > room)
				room = most;
		}
		room = (room + 0xffff) & ~0xffff;
		fb = vm_acquire(room, VM_MAP_DEFAULT | VM_MAP_32BIT);
#if DIRECT_ADDRESSING && !defined(SHEEPSHAVER)
		// Basilisk II: no Mac address reaches what lies below the Mac's RAM, a
		// black window. That place stays taken, the next one is tried (r79)
		while (fb != VM_MAP_FAILED && (uint8 *)fb < RAMBaseHost)
			fb = vm_acquire(room, VM_MAP_DEFAULT | VM_MAP_32BIT);
#endif
		if (fb == VM_MAP_FAILED) {
			ErrorAlert("Not enough free memory for the screen.");
			QuitEmulator();
		}
	}
	return fb;
#endif
}

static inline int get_customized_color_depth(int default_depth)
{
	int display_color_depth = PrefsFindInt32("displaycolordepth");

	D(bug("Get displaycolordepth %d\n", display_color_depth));

	if(0 == display_color_depth)
		return default_depth;
	else{
		switch (display_color_depth) {
		case 8:
			return VIDEO_DEPTH_8BIT;
		case 15: case 16:
			return VIDEO_DEPTH_16BIT;
		case 24: case 32:
			return VIDEO_DEPTH_32BIT;
		default:
			return default_depth;
		}
	}
}

/*
 *  Windows message handler
 */

#ifdef WIN32
#include <dbt.h>
static WNDPROC sdl_window_proc = NULL;				// Window proc used by SDL
// r75 (issue 15): a disc put in while this window is in front: Windows asks
// the front window whether AutoPlay may act on it (the registered message
// "QueryCancelAutoPlay"; wParam = the drive, 0 = A:). For a CD or DVD drive,
// with the CD-ROM driver on, the answer is "leave it": the disc is Mac OS's.
// (A pure HFS disc made Explorer show "Insert disc", then an error about
// ejecting, the tray being locked for Mac OS; with AutoPlay off in Windows
// neither came.) Not in front, Windows asks nobody
static UINT autoplay_msg = 0;

extern void SysMediaArrived(void);
extern void SysMediaRemoved(void);
extern HWND GetMainWindowHandle(void);

static LRESULT CALLBACK windows_message_handler(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	switch (msg) {
	case WM_DEVICECHANGE:
		if (wParam == DBT_DEVICEREMOVECOMPLETE) {
			DEV_BROADCAST_HDR *p = (DEV_BROADCAST_HDR *)lParam;
			if (p->dbch_devicetype == DBT_DEVTYP_VOLUME)
				SysMediaRemoved();
		}
		else if (wParam == DBT_DEVICEARRIVAL) {
			DEV_BROADCAST_HDR *p = (DEV_BROADCAST_HDR *)lParam;
			if (p->dbch_devicetype == DBT_DEVTYP_VOLUME)
				SysMediaArrived();
		}
		return 0;

	default:
		if (autoplay_msg && msg == autoplay_msg) {
			const char root[4] = { (char)('A' + (wParam & 31)), ':', '\\', 0 };
			if (!PrefsFindBool("nocdrom") && GetDriveTypeA(root) == DRIVE_CDROM)
				return TRUE;
		}
		if (sdl_window_proc)
			return CallWindowProc(sdl_window_proc, hwnd, msg, wParam, lParam);
	}

	return DefWindowProc(hwnd, msg, wParam, lParam);
}
#endif


/*
 *  SheepShaver glue
 */

#ifdef SHEEPSHAVER
// Color depth modes type
typedef int video_depth;

// 1, 2, 4 and 8 bit depths use a color palette
static inline bool IsDirectMode(VIDEO_MODE const & mode)
{
	return IsDirectMode(mode.viAppleMode);
}

// Abstract base class representing one (possibly virtual) monitor
// ("monitor" = rectangular display with a contiguous frame buffer)
class monitor_desc {
public:
	monitor_desc(const vector<VIDEO_MODE> &available_modes, video_depth default_depth, uint32 default_id) {}
	virtual ~monitor_desc() {}

	// Get current Mac frame buffer base address
	uint32 get_mac_frame_base(void) const {return screen_base;}

	// Set Mac frame buffer base address (called from switch_to_mode())
	void set_mac_frame_base(uint32 base) {screen_base = base;}

	// Get current video mode
	const VIDEO_MODE &get_current_mode(void) const {return VModes[cur_mode];}

	// Called by the video driver to switch the video mode on this display
	// (must call set_mac_frame_base())
	virtual void switch_to_current_mode(void) = 0;

	// Called by the video driver to set the color palette (in indexed modes)
	virtual void set_palette(uint8 *pal, int num) = 0;
	
	// Called by the video driver to set the gamma table
	virtual void set_gamma(uint8 *gamma, int num) = 0;
};

// Vector of pointers to available monitor descriptions, filled by VideoInit()
static vector<monitor_desc *> VideoMonitors;

// Find Apple mode matching best specified dimensions
// The host screen's size, 1/2 and 1/3 get their IDs by role (APPLE_HOST_n),
// set before their modes are added; any other size not in Apple's list is
// the screen setting's (APPLE_CUSTOM)
static int host_size[3][2];
static int wide_size[4][2];		// APPLE_WIDE_624..870 (0.1.20)

static int find_apple_resolution(int xsize, int ysize)
{
	static const struct { int w, h, id; } apple_sizes[] = {
		{ 640, 480, APPLE_640x480 }, { 800, 600, APPLE_800x600 }, { 1024, 768, APPLE_1024x768 },
		{ 1152, 768, APPLE_1152x768 }, { 1152, 900, APPLE_1152x900 }, { 1280, 1024, APPLE_1280x1024 },
		{ 1600, 1200, APPLE_1600x1200 }, { 832, 624, APPLE_832x624 }, { 1152, 870, APPLE_1152x870 },
		{ 512, 342, APPLE_512x342 }, { 0, 0, 0 }
	};
	for (int i = 0; apple_sizes[i].w; i++)
		if (apple_sizes[i].w == xsize && apple_sizes[i].h == ysize)
			return apple_sizes[i].id;
	for (int i = 0; i < 3; i++)
		if (host_size[i][0] == xsize && host_size[i][1] == ysize)
			return APPLE_HOST_1 + i;
	for (int i = 0; i < 4; i++)
		if (wide_size[i][0] == xsize && wide_size[i][1] == ysize)
			return APPLE_WIDE_624 + i;
	return APPLE_CUSTOM;
}

// Display error alert
static void ErrorAlert(int error)
{
	ErrorAlert(GetString(error));
}
#endif

#ifdef SHEEPSHAVER
/*
 *  r76, Gestalt 'SSSw' (asked by UX fixer, classic-mac-tools): the picture of
 *  a window being dragged, shown by the host over the Mac's screen, so that
 *  Mac OS works only at the start and at the end of the drag. One picture at
 *  a time; nothing is written in the Mac's screen but by COPIE. The picture
 *  is mixed in at the moment the changed parts go to the texture (and to the
 *  screen mixed in light): scale and filter are the screen's own. The Mac's
 *  pointer is in its screen, so under the picture: it is drawn again over it,
 *  with the colours it had there at the start of the drag (r78). It is hidden
 *  while the picture is taken and while COPIE writes: else it stayed in the
 *  picture, and Mac OS put back what it had covered over the window's new
 *  place (Alex, 22 Dec: pale squares there). All of it runs on the emulator's
 *  thread (the routine as VideoVBL), like the display. Nothing runs unless
 *  a program calls the routine. Millions of colours only (there the Mac's
 *  pixels are the texture's): at other depths DEBUT refuses, the caller
 *  goes its usual way.
 */
extern bool idle_wait_us(uint32 max_us);				// timer_*.cpp
volatile uint32 prof_ovl_gestures, prof_ovl_watchdog;	// profile: drags led, pictures the watchdog removed
static struct {
	bool on;				// a picture is shown
	int n;					// its rectangles, where they were captured
	SDL_Rect r[32];
	SDL_Rect box;			// around them
	int dx, dy;				// shown this far from there
	SDL_Surface *img;		// the box's pixels (the host's format is the Mac's)
	SDL_Surface *mix;		// Mac screen + picture + pointer: what is shown meanwhile
	SDL_Rect last;			// where picture and pointer were drawn last
	int ldx, ldy, lmx, lmy;	// and with what offset and pointer place
	bool fresh;				// not drawn yet
	uint64 seen_us;			// the last call (watchdog: 2 s)
	uint32 end_vbl;			// FIN(ticks): removed at this VBL
	bool ending;
	uint8 cursor[68];		// Mac OS's pointer at the start (TheCrsr) and
	Uint32 cpix[256];		// how its screen showed it, colours too (r78)
	uint16 cgot[16];		// the points taken (the pointer can be partly off screen)
} ovl;

static inline SDL_Surface *shown_surface(void)
{
	return ovl.on ? ovl.mix : host_surface;
}

static void ovl_dirty(const SDL_Rect &r)
{
	SDL_LockMutex(sdl_update_video_mutex);
	SDL_UnionRect(&sdl_update_video_rect, &r, &sdl_update_video_rect);
	union_only = true;
	SDL_UnlockMutex(sdl_update_video_mutex);
}

// Take the picture away; the screen under it is shown again at the next VBL
static void ovl_remove(bool show)
{
	if (!ovl.on && !ovl.img)
		return;
	ovl.on = false;
	if (ovl.img) SDL_FreeSurface(ovl.img);
	if (ovl.mix) SDL_FreeSurface(ovl.mix);
	ovl.img = ovl.mix = NULL;
	if (show && guest_surface && sdl_update_video_mutex) {
		const SDL_Rect all = { 0, 0, guest_surface->w, guest_surface->h };
		ovl_dirty(all);
	}
}

// The Mac's pointer as Mac OS has it (low memory: Mouse, TheCrsr, CrsrVis)
static inline void ovl_pointer(int &x, int &y)
{
	x = (int16)ReadMacInt16(0x832) - (int16)ReadMacInt16(0x844 + 66);
	y = (int16)ReadMacInt16(0x830) - (int16)ReadMacInt16(0x844 + 64);
}

// Mac OS's own pointer put away, or shown again, by Mac OS (it counts both)
static void ovl_mac_pointer(bool show)
{
	M68kRegisters r;
	memset(&r, 0, sizeof(r));
	r.a[5] = ReadMacInt32(0x904);			// CurrentA5: QuickDraw's globals
	Execute68kTrap(show ? 0xa853 : 0xa852, &r);	// ShowCursor, HideCursor
}

// The pointer's points as the Mac's screen shows them now
static void ovl_take_pointer(void)
{
	int mx, my;
	ovl_pointer(mx, my);
	Mac2Host_memcpy(ovl.cursor, 0x844, sizeof(ovl.cursor));
	memset(ovl.cgot, 0, sizeof(ovl.cgot));
	if (ReadMacInt8(0x8cc) == 0)			// CrsrVis: none in the screen
		return;
	for (int j = 0; j < 16; j++)
		for (int i = 0; i < 16; i++) {
			const int x = mx + i, y = my + j;
			if (x < 0 || y < 0 || x >= guest_surface->w || y >= guest_surface->h)
				continue;
			memcpy(&ovl.cpix[j * 16 + i], the_buffer + y * guest_surface->pitch + x * 4, 4);
			ovl.cgot[j] |= 0x8000 >> i;
		}
}

// With the pointer put away: did those points show it? It may just have moved
// without being drawn yet: then its black and white form serves, as before
static void ovl_check_pointer(int mx, int my)
{
	bool shown = false, other = false;
	for (int j = 0; j < 16; j++) {
		const uint32 form = ReadMacInt16(0x844 + 2 * j) | ReadMacInt16(0x844 + 32 + 2 * j);
		for (int i = 0; i < 16; i++)
			if (ovl.cgot[j] & (0x8000 >> i)) {
				const bool changed = memcmp(&ovl.cpix[j * 16 + i], the_buffer + (my + j) * guest_surface->pitch + (mx + i) * 4, 4) != 0;
				if (form & (0x8000 >> i))
					shown |= changed;
				else
					other |= changed;
			}
	}
	if (!shown || other)
		memset(ovl.cgot, 0, sizeof(ovl.cgot));
}

// Where the picture and the pointer are now
static SDL_Rect ovl_place(int mx, int my)
{
	const SDL_Rect screen = { 0, 0, ovl.mix->w, ovl.mix->h };
	SDL_Rect p = { ovl.box.x + ovl.dx, ovl.box.y + ovl.dy, ovl.box.w, ovl.box.h }, c = { mx, my, 16, 16 }, u;
	SDL_UnionRect(&p, &c, &u);
	SDL_IntersectRect(&u, &screen, &u);
	return u;
}

// Before the changed parts are shown: has the picture or the pointer moved?
// Then its old and new places are shown again too (called under the lock)
static void ovl_before_update(void)
{
	int mx, my;
	ovl_pointer(mx, my);
	if (!ovl.fresh && ovl.dx == ovl.ldx && ovl.dy == ovl.ldy && mx == ovl.lmx && my == ovl.lmy)
		return;
	const SDL_Rect now = ovl_place(mx, my);
	SDL_UnionRect(&sdl_update_video_rect, &ovl.last, &sdl_update_video_rect);
	SDL_UnionRect(&sdl_update_video_rect, &now, &sdl_update_video_rect);
	union_only = true;
	ovl.last = now;
	ovl.ldx = ovl.dx; ovl.ldy = ovl.dy; ovl.lmx = mx; ovl.lmy = my;
	ovl.fresh = false;
}

// One changed rectangle: Mac screen, then the picture, then the pointer
static void ovl_mix(const SDL_Rect &u)
{
	for (int y = u.y; y < u.y + u.h; y++)
		memcpy((uint8 *)ovl.mix->pixels + y * ovl.mix->pitch + u.x * 4,
			   (uint8 *)host_surface->pixels + y * host_surface->pitch + u.x * 4, u.w * 4);
	for (int i = 0; i < ovl.n; i++) {
		const SDL_Rect to = { ovl.r[i].x + ovl.dx, ovl.r[i].y + ovl.dy, ovl.r[i].w, ovl.r[i].h };
		SDL_Rect c;
		if (!SDL_IntersectRect(&to, &u, &c))
			continue;
		for (int y = c.y; y < c.y + c.h; y++)
			memcpy((uint8 *)ovl.mix->pixels + y * ovl.mix->pitch + c.x * 4,
				   (uint8 *)ovl.img->pixels + (y - ovl.dy - ovl.box.y) * ovl.img->pitch + (c.x - ovl.dx - ovl.box.x) * 4, c.w * 4);
	}
	if (ReadMacInt8(0x8cc) == 0)			// CrsrVis: Mac OS shows none
		return;
	const Uint32 black = SDL_MapRGBA(ovl.mix->format, 0, 0, 0, 255), white = SDL_MapRGBA(ovl.mix->format, 255, 255, 255, 255);
	const bool same = !memcmp(Mac2HostAddr(0x844), ovl.cursor, sizeof(ovl.cursor));	// not changed since the start
	for (int j = 0; j < 16; j++) {
		const int y = ovl.lmy + j;
		if (y < u.y || y >= u.y + u.h)
			continue;
		const uint32 data = ReadMacInt16(0x844 + 2 * j), mask = ReadMacInt16(0x844 + 32 + 2 * j);
		Uint32 *row = (Uint32 *)((uint8 *)ovl.mix->pixels + y * ovl.mix->pitch);
		for (int i = 0; i < 16; i++) {
			const int x = ovl.lmx + i;
			if (x < u.x || x >= u.x + u.w)
				continue;
			const bool d = (data >> (15 - i)) & 1, m = (mask >> (15 - i)) & 1;
			if (m)
				row[x] = same && (ovl.cgot[j] & (0x8000 >> i)) ? ovl.cpix[j * 16 + i] : d ? black : white;
			else if (d)
				row[x] ^= black ^ white;	// outside the mask: the pixel under it, inverted
		}
	}
}

// n rectangles (32 at most) at a Mac address: top, left, bottom, right, 16
// bits each
static bool ovl_read_rects(uint32 n, uint32 addr, SDL_Rect *out)
{
	if (n < 1 || n > 32 || addr < RAMBase || addr - RAMBase > RAMSize - 8 * 32)
		return false;
	for (uint32 i = 0; i < n; i++, addr += 8) {
		out[i].y = (int16)ReadMacInt16(addr);
		out[i].x = (int16)ReadMacInt16(addr + 2);
		out[i].h = (int16)ReadMacInt16(addr + 4) - out[i].y;
		out[i].w = (int16)ReadMacInt16(addr + 6) - out[i].x;
	}
	return true;
}

// The same, each inside "in": false if one is not
static bool ovl_rects(uint32 n, uint32 addr, const SDL_Rect &in, SDL_Rect *out)
{
	if (!ovl_read_rects(n, addr, out))
		return false;
	for (uint32 i = 0; i < n; i++)
		if (out[i].x < in.x || out[i].y < in.y || out[i].w <= 0 || out[i].h <= 0
			|| out[i].x + out[i].w > in.x + in.w || out[i].y + out[i].h > in.y + in.h)
			return false;
	return true;
}

#include "mac_show.h"					// version 2 (r80)

// Each VBL: the watchdog and FIN's delay
static inline void ovl_vbl(void)
{
	if (!ovl.on && !show_on)
		return;
	const bool late = GetTicks_usec() - ovl.seen_us > 2000000;
	if (late)
		prof_ovl_watchdog++;
	if (late || (ovl.ending && (int32)(vbl_ticks - ovl.end_vbl) >= 0)) {
		ovl_remove(true);
		show_end(true);
	}
}

// The routine behind Gestalt 'SSSw': long f(long op, long a, long b, long c, long d)
int32 VideoOverlayOp(uint32 op, uint32 a, uint32 b, uint32 c, uint32 d)
{
	enum { VERSION, DEBUT, BOUGE, COPIE, FIN, ATTEND, PHOTO, OUBLIE, MONTRE, IMAGE };
	if (ovl.on || show_on)
		ovl.seen_us = GetTicks_usec();
	switch (op) {
	case VERSION:
		return 2;
	case PHOTO:								// version 2 (r80): number, frame, rectangles of it to read (0: all of it), theirs
		return show_photograph(a, b, c, d);
	case IMAGE:								// number, pixels, bytes a row, frame (its size)
		return show_image(a, b, c, d);
	case MONTRE:							// sheets, their address, black 0 to 100, how many are under it
		return show_show(a, b, c, d);
	case OUBLIE:							// number; 0: all
		for (int i = 0; i < SHOW_KEPT; i++)
			if (show_photos[i].id && (a == 0 || show_photos[i].id == a))
				show_forget(show_photos[i]);
		return 0;
	case DEBUT: {
		ovl_remove(true);
		show_end(true);
		if (!guest_surface || !host_surface || !sdl_update_video_mutex
			|| host_surface != guest_surface || guest_surface->pixels != the_buffer
			|| guest_surface->format->BytesPerPixel != 4)
			return -2;						// no screen, or not Millions of colours
		const SDL_Rect screen = { 0, 0, guest_surface->w, guest_surface->h };
		if (!ovl_rects(a, b, screen, ovl.r))
			return -3;
		ovl.n = (int)a;
		ovl.box = ovl.r[0];
		for (int i = 1; i < ovl.n; i++)
			SDL_UnionRect(&ovl.box, &ovl.r[i], &ovl.box);
		const SDL_PixelFormat *f = host_surface->format;
		ovl.img = SDL_CreateRGBSurface(0, ovl.box.w, ovl.box.h, 32, f->Rmask, f->Gmask, f->Bmask, f->Amask);
		ovl.mix = SDL_CreateRGBSurface(0, screen.w, screen.h, 32, f->Rmask, f->Gmask, f->Bmask, f->Amask);
		if (!ovl.img || !ovl.mix) {
			ovl_remove(false);
			return -4;
		}
		int mx, my;
		ovl_pointer(mx, my);
		// UX fixer d10 puts the pointer away before it calls (r79; Alex, 23
		// Dec: black again): shown for a moment, its colours are seen; then
		// away again, as the caller left it
		const bool away = ReadMacInt8(0x8cc) == 0;
		if (away)
			ovl_mac_pointer(true);
		ovl_take_pointer();
		ovl_mac_pointer(false);
		ovl_check_pointer(mx, my);
		for (int y = 0; y < ovl.box.h; y++)	// the Mac's pixels as they are now
			memcpy((uint8 *)ovl.img->pixels + y * ovl.img->pitch,
				   the_buffer + (ovl.box.y + y) * guest_surface->pitch + ovl.box.x * 4, ovl.box.w * 4);
		if (!away)
			ovl_mac_pointer(true);
		ovl.dx = ovl.dy = 0;
		ovl.last.x = ovl.last.y = ovl.last.w = ovl.last.h = 0;
		ovl.fresh = true;
		ovl.ending = false;
		ovl.seen_us = GetTicks_usec();
		ovl.on = true;
		ovl_dirty(screen);					// the whole mix is made at the first update
		prof_ovl_gestures++;
		return 0;
	}
	case BOUGE:
		if (!ovl.on)
			return -1;
		if (ovl.dx != (int32)a || ovl.dy != (int32)b) {
			ovl.dx = (int32)a;
			ovl.dy = (int32)b;
			if (ovl.dx < -32768 || ovl.dx > 32767 || ovl.dy < -32768 || ovl.dy > 32767)
				ovl.dx = ovl.dy = 32767;	// out of sight
			ovl_dirty(ovl.last);			// an update, Mac screen changed or not
		}
		return 0;
	case COPIE: {
		if (!ovl.on)
			return -1;
		SDL_Rect q[32];
		const int dx = (int32)a, dy = (int32)b;
		if (dx < -32768 || dx > 32767 || dy < -32768 || dy > 32767 || !ovl_rects(c, d, ovl.box, q))
			return -3;
		const SDL_Rect screen = { 0, 0, guest_surface->w, guest_surface->h };
		ovl_mac_pointer(false);
		for (uint32 i = 0; i < c; i++) {
			const SDL_Rect to = { q[i].x + dx, q[i].y + dy, q[i].w, q[i].h };
			SDL_Rect k;
			if (!SDL_IntersectRect(&to, &screen, &k))
				continue;
			for (int y = k.y; y < k.y + k.h; y++) {
				const int sx = k.x - dx - ovl.box.x, sy = y - dy - ovl.box.y;
				memcpy(the_buffer + y * guest_surface->pitch + k.x * 4,
					   (const uint8 *)ovl.img->pixels + sy * ovl.img->pitch + sx * 4, k.w * 4);
			}
		}
		ovl_mac_pointer(true);
		return 0;
	}
	case FIN:
		if (a == 0) {
			ovl_remove(true);
			show_end(true);
		} else if (ovl.on || show_on) {
			ovl.ending = true;
			ovl.end_vbl = vbl_ticks + (a > 60 ? 60 : a);
		}
		return 0;
	case ATTEND:							// rest until the next interrupt (a tick at most)
		if (PrefsFindBool("idlewait"))
			idle_wait_us(17000);
		return 0;
	}
	return -1;
}
#else
static inline SDL_Surface *shown_surface(void) { return host_surface; }
#endif


/*
 *  monitor_desc subclass for SDL display
 */

class SDL_monitor_desc : public monitor_desc {
public:
	SDL_monitor_desc(const vector<VIDEO_MODE> &available_modes, video_depth default_depth, uint32 default_id) : monitor_desc(available_modes, default_depth, default_id) {}
	~SDL_monitor_desc() {}

	virtual void switch_to_current_mode(void);
	virtual void set_palette(uint8 *pal, int num);
	virtual void set_gamma(uint8 *gamma, int num);

	bool video_open(void);
	void video_close(void);
};


/*
 *  Utility functions
 */

#ifdef SHEEPSHAVER
// Find palette size for given color depth
static int palette_size(int mode)
{
	switch (mode) {
	case VIDEO_DEPTH_1BIT: return 2;
	case VIDEO_DEPTH_2BIT: return 4;
	case VIDEO_DEPTH_4BIT: return 16;
	case VIDEO_DEPTH_8BIT: return 256;
	case VIDEO_DEPTH_16BIT: return 32;
	case VIDEO_DEPTH_32BIT: return 256;
	default: return 0;
	}
}
#endif

// Map video_mode depth ID to numerical depth value
static int mac_depth_of_video_depth(int video_depth)
{
	int depth = -1;
	switch (video_depth) {
	case VIDEO_DEPTH_1BIT:
		depth = 1;
		break;
	case VIDEO_DEPTH_2BIT:
		depth = 2;
		break;
	case VIDEO_DEPTH_4BIT:
		depth = 4;
		break;
	case VIDEO_DEPTH_8BIT:
		depth = 8;
		break;
	case VIDEO_DEPTH_16BIT:
		depth = 16;
		break;
	case VIDEO_DEPTH_32BIT:
		depth = 32;
		break;
	default:
		abort();
	}
	return depth;
}

// Map video_mode depth ID to SDL screen depth
static int sdl_depth_of_video_depth(int video_depth)
{
	return (video_depth <= VIDEO_DEPTH_8BIT) ? 8 : mac_depth_of_video_depth(video_depth);
}

// Get screen dimensions, in the units of the host's windows (r80: Windows'
// desktop at 125 % or more gives its mode in smaller ones: sizes too large)
static void sdl_display_dimensions(int &width, int &height)
{
	SDL_Rect b;
	const int display_index = 0;	// TODO: try supporting multiple displays
	if (SDL_GetDisplayBounds(display_index, &b) != 0) {
		// TODO: report a warning, here?
		width = height = 0;
		return;
	}
	width = b.w;
	height = b.h;
}

static inline int sdl_display_width(void)
{
	int width, height;
	sdl_display_dimensions(width, height);
	return width;
}

static inline int sdl_display_height(void)
{
	int width, height;
	sdl_display_dimensions(width, height);
	return height;
}

// Check whether specified mode is available
static bool has_mode(int type, int width, int height, int depth)
{
	// Filter out out-of-bounds resolutions
	if (width > sdl_display_width() || height > sdl_display_height())
		return false;

	// Whatever size it is, beyond what we've checked, we'll scale to/from as appropriate.
	return true;
}

// Add mode to list of supported modes
static void add_mode(int type, int width, int height, int resolution_id, int bytes_per_row, int depth)
{
	// Filter out unsupported modes
	if (!has_mode(type, width, height, depth))
		return;

	// Fill in VideoMode entry
	VIDEO_MODE mode;
#ifdef SHEEPSHAVER
	resolution_id = find_apple_resolution(width, height);
	mode.viType = type;
#endif
	VIDEO_MODE_X = width;
	VIDEO_MODE_Y = height;
	VIDEO_MODE_RESOLUTION = resolution_id;
	VIDEO_MODE_ROW_BYTES = bytes_per_row;
	VIDEO_MODE_DEPTH = (video_depth)depth;
	VideoModes.push_back(mode);
}

// Set Mac frame layout and base address (uses the_buffer/MacFrameBaseMac)
static void set_mac_frame_buffer(SDL_monitor_desc &monitor, int depth, bool native_byte_order)
{
#if !REAL_ADDRESSING && !DIRECT_ADDRESSING
	int layout = FLAYOUT_DIRECT;
	if (depth == VIDEO_DEPTH_16BIT)
		layout = (screen_depth == 15) ? FLAYOUT_HOST_555 : FLAYOUT_HOST_565;
	else if (depth == VIDEO_DEPTH_32BIT)
		layout = (screen_depth == 24) ? FLAYOUT_HOST_888 : FLAYOUT_DIRECT;
	if (native_byte_order)
		MacFrameLayout = layout;
	else
		MacFrameLayout = FLAYOUT_DIRECT;
	monitor.set_mac_frame_base(MacFrameBaseMac);

	// Set variables used by UAE memory banking
	const VIDEO_MODE &mode = monitor.get_current_mode();
	MacFrameBaseHost = the_buffer;
	MacFrameSize = VIDEO_MODE_ROW_BYTES * VIDEO_MODE_Y;
	InitFrameBufferMapping();
#else
	monitor.set_mac_frame_base(Host2MacAddr(the_buffer));
#endif
	D(bug("monitor.mac_frame_base = %08x\n", monitor.get_mac_frame_base()));
}

// Set window name and class
static std::string title_status;		// files dropped on the window being copied (0.1.52)
static void host_drop_show(void);

static void set_window_name() {
	if (!sdl_window) return;
	const char *title = PrefsFindString("title");
	std::string s = GetString(STR_WINDOW_TITLE);	// with the version (SheepShaver)
	if (title && *title)
		s = std::string(title) + " (" + s + ")";
#ifdef SHEEPSHAVER
	if (DREmulatorReady)		// a reminder: the DR is experimental, on Intel above all (0.1.38)
		s += " - 68k DR on";
#endif
	if (mouse_grabbed)
#ifdef __APPLE__
		s += " (mouse captured, Control-Option-G lets it go)";
#else
		s += " (mouse captured, Ctrl+Alt+G lets it go)";
#endif
	if (!title_status.empty())		// first (0.1.60): what a cut title keeps
		s = title_status + " - " + s;
	SDL_SetWindowTitle(sdl_window, s.c_str());
}

/*
 *  The window's title bar kept inside the screen's usable area (0.1.60).
 *  SDL centres a new window on the whole screen by its inside size: a Mac
 *  screen as tall as the host's (1024x768 on a 1366x768 laptop, issues 5
 *  and 7) had its title bar above the top, out of reach. Now centred in the
 *  usable area (no taskbar, Dock or menu bar), frame included; a window
 *  taller or wider than it starts at its top or left edge.
 *  centred false (r89): it stays where the user has it, moved only as far as
 *  a new size needs to be all in that area.
 */
static void place_window(bool centred = true)
{
#if SDL_VERSION_ATLEAST(2, 0, 5)
	if (!sdl_window || (SDL_GetWindowFlags(sdl_window) & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED)))
		return;
	int top = 0, left = 0, bottom = 0, right = 0;
#ifdef __APPLE__				// SDL 2 does not say there; the frame is a title bar, no more (r80)
	ScreenRoom r;
	if (!screen_room_ask(NULL, r))
		return;
	top = r.fh;
#else
	if (SDL_GetWindowBordersSize(sdl_window, &top, &left, &bottom, &right) != 0)
		return;					// frame not known (no window manager): as SDL put it
#endif
	const int d = SDL_GetWindowDisplayIndex(sdl_window);
	SDL_Rect u;
	if (d < 0 || SDL_GetDisplayUsableBounds(d, &u) != 0 || u.w <= 0 || u.h <= 0)
		return;
	int w, h;
	SDL_GetWindowSize(sdl_window, &w, &h);
	const int fw = w + left + right, fh = h + top + bottom;
	int x = u.x + (fw < u.w ? (u.w - fw) / 2 : 0) + left;
	int y = u.y + (fh < u.h ? (u.h - fh) / 2 : 0) + top;
	if (!centred) {
		int hx, hy;
		SDL_GetWindowPosition(sdl_window, &hx, &hy);
		if (fw < u.w) x = std::max(u.x + left, std::min(hx, u.x + u.w - w - right));
		if (fh < u.h) y = std::max(u.y + top, std::min(hy, u.y + u.h - h - bottom));
		if (x == hx && y == hy)
			return;
	}
	SDL_SetWindowPosition(sdl_window, x, y);
#endif
}

// Migrate preferences items (XXX to be handled in MigratePrefs())
static void migrate_screen_prefs(void)
{
#ifdef SHEEPSHAVER
	// Look-up priorities are: "screen", "screenmodes", "windowmodes".
	if (PrefsFindString("screen"))
		return;

	uint32 window_modes = PrefsFindInt32("windowmodes");
	uint32 screen_modes = PrefsFindInt32("screenmodes");
	int width = 0, height = 0;
	if (screen_modes) {
		static const struct {
			int id;
			int width;
			int height;
		}
		modes[] = {
			{  1,	 640,	 480 },
			{  2,	 800,	 600 },
			{  4,	1024,	 768 },
			{ 64,	1152,	 768 },
			{  8,	1152,	 900 },
			{ 16,	1280,	1024 },
			{ 32,	1600,	1200 },
			{ 0, }
		};
		for (int i = 0; modes[i].id != 0; i++) {
			if (screen_modes & modes[i].id) {
				if (width < modes[i].width && height < modes[i].height) {
					width = modes[i].width;
					height = modes[i].height;
				}
			}
		}
	} else {
		if (window_modes & 1)
			width = 640, height = 480;
		if (window_modes & 2)
			width = 800, height = 600;
	}
	if (width && height) {
		char str[32];
		snprintf(str, sizeof(str), "%s/%d/%d", screen_modes ? "dga" : "win", width, height);
		PrefsReplaceString("screen", str);
	}
#endif
}


/*
 *  Display "driver" classes
 */

class driver_base {
public:
	driver_base(SDL_monitor_desc &m);
	~driver_base();

	void init(); // One-time init
	void set_video_mode(int flags, int pitch);
	void adapt_to_video_mode();

	void update_palette(void);
	void toggle_mouse_grab(void);
	void mouse_moved(int x, int y) { ADBMouseMoved(x, y); }

	void disable_mouse_accel(void);
	void restore_mouse_accel(void);

	void grab_mouse(void);
	void ungrab_mouse(void);

public:
	SDL_monitor_desc &monitor; // Associated video monitor
	const VIDEO_MODE &mode;    // Video mode handled by the driver

	bool init_ok;	// Initialization succeeded (we can't use exceptions because of -fomit-frame-pointer)
	SDL_Surface *s;	// The surface we draw into
};

#ifdef ENABLE_VOSF
static void update_display_window_vosf(driver_base *drv);
#endif
static void update_display_static(driver_base *drv);

static driver_base *drv = NULL;	// Pointer to currently used driver object

#ifdef ENABLE_VOSF
# include "video_vosf.h"
#endif

driver_base::driver_base(SDL_monitor_desc &m)
	: monitor(m), mode(m.get_current_mode()), init_ok(false), s(NULL)
{
	the_buffer = NULL;
	the_buffer_copy = NULL;
}

// Scaling the Mac screen to the window or full screen (0.1.12, 0.1.40). Mac
// pixels stay square; the picture is centered (SDL's logical size, which also
// maps the mouse). Alex's rule (10 Dec):
// - Whole multiples (the screen is k times the Mac screen in width or in
//   height, the other side smaller): whole pixels, every Mac pixel a k x k
//   block, whatever the setting (960x540 on a 1080p screen: 2x2).
// - Other sizes: setting "scaling".
//   sharp (default): the Mac screen is first enlarged k times with whole
//     pixels into a texture, k = the next whole number above the scale, then
//     shrunk smoothly onto the screen: every Mac pixel keeps its color, only
//     the screen pixel where two Mac pixels meet mixes them: even and crisp.
//     One extra texture pass: free on any GPU.
//   smooth: one smooth (linear) step, softer (games, pictures).
// - Mac screen larger than the display, software renderer (Windows by
//   default) or no render targets: smooth.
// Never nearest at other sizes (uneven pixel widths): the older
// scale_nearest line is ignored. scale_integer (settings file only) still
// keeps whole steps with black borders.
static SDL_Texture *sharp_texture = NULL;		// Mac screen x k (render target)
static bool sharp_ok;							// GPU renderer with render targets
static int sharp_max_w, sharp_max_h;			// largest texture the renderer takes
static bool scale_integer_pref;
static int scaling_mode;						// 0 sharp, 1 smooth
static int linear_works = -1;					// smooth filter checked at start: 1 yes, 0 no, -1 unknown

// 0.1.41: other sizes mixed in light by the processor (scale_linear.h), so
// thin bright lines keep their brightness; drawn 1:1 on the display. Only
// the part of the Mac screen that changed is done again. Setting
// scalinglight (default true; false = the GPU's mixing, as in 0.1.40).
// Above ~4 million screen pixels the GPU does it (cost of a full update)
#include "scale_linear.h"
static SDL_Texture *light_texture = NULL;		// the display's part showing the Mac screen
static lin_scale::axis light_ax, light_ay;
static SDL_Rect light_dirty = {0, 0, 0, 0};	// Mac screen changed since the last mixing
static bool light_pref = true;
static const int LIGHT_MAX_PIXELS = 4200000;	// 2560x1600 = 4.1 M

// 0.1.53: a big update is split in bands of rows over helper threads (Mac
// Pro 2013: ~9 ms per 1440x1080 picture on the emulator's own thread, so
// Lunatic Fringe got every other VBL: 30 pictures/s). Rows are independent:
// the same pixels as one thread. Up to 3 helpers (the processor count - 1).
enum { LIGHT_HELPERS_MAX = 3 };
static const long LIGHT_SPLIT_PIXELS = 120000;	// below: one thread (wake-up cost)
static int light_helpers = -1;					// -1: not started yet
static SDL_Thread *light_thread[LIGHT_HELPERS_MAX];
static SDL_sem *light_go[LIGHT_HELPERS_MAX], *light_done;
static bool light_quit;						// read after light_go: ordered by it
static struct {
	const uint8 *src; int spitch, ox0, ox1, oy0; uint8 *dst; int dpitch;
	int y[LIGHT_HELPERS_MAX + 2];				// band k = rows [y[k], y[k+1])
} light_job;

static int light_helper_func(void *arg)
{
	const int i = (int)(intptr_t)arg;
	for (;;) {
		SDL_SemWait(light_go[i]);
		if (light_quit)
			break;
		const int y0 = light_job.y[i + 1], y1 = light_job.y[i + 2];
		lin_scale::scale_rect(light_job.src, light_job.spitch, light_ax, light_ay, light_job.ox0, light_job.ox1,
							  y0, y1, light_job.dst + (y0 - light_job.oy0) * light_job.dpitch, light_job.dpitch);
		SDL_SemPost(light_done);
	}
	return 0;
}

static void light_helpers_start(void)
{
	light_helpers = 0;
	int n = SDL_GetCPUCount() - 1;
	if (n > LIGHT_HELPERS_MAX)
		n = LIGHT_HELPERS_MAX;
	if (n <= 0 || !(light_done = SDL_CreateSemaphore(0)))
		return;
	for (int i = 0; i < n; i++) {
		if (!(light_go[i] = SDL_CreateSemaphore(0)))
			break;
		if (!(light_thread[i] = SDL_CreateThread(light_helper_func, "light", (void *)(intptr_t)i))) {
			SDL_DestroySemaphore(light_go[i]);
			break;
		}
		light_helpers++;
	}
}

static void light_helpers_stop(void)
{
	if (light_helpers > 0) {
		light_quit = true;
		for (int i = 0; i < light_helpers; i++)
			SDL_SemPost(light_go[i]);
		for (int i = 0; i < light_helpers; i++) {
			SDL_WaitThread(light_thread[i], NULL);
			SDL_DestroySemaphore(light_go[i]);
		}
		light_quit = false;
	}
	if (light_done) {
		SDL_DestroySemaphore(light_done);
		light_done = NULL;
	}
	light_helpers = -1;
}

// Screen rows [oy0, oy1) mixed: in bands when big enough and helpers exist
static void light_scale(const uint8 *src, int spitch, int ox0, int ox1, int oy0, int oy1, uint8 *dst, int dpitch)
{
	if (light_helpers < 0)
		light_helpers_start();
	int bands = light_helpers + 1;
	if (bands > (oy1 - oy0) / 8)
		bands = (oy1 - oy0) / 8;
	if (bands < 2 || (long)(ox1 - ox0) * (oy1 - oy0) < LIGHT_SPLIT_PIXELS) {
		lin_scale::scale_rect(src, spitch, light_ax, light_ay, ox0, ox1, oy0, oy1, dst, dpitch);
		return;
	}
	light_job.src = src; light_job.spitch = spitch;
	light_job.ox0 = ox0; light_job.ox1 = ox1; light_job.oy0 = oy0;
	light_job.dst = dst; light_job.dpitch = dpitch;
	for (int k = 0; k <= bands; k++)
		light_job.y[k] = oy0 + (int)((long)(oy1 - oy0) * k / bands);
	for (int i = 0; i < bands - 1; i++)
		SDL_SemPost(light_go[i]);
	lin_scale::scale_rect(src, spitch, light_ax, light_ay, ox0, ox1, oy0, light_job.y[1], dst, dpitch);
	for (int i = 0; i < bands - 1; i++)
		SDL_SemWait(light_done);
}

static void free_sharp_texture()
{
	if (sharp_texture) {
		SDL_DestroyTexture(sharp_texture);
		sharp_texture = NULL;
	}
	if (light_texture) {
		SDL_DestroyTexture(light_texture);
		light_texture = NULL;
	}
}

// The display's rectangle for the Mac screen, as SDL's logical size sets it
// (SDL 2.26 UpdateLogicalSize, letterbox; same float steps)
static void logical_viewport(int w, int h, int ow, int oh, int &vw, int &vh, float &scale)
{
	const float want = (float)w / h, real = (float)ow / oh;
	if (SDL_fabs(want - real) < 0.0001) {
		scale = (float)ow / w; vw = ow; vh = oh;
	} else if (want > real) {
		scale = (float)ow / w; vw = ow; vh = (int)SDL_floor(h * scale);
	} else {
		scale = (float)oh / h; vh = oh; vw = (int)SDL_floor(w * scale);
	}
}

// Mac screen mixed in light into light_texture (vw x vh), the changed part
// only (all of it after a new size); false: not possible, use the GPU
static bool light_update(int w, int h, int vw, int vh)
{
#if SDL_BYTEORDER != SDL_LIL_ENDIAN
	return false;					// byte order of the textures assumed below
#endif
	Uint32 fmt = 0;						// x R G B in memory (SheepShaver; not Basilisk II's VOSF)
	const SDL_Surface *const shown = shown_surface();	// (the Mac screen, or it with the dragged picture: r76)
	if (!shown || !shown->pixels || shown->format->BytesPerPixel != 4
		|| shown->w != w || shown->h != h
		|| SDL_QueryTexture(sdl_texture, &fmt, NULL, NULL, NULL) != 0 || fmt != SDL_PIXELFORMAT_BGRA8888)
		return false;
	lin_scale::init_tables();
	bool full = false;
	int tw = 0, th = 0;
	if (light_texture)
		SDL_QueryTexture(light_texture, NULL, NULL, &tw, &th);
	if (!light_texture || tw != vw || th != vh) {
		if (light_texture)
			SDL_DestroyTexture(light_texture);
		light_texture = SDL_CreateTexture(sdl_renderer, SDL_PIXELFORMAT_BGRA8888, SDL_TEXTUREACCESS_STREAMING, vw, vh);
		if (!light_texture)
			return false;
		SDL_SetTextureBlendMode(light_texture, SDL_BLENDMODE_NONE);
		SDL_SetTextureScaleMode(light_texture, SDL_ScaleModeNearest);
		full = true;
	}
	if (light_ax.n_src != w || light_ax.n_out != vw || light_ax.mode != scaling_mode
		|| light_ay.n_src != h || light_ay.n_out != vh || light_ay.mode != scaling_mode) {
		if (!light_ax.build(w, vw, scaling_mode) || !light_ay.build(h, vh, scaling_mode))
			return false;
		full = true;
	}
	SDL_Rect d = light_dirty;
	if (full) {
		d.x = 0; d.y = 0; d.w = w; d.h = h;
	}
	light_dirty.x = light_dirty.y = light_dirty.w = light_dirty.h = 0;
	if (d.x < 0) { d.w += d.x; d.x = 0; }
	if (d.y < 0) { d.h += d.y; d.y = 0; }
	if (d.x + d.w > w) d.w = w - d.x;
	if (d.y + d.h > h) d.h = h - d.y;
	if (d.w <= 0 || d.h <= 0)
		return true;					// nothing changed: the texture is right
	const int ox0 = light_ax.lo[d.x], ox1 = light_ax.hi[d.x + d.w];
	const int oy0 = light_ay.lo[d.y], oy1 = light_ay.hi[d.y + d.h];
	if (ox1 <= ox0 || oy1 <= oy0)
		return true;
	SDL_Rect o = { ox0, oy0, ox1 - ox0, oy1 - oy0 };
	uint8 *dst;
	int dpitch;
	if (SDL_LockTexture(light_texture, &o, (void **)&dst, &dpitch) != 0)
		return false;
	light_scale((const uint8 *)shown->pixels, shown->pitch, ox0, ox1, oy0, oy1, dst, dpitch);
	SDL_UnlockTexture(light_texture);
	return true;
}

// Renderer, and for OpenGL the chip that draws (llvmpipe = the processor
// draws: no GPU), for the profile header and the sharp-scaling choice
static bool renderer_is_software_gl;
static void describe_renderer(const SDL_RendererInfo &info)
{
	char gl[120] = "";
	renderer_is_software_gl = false;
	if (info.name && !strncmp(info.name, "opengl", 6)) {
		typedef const unsigned char *(*gl_get_string_t)(unsigned int);
		gl_get_string_t gs = (gl_get_string_t)SDL_GL_GetProcAddress("glGetString");
		const char *r = gs ? (const char *)gs(0x1F01) : NULL;	// GL_RENDERER
		if (r) {
			snprintf(gl, sizeof(gl), " (%s)", r);
			renderer_is_software_gl = strstr(r, "llvmpipe") || strstr(r, "softpipe")
				|| strstr(r, "Software") || strstr(r, "SWR");
		}
	}
	const char *drv = SDL_GetCurrentVideoDriver();
	snprintf(video_renderer_desc, sizeof(video_renderer_desc), "%s%s, %s, vsync %s, video driver %s",
			 info.name ? info.name : "?", gl,
			 (info.flags & SDL_RENDERER_SOFTWARE) || renderer_is_software_gl ? "drawn by the processor (no GPU)" : "GPU",
			 info.flags & SDL_RENDERER_PRESENTVSYNC ? "on" : "off", drv ? drv : "?");
	printf("Screen: %s\n", video_renderer_desc);
}

// Does this renderer really filter smoothly? (0.1.40: Alex's Intel mini
// showed pure nearest-neighbour pixels in full screen where 0.1.38 asked
// for a smooth step.) Two pixels, black and white, drawn smoothly 2x into a
// 4-pixel target: the middle two come out grey if the filter works.
static void check_linear_filter(void)
{
	linear_works = -1;
	SDL_Texture *src = SDL_CreateTexture(sdl_renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, 2, 1);
	SDL_Texture *dst = SDL_CreateTexture(sdl_renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 4, 1);
	if (src && dst) {
		const Uint32 two[2] = { 0xff000000, 0xffffffff };
		Uint32 out[4] = { 0, 0, 0, 0 };
		SDL_UpdateTexture(src, NULL, two, sizeof(two));
		SDL_SetTextureBlendMode(src, SDL_BLENDMODE_NONE);
		SDL_SetTextureScaleMode(src, SDL_ScaleModeLinear);
		SDL_Texture *old = SDL_GetRenderTarget(sdl_renderer);
		if (SDL_SetRenderTarget(sdl_renderer, dst) == 0) {
			SDL_RenderCopy(sdl_renderer, src, NULL, NULL);
			if (SDL_RenderReadPixels(sdl_renderer, NULL, SDL_PIXELFORMAT_ARGB8888, out, sizeof(out)) == 0) {
				const int a = out[1] & 0xff, b = out[2] & 0xff;
				linear_works = (a > 16 && a < 240) || (b > 16 && b < 240);
			}
			SDL_SetRenderTarget(sdl_renderer, old);
		}
	}
	if (src) SDL_DestroyTexture(src);
	if (dst) SDL_DestroyTexture(dst);
	const size_t n = strlen(video_renderer_desc);
	snprintf(video_renderer_desc + n, sizeof(video_renderer_desc) - n, ", smooth filter %s",
			 linear_works > 0 ? "works" : linear_works == 0 ? "NOT applied (pixels stay whole)" : "not checked");
}

static void sharp_setup(const SDL_RendererInfo &info)
{
	describe_renderer(info);
	check_linear_filter();
	// two passes cost too much when the processor draws (llvmpipe, software)
	sharp_ok = SDL_RenderTargetSupported(sdl_renderer) && !(info.flags & SDL_RENDERER_SOFTWARE)
		&& !renderer_is_software_gl;
	sharp_max_w = info.max_texture_width > 0 ? info.max_texture_width : 4096;
	sharp_max_h = info.max_texture_height > 0 ? info.max_texture_height : 4096;
}

// Clear the display (black bars around the Mac screen), then draw tex on it
static int draw_on_display(SDL_Texture *tex)
{
	SDL_SetRenderDrawColor(sdl_renderer, 0, 0, 0, 0);
	SDL_RenderClear(sdl_renderer);
	return SDL_RenderCopy(sdl_renderer, tex, NULL, NULL);
}

static int render_mac_screen()
{
	int w, h, ow, oh;
	if (SDL_QueryTexture(sdl_texture, NULL, NULL, &w, &h) != 0 ||
		SDL_GetRendererOutputSize(sdl_renderer, &ow, &oh) != 0 || w <= 0 || h <= 0)
		return draw_on_display(sdl_texture);
	const double fit = SDL_min((double)ow / w, (double)oh / h);	// SDL's scale
	int k = (int)(fit + 1e-9);
	// profile header: what was done last (written only when it changes)
	static int last_w, last_h, last_ow, last_oh, last_way = -1, last_bits;
	int way, bits = 0;					// Mac screen depth (rows may be padded: rounds down)
	if (drv) {
		const VIDEO_MODE &mode = drv->mode;
		if (VIDEO_MODE_X > 0)
			bits = (int)(VIDEO_MODE_ROW_BYTES * 8 / VIDEO_MODE_X);
	}
	int vw = 0, vh = 0;
	float scale = 1;
	logical_viewport(w, h, ow, oh, vw, vh, scale);
	// Up to 5 % more than a whole multiple: whole pixels with thin bars around
	// them, not a picture blurred for so little (r80: a Mac made for the room
	// available, 1912x1011, in full screen on 1920x1080)
	const SDL_bool whole = scale_integer_pref || (k >= 1 && fit - k >= 1e-9 && fit < k * 1.05) ? SDL_TRUE : SDL_FALSE;
	if (SDL_RenderGetIntegerScale(sdl_renderer) != whole)
		SDL_RenderSetIntegerScale(sdl_renderer, whole);
	if (whole || (k >= 1 && fit - k < 1e-9))
		way = 0;							// whole multiple: exact pixels
	else if (light_pref && fit > 1 && (long)vw * vh <= LIGHT_MAX_PIXELS
			 && vw <= sharp_max_w && vh <= sharp_max_h && light_update(w, h, vw, vh))
		way = 3 + scaling_mode;				// mixed in light (0.1.41)
	else if (scaling_mode == 1 || fit < 1)
		way = 1;
	else {
		k++;								// above the scale: the last step only shrinks
		way = (!sharp_ok || w * k > sharp_max_w || h * k > sharp_max_h) ? 1 : 2;
	}
	if (way < 3) {							// all of it again if it comes back
		light_dirty.w = light_dirty.h = 0;
		if (light_texture) {
			SDL_DestroyTexture(light_texture);
			light_texture = NULL;
		}
	}
	if (way != last_way || w != last_w || h != last_h || ow != last_ow || oh != last_oh || bits != last_bits) {
		static const char *ways[5] = { "whole pixels (exact)", "smooth (linear, by the GPU)",
			"sharp (whole pixels x%d, then smoothly down, by the GPU)",
			"sharp, Mac pixels mixed in light by the processor", "smooth, mixed in light by the processor" };
		char how[100];
		snprintf(how, sizeof(how), ways[way], k);
		if (way >= 3 && light_helpers > 0)
			snprintf(how + strlen(how), sizeof(how) - strlen(how), " (big updates on %d threads)", light_helpers + 1);
		snprintf(video_scale_desc, sizeof(video_scale_desc), "Mac %dx%d, %d bits per pixel, shown in %dx%d pixels (x%.2f): %s",
				 w, h, bits, ow, oh, fit, how);
		if (display_type == DISPLAY_SCREEN)	// profile: what full screen used (0.1.40)
			memcpy(video_scale_full_desc, video_scale_desc, sizeof(video_scale_full_desc));
		last_way = way; last_w = w; last_h = h; last_ow = ow; last_oh = oh; last_bits = bits;
	}
	if (way == 0) {
		SDL_SetTextureScaleMode(sdl_texture, SDL_ScaleModeNearest);
		return draw_on_display(sdl_texture);
	}
	if (way >= 3) {						// 1:1 onto the display: vw x vh pixels exactly
		SDL_SetRenderDrawColor(sdl_renderer, 0, 0, 0, 0);
		SDL_RenderClear(sdl_renderer);
		const SDL_FRect dst = { 0, 0, vw / scale, vh / scale };
		return SDL_RenderCopyF(sdl_renderer, light_texture, NULL, &dst);
	}
	if (way == 1) {
		SDL_SetTextureScaleMode(sdl_texture, SDL_ScaleModeLinear);
		return draw_on_display(sdl_texture);
	}
	int sw = 0, sh = 0;
	if (sharp_texture)
		SDL_QueryTexture(sharp_texture, NULL, NULL, &sw, &sh);
	if (sw != w * k || sh != h * k) {
		free_sharp_texture();
		// ARGB8888: a target format every renderer has (GL, Metal, D3D)
		sharp_texture = SDL_CreateTexture(sdl_renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, w * k, h * k);
		if (!sharp_texture) {
			sharp_ok = false;				// do not retry every frame
			SDL_SetTextureScaleMode(sdl_texture, SDL_ScaleModeLinear);
			return draw_on_display(sdl_texture);
		}
		SDL_SetTextureBlendMode(sharp_texture, SDL_BLENDMODE_NONE);
		SDL_SetTextureScaleMode(sharp_texture, SDL_ScaleModeLinear);
	}
	// Mac screen x k into the texture (a target has no logical size), over
	// opaque black as on the display, then the texture smoothly onto it
	SDL_SetTextureScaleMode(sdl_texture, SDL_ScaleModeNearest);
	SDL_SetRenderTarget(sdl_renderer, sharp_texture);
	SDL_SetRenderDrawColor(sdl_renderer, 0, 0, 0, 255);
	SDL_RenderClear(sdl_renderer);
	const int r = SDL_RenderCopy(sdl_renderer, sdl_texture, NULL, NULL);
	SDL_SetRenderTarget(sdl_renderer, NULL);
	return r != 0 ? r : draw_on_display(sharp_texture);
}

static void delete_sdl_video_surfaces()
{
#ifdef SHEEPSHAVER
	ovl_remove(false);					// the dragged picture goes with its screen (r76)
	show_screen_gone();					// so do the windows' (r80)
#endif
	free_sharp_texture();
	if (sdl_texture) {
		SDL_DestroyTexture(sdl_texture);
		sdl_texture = NULL;
	}
	
	if (host_surface) {
		if (host_surface == guest_surface) {
			guest_surface = NULL;
		}
		
		SDL_FreeSurface(host_surface);
		host_surface = NULL;
	}
	
	if (guest_surface) {
		SDL_FreeSurface(guest_surface);
		guest_surface = NULL;
	}
}

static void delete_sdl_video_window()
{
	free_sharp_texture();
	if (sdl_renderer) {
		SDL_DestroyRenderer(sdl_renderer);
		sdl_renderer = NULL;
	}
	
	if (sdl_window) {
		SDL_DestroyWindow(sdl_window);
		sdl_window = NULL;
	}
}

static void shutdown_sdl_video()
{
	delete_sdl_video_surfaces();
	delete_sdl_video_window();
}

static float get_mag_rate()
{
	float m;
	const char *s = PrefsFindString("mag_rate");
	if (s == NULL || sscanf(s, "%f", &m) != 1) return 1;
	return m < 1 ? 1 : m > 4 ? 4 : m;
}

// The window: made, named, placed
static bool make_window(int width, int height, Uint32 flags)
{
	sdl_window = SDL_CreateWindow("", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, width, height, flags);
	if (!sdl_window)
		return false;
	set_window_name();
	if (!(flags & SDL_WINDOW_FULLSCREEN_DESKTOP))
		place_window();
	return true;
}

// r80, "screen win/0/0": the size that fills the room available. X11's frame
// is the window manager's, known once a window is on the screen: the Mac's
// is made here at a first size, measured, and brought to its own
static void room_window(ScreenRoom &r, int &width, int &height)
{
	const float m = get_mag_rate();
#if !defined(WIN32) && !defined(__APPLE__)
	r.fw = 8, r.fh = 32;		// most frames; stays when nobody tells
	screen_room_size(r, m, width, height);
	int t, l, b, k;
	if (!sdl_window && make_window(m * width, m * height, SDL_WINDOW_ALLOW_HIGHDPI)
	 && SDL_GetWindowBordersSize(sdl_window, &t, &l, &b, &k) == 0) {
		r.fw = l + k, r.fh = t + b;
		screen_room_size(r, m, width, height);
		SDL_SetWindowSize(sdl_window, m * width, m * height);
		place_window();
	}
#endif
	screen_room_size(r, m, width, height);
	printf("Screen: room available %dx%d (screen %dx%d, free of taskbar or Dock %dx%d, window's frame %dx%d)\n",
		   width, height, r.sw, r.sh, r.uw, r.uh, r.fw, r.fh);
}

static SDL_Surface *init_sdl_video(int width, int height, int depth, Uint32 flags, int pitch)
{
    if (guest_surface) {
        delete_sdl_video_surfaces();
    }
    
	int window_width = width;
	int window_height = height;
	Uint32 window_flags = SDL_WINDOW_ALLOW_HIGHDPI;
	const int window_flags_to_monitor = SDL_WINDOW_FULLSCREEN;
	
	if (flags & SDL_WINDOW_FULLSCREEN) {
		SDL_DisplayMode desktop_mode;
		if (SDL_GetDesktopDisplayMode(0, &desktop_mode) != 0) {
			shutdown_sdl_video();
			return NULL;
		}
		window_flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
		window_width = desktop_mode.w;
		window_height = desktop_mode.h;
	}
	
	if (sdl_window) {
		int old_window_width, old_window_height, old_window_flags;
		SDL_GetWindowSize(sdl_window, &old_window_width, &old_window_height);
		old_window_flags = SDL_GetWindowFlags(sdl_window);
		float m = get_mag_rate();
		if ((old_window_flags & window_flags_to_monitor) != (window_flags & window_flags_to_monitor))
			delete_sdl_video_window();
		else if (old_window_width != m * window_width || old_window_height != m * window_height) {
			// Mac OS chose another size: the same window takes it, where it is
			// and as it is (r89, Alex: a new one, made here until then, came to
			// the middle of the screen in front of what he was doing). In full
			// screen the sizes differ only with another monitor: a new window.
			if (window_flags & SDL_WINDOW_FULLSCREEN)
				delete_sdl_video_window();
			else {
				SDL_SetWindowSize(sdl_window, m * window_width, m * window_height);
				place_window(false);
			}
		}
	}
	
	{	// 0.1.40: sharp or smooth; whole multiples always exact (see render_mac_screen)
		const char *sc = PrefsFindString("scaling");
		scaling_mode = sc && !strcmp(sc, "smooth") ? 1 : 0;
		scale_integer_pref = PrefsFindBool("scale_integer");
		light_pref = PrefsFindBool("scalinglight");
		snprintf(video_scaling_setting, sizeof(video_scaling_setting), "setting scaling %s%s%s%s",
				 scaling_mode ? "smooth" : "sharp", light_pref ? "" : "; scalinglight false: the GPU mixes",
				 PrefsFindBool("scale_nearest") ? "; old line scale_nearest true ignored" : "",
				 scale_integer_pref ? "; scale_integer true: whole steps only" : "");
	}
	SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");
	
#if defined(__MACOSX__) && SDL_VERSION_ATLEAST(2,0,14)
	if (MetalIsAvailable()) window_flags |= SDL_WINDOW_METAL;
#endif
	
	if (!sdl_window) {
		float m = get_mag_rate();
		if (!make_window(m * window_width, m * window_height, window_flags)) {
			shutdown_sdl_video();
			return NULL;
		}
	}
	if (flags & SDL_WINDOW_FULLSCREEN) SDL_SetWindowGrab(sdl_window, SDL_TRUE);
	
	// Some SDL events (regarding some native-window events), need processing
	// as they are generated.  SDL2 has a facility, SDL_AddEventWatch(), which
	// allows events to be processed as they are generated.
	if (!did_add_event_watch) {
		SDL_AddEventWatch(&on_sdl_event_generated, NULL);
		did_add_event_watch = true;
	}

	if (!sdl_renderer) {
		const char *render_driver = PrefsFindString("sdlrender");
		if (render_driver) {
			SDL_SetHint(SDL_HINT_RENDER_DRIVER, render_driver);
		}
		else {
#if defined(WIN32) || defined(__HAIKU__)	// (Haiku's OpenGL is the processor's work too: 1.25 ms an update, this 0.24)
#ifdef __HAIKU__			// by SDL's window surfaces neither (r80)
			SDL_SetHint(SDL_HINT_FRAMEBUFFER_ACCELERATION, "0");
#endif
			SDL_SetHint(SDL_HINT_RENDER_DRIVER, "software");
#elif defined(__MACOSX__) && SDL_VERSION_ATLEAST(2,0,14)
			SDL_SetHint(SDL_HINT_RENDER_DRIVER, window_flags & SDL_WINDOW_METAL ? "metal" : "opengl");
#else
			SDL_SetHint(SDL_HINT_RENDER_DRIVER, "");
#endif
	    }

		bool sdl_vsync = PrefsFindBool("sdl_vsync");
		if (sdl_vsync) {
			SDL_SetHint(SDL_HINT_RENDER_VSYNC, "1");
		}

		sdl_renderer = SDL_CreateRenderer(sdl_window, -1, 0);

		if (!sdl_renderer) {
			shutdown_sdl_video();
			return NULL;
		}
		sdl_renderer_thread_id = SDL_ThreadID();
		// X11: a renderer by OpenGL has made the window again, lower by the
		// height of its title bar (r80: seen when it fills the room available)
		if (!(window_flags & SDL_WINDOW_FULLSCREEN_DESKTOP))
			place_window();

		SDL_RendererInfo info;
		memset(&info, 0, sizeof(info));
		SDL_GetRendererInfo(sdl_renderer, &info);
		printf("Using SDL_Renderer driver: %s\n", (info.name ? info.name : "(null)"));
		sharp_setup(info);
	}
    
    if (!sdl_update_video_mutex) {
        sdl_update_video_mutex = SDL_CreateMutex();
    }

	SDL_assert(sdl_texture == NULL);
#ifdef ENABLE_VOSF
	sdl_texture = SDL_CreateTexture(sdl_renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, width, height);
#else
	sdl_texture = SDL_CreateTexture(sdl_renderer, SDL_PIXELFORMAT_BGRA8888, SDL_TEXTUREACCESS_STREAMING, width, height);
#endif
    if (!sdl_texture) {
        shutdown_sdl_video();
        return NULL;
    }
    sdl_update_video_rect.x = 0;
    sdl_update_video_rect.y = 0;
    sdl_update_video_rect.w = 0;
    sdl_update_video_rect.h = 0;
	memset(band_rect, 0, sizeof(band_rect));	// (the old mode's bands)
	band_any = union_only = false;

	SDL_assert(guest_surface == NULL);
	SDL_assert(host_surface == NULL);
    switch (depth) {
		case VIDEO_DEPTH_1BIT:
		case VIDEO_DEPTH_2BIT:
		case VIDEO_DEPTH_4BIT:
			guest_surface = SDL_CreateRGBSurface(0, width, height, 8, 0, 0, 0, 0);
			break;
		case VIDEO_DEPTH_8BIT:
#ifdef ENABLE_VOSF
			guest_surface = SDL_CreateRGBSurface(0, width, height, 8, 0, 0, 0, 0);
#else
			guest_surface = SDL_CreateRGBSurfaceFrom(the_buffer, width, height, 8, pitch, 0, 0, 0, 0);
#endif
			break;
		case VIDEO_DEPTH_16BIT:
			guest_surface = SDL_CreateRGBSurface(0, width, height, 16, 0xf800, 0x07e0, 0x001f, 0);
			break;
		case VIDEO_DEPTH_32BIT:
#ifdef ENABLE_VOSF
			guest_surface = SDL_CreateRGBSurface(0, width, height, 32, 0x00ff0000, 0x0000ff00, 0x000000ff, 0xff000000);
#else
			guest_surface = SDL_CreateRGBSurfaceFrom(the_buffer, width, height, 32, pitch, 0xff000000, 0x00ff0000, 0x0000ff00, 0x000000ff);
#endif
			host_surface = guest_surface;
            break;
        default:
            printf("WARNING: An unsupported depth of %d was used\n", depth);
            break;
    }
    if (!guest_surface) {
        shutdown_sdl_video();
        return NULL;
    }

    if (!host_surface) {
    	Uint32 texture_format;
    	if (SDL_QueryTexture(sdl_texture, &texture_format, NULL, NULL, NULL) != 0) {
    		printf("ERROR: Unable to get the SDL texture's pixel format: %s\n", SDL_GetError());
    		shutdown_sdl_video();
    		return NULL;
    	}

    	int bpp;
    	Uint32 Rmask, Gmask, Bmask, Amask;
    	if (!SDL_PixelFormatEnumToMasks(texture_format, &bpp, &Rmask, &Gmask, &Bmask, &Amask)) {
    		printf("ERROR: Unable to determine format for host SDL_surface: %s\n", SDL_GetError());
    		shutdown_sdl_video();
    		return NULL;
    	}

        host_surface = SDL_CreateRGBSurface(0, width, height, bpp, Rmask, Gmask, Bmask, Amask);
        if (!host_surface) {
        	printf("ERROR: Unable to create host SDL_surface: %s\n", SDL_GetError());
            shutdown_sdl_video();
            return NULL;
        }
    }

	if (SDL_RenderSetLogicalSize(sdl_renderer, width, height) != 0) {
		printf("ERROR: Unable to set SDL rendeer's logical size (to %dx%d): %s\n",
			   width, height, SDL_GetError());
		shutdown_sdl_video();
		return NULL;
	}

	SDL_RenderSetIntegerScale(sdl_renderer, PrefsFindBool("scale_integer") ? SDL_TRUE : SDL_FALSE);

    return guest_surface;
}

static int present_sdl_video()
{
	if (SDL_RectEmpty(&sdl_update_video_rect)) return 0;

	// Window minimized, hidden, or (macOS) with no point of it in view: Mac OS
	// goes on, nothing is drawn on the host (r71, Alex). The changed parts
	// keep adding up above, and are drawn at the first update once it shows.
	if (sdl_window) {
		bool unseen = (SDL_GetWindowFlags(sdl_window) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN)) != 0;
#if defined(__MACOSX__) && !SDL_VERSION_ATLEAST(3, 0, 0)
		if (!unseen && SDL_ThreadID() == sdl_renderer_thread_id)
			unseen = host_window_unseen(sdl_window);
#endif
		if (unseen) {
			prof_unseen_updates++;
			return 0;
		}
	}

	if (!sdl_renderer || !sdl_texture || !guest_surface) {
		printf("WARNING: A video mode does not appear to have been set.\n");
		return -1;
	}

	// Some systems, such as D3D9, can fail if and when they are used across
	// certain operations.  To address this, only utilize SDL_Renderer in a
	// single thread, preferably the main thread.
	//
	// This was added as part of a fix for https://github.com/DavidLudwig/macemu/issues/21
	// "BasiliskII, Win32: resizing a window does not stretch "
	SDL_assert(SDL_ThreadID() == sdl_renderer_thread_id);

	// (the display is cleared in render_mac_screen, right before drawing)
	
	// We're about to work with sdl_update_video_rect, so stop other threads from
	// modifying it!
	const uint64 up0 = GetTicks_usec();
	LOCK_PALETTE;
	SDL_LockMutex(sdl_update_video_mutex);
#ifdef SHEEPSHAVER
	if (ovl.on)
		ovl_before_update();			// r76: the dragged picture's old and new places
#endif
	// The changed bands, or the whole changed rectangle (see band_rect)
	SDL_Rect one[1] = { sdl_update_video_rect };
	SDL_Rect *rects = one;
	int nrects = 1;
	SDL_Rect bands[MAX_BANDS];
	if (band_any && !union_only) {
		nrects = 0;
		for (int b = 0; b < MAX_BANDS; b++)
			if (!SDL_RectEmpty(&band_rect[b]))
				bands[nrects++] = band_rect[b];
		rects = bands;
	}
	for (int i = 0; i < nrects; i++) {
		SDL_Rect &u = rects[i];
		// Convert from the guest OS' pixel format, to the host OS' texture, if necessary.
		if (host_surface != guest_surface &&
			host_surface != NULL &&
			guest_surface != NULL)
		{
			SDL_Rect destRect = u;
			int result = SDL_BlitSurface(guest_surface, &u, host_surface, &destRect);
			if (result != 0) {
				SDL_UnlockMutex(sdl_update_video_mutex);
				UNLOCK_PALETTE;
				return -1;
			}
		}
	}
	UNLOCK_PALETTE; // passed potential deadlock, can unlock palette
	
	// Update the host OS' texture
	for (int i = 0; i < nrects; i++) {
		const SDL_Rect &u = rects[i];
		const SDL_Surface *from = host_surface;
#ifdef SHEEPSHAVER
		if (ovl.on) {						// r76: with the dragged picture and the pointer
			ovl_mix(u);
			from = ovl.mix;
		}
#endif
		uint8_t *srcPixels = (uint8_t *)from->pixels +
			u.y * from->pitch +
			u.x * from->format->BytesPerPixel;

		uint8_t *dstPixels;
		int dstPitch;
		if (SDL_LockTexture(sdl_texture, &u, (void **)&dstPixels, &dstPitch) < 0) {
			SDL_UnlockMutex(sdl_update_video_mutex);
			return -1;
		}
		for (int y = 0; y < u.h; y++) {
			memcpy(dstPixels, srcPixels, u.w << 2);
			srcPixels += from->pitch;
			dstPixels += dstPitch;
		}
		SDL_UnlockTexture(sdl_texture);
		video_upload_bytes += (uint64)u.w * u.h * 4;
	}
	video_upload_rects += nrects;
	video_uploads++;
	if ((uint32)(up0 / 1000000) != pic_sec) {		// a new second: file the last one
		if (pic_now) {
			video_pic_secs[pic_now <= 5 ? 0 : pic_now <= 12 ? 1 : pic_now <= 20 ? 2 : pic_now <= 40 ? 3 : 4]++;
			if (pic_now > video_pic_most)
				video_pic_most = pic_now;
		}
		pic_sec = (uint32)(up0 / 1000000);
		pic_now = 0;
	}
	pic_now++;

    // Changed part, for the screen mixed in light (0.1.41)
    SDL_UnionRect(&light_dirty, &sdl_update_video_rect, &light_dirty);

    // We are done working with pixels in host_surface.  Reset sdl_update_video_rect, then let
    // other threads modify it, as-needed.
    sdl_update_video_rect.x = 0;
    sdl_update_video_rect.y = 0;
    sdl_update_video_rect.w = 0;
    sdl_update_video_rect.h = 0;
	if (band_any)
		memset(band_rect, 0, sizeof(band_rect));
	band_any = union_only = false;
    SDL_UnlockMutex(sdl_update_video_mutex);
	video_upload_us += GetTicks_usec() - up0;

    // Copy the texture to the display
    if (render_mac_screen() != 0) {
		return -1;
	}
#ifdef SHEEPSHAVER
	if (show_on)						// r80: the windows shown small, over it
		show_draw();
#endif
	hud_draw(sdl_renderer, guest_surface->w, guest_surface->h);
	
    // Update the display
	SDL_RenderPresent(sdl_renderer);
	prof_frames++;					// profiler: screen updates shown
	if (drag_in_vbl)
		prof_drag_updates++;
	static uint64 last_present;
	const uint64 now = GetTicks_usec(), gap = now - last_present;
	last_present = now;
	if (gap < 100000)				// in a run (moving, scrolling, animation)
		prof_present_gaps[gap < 12000 ? 0 : gap < 25000 ? 1 : gap < 42000 ? 2 : 3]++;
    
    // Indicate success to the caller!
    return 0;
}

void update_sdl_video(SDL_Surface *s, int numrects, SDL_Rect *rects)
{
    // TODO: make sure SDL_Renderer resources get displayed, if and when
    // MacsBug is running (and VideoInterrupt() might not get called)
    
    SDL_LockMutex(sdl_update_video_mutex);
    for (int i = 0; i < numrects; ++i) {
        SDL_UnionRect(&sdl_update_video_rect, &rects[i], &sdl_update_video_rect);
    }
    union_only = true;					// not boxes: the rectangle goes whole (see band_rect)
    SDL_UnlockMutex(sdl_update_video_mutex);
}

void update_sdl_video(SDL_Surface *s, Sint32 x, Sint32 y, Sint32 w, Sint32 h)
{
    SDL_Rect temp = {x, y, w, h};
    update_sdl_video(s, 1, &temp);
}

#ifdef SHEEPSHAVER
static void MagBits(Uint8 *dst, Uint8 *src, int size) {
	float s = 16.f / size;
	for (int y = 0; y < size; y++)
		for (int x = 0; x < size; x++) {
			int sa = 16 * int(y * s) + int(x * s);
			if (src[sa >> 3] & 0x80 >> (sa & 7)) {
				int da = (size + 7 & ~7) * y + x;
				dst[da >> 3] |= 0x80 >> (da & 7);
			}
		}
}
static SDL_Cursor *MagCursor(bool hot) {
	int w, h;
	SDL_GetWindowSize(sdl_window, &w, &h);
	float mag = std::min((float)w / drv->VIDEO_MODE_X, (float)h / drv->VIDEO_MODE_Y);
	int size = ceilf(16 * mag), n = ((size + 7) >> 3) * size;
	Uint8 *data = (Uint8 *)SDL_calloc(n, 2);
	Uint8 *mask = (Uint8 *)SDL_calloc(n, 2);
	MagBits(data, &MacCursor[4], size);
	MagBits(mask, &MacCursor[36], size);
	SDL_Cursor *cursor = SDL_CreateCursor(data, mask, size, size, hot ? MacCursor[2] * mag : 0, hot ? MacCursor[3] * mag : 0);
	SDL_free(data);
	SDL_free(mask);
	return cursor;
}
#endif

void driver_base::set_video_mode(int flags, int pitch)
{
	if ((s = init_sdl_video(VIDEO_MODE_X, VIDEO_MODE_Y, VIDEO_MODE_DEPTH, flags, pitch)) == NULL)
		return;
#ifdef ENABLE_VOSF
	the_host_buffer = (uint8 *)s->pixels;
#endif
}

void driver_base::init()
{
	int pitch = VIDEO_MODE_X;
	switch (VIDEO_MODE_DEPTH) {
		case VIDEO_DEPTH_16BIT: pitch <<= 1; break;
		case VIDEO_DEPTH_32BIT: pitch <<= 2; break;
	}
		
	int aligned_height = (VIDEO_MODE_Y + 15) & ~15;

#ifdef ENABLE_VOSF
	use_vosf = true;
	// Allocate memory for frame buffer (SIZE is extended to page-boundary)
	the_buffer_size = page_extend((aligned_height + 2) * pitch);
	the_buffer = (uint8 *)vm_acquire_framebuffer(the_buffer_size);
	the_buffer_copy = (uint8 *)malloc(the_buffer_size);
	D(bug("the_buffer = %p, the_buffer_copy = %p, the_host_buffer = %p\n", the_buffer, the_buffer_copy, the_host_buffer));

	// Check whether we can initialize the VOSF subsystem and it's profitable
	if (!video_vosf_init(monitor)) {
		WarningAlert(GetString(STR_VOSF_INIT_ERR));
		use_vosf = false;
	}
	else if (!video_vosf_profitable()) {
		video_vosf_exit();
		printf("VOSF acceleration is not profitable on this platform, disabling it\n");
		use_vosf = false;
	}
    if (!use_vosf) {
		free(the_buffer_copy);
		the_host_buffer = NULL;
	}
#endif
	if (!use_vosf) {
		// Allocate memory for frame buffer
		the_buffer_size = (aligned_height + 2) * pitch;
		the_buffer_copy = (uint8 *)calloc(1, the_buffer_size);
		the_buffer = (uint8 *)vm_acquire_framebuffer(the_buffer_size);
		memset(the_buffer, 0, the_buffer_size);
		D(bug("the_buffer = %p, the_buffer_copy = %p\n", the_buffer, the_buffer_copy));
	}

	set_video_mode(display_type == DISPLAY_SCREEN ? SDL_WINDOW_FULLSCREEN : 0, pitch);

	// Set frame buffer base
	set_mac_frame_buffer(monitor, VIDEO_MODE_DEPTH, true);

	adapt_to_video_mode();
	
	// set default B/W palette
	sdl_palette = SDL_AllocPalette(256);
	sdl_palette->colors[1] = (SDL_Color){ .r = 0, .g = 0, .b = 0, .a = 255 };
	SDL_SetSurfacePalette(s, sdl_palette);

	if (PrefsFindBool("init_grab") && !PrefsFindBool("hardcursor")) grab_mouse();
	else if (mouse_grabbed) update_mouse_grab();	// a new window forgets the relative mode (0.1.68)
}

void driver_base::adapt_to_video_mode() {
	ADBSetRelMouseMode(mouse_grabbed);

	// Init blitting routines
	if (!s) return;
	SDL_PixelFormat *f = s->format;
	VisualFormat visualFormat;
	visualFormat.depth = sdl_depth_of_video_depth(VIDEO_MODE_DEPTH);
	visualFormat.Rmask = f->Rmask;
	visualFormat.Gmask = f->Gmask;
	visualFormat.Bmask = f->Bmask;
	Screen_blitter_init(visualFormat, true, mac_depth_of_video_depth(VIDEO_MODE_DEPTH));

	// Load gray ramp to 8->16/32 expand map
	if (!IsDirectMode(mode))
		for (int i=0; i<256; i++)
			ExpandMap[i] = SDL_MapRGB(f, i, i, i);


	bool hardware_cursor = false;
#ifdef SHEEPSHAVER
	hardware_cursor = video_can_change_cursor();
	if (hardware_cursor) {
		// Create cursor
		if ((sdl_cursor = MagCursor(false)) != NULL) {
			SDL_SetCursor(sdl_cursor);
		}
	}
	// Tell the video driver there's a change in cursor type
	if (private_data)
		private_data->cursorHardware = hardware_cursor;
#endif
	SDL_LockMutex(sdl_update_video_mutex);
	sdl_update_video_rect.x = 0;
	sdl_update_video_rect.y = 0;
	sdl_update_video_rect.w = VIDEO_MODE_X;
	sdl_update_video_rect.h = VIDEO_MODE_Y;
	union_only = true;
	SDL_UnlockMutex(sdl_update_video_mutex);
	
	// Hide cursor
	host_pointer_show(hardware_cursor);

	// Set window name/class
	set_window_name();

	// Everything went well
	init_ok = true;
}

driver_base::~driver_base()
{
	ungrab_mouse();
	mouse_keep(false);
	restore_mouse_accel();

	// HACK: Just delete instances of SDL_Surface and SDL_Texture, rather
	// than also the SDL_Window and SDL_Renderer.  This fixes a bug whereby
	// OSX hosts, when in fullscreen, will, on a guest OS resolution change,
	// do a series of switches (using OSX's "Spaces" feature) to and from
	// the Basilisk II desktop,
	delete_sdl_video_surfaces();	// This deletes instances of SDL_Surface and SDL_Texture
	//shutdown_sdl_video();			// This deletes SDL_Window, SDL_Renderer, in addition to
									// instances of SDL_Surface and SDL_Texture.

	the_buffer = NULL;				// its memory is kept for the next screen

	// Free frame buffer(s)
	if (!use_vosf) {
		if (the_buffer_copy) {
			free(the_buffer_copy);
			the_buffer_copy = NULL;
		}
	}
#ifdef ENABLE_VOSF
	else {
		if (the_buffer_copy) {
			D(bug(" freeing the_buffer_copy at %p\n", the_buffer_copy));
			free(the_buffer_copy);
			the_buffer_copy = NULL;
		}

		// Deinitialize VOSF
		video_vosf_exit();
	}
#endif

	SDL_ShowCursor(1);
}

// Palette has changed
void driver_base::update_palette(void)
{
	const VIDEO_MODE &mode = monitor.get_current_mode();

	if ((int)VIDEO_MODE_DEPTH <= VIDEO_DEPTH_8BIT) {
		SDL_SetSurfacePalette(s, sdl_palette);
		SDL_LockMutex(sdl_update_video_mutex);
		sdl_update_video_rect.x = 0;
		sdl_update_video_rect.y = 0;
		sdl_update_video_rect.w = VIDEO_MODE_X;
		sdl_update_video_rect.h = VIDEO_MODE_Y;
		union_only = true;
		SDL_UnlockMutex(sdl_update_video_mutex);
	}
}

// Disable mouse acceleration
void driver_base::disable_mouse_accel(void)
{
}

// Restore mouse acceleration to original value
void driver_base::restore_mouse_accel(void)
{
}

/*
 *  The mouse captured (r80): kept in the window, Mac OS given its moves
 *  without end instead of places on the screen. By hand: Ctrl+Alt+G (QEMU's,
 *  so free on every desktop); hotkey + F5 until r93 (Trinity and KDE 3 may keep
 *  Ctrl+F5 for "desktop 5", macOS for its toolbars). By itself while a program
 *  reads the mouse without Mac OS (InputSprocket: Unreal): setting autograb.
 *  All on the window's thread.
 */
static bool grab_for_game = false;			// captured for a program, not by hand
static uint32 prof_grabs[2];				// profiles: by hand, for a program
static uint32 prof_takers;					// times a program took the mouse for itself
static uint64 prof_grab_us, prof_taken_us;	// how long, both; and since when, now
static uint64 grab_since_us, taken_since_us;

// Toggle mouse grab
void driver_base::toggle_mouse_grab(void)
{
	if (mouse_grabbed)
		ungrab_mouse();
	else
		grab_mouse();
}

static void update_mouse_grab()
{
	if (mouse_grabbed) {
		SDL_SetRelativeMouseMode(SDL_TRUE);
	} else {
		SDL_SetRelativeMouseMode(SDL_FALSE);
	}
}

/*
 *  The mouse kept in full screen (r80, asked by Alex): the computer's pointer
 *  rests in the middle of the window, its moves, as fast as ever, move the
 *  Mac's alone. The corners and edges are then Mac OS 9's, not macOS's (hot
 *  corners, menu bar, Dock). Not the capture above: Mac OS still gets places,
 *  the moves added up here, never past the Mac's edges. Setting mousekept.
 */
static bool mouse_kept = false;
static int kept_x, kept_y;					// the Mac's pointer
static uint32 prof_keeps;					// profile: times it began

static void mouse_keep(bool on)
{
	if (on == mouse_kept)
		return;
	// SDL's way for the computer's own speed: the pointer put back in the
	// middle at each move (macOS gives that speed in any case)
	SDL_SetHint(SDL_HINT_MOUSE_RELATIVE_MODE_WARP, on ? "1" : "0");
	mouse_kept = SDL_SetRelativeMouseMode(on ? SDL_TRUE : SDL_FALSE) == 0 && on;
	prof_keeps += mouse_kept;
}

static void kept_move(int dx, int dy)
{
	static uint64 last;
	const uint64 now = GetTicks_usec();
	if (now - last > 100000 && HasMacStarted()) {	// after a rest: from where Mac OS has it (Mouse),
		kept_y = (int16)ReadMacInt16(0x830);		// a program may have moved it
		kept_x = (int16)ReadMacInt16(0x832);
	}
	last = now;
	kept_x = SDL_max(0, SDL_min(kept_x + dx, (int)drv->VIDEO_MODE_X - 1));
	kept_y = SDL_max(0, SDL_min(kept_y + dy, (int)drv->VIDEO_MODE_Y - 1));
}

// A Wayland desktop, or its X server: no program puts the pointer back in the
// middle there. SDL's stand-in stops for good once a program has captured the
// mouse: the pointer went on by itself and met the edges of the screen (r86,
// Alex's Raspberry Pi: "it hits some walls"). The full-screen window's own grab
// keeps it in the screen, and holds back the desktop's corners: that is enough
static bool on_wayland(void)
{
	static const bool w = getenv("WAYLAND_DISPLAY") != NULL;
	return w;
}

// The keyboard is the Mac's while its window is in front (setting mackeys, on;
// r94, ORCHESTRE 012): the desktop's own shortcuts rest, Command-W, Command-Q and
// Command-Tab go to Mac OS. When the window is no longer in front, or one of our
// own has the keyboard, it is given back. X11: a grab, which passes before the
// desktop's; Wayland: asked for, some desktops ask you first, the Pi's does not
// know it; macOS: its hot keys rest, as for a screen-sharing program (SDL has the
// call, left out of its own build). Windows: keyboard_windows.cpp.
static uint64 keys_focus_us = 0;				// the window came in front (0: nothing to try again)

static void keyboard_care(void)
{
#if defined(__linux__) || defined(__APPLE__)
	if (!sdl_window)
		return;
	const bool on = PrefsFindBool("mackeys") && !video_events_held;
#ifdef __APPLE__
	static bool resting = false;
	const bool rest = on && (SDL_GetWindowFlags(sdl_window) & SDL_WINDOW_INPUT_FOCUS);
	if (rest != resting) {
		typedef int (*get_f)(void);
		typedef int (*set_f)(int, int);
		static const get_f get = (get_f)dlsym(RTLD_DEFAULT, "_CGSDefaultConnection");
		static const set_f set = (set_f)dlsym(RTLD_DEFAULT, "CGSSetGlobalHotKeyOperatingMode");
		if (get && set)
			set(get(), rest ? 1 : 0);
		resting = rest;
	}
#else
	// A desktop that holds the keyboard itself while it changes windows
	// (Alt+Tab) makes the grab fail, and SDL does not say so: again, three times
	static const int again_ms[3] = { 200, 800, 2500 };
	static uint64 since = 0;
	static int tries = 3;
	if (keys_focus_us != since) {
		since = keys_focus_us;
		tries = 0;
	}
	if (on && tries < 3 && GetTicks_usec() - since > (uint64)again_ms[tries] * 1000) {
		tries++;
		SDL_SetWindowKeyboardGrab(sdl_window, SDL_FALSE);
	}
	SDL_SetWindowKeyboardGrab(sdl_window, on ? SDL_TRUE : SDL_FALSE);
#endif
#elif defined(WIN32)
	WindowsKeyboardCare();
#endif
}

static void hud_again(void)
{
	update_sdl_video(NULL, 0, 0, 1, 1);		// any change: the whole picture is drawn again
}

static void keep_care(void)					// at every VBL
{
	static int hud_turn = 0;
	if (sdl_window && ++hud_turn >= 6) {	// has the system changed a light?
		hud_turn = 0;
		if (hud_look((SDL_GetWindowFlags(sdl_window) & SDL_WINDOW_INPUT_FOCUS) != 0))
			hud_again();
	}
#ifndef __HAIKU__							// (grab_mouse)
	if (!mouse_grabbed)
		mouse_keep(sdl_window && !video_events_held && PrefsFindBool("mousekept") && !PrefsFindBool("hardcursor") && !on_wayland()
				   && is_fullscreen(sdl_window) && (SDL_GetWindowFlags(sdl_window) & SDL_WINDOW_INPUT_FOCUS));
#endif
	keyboard_care();
}

// Grab mouse, switch to relative mouse mode
void driver_base::grab_mouse(void)
{
#ifdef __HAIKU__				// not there: SDL 2.32's own code for it wants an OpenGL window, a null pointer without (r80)
	return;
#endif
	if (!mouse_grabbed) {
		mouse_keep(false);
		middle_f13_release();
		mouse_grabbed = true;
		grab_since_us = GetTicks_usec();
		update_mouse_grab();
		set_window_name();
		disable_mouse_accel();
		ADBSetRelMouseMode(true);
	}
}

// Ungrab mouse, switch to absolute mouse mode
void driver_base::ungrab_mouse(void)
{
	if (mouse_grabbed) {
		middle_f13_release();
		mouse_grabbed = false;
		prof_grab_us += GetTicks_usec() - grab_since_us;
		update_mouse_grab();
		set_window_name();
		restore_mouse_accel();
		ADBSetRelMouseMode(false);
	}
}

static bool grab_possible(void)
{
#ifdef __HAIKU__				// (grab_mouse)
	return false;
#endif
	return drv && sdl_window && !video_events_held && !PrefsFindBool("hardcursor");
}

void VideoGrabAsked(void)
{
	video_grab_ask = false;
	grab_for_game = false;
	if (grab_possible()) {
		drv->toggle_mouse_grab();
		prof_grabs[0] += mouse_grabbed;
	}
}

#ifdef SHEEPSHAVER
static void grab_care(void)					// at every VBL
{
	static bool served = false;				// this turn of the program is dealt with: let go by hand, it stays so
	static int vbls = 0;
	if (!ADBMouseTaken(video_startup_over())) {
		if (taken_since_us)
			prof_taken_us += GetTicks_usec() - taken_since_us;
		taken_since_us = 0;
		vbls = 0;
		if (grab_for_game && mouse_grabbed)
			drv->ungrab_mouse();
		grab_for_game = served = false;
		return;
	}
	if (vbls < 10 && ++vbls == 10) {		// (a sixth of a second: it means it)
		prof_takers++;
		taken_since_us = GetTicks_usec();
	}
	if (vbls == 10 && !served && PrefsFindBool("autograb") && grab_possible()
		&& (SDL_GetWindowFlags(sdl_window) & SDL_WINDOW_INPUT_FOCUS)) {
		served = true;
		if (!mouse_grabbed) {
			drv->grab_mouse();
			grab_for_game = true;
			prof_grabs[1]++;
		}
	}
}

// The window closed while a dialog of a program is in front (r81): Mac OS
// takes no notice of the Power key then, nothing happened. The same dialog
// there 1.5 s later: say so. (Another one: Mac OS asks about shutting down.)
static void close_care(void)				// at every VBL
{
	static uint32 dialog = 0;
	static int vbls = 0;
	const uint32 front = ADBFrontDialog();
	if (close_asked) {
		close_asked = false;
		dialog = front;
		vbls = 0;
	}
	if (!dialog)
		return;
	if (front != dialog)
		dialog = 0;
	else if (++vbls == 90) {
		dialog = 0;
		close_dialog = video_quit_ask = true;
	}
}

// Profile: what became of the mouse, and of the keys (r84: Tab was swallowed)
void VideoGrabProfile(FILE *f)
{
	const uint64 now = GetTicks_usec();
	fprintf(f, "Mouse capture: %u time(s) by hand, %u for a program, %.0f s in all%s; the mouse read by a program itself "
			   "(InputSprocket) %u time(s), %.0f s%s%s\n", prof_grabs[0], prof_grabs[1],
			(prof_grab_us + (mouse_grabbed ? now - grab_since_us : 0)) / 1e6, mouse_grabbed ? " (still on)" : "", prof_takers,
			(prof_taken_us + (taken_since_us ? now - taken_since_us : 0)) / 1e6,
			PrefsFindBool("autograb") ? "" : "; setting autograb off", PrefsFindBool("hardcursor") ? "; setting hardcursor on: no capture" : "");
	if (PrefsFindBool("mousekept"))
		fprintf(f, "Mouse kept in the Mac's screen in full screen (setting mousekept): %u time(s)%s\n", prof_keeps, mouse_kept ? ", still on" : "");
	fprintf(f, "Keys pressed: %u, given to Mac OS: %u; Tab: %u, given: %u (the others: hot keys)\n",
			prof_keys[0], prof_keys[1], prof_keys[2], prof_keys[3]);
#if !defined(__APPLE__) && !defined(_WIN32)
	extern uint32 clip_stats[5];		// clip_sdl.cpp (r88)
	fprintf(f, "Clipboard: the host's seen changed %u time(s); text taken into Mac OS %u, the same as the last %u, none readable %u; given to the host %u\n",
			clip_stats[0], clip_stats[1], clip_stats[2], clip_stats[3], clip_stats[4]);
#endif
}
#endif

/*
 *  Initialization
 */

// Init keycode translation table
// One keycodes file read: true if it has a table for this video driver
static bool keycode_read(FILE *f, const char *video_driver)
{
	// Default translation table
	for (int i=0; i<256; i++)
		keycode_table[i] = CODE_INVALID;

	// Search for server vendor string, then read keycodes
	bool video_driver_found = false;
	char line[256];
	int n_keys = 0;
	while (fgets(line, sizeof(line) - 1, f)) {
		// Read line (r77: any system's line end; a last line without one lost
		// its last digit)
		line[strcspn(line, "\r\n")] = 0;

		// Comments begin with "#" or ";"
		if (line[0] == '#' || line[0] == ';' || line[0] == 0)
			continue;

		if (video_driver_found) {
			// Skip aliases as long as we have read keycodes yet
			// Otherwise, it's another mapping and we have to stop
			static const char sdl_str[] = "sdl";
			if (strncmp(line, sdl_str, sizeof(sdl_str) - 1) == 0 && n_keys == 0)
				continue;

			// Read keycode
			int x_code, mac_code;
			if (sscanf(line, "%d %d", &x_code, &mac_code) == 2) {
				if (mac_code >= 0 && mac_code < 128)	// Mac OS's keys (r77: others were written past their table)
					keycode_table[x_code & 0xff] = mac_code;
				n_keys++;
			} else
				break;
		} else {
			// Search for SDL video driver string
			static const char sdl_str[] = "sdl";
			if (strncmp(line, sdl_str, sizeof(sdl_str) - 1) == 0) {
				char *p = line + sizeof(sdl_str);
				if (video_driver && strstr(video_driver, p) == video_driver)
					video_driver_found = true;
			}
		}
	}
	D(bug("SDL/%s keycodes table: %d key mappings\n", video_driver ? video_driver : "", n_keys));
	return video_driver_found;
}

// The keycodes file shipped with the program
static FILE *keycode_open_shipped(void)
{
	FILE *f = fopen(KEYCODE_FILE_NAME, "r");
	if (f == NULL) f = fopen(KEYCODE_FILE_NAME2, "r");
	if (f == NULL) {
		// The app's Resources (macOS), the program's folder (Linux)
		char *base = SDL_GetBasePath();
		if (base) {
			std::string p = std::string(base) + "keycodes";
			SDL_free(base);
			f = fopen(p.c_str(), "r");
		}
	}
	return f;
}

// r75 (issue 16): the keycodes file gives the key left of "1" and the extra
// key next to the left Shift the way an ISO keyboard wants them (53 -> 10,
// 100 -> 50). Mac OS told an ANSI keyboard (setting "keyboardtype", 2; the
// ISO ones are 4, 5, 7 and 9) wants them the other way round, or the key
// left of "1" types the ISO key's character. Exchanged here when the table
// has exactly that pair: a file written otherwise is left as it is
static void keycode_keyboard_type(void)
{
	const int t = PrefsFindInt32("keyboardtype");
	bool iso = t == 4 || t == 5 || t == 7 || t == 9;
#ifdef WIN32
	// An Apple ISO keyboard numbers those two keys the other way round from a
	// PC's (Linux exchanges them in its driver, hid-apple)
	if (host_keyboard_is_apple())
		iso = false;
#endif
	if (!iso && keycode_table[SDL_SCANCODE_GRAVE] == 0x0a && keycode_table[SDL_SCANCODE_NONUSBACKSLASH] == 0x32) {
		keycode_table[SDL_SCANCODE_GRAVE] = 0x32;
		keycode_table[SDL_SCANCODE_NONUSBACKSLASH] = 0x0a;
	}
}

// The keys of the shipped file, the same in all its tables, from SDL's number 4
// on (r84): for when no file can be read (the program copied without it, or the
// file held by another program). The keys were read by their symbols then: right
// for an American keyboard only. The modifiers go by their names
static const uint8 keycode_builtin[] = {
	  0,  11,   8,   2,  14,   3,   5,   4,  34,  38,  40,  37,  46,  45,  31,  35,	// A to P
	 12,  15,   1,  17,  32,   9,  13,   7,  16,   6,								// Q to Z
	 18,  19,  20,  21,  23,  22,  26,  28,  25,  29,								// 1 to 0
	 36,  53,  51,  48,  49,  27,  24,  33,  30,  42, 255,  41,  39,  10,  43,  47,  44,  57,
	122, 120,  99, 118,  96,  97,  98, 100, 101, 109, 103, 111, 105, 107, 113,		// F1 to F15
	114, 115, 116, 117, 119, 121,  60,  59,  61,  62,								// Help to the arrows
	 71,  75,  67,  78,  69,  76,  83,  84,  85,  86,  87,  88,  89,  91,  92,  82,  65,	// keypad
	 50, 255, 255,  81 };

static void keycode_init(void)
{
	if (!PrefsFindBool("keycodes"))
		return;
	const char *kc_path = PrefsFindString("keycodefile");
	const char *video_driver = SDL_GetCurrentVideoDriver();

	// The file chosen in the settings first. Missing, or without a table
	// for this display (r68: a first set-up had the ROM's path in that
	// field, a warning at every start and no table): the shipped file
	// serves, as when the field is empty; the settings check says it
	// before Mac OS starts (prefs_check.h)
	if (kc_path && *kc_path) {
		FILE *f = fopen(kc_path, "r");
		const bool ok = f && keycode_read(f, video_driver);
		if (f)
			fclose(f);
		if (ok) {
			use_keycodes = true;
			keycode_keyboard_type();
			return;
		}
	}

	FILE *f = keycode_open_shipped();
	bool ok = false;
	if (f) {
		ok = keycode_read(f, video_driver);
		fclose(f);
	}
	if (!ok) {
		fprintf(stderr, "keycodes file not read: the program's own keyboard map serves\n");
		for (int i = 0; i < 256; i++)
			keycode_table[i] = CODE_INVALID;
		for (int i = 0; i < (int)sizeof(keycode_builtin); i++)
			if (keycode_builtin[i] != 255)
				keycode_table[4 + i] = keycode_builtin[i];
	}
	use_keycodes = true;
	keycode_keyboard_type();
}

// Open display for current mode
bool SDL_monitor_desc::video_open(void)
{
	D(bug("video_open()\n"));
#if DEBUG
	const VIDEO_MODE &mode = get_current_mode();
	D(bug("Current video mode:\n"));
	D(bug(" %dx%d (ID %02x), %d bpp\n", VIDEO_MODE_X, VIDEO_MODE_Y, VIDEO_MODE_RESOLUTION, 1 << (VIDEO_MODE_DEPTH & 0x0f)));
#endif

	// Create display driver object of requested type
	drv = new(std::nothrow) driver_base(*this);
	if (drv == NULL)
		return false;
	drv->init();
	if (!drv->init_ok) {
		delete drv;
		drv = NULL;
		return false;
	}

#ifdef WIN32
	// Chain in a new message handler for WM_DEVICECHANGE
	HWND the_window = GetMainWindowHandle();
	sdl_window_proc = (WNDPROC)GetWindowLongPtr(the_window, GWLP_WNDPROC);
	SetWindowLongPtr(the_window, GWLP_WNDPROC, (LONG_PTR)windows_message_handler);
	autoplay_msg = RegisterWindowMessageA("QueryCancelAutoPlay");
#endif

	// Initialize VideoRefresh function
	VideoRefreshInit();

	// Lock down frame buffer
	LOCK_FRAME_BUFFER;

	// Start redraw/input thread
#ifndef USE_CPU_EMUL_SERVICES
	redraw_thread_cancel = false;
	redraw_thread_active = ((redraw_thread = SDL_CreateThread(redraw_func, "Redraw Thread", NULL)) != NULL);
	if (!redraw_thread_active) {
		printf("FATAL: cannot create redraw thread\n");
		return false;
	}
#else
	redraw_thread_active = true;
#endif
	return true;
}

#ifdef SHEEPSHAVER
bool VideoInit(void)
{
	const bool classic = false;
#else
bool VideoInit(bool classic)
{
#endif
	classic_mode = classic;

#ifdef ENABLE_VOSF
	// Zero the mainBuffer structure
	mainBuffer.dirtyPages = NULL;
	mainBuffer.pageInfo = NULL;
#endif

	// Create Mutexes
	if ((sdl_events_lock = SDL_CreateMutex()) == NULL)
		return false;
	if ((sdl_palette_lock = SDL_CreateMutex()) == NULL)
		return false;
	if ((frame_buffer_lock = SDL_CreateMutex()) == NULL)
		return false;

	// Init keycode translation
	keycode_init();
	video_tid = SDL_ThreadID();		// the window's thread: message boxes leave full screen there (0.1.47)

	// Read prefs
	frame_skip = PrefsFindInt32("frameskip");
	frame_sync = PrefsFindBool("framesync");	// absent (Basilisk II): the old way
	if (frame_sync && !vbl_sem && !(vbl_sem = SDL_CreateSemaphore(0)))
		frame_sync = false;
#ifdef SHEEPSHAVER
	screen_rest = PrefsFindBool("idlenaps");
#else
	screen_rest = true;
#endif
	// Right button (0.1.23): Control-click (adb.cpp code 3, Mac OS's contextual
	// menus), the default; "button2" = the second ADB button, as SheepShaver
	// (also with no setting at all: Basilisk II has none)
	const char *rb = PrefsFindString("rightbutton");
	right_button_adb = rb && strcmp(rb, "button2") ? 3 : 1;
	// Middle button (0.1.25): the F13 key, the default ("f13": a hot key for
	// DragThing, QuicKeys...); "button3" = the third ADB button, as SheepShaver
	// (also with no setting at all: Basilisk II has none)
	const char *mb = PrefsFindString("middlebutton");
	middle_f13 = mb && strcmp(mb, "button3");
	mouse_wheel_mode = PrefsFindInt32("mousewheelmode");
	mouse_wheel_lines = PrefsFindInt32("mousewheellines");
	mouse_wheel_reverse = mouse_wheel_lines < 0;
	if (mouse_wheel_reverse) mouse_wheel_lines = -mouse_wheel_lines;

	// Get screen mode from preferences
	migrate_screen_prefs();
	const char *mode_str = NULL;
	if (classic_mode)
		mode_str = "win/512/342";
	else
		mode_str = fusion_session ? "dga/0/0" : PrefsFindString("screen");

	// Determine display type and default dimensions
	int default_width, default_height;
	if (classic) {
		default_width = 512;
		default_height = 384;
	}
	else {
		default_width = 640;
		default_height = 480;
	}
	display_type = DISPLAY_WINDOW;
	if (mode_str) {
		if (sscanf(mode_str, "win/%d/%d", &default_width, &default_height) == 2)
			display_type = DISPLAY_WINDOW;
		else if (sscanf(mode_str, "dga/%d/%d", &default_width, &default_height) == 2)
			display_type = DISPLAY_SCREEN;
	}
	// 0/0: found at each start (r80, screen_room.h). In a window the room
	// available; in full screen this computer's screen, or half of it
	ScreenRoom room;
	if (!classic && default_width <= 0 && default_height <= 0 && screen_room_ask(NULL, room)) {
		if (display_type == DISPLAY_SCREEN)
			screen_full_size(room, default_width, default_height);
		else
			room_window(room, default_width, default_height);
	}
	if (default_width <= 0)
		default_width = sdl_display_width();
	else if (default_width > sdl_display_width())
		default_width = sdl_display_width();
	if (default_height <= 0)
		default_height = sdl_display_height();
	else if (default_height > sdl_display_height())
		default_height = sdl_display_height();

	// Mac screen depth follows X depth
	screen_depth = 32;
	SDL_DisplayMode desktop_mode;
	if (SDL_GetDesktopDisplayMode(0, &desktop_mode) == 0) {
		screen_depth = SDL_BITSPERPIXEL(desktop_mode.format);
	}
	int default_depth;
	switch (screen_depth) {
	case 8:
		default_depth = VIDEO_DEPTH_8BIT;
		break;
	case 15: case 16:
		default_depth = VIDEO_DEPTH_16BIT;
		break;
	case 24: case 32:
		default_depth = VIDEO_DEPTH_32BIT;
		break;
	default:
		default_depth =  VIDEO_DEPTH_1BIT;
		break;
	}

	// Sizes offered in Monitors (0.1.13, Alex's list; Basilisk II too since
	// r75, it offered only sizes below the settings' one): the settings' size
	// first, Apple's classic sizes, then the host screen's size, 1/2 and 1/3
	// (whole pixels in full screen). Never larger than the host screen
	// (has_mode). Under 480 lines Mac OS dialogs may not fit: such sizes are
	// listed only under "All" in Monitors, and host sizes stop at 450 lines
	// (720x450 on a 1440x900 screen still passes, 640x360 does not).
	static const int apple_list[][2] = {
		{ 512, 342 }, { 640, 480 }, { 800, 600 }, { 832, 624 }, { 1024, 768 },
		{ 1152, 870 }, { 1280, 1024 }, { 1600, 1200 }, { 0, 0 }
	};
	int sizes[24][2], nsizes = 0;
	sizes[nsizes][0] = default_width; sizes[nsizes++][1] = default_height;
	if (!classic) {
		for (int i = 0; apple_list[i][0]; i++) {
			sizes[nsizes][0] = apple_list[i][0]; sizes[nsizes++][1] = apple_list[i][1];
		}
		struct { int w, h; } dm;
		sdl_display_dimensions(dm.w, dm.h);
		if (dm.w > 0) {
			for (int div = 1; div <= 3; div++) {
				// height exact, width a multiple of 8 (1366 -> 1360: 3-pixel
				// bars, still whole pixels)
				const int w = (dm.w / div) & ~7, h = dm.h / div;
				if (dm.h % div || w < 640 || h < 450)
					continue;
#ifdef SHEEPSHAVER
				host_size[div - 1][0] = w;
				host_size[div - 1][1] = h;
#endif
				sizes[nsizes][0] = w; sizes[nsizes++][1] = h;
			}
			// Alex's widescreen sizes (0.1.20): the host screen's own shape
			// at Apple's heights 624, 768, 870 and HD's 720, on screens wider
			// than 4:3 (16:10, 16:9...): full screen with no bars. Width to
			// the nearest multiple of 8 (1920x1080: 1112, 1280, 1368, 1544).
			static const int wide_h[4] = { 624, 720, 768, 870 };
			if (dm.w * 10 > dm.h * 14) {
				for (int i = 0; i < 4; i++) {
					const int h = wide_h[i];
					const int w = (int)(((int64)h * dm.w + 4 * dm.h) / (8 * dm.h)) * 8;
					if (w > dm.w || h > dm.h)
						continue;
					bool close_size = false;	// e.g. 1365x768 from the settings
					for (int j = 0; j < nsizes; j++)	// ("near" is a macro on Windows)
						close_size |= sizes[j][1] == h && abs(sizes[j][0] - w) <= 8;
					if (close_size)
						continue;
#ifdef SHEEPSHAVER
					wide_size[i][0] = w;
					wide_size[i][1] = h;
#endif
					sizes[nsizes][0] = w; sizes[nsizes++][1] = h;
				}
			}
		}
	}
	int next_id = 0x80;		// Basilisk II: one ID per size, its driver lists 0x80 up
	for (int i = 0; i < nsizes; i++) {
		const int w = sizes[i][0], h = sizes[i][1];
		bool have = false;
		for (int j = 0; j < i; j++)
			have |= sizes[j][0] == w && sizes[j][1] == h;
		if (have)
			continue;
		if (classic) {
			add_mode(display_type, 512, 342, 0x80, 64, VIDEO_DEPTH_1BIT);
			break;
		}
		for (int d = VIDEO_DEPTH_1BIT; d <= default_depth; d++)
			add_mode(display_type, w, h, next_id, TrivialBytesPerRow(w, (video_depth)d), d);
		next_id++;
	}

	if (VideoModes.empty()) {
		ErrorAlert(STR_NO_XVISUAL_ERR);
		return false;
	}

	// Find requested default mode with specified dimensions
	uint32 default_id;
	std::vector<VIDEO_MODE>::const_iterator i, end = VideoModes.end();
	for (i = VideoModes.begin(); i != end; ++i) {
		const VIDEO_MODE & mode = (*i);
		if (VIDEO_MODE_X == default_width && VIDEO_MODE_Y == default_height && VIDEO_MODE_DEPTH == default_depth) {
			default_id = VIDEO_MODE_RESOLUTION;
#ifdef SHEEPSHAVER
			std::vector<VIDEO_MODE>::const_iterator begin = VideoModes.begin();
			cur_mode = distance(begin, i);
#endif
			break;
		}
	}
	if (i == end) { // not found, use first available mode
		const VIDEO_MODE & mode = VideoModes[0];
		default_depth = VIDEO_MODE_DEPTH;
		default_id = VIDEO_MODE_RESOLUTION;
#ifdef SHEEPSHAVER
		cur_mode = 0;
#endif
	}
	PrefsScreenStarted(classic ? NULL : mode_str, default_width, default_height);

#ifdef SHEEPSHAVER
	if (VideoModes.size() > 127)			// VModes[128] (video.cpp), end marker included
		VideoModes.resize(127);
	for (int i = 0; i < VideoModes.size(); i++)
		VModes[i] = VideoModes[i];
	VideoInfo *p = &VModes[VideoModes.size()];
	p->viType = DIS_INVALID;        // End marker
	p->viRowBytes = 0;
	p->viXsize = p->viYsize = 0;
	p->viAppleMode = 0;
	p->viAppleID = 0;

	// "Recommended" in Monitors (the rest under "All"): 480 lines or more,
	// and the settings' size or a size that fills the host screen with whole
	// pixels in full screen (its height or width a whole multiple, the
	// other side fitting); and the three sizes games ask for (r80): a size
	// not "safe" makes DrawSprocket want the player's confirmation
	{
		extern uint32 video_recommended_ids[16];
		extern int video_recommended_count;
		struct { int w, h; } dm;
		sdl_display_dimensions(dm.w, dm.h);
		const bool have_dm = dm.w > 0;
		video_recommended_count = 0;
		for (size_t i = 0; i < VideoModes.size() && video_recommended_count < 16; i++) {
			const int w = VModes[i].viXsize, h = VModes[i].viYsize;
			if (h < 480)
				continue;
			bool whole = false;
			if (have_dm && w > 0 && h > 0) {
				const int k = SDL_min(dm.w / w, dm.h / h);
				whole = k >= 1 && (k * w == dm.w || k * h == dm.h);
			}
			const uint32 id = VModes[i].viAppleID;
			const bool wide = id >= APPLE_WIDE_624 && id <= APPLE_WIDE_870;	// asked for (0.1.20)
			const bool game = (w == 640 && h == 480) || (w == 800 && h == 600) || (w == 1024 && h == 768);
			if (!whole && !wide && !game && !(w == default_width && h == default_height))
				continue;
			bool have = false;
			for (int j = 0; j < video_recommended_count; j++)
				have |= video_recommended_ids[j] == VModes[i].viAppleID;
			if (!have)
				video_recommended_ids[video_recommended_count++] = VModes[i].viAppleID;
		}
	}
#endif

#if DEBUG
	D(bug("Available video modes:\n"));
	for (i = VideoModes.begin(); i != end; ++i) {
		const VIDEO_MODE & mode = (*i);
		int bits = 1 << VIDEO_MODE_DEPTH;
		if (bits == 16)
			bits = 15;
		else if (bits == 32)
			bits = 24;
		D(bug(" %dx%d (ID %02x), %d colors\n", VIDEO_MODE_X, VIDEO_MODE_Y, VIDEO_MODE_RESOLUTION, 1 << bits));
	}
#endif

	int color_depth = get_customized_color_depth(default_depth);

	D(bug("Return get_customized_color_depth %d\n", color_depth));

	// Create SDL_monitor_desc for this (the only) display
	SDL_monitor_desc *monitor = new SDL_monitor_desc(VideoModes, (video_depth)color_depth, default_id);
	VideoMonitors.push_back(monitor);

	// Open display
	return monitor->video_open();
}


/*
 *  Deinitialization
 */

// Close display
void SDL_monitor_desc::video_close(void)
{
	D(bug("video_close()\n"));

#ifdef WIN32
	// Remove message handler for WM_DEVICECHANGE
	HWND the_window = GetMainWindowHandle();
	SetWindowLongPtr(the_window, GWLP_WNDPROC, (LONG_PTR)sdl_window_proc);
#endif

	// Stop redraw thread
#ifndef USE_CPU_EMUL_SERVICES
	if (redraw_thread_active) {
		redraw_thread_cancel = true;
		SDL_WaitThread(redraw_thread, NULL);
	}
#endif
	redraw_thread_active = false;

	// Unlock frame buffer
	UNLOCK_FRAME_BUFFER;
	D(bug(" frame buffer unlocked\n"));

	// Close display
	delete drv;
	drv = NULL;
}

void VideoExit(void)
{
	// Close displays
	vector<monitor_desc *>::iterator i, end = VideoMonitors.end();
	for (i = VideoMonitors.begin(); i != end; ++i)
		dynamic_cast<SDL_monitor_desc *>(*i)->video_close();

	// Destroy SDL video window
	delete_sdl_video_window();
	light_helpers_stop();

	// Destroy locks
	if (frame_buffer_lock)
		SDL_DestroyMutex(frame_buffer_lock);
	if (sdl_palette_lock)
		SDL_DestroyMutex(sdl_palette_lock);
	if (sdl_events_lock)
		SDL_DestroyMutex(sdl_events_lock);
	frame_sync = false;						// the redraw thread is gone (video_close)
	if (vbl_sem) {
		SDL_DestroySemaphore(vbl_sem);
		vbl_sem = NULL;
	}
}


/*
 *  Close down full-screen mode (if bringing up error alerts is unsafe while in full-screen mode)
 */

static void do_toggle_fullscreen(void);

void VideoQuitFullScreen(void)
{
	D(bug("VideoQuitFullScreen()\n"));
	// r77: the window's own thread leaves full screen here and now. (The redraw
	// thread did it, by deleting the screen while others used it, then used it
	// itself: a crash after Ctrl+Esc in full screen, or after a message box of
	// Basilisk II there.) Any other thread only gives the pointer back
	if (sdl_window && drv && redraw_thread_active && display_type == DISPLAY_SCREEN && SDL_ThreadID() == video_tid
#ifndef USE_CPU_EMUL_SERVICES
		&& !thread_stop_req
#endif
		)
		do_toggle_fullscreen();
	quit_full_screen = true;
}

// The redraw thread stops between two updates (it goes on when thread_stop_req
// is false again)
static void redraw_pause(void)
{
#ifndef USE_CPU_EMUL_SERVICES
	thread_stop_ack = false;
	thread_stop_req = true;
	if (vbl_sem)
		SDL_SemPost(vbl_sem);
	while (redraw_thread_active && !thread_stop_ack)
		Delay_usec(200);
#endif
}

static void ApplyGammaRamp() {
	if (sdl_window) {
		int result;
		const char *s = PrefsFindString("gammaramp");
		if (!s) s = "off";
		const bool wanted = strcmp(s, "off") && (strcmp(s, "fullscreen") || display_type == DISPLAY_SCREEN);
		// r77: "off" (the default) leaves the computer's own colours alone; they
		// were read once and set again and again, over a night colour or a
		// calibration changed since
		static bool ours = false;
		if (!wanted && !ours)
			return;
		ours = wanted;
		if (!init_gamma_valid) {
			result = SDL_GetWindowGammaRamp(sdl_window, init_gamma_red, init_gamma_green, init_gamma_blue);
			if (result < 0)
				fprintf(stderr, "SDL_GetWindowGammaRamp returned %d, SDL error: %s\n", result, SDL_GetError());
			init_gamma_valid = true;
		}
		if (wanted)
			result = SDL_SetWindowGammaRamp(sdl_window, last_gamma_red, last_gamma_green, last_gamma_blue);
		else
			result = SDL_SetWindowGammaRamp(sdl_window, init_gamma_red, init_gamma_green, init_gamma_blue);
		if (result < 0)
			fprintf(stderr, "SDL_SetWindowGammaRamp returned %d, SDL error: %s\n", result, SDL_GetError());
	}
}

static void do_toggle_fullscreen(void)
{
	redraw_pause();
	mouse_keep(false);							// (keep_care begins again)

	// Apply fullscreen
	if (sdl_window) {
		if (display_type == DISPLAY_SCREEN) {
			display_type = DISPLAY_WINDOW;
#if defined(__MACOSX__) && !SDL_VERSION_ATLEAST(3, 0, 0)
			host_fullscreen_leave(sdl_window);
#endif
			SDL_SetWindowFullscreen(sdl_window, 0);
			const VIDEO_MODE &mode = drv->mode;
			float m = get_mag_rate();
			SDL_SetWindowSize(sdl_window, m * VIDEO_MODE_X, m * VIDEO_MODE_Y);
			SDL_SetWindowGrab(sdl_window, SDL_FALSE);
#ifndef __MACOSX__
			SDL_SetWindowPosition(sdl_window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
			place_window();
#endif
		} else {
			display_type = DISPLAY_SCREEN;
			SDL_SetWindowFullscreen(sdl_window, SDL_WINDOW_FULLSCREEN_DESKTOP);
			SDL_SetWindowGrab(sdl_window, SDL_TRUE);
		}
	}

	// switch modes
	drv->adapt_to_video_mode();

	// reset the palette
#ifdef SHEEPSHAVER
	video_set_palette();
#endif
	ApplyGammaRamp();
	drv->update_palette();

	// reset the video refresh handler
	VideoRefreshInit();

	// while SetVideoMode is happening, control key up may be missed
	ADBKeyUp(0x36);
	if (mouse_grabbed) update_mouse_grab();		// full screen on or off resets SDL's relative mode (0.1.68)
	
	// resume redraw thread
	toggle_fullscreen = false;
#ifndef USE_CPU_EMUL_SERVICES
	thread_stop_req = false;
#endif
}

/*
 *  Mac VBL interrupt
 */

/*
 *  Execute video VBL routine
 */

#if defined(__MACOSX__) && !SDL_VERSION_ATLEAST(3, 0, 0)
// Full screen: a press against an edge that macOS keeps for itself (r79). Its
// cure is fullscreen_edges_ours (utils_macosx.mm); this is for what it would
// miss: a press SDL has not heard two VBLs later is told from here, the way
// SDL tells one, with the moves and the release that follow
static void macos_edge_press(void)
{
	static int unheard = 0, x0, y0, told_x, told_y;
	static bool told = false;
	if (display_type != DISPLAY_SCREEN && !told)
		return;
	double x = 0, y = 0;
	const bool down = host_press_unheard(sdl_window, &x, &y);
	SDL_Event move, press;
	SDL_zero(move);
	move.type = SDL_MOUSEMOTION;
	move.motion.windowID = SDL_GetWindowID(sdl_window);
	move.motion.state = SDL_BUTTON_LMASK;
	SDL_zero(press);
	press.button.windowID = move.motion.windowID;
	press.button.button = SDL_BUTTON_LEFT;
	press.button.clicks = 1;
	if (!told) {
		int w = 0, h = 0;
		SDL_GetWindowSize(sdl_window, &w, &h);
		if (!down)
			unheard = 0;
		else if (unheard)
			unheard++;
		else if (x < 8 || y < 8 || x > w - 8 || y > h - 8) {	// (it may have moved since the press)
			unheard = 1;
			x0 = std::max(0, std::min((int)x, w - 1));
			y0 = std::max(0, std::min((int)y, h - 1));
			prof_kept_x = x;
			prof_kept_y = y;
		}
		if (unheard < 2)
			return;
		unheard = 0;
		told = true;
		prof_kept_presses++;
		move.motion.x = told_x = x0;
		move.motion.y = told_y = y0;
		SDL_PushEvent(&move);
		press.type = SDL_MOUSEBUTTONDOWN;
		press.button.state = SDL_PRESSED;
	} else if (down) {
		if ((int)x == told_x && (int)y == told_y)
			return;
		move.motion.x = told_x = (int)x;
		move.motion.y = told_y = (int)y;
		SDL_PushEvent(&move);
		return;
	} else {
		told = false;
		press.type = SDL_MOUSEBUTTONUP;
		press.button.state = SDL_RELEASED;
	}
	press.button.x = told_x;
	press.button.y = told_y;
	SDL_PushEvent(&press);
}
#endif

// Each VBL on macOS, on the main thread (the emulator's is main()'s)
static inline void macos_pointer_care(void)
{
#if defined(__MACOSX__) && !SDL_VERSION_ATLEAST(3, 0, 0)
	if (!sdl_window)
		return;
	// No host arrow over the Mac's own pointer (0.1.50): macOS can miss the
	// pointer coming into the window, then shows both
	if (SDL_ShowCursor(SDL_QUERY) == SDL_DISABLE)
		prof_host_arrow_fixes += host_cursor_keep_hidden(sdl_window);
	// Full screen: the pointer against the top edge is ours too (r78)
	static uint32 n = 0;
	if (display_type == DISPLAY_SCREEN && n++ % 30 == 0)
		host_fullscreen_top(sdl_window, video_top_note, sizeof(video_top_note));
	macos_edge_press();
#endif
}

static bool is_fullscreen(SDL_Window * window)
{
#ifdef __MACOSX__
	// On OSX, SDL, at least as of 2.0.5 (and possibly beyond), does not always
	// report changes to fullscreen via the SDL_WINDOW_FULLSCREEN flag.
	// (Example: https://bugzilla.libsdl.org/show_bug.cgi?id=3766 , which
	// involves fullscreen/windowed toggles via window-manager UI controls).
	// Until it does, or adds a facility to do so, we'll use a platform-specific
	// code path to detect fullscreen changes.
	return is_fullscreen_osx(sdl_window);
#else
	if (!window) {
		return false;
	}
	const Uint32 sdl_window_flags = SDL_GetWindowFlags(sdl_window);
	return (sdl_window_flags & SDL_WINDOW_FULLSCREEN) != 0;
#endif
}

#ifdef SHEEPSHAVER
/*
 *  Mac OS not taking your clicks (0.1.20). A mouse or key event that waits
 *  first in Mac OS's event queue for more than 2 s means the program in
 *  front is busy, or Mac OS waits for something (a file server that went
 *  away). A real Mac shows a watch only when the program asks for one; here
 *  a clock cursor shows over the window until Mac OS takes the event, like
 *  the spinning wheel of macOS. The drawing is ours (a plain clock face).
 */
static SDL_Cursor *busy_cursor_make(int k)
{
	const int size = 16 * k, rb = size / 8;
	Uint8 *data = (Uint8 *)SDL_calloc(rb * size, 1), *mask = (Uint8 *)SDL_calloc(rb * size, 1);
	const float c = size / 2.0f - 0.5f, r = size / 2.0f - 0.5f;
	for (int y = 0; y < size; y++)
		for (int x = 0; x < size; x++) {
			const float dx = x - c, dy = y - c, d = sqrtf(dx * dx + dy * dy);
			if (d > r)
				continue;
			const bool black = d > r - 1.5f * k							// rim
				|| (fabsf(dx) < 0.75f * k && dy < 0.5f * k && dy > -r + 3.0f * k)	// hand to 12
				|| (fabsf(dy) < 0.75f * k && dx > -0.5f * k && dx < r - 4.0f * k);	// hand to 3
			mask[y * rb + x / 8] |= 0x80 >> (x & 7);
			if (black)
				data[y * rb + x / 8] |= 0x80 >> (x & 7);
		}
	SDL_Cursor *cursor = SDL_CreateCursor(data, mask, size, size, size / 2, size / 2);
	SDL_free(data);
	SDL_free(mask);
	return cursor;
}

static void update_busy_cursor(void)
{
	static int enabled = -1;
	static SDL_Cursor *busy_cursor = NULL;
	static bool busy = false;
	uint32 wait = 0;										// ticks the first click or key has waited
	const uint32 head = ReadMacInt32(0x14c);				// EventQueue.qHead
	if (head && head - RAMBase < RAMSize - 24) {
		const uint16 what = ReadMacInt16(head + 6);			// evtQWhat
		const uint32 age = ReadMacInt32(0x16a) - ReadMacInt32(head + 12);	// Ticks - evtQWhen
		if ((what == 1 || what == 2 || what == 3 || what == 5)	// mouse down/up, key down, repeat
			&& age < 0x10000000)
			wait = age;
	}
	input_wait_ticks = wait;								// window close (0.1.27)
	if (enabled < 0)
		enabled = PrefsFindBool("busycursor");
	if (!enabled || !drv || !sdl_window)
		return;
	const bool now = wait > 120;
	if (now == busy)
		return;
	busy = now;
	if (busy) {
		if (!busy_cursor) {
			int w, h;
			SDL_GetWindowSize(sdl_window, &w, &h);
			const float mag = std::min((float)w / drv->VIDEO_MODE_X, (float)h / drv->VIDEO_MODE_Y);
			busy_cursor = busy_cursor_make(std::max(1, (int)(mag + 0.5f)));
		}
		if (busy_cursor) {
			SDL_SetCursor(busy_cursor);
			host_pointer_show(SDL_ENABLE);
		}
	} else {	// as before: the Mac's cursor image (hardware cursor), else none over the window
		SDL_SetCursor(sdl_cursor ? sdl_cursor : SDL_GetDefaultCursor());
		host_pointer_show(video_can_change_cursor() && (private_data == NULL || private_data->cursorVisible));
	}
}

// SDL's X11 message box breaks lines only at '\n': a long paragraph ran off
// the screen (Linux, 0.1.32). There, break at a space before 72 characters;
// macOS and Windows wrap by themselves.
static const char *box_text(const char *in, char *buf, size_t n)
{
#if defined(__APPLE__) || defined(_WIN32)
	return in;
#else
	size_t o = 0, col = 0, space = (size_t)-1;
	for (size_t i = 0; in[i] && o + 1 < n; i++) {
		buf[o++] = in[i];
		if (in[i] == '\n') {
			col = 0;
			space = (size_t)-1;
			continue;
		}
		if (in[i] == ' ')
			space = o - 1;
		if (++col > 72 && space != (size_t)-1) {
			buf[space] = '\n';
			col = o - space - 1;
			space = (size_t)-1;
		}
	}
	buf[o] = 0;
	return buf;
#endif
}

extern void prof_box_begin(const char *text);	// sheepshaver_glue.cpp: Mac OS paused by a box (0.1.47)
extern void prof_box_end(void);
extern int PrefsEditorNewSession(void);			// prefs_editor_imgui.cpp

// Message boxes are never under the full-screen picture (0.1.47). M4, 12 Dec:
// a crash notice opened while Lunatic Fringe ran in full screen; macOS kept
// it behind the picture, Mac OS waited for its OK, and the session looked
// frozen ("colours went off and it froze"). So: full screen left and the
// pointer given back before a box, both back after it. Only on the window's
// thread (the emulator's on Unix and Windows): toggling elsewhere is unsafe.
// Returns what to put back: bit 0 full screen, bit 1 pointer grabbed.
int VideoBoxBegin(void)
{
	// (not in the middle of a screen mode switch: its redraw-thread pause
	// would end with ours)
	if (!sdl_window || !drv || !redraw_thread_active || thread_stop_req || SDL_ThreadID() != video_tid)
		return 0;
	int was = 0;
	if (mouse_grabbed) {
		drv->ungrab_mouse();
		was |= 2;
	}
	if (display_type == DISPLAY_SCREEN) {
		do_toggle_fullscreen();
		was |= 1;
	}
	return was;
}

void VideoBoxEnd(int was)
{
	if (!was || !sdl_window || !drv || !redraw_thread_active || SDL_ThreadID() != video_tid)
		return;
	if ((was & 1) && display_type == DISPLAY_WINDOW)
		do_toggle_fullscreen();
	if ((was & 2) && !mouse_grabbed)
		drv->grab_mouse();
}

// SDL's message box with full screen left for it, and the pause recorded
static int show_box(const SDL_MessageBoxData &data)
{
	const int was = VideoBoxBegin();
	prof_box_begin(data.message);
	int choice = -1;
	if (SDL_ShowMessageBox(&data, &choice) != 0)
		choice = -1;
	prof_box_end();
	VideoBoxEnd(was);
	return choice;
}

// The settings window during a session (0.1.47; macOS: Settings...). Mac OS
// waits while it is open, as with the older Cocoa window. Returns 1 saved,
// 0 cancelled, -1 could not open (the caller shows the older window then)
int VideoSettingsWindow(void)
{
	if (!sdl_window || SDL_ThreadID() != video_tid)
		return -1;
	video_events_held = true;
	keyboard_care();
	const int was = VideoBoxBegin();
	prof_settings_open = true;
	const int r = PrefsEditorNewSession();
	prof_settings_open = false;
	HostPauseEnded();
	video_settings_closed_us = GetTicks_usec();
	// Keys let go while it had the keyboard never came here (the Ctrl of
	// Ctrl+comma): no modifier left down
	keys_forgotten();
	SDL_RaiseWindow(sdl_window);
#if !defined(__APPLE__) && !defined(_WIN32)
	SDL_SetWindowInputFocus(sdl_window);	// X11: raising alone leaves the keyboard nowhere without a window manager
#endif
	video_events_held = false;
	VideoBoxEnd(was);
	return r;
}

// Window closed while Mac OS did not answer, or closed again (0.1.27): quit at
// once, or let Mac OS go on. Called on the emulator's thread (HandleInterrupt):
// macOS shows windows on that thread only. "Wait" is the default (Return, Esc).
void VideoQuitAsk(void)
{
	video_quit_ask = false;
	if (emerg_quit) {
		SetQuitReason("Ctrl+Alt+Esc (quit at once)", QUIT_OUTSIDE);	// unless the window's close said why first
		QuitEmulator();
	}
	const uint64 now = GetTicks_usec();
	const uint32 still_s = vbl_last_us ? (uint32)((now - vbl_last_us) / 1000000) : 0;
	char why[160], msg[640];
	if (still_s >= 2)
		snprintf(why, sizeof(why), "Mac OS has not answered for %u s.", still_s);
	else if (close_dialog)
		snprintf(why, sizeof(why), "A message in Mac OS waits for its button: until then Mac OS cannot shut down.");
	else if (input_wait_ticks > 120)
		snprintf(why, sizeof(why), "Mac OS has not taken a click or key for %u s: "
				 "a program is stuck, or still working.", input_wait_ticks / 60);
	else
		snprintf(why, sizeof(why), "You closed the window again.");
	snprintf(msg, sizeof(msg), "%s\n\nQuit ShapeShiftShaver now, without shutting Mac OS down? "
			 "Changes not saved in Mac OS programs are lost, and Mac OS checks the disk at the next start.\n\n"
			 "%s", why, close_dialog ? "Wait: Mac OS goes on. Answer its message, then close the window again."
			 : "Wait: Mac OS goes on, and asks about shutting down when it answers again.");
	close_dialog = false;
	const SDL_MessageBoxButtonData buttons[2] = {
		{ SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Wait" },
		{ 0, 1, "Quit Now" },
	};
	char text[1200];
	const SDL_MessageBoxData data = { SDL_MESSAGEBOX_WARNING, sdl_window, "ShapeShiftShaver",
									  box_text(msg, text, sizeof(text)), 2, buttons, NULL };
	if (show_box(data) == 1) {
		SetQuitReason("window closed while Mac OS did not answer: quit at once", QUIT_OUTSIDE);
		QuitEmulator();
	}
}

// Two buttons, on the emulator's thread (0.1.29: Mac OS crashed): the button
// pressed (0 = the first, also Return and Esc), -1 if no box could be shown
int VideoAskChoice(const char *msg, const char *b0, const char *b1)
{
	const SDL_MessageBoxButtonData buttons[2] = {
		{ SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, b0 },
		{ 0, 1, b1 },
	};
	char text[2000];
	const SDL_MessageBoxData data = { SDL_MESSAGEBOX_ERROR, sdl_window, "ShapeShiftShaver",
									  box_text(msg, text, sizeof(text)), 2, buttons, NULL };
	return show_box(data);
}

// Three buttons, a warning (0.1.32: Mac OS stopped answering): Wait, Quit,
// Restart. The first is the default (Return, Esc). Emulator's thread.
int VideoAskChoice3(const char *msg, const char *b0, const char *b1, const char *b2)
{
	const SDL_MessageBoxButtonData buttons[3] = {
		{ SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, b0 },
		{ 0, 1, b1 },
		{ 0, 2, b2 },
	};
	char text[2000];
	const SDL_MessageBoxData data = { SDL_MESSAGEBOX_WARNING, sdl_window, "ShapeShiftShaver",
									  box_text(msg, text, sizeof(text)), 3, buttons, NULL };
	return show_box(data);
}

void VideoVBL(void)
{
	// Emergency quit requested? Then quit
	if (emerg_quit) {
		SetQuitReason("Ctrl+Alt+Esc (quit at once)", QUIT_OUTSIDE);	// unless the window's close said why first
		QuitEmulator();
	}

	// A file dropped on the window that did nothing: say why (0.1.51; the
	// drop itself arrives inside SDL's event callback, no box there)
	if (const char *t = CDROMDropNotice())
		WarningAlert(t);
	host_drop_show();
#ifdef __APPLE__
	if (const char *t = EtherLanNotice())	// macOS refuses the local network (0.1.59)
		WarningAlert(t);
#endif

	update_busy_cursor();
	macos_pointer_care();

	if (toggle_fullscreen)
		do_toggle_fullscreen();
	
	// Drawing happens here, on the emulator's own thread (SDL renderers stay
	// on the thread that made them): the profile shows what it costs
	const uint64 t0 = GetTicks_usec();
	static uint64 last_vbl;
	const uint64 vgap = t0 - last_vbl;
	last_vbl = vbl_last_us = t0;
	if (vgap < 100000)
		prof_vbl_gaps[vgap < 12000 ? 0 : vgap < 25000 ? 1 : vgap < 42000 ? 2 : 3]++;
#ifdef SHEEPSHAVER
	ovl_vbl();
	grab_care();
	close_care();
#endif
	keep_care();
	drag_in_vbl = left_held && drag_moved;	// dragging since the last VBL
	drag_moved = false;
	if (drag_in_vbl)
		prof_drag_vbls++;
	present_sdl_video();
	drag_in_vbl = false;
	prof_present_us += GetTicks_usec() - t0;
	if (frame_sync)
		SDL_SemPost(vbl_sem);			// the redraw thread looks for changes now

	// Temporarily give up frame buffer lock (this is the point where
	// we are suspended when the user presses Ctrl-Tab)
	UNLOCK_FRAME_BUFFER;
	LOCK_FRAME_BUFFER;

	// Execute video VBL
	if (private_data != NULL && private_data->interruptsEnabled)
		VSLDoInterruptService(private_data->vslServiceID);
}
#else
// Basilisk II (r75): the settings window during a session (hotkey + comma),
// ShapeShiftShaver's. Mac OS waits while it is open; what is saved serves
// from the next start. Full screen is left and the pointer given back for
// it, both back after (as VideoBoxBegin does for ShapeShiftShaver)
extern int PrefsEditorNewSession(void);			// prefs_editor_imgui.cpp

static void settings_window_now(void)
{
	if (!sdl_window || !drv || SDL_ThreadID() != video_tid)
		return;
	video_events_held = true;
	keyboard_care();
	const bool grabbed = mouse_grabbed;
	if (grabbed)
		drv->ungrab_mouse();
	const bool full = display_type == DISPLAY_SCREEN;
	if (full)
		do_toggle_fullscreen();
	PrefsEditorNewSession();
	// Keys let go while it had the keyboard never came here (the Ctrl of
	// Ctrl+comma): no modifier left down
	keys_forgotten();
	SDL_RaiseWindow(sdl_window);
#if !defined(__APPLE__) && !defined(_WIN32)
	SDL_SetWindowInputFocus(sdl_window);	// X11: raising alone leaves the keyboard nowhere without a window manager
#endif
	video_events_held = false;
	if (full && display_type == DISPLAY_WINDOW)
		do_toggle_fullscreen();
	if (grabbed && !mouse_grabbed)
		drv->grab_mouse();
}

void VideoInterrupt(void)
{
	// We must fill in the events queue in the same thread that did call SDL_SetVideoMode()
	SDL_PumpEvents();
	if (video_grab_ask)
		VideoGrabAsked();
	if (video_settings_ask) {
		video_settings_ask = false;
		settings_window_now();
	}
	macos_pointer_care();

	// Emergency quit requested? Then quit
	if (emerg_quit)
		QuitEmulator();

	if (const char *t = CDROMDropNotice())	// a dropped file that did nothing (0.1.51)
		WarningAlert(t);
	host_drop_show();
#ifdef __APPLE__
	if (const char *t = EtherLanNotice())	// macOS refuses the local network (0.1.59)
		WarningAlert(t);
#endif

	if (toggle_fullscreen)
		do_toggle_fullscreen();

	present_sdl_video();

	// Temporarily give up frame buffer lock (this is the point where
	// we are suspended when the user presses Ctrl-Tab)
	UNLOCK_FRAME_BUFFER;
	LOCK_FRAME_BUFFER;
}
#endif


/*
 *  Set palette
 */

#ifdef SHEEPSHAVER
void video_set_palette(void)
{
	monitor_desc * monitor = VideoMonitors[0];
	int n_colors = palette_size(monitor->get_current_mode().viAppleMode);
	uint8 pal[256 * 3];
	for (int c = 0; c < n_colors; c++) {
		pal[c*3 + 0] = mac_pal[c].red;
		pal[c*3 + 1] = mac_pal[c].green;
		pal[c*3 + 2] = mac_pal[c].blue;
	}
	monitor->set_palette(pal, n_colors);
}
	
void video_set_gamma(int n_colors)
{
	monitor_desc * monitor = VideoMonitors[0];
	uint8 gamma[256 * 3];
	for (int c = 0; c < n_colors; c++) {
		gamma[c*3 + 0] = mac_gamma[c].red;
		gamma[c*3 + 1] = mac_gamma[c].green;
		gamma[c*3 + 2] = mac_gamma[c].blue;
	}
	monitor->set_gamma(gamma, n_colors);
}
#endif
	
void SDL_monitor_desc::set_palette(uint8 *pal, int num_in)
{
	
	const VIDEO_MODE &mode = get_current_mode();
	
	LOCK_PALETTE;

	// Convert colors to XColor array
	int num_out = 256;
	bool stretch = false;
	
	if (!sdl_palette) {
		sdl_palette = SDL_AllocPalette(num_out);
	}
	
	SDL_Color *p = sdl_palette->colors;
	for (int i=0; i<num_out; i++) {
		int c = (stretch ? (i * num_in) / num_out : i);
		p->r = pal[c*3 + 0] * 0x0101;
		p->g = pal[c*3 + 1] * 0x0101;
		p->b = pal[c*3 + 2] * 0x0101;
		p++;
	}

	// Recalculate pixel color expansion map
	if (!IsDirectMode(mode)) {
		for (int i=0; i<256; i++) {
			int c = i & (num_in-1); // If there are less than 256 colors, we repeat the first entries (this makes color expansion easier)
			ExpandMap[i] = SDL_MapRGB(drv->s->format, pal[c*3+0], pal[c*3+1], pal[c*3+2]);
		}

#ifdef ENABLE_VOSF
		if (use_vosf) {
			// We have to redraw everything because the interpretation of pixel values changed
			LOCK_VOSF;
			PFLAG_SET_ALL;
			UNLOCK_VOSF;
			memset(the_buffer_copy, 0, VIDEO_MODE_ROW_BYTES * VIDEO_MODE_Y);
		}
#endif
	}

	// Tell redraw thread to change palette
	sdl_palette_changed = true;

	UNLOCK_PALETTE;
}
	
void SDL_monitor_desc::set_gamma(uint8 *gamma, int num_in)
{
	// handle the gamma ramp
		
	if (gamma[0] == 127 && gamma[num_in*3-1] == 127) // solid grey
		return; // ignore

	uint16 red[256];
	uint16 green[256];
	uint16 blue[256];
	
	int repeats = 256 / num_in;
			
	for (int i = 0; i < num_in; i++) {
		for (int j = 0; j < repeats; j++) {
			red[i*repeats + j] = gamma[i*3 + 0] << 8;
			green[i*repeats + j] = gamma[i*3 + 1] << 8;
			blue[i*repeats + j] = gamma[i*3 + 2] << 8;
		}
	}

	// fill remaining entries (if any) with last value
	for (int i = num_in * repeats; i < 256; i++) {
		red[i] = gamma[(num_in - 1) * 3] << 8;
		green[i] = gamma[(num_in - 1) * 3 + 1] << 8;
		blue[i] = gamma[(num_in - 1) * 3 + 2] << 8;
	}
	
	bool changed = (memcmp(red, last_gamma_red, 512) != 0 ||
					memcmp(green, last_gamma_green, 512) != 0 ||
					memcmp(blue, last_gamma_blue, 512) != 0);
	
	if (changed) {
		memcpy(last_gamma_red, red, 512);
		memcpy(last_gamma_green, green, 512);
		memcpy(last_gamma_blue, blue, 512);
		ApplyGammaRamp();
	}

}



/*
 *  Switch video mode
 */

#ifdef SHEEPSHAVER
int16 video_mode_change(VidLocals *csSave, uint32 ParamPtr)
{
	/* return if no mode change */
	if ((csSave->saveData == ReadMacInt32(ParamPtr + csData)) &&
	    (csSave->saveMode == ReadMacInt16(ParamPtr + csMode))) return noErr;

	/* first find video mode in table */
	for (int i=0; VModes[i].viType != DIS_INVALID; i++) {
		if ((ReadMacInt16(ParamPtr + csMode) == VModes[i].viAppleMode) &&
		    (ReadMacInt32(ParamPtr + csData) == VModes[i].viAppleID)) {
			csSave->saveMode = ReadMacInt16(ParamPtr + csMode);
			csSave->saveData = ReadMacInt32(ParamPtr + csData);
			csSave->savePage = ReadMacInt16(ParamPtr + csPage);

			// Disable interrupts and pause redraw thread
			DisableInterrupt();
			redraw_pause();

			cur_mode = i;
			monitor_desc *monitor = VideoMonitors[0];
			monitor->switch_to_current_mode();

			WriteMacInt32(ParamPtr + csBaseAddr, screen_base);
			csSave->saveBaseAddr=screen_base;
			csSave->saveData=VModes[cur_mode].viAppleID;/* First mode ... */
			csSave->saveMode=VModes[cur_mode].viAppleMode;

			// Enable interrupts and resume redraw thread
			thread_stop_req = false;
			EnableInterrupt();
			return noErr;
		}
	}
	return paramErr;
}
#endif

#ifdef SHEEPSHAVER
static bool is_cursor_in_mac_screen()
{
	int windowX, windowY;
	int cursorX, cursorY;
	int deltaX, deltaY;
	bool out;
	
	// TODO figure out a check for full screen mode
	if (display_type == DISPLAY_SCREEN)
		return true; 

	if (display_type == DISPLAY_WINDOW) {

		if (sdl_window == NULL || SDL_GetMouseFocus() != sdl_window)
			return false;

		SDL_GetWindowPosition(sdl_window, &windowX, &windowY);
		SDL_GetGlobalMouseState(&cursorX, &cursorY);
		deltaX = cursorX - windowX;
		deltaY = cursorY - windowY;
		D(bug("cursor relative {%d,%d}\n", deltaX, deltaY));
		const VIDEO_MODE &mode = drv->mode;
		float m = get_mag_rate();
		out = deltaX >= 0 && deltaX < VIDEO_MODE_X * m &&
				deltaY >= 0 && deltaY < VIDEO_MODE_Y * m;
		D(bug("cursor in window? %s\n", out? "yes" : "no"));
		return out;
	}

	return false;
}
#endif
	
void SDL_monitor_desc::switch_to_current_mode(void)
{
	// Close and reopen display
	const bool grabbed = mouse_grabbed;
	LOCK_EVENTS;
	video_close();
	video_open();
	UNLOCK_EVENTS;

	if (drv == NULL) {
		ErrorAlert(STR_OPEN_WINDOW_ERR);
		QuitEmulator();
	}
	// The mouse captured stays so (r81): Unreal takes it first and changes the
	// size next; ~driver_base had let it go, and it was never had again
	if (grabbed && !mouse_grabbed)
		drv->grab_mouse();
}


/*
 *  Can we set the MacOS cursor image into the window?
 */

#ifdef SHEEPSHAVER
bool video_can_change_cursor(void)
{
	return PrefsFindBool("hardcursor");
}
#endif


/*
 *  Set cursor image for window
 */

#ifdef SHEEPSHAVER
void video_set_cursor(void)
{
	// Set new cursor image if it was changed
	if (sdl_cursor) {
		SDL_FreeCursor(sdl_cursor);
		sdl_cursor = MagCursor(true);
		if (sdl_cursor) {
			host_pointer_show(private_data == NULL || private_data->cursorVisible);
			SDL_SetCursor(sdl_cursor);

			// XXX Windows apparently needs an extra mouse event to
			// make the new cursor image visible.
			// On Mac, if mouse is grabbed, SDL_ShowCursor() recenters the
			// mouse, we have to put it back.
			bool move = false;
#ifdef WIN32
			move = true;
#elif defined(__APPLE__)
			move = mouse_grabbed;
#endif
			if (move) {
				int visible = SDL_ShowCursor(-1);
				if (visible) {
					bool cursor_in_window = is_cursor_in_mac_screen();

					if (cursor_in_window) {
						int x, y;
						SDL_GetMouseState(&x, &y);
						D(bug("WarpMouse to {%d,%d} via video_set_cursor\n", x, y));
						SDL_WarpMouseInWindow(sdl_window, x, y);
					}
				}
			}
		}
	}
}
#endif


/*
 *  Keyboard-related utilify functions
 */

// The hot key is the PHYSICAL Ctrl, Alt (Option) and Windows (Command, Super)
// keys, as the settings name them (0.1.65, issue 9), whatever Mac OS gets from
// them: SDL's own state, given with each key. r84: no second copy of it here.
// Ours missed the key-up that the settings window takes when Ctrl+comma opens
// it: Ctrl stayed "held", so Tab did nothing, "<" (the key left of 1 of an
// Apple ISO keyboard for SDL) opened the settings and Escape alone quit (Alex,
// 27 Dec). Only the Windows keys are followed: their hook makes the events
// itself, without SDL's modifier bits.
#ifdef WIN32
static void hotkey_track(SDL_Scancode sc, bool down)
{
	const int k = sc == SDL_SCANCODE_LGUI ? 1 : sc == SDL_SCANCODE_RGUI ? 2 : 0;
	winkeys_held = down ? winkeys_held | k : winkeys_held & ~k;
}
#endif

static bool hotkey_held(SDL_Keysym const & ks, int hotkey)
{
	int mod = ks.mod;
#ifdef WIN32
	if ((mod & (KMOD_CTRL | KMOD_ALT)) == (KMOD_LCTRL | KMOD_RALT))
		return false;					// AltGr, sent as left Ctrl + right Alt: it types a character
	mod |= (winkeys_held & 1 ? KMOD_LGUI : 0) | (winkeys_held & 2 ? KMOD_RGUI : 0);
	if (host_keyboard_is_apple()) {		// as printed on its keys, for Mac OS and for us: where Ctrl and the Windows
		static const int held[6] = { KMOD_LCTRL, KMOD_RCTRL, KMOD_LALT, KMOD_RALT, KMOD_LGUI, KMOD_RGUI };
		int printed = 0;				// key are exchanged, Command + Return must not be our Ctrl + Return
		for (int i = 0; i < 6; i++)
			if (mod & held[i])
				printed |= apple_modifier(i) == 0x36 ? KMOD_CTRL : apple_modifier(i) == 0x3a ? KMOD_ALT : KMOD_GUI;
		mod = printed;
	}
#endif
	return ((mod & KMOD_CTRL) || !(hotkey & 1)) &&
			((mod & KMOD_ALT) || !(hotkey & 2)) &&
			((mod & KMOD_GUI) || !(hotkey & 4));
}

// The keyboard was with another window (the settings), or keys were found up:
// none is down any more, for Mac OS and for the hot key
static void keys_forgotten(void)
{
	ADBReleaseModifiers();
	hotkey_key = 0;
#ifdef SHEEPSHAVER
	opt_tab_cmd = false;
#endif
#ifdef WIN32
	winkeys_held = 0;
#endif
}

// A press with the hot key held, and that key's release: Ctrl may be let go
// first (r80; it was looked at when the key came up, too late for quick hands)
static bool is_hotkey_down(SDL_Keysym const & ks, bool key_down, bool ctrl_alt = false)
{
	if (key_down) {
		const int hotkey = ctrl_alt || fusion_session ? 3 : PrefsFindInt32("hotkey");
		const bool held = hotkey_held(ks, hotkey ? hotkey : 1);
		hotkey_key = held ? ks.sym : 0;
	}
	return hotkey_key == ks.sym;
}

static int modify_opt_cmd(int code) {
	if (PrefsFindBool("swap_opt_cmd")) {	// read at each key: a change works at once (0.1.60)
		switch (code) {
			case 0x37: return 0x3a;
			case 0x3a: return 0x37;
		}
	}
	return code;
}

/*
 *  Modifier keys chosen in the settings window (0.1.60, setting "modkeys"):
 *  what this keyboard's Ctrl, Alt and Windows (Super, Command) keys give
 *  Mac OS, one letter each: c Control, o Option, m Command. Unset: the
 *  keys of an Apple keyboard give what is printed on them (Windows r84,
 *  Linux r91); another's: the keyboard map and the Option/Command swap; the
 *  Windows map gives Ctrl as Option and the Linux one Super as Option.
 *  Alex swapped Ctrl and the Windows key in Windows itself, to have Mac
 *  shortcuts there (15 Dec): "moc" gives each of his keys its Mac place.
 */
static int chosen_modifier(int scancode)	// the Mac key code, or -1
{
	int i;
	switch (scancode) {
		case SDL_SCANCODE_LCTRL: i = 0; break;
		case SDL_SCANCODE_RCTRL: i = 1; break;
		case SDL_SCANCODE_LALT: i = 2; break;
		case SDL_SCANCODE_RALT: i = 3; break;
		case SDL_SCANCODE_LGUI: i = 4; break;
		case SDL_SCANCODE_RGUI: i = 5; break;
		default: return -1;
	}
	const char *m = PrefsFindString("modkeys");
	if (!m || strlen(m) != 3) {
#if defined(WIN32) || defined(__linux__)
		return apple_modifier(i);			// as printed on an Apple keyboard, -1 for another
#else
		return -1;
#endif
	}
	switch (m[i / 2]) {
		case 'c': return 0x36;
		case 'o': return 0x3a;
		case 'm': return 0x37;
		default: return -1;
	}
}

// A host modifier (bits as host_held_modifiers': Control 2, Alt 4, GUI 8)
// as Mac OS gets it from a key event; Shift is Shift. The keyboard map file's
// key when it serves (r86: Linux's file gives Command to Alt, Option to Super)
static int host_modifier_code(int bit)
{
	static const struct { int bit, scancode, code; } m[] = {
		{ 2, SDL_SCANCODE_LCTRL, 0x36 }, { 4, SDL_SCANCODE_LALT, 0x3a }, { 8, SDL_SCANCODE_LGUI, 0x37 } };
	for (int i = 0; i < 3; i++)
		if (m[i].bit == bit) {
			const int c = chosen_modifier(m[i].scancode), t = use_keycodes ? keycode_table[m[i].scancode] : CODE_INVALID;
			return c >= 0 ? c : modify_opt_cmd(t >= 0 ? t : m[i].code);
		}
	return 0x38;
}

/*
 *  Translate key event to Mac keycode, returns CODE_INVALID if no keycode was found
 *  and CODE_HOTKEY if the key was recognized as a hotkey
 */

static int kc_decode(SDL_Keysym const & ks, bool key_down)
{
	switch (ks.sym) {
	case SDLK_a: return 0x00;
	case SDLK_b: return 0x0b;
	case SDLK_c: return 0x08;
	case SDLK_d: return 0x02;
	case SDLK_e: return 0x0e;
	case SDLK_f: return 0x03;
	case SDLK_g:		// Ctrl+Alt+G: the mouse captured or let go (r80), as F5 below
		if (is_hotkey_down(ks, key_down, true)) {if (!key_down) video_grab_ask = true; return CODE_HOTKEY;} else return 0x05;
	case SDLK_h: return 0x04;
	case SDLK_i: return 0x22;
	case SDLK_j: return 0x26;
	case SDLK_k: return 0x28;
	case SDLK_l: return 0x25;
	case SDLK_m: return 0x2e;
	case SDLK_n: return 0x2d;
	case SDLK_o: return 0x1f;
	case SDLK_p: return 0x23;
	case SDLK_q: return 0x0c;
	case SDLK_r: return 0x0f;
	case SDLK_s: return 0x01;
	case SDLK_t: return 0x11;
	case SDLK_u: return 0x20;
	case SDLK_v: return 0x09;
	case SDLK_w: return 0x0d;
	case SDLK_x: return 0x07;
	case SDLK_y: return 0x10;
	case SDLK_z: return 0x06;

	case SDLK_1: case SDLK_EXCLAIM: return 0x12;
	case SDLK_2: case SDLK_AT: return 0x13;
	case SDLK_3: case SDLK_HASH: return 0x14;
	case SDLK_4: case SDLK_DOLLAR: return 0x15;
	case SDLK_5: return 0x17;
	case SDLK_6: return 0x16;
	case SDLK_7: return 0x1a;
	case SDLK_8: return 0x1c;
	case SDLK_9: return 0x19;
	case SDLK_0: return 0x1d;

	case SDLK_BACKQUOTE: case 167: return 0x32;
	case SDLK_MINUS: case SDLK_UNDERSCORE: return 0x1b;
	case SDLK_EQUALS: case SDLK_PLUS: return 0x18;
	case SDLK_LEFTBRACKET: return 0x21;
	case SDLK_RIGHTBRACKET: return 0x1e;
	case SDLK_BACKSLASH: return 0x2a;
	case SDLK_SEMICOLON: case SDLK_COLON: return 0x29;
	case SDLK_QUOTE: case SDLK_QUOTEDBL: return 0x27;
	case SDLK_LESS: return 0x2b;
	case SDLK_COMMA:		// (macOS too since r80, with its Settings... menu item)
		if (is_hotkey_down(ks, key_down)) {if (key_down) video_settings_ask = true; return CODE_HOTKEY;}
		return 0x2b;
	case SDLK_PERIOD: case SDLK_GREATER: return 0x2f;
	case SDLK_SLASH: case SDLK_QUESTION: return 0x2c;

	case SDLK_TAB: return 0x30;				// (Ctrl+Tab too since r84: "suspend" did nothing here)
	case SDLK_RETURN: if (is_hotkey_down(ks, key_down)) {if (!key_down) toggle_fullscreen = true; return CODE_HOTKEY;} else return 0x24;
	case SDLK_SPACE: return 0x31;
	case SDLK_BACKSPACE: return 0x33;

	case SDLK_DELETE: return 0x75;
	case SDLK_INSERT: return 0x72;
	case SDLK_HOME: case SDLK_HELP: return 0x73;
	case SDLK_END: return 0x77;
	case SDLK_PAGEUP: return 0x74;
	case SDLK_PAGEDOWN: return 0x79;

	case SDLK_LCTRL: return 0x36;
	case SDLK_RCTRL: return 0x36;
	case SDLK_LSHIFT: return 0x38;
	case SDLK_RSHIFT: return 0x38;
	case SDLK_LALT: case SDLK_RALT: return 0x3a;
	case SDLK_LGUI: case SDLK_RGUI: return 0x37;
	case SDLK_MENU: return 0x32;
	case SDLK_CAPSLOCK: return 0x39;
	case SDLK_NUMLOCKCLEAR: return 0x47;

	case SDLK_UP: return 0x3e;
	case SDLK_DOWN: return 0x3d;
	case SDLK_LEFT: return 0x3b;
	case SDLK_RIGHT: return 0x3c;

	case SDLK_ESCAPE:		// Ctrl+Alt, whatever the hot key (r94): Ctrl+Esc is the Mac's
		if (!is_hotkey_down(ks, key_down, true))
			return 0x35;
		if (!key_down) {
			quit_full_screen = true;
			emerg_quit = true;
#ifdef SHEEPSHAVER
			video_quit_ask = true;			// also when Mac OS takes no VBL (VideoQuitAsk, r77)
#endif
		}
		return CODE_HOTKEY;

	case SDLK_F1: if (is_hotkey_down(ks, key_down, true)) {if (!key_down) SysMountFirstFloppy(); return CODE_HOTKEY;} else return 0x7a;
	case SDLK_F2: return 0x78;
	case SDLK_F3: return 0x63;
	case SDLK_F4: return 0x76;
	case SDLK_F5: return 0x60;
	case SDLK_F6: return 0x61;
	case SDLK_F7: return 0x62;
	case SDLK_F8: return 0x64;
	case SDLK_F9: return 0x65;
	case SDLK_F10: return 0x6d;
	case SDLK_F11: return 0x67;
	case SDLK_F12: return 0x6f;

	case SDLK_PRINTSCREEN: return 0x69;
	case SDLK_SCROLLLOCK: return 0x6b;
	case SDLK_PAUSE: return 0x71;

	case SDLK_KP_0: return 0x52;
	case SDLK_KP_1: return 0x53;
	case SDLK_KP_2: return 0x54;
	case SDLK_KP_3: return 0x55;
	case SDLK_KP_4: return 0x56;
	case SDLK_KP_5: return 0x57;
	case SDLK_KP_6: return 0x58;
	case SDLK_KP_7: return 0x59;
	case SDLK_KP_8: return 0x5b;
	case SDLK_KP_9: return 0x5c;
	case SDLK_KP_PERIOD: return 0x41;
	case SDLK_KP_PLUS: return 0x45;
	case SDLK_KP_MINUS: return 0x4e;
	case SDLK_KP_MULTIPLY: return 0x43;
	case SDLK_KP_DIVIDE: return 0x4b;
	case SDLK_KP_ENTER: return 0x4c;
	case SDLK_KP_EQUALS: return 0x51;
	}
	D(bug("Unhandled SDL keysym: %d\n", ks.sym));
	return CODE_INVALID;
}

static int event2keycode(SDL_KeyboardEvent const &ev, bool key_down)
{
	return kc_decode(ev.keysym, key_down);
}

static uint64 cmd_up_us = 0;		// Command let go, last time

// The keyboard's sound keys move Mac OS's own volume (r94): the output device's,
// the one its Sound control panel shows, in sixteen steps. Mac OS 9.0.4 does
// nothing with an Apple keyboard's own codes for them (48, 49, 4A). macOS keeps
// these keys for itself. A key held goes on
// Print Screen: Mac OS's own picture of the screen, Command-Shift-3 (r96; issue 22). It
// gave F13 until then, which is the middle button's. macOS: that key IS a Mac's F13
static bool print_screen_key(SDL_Keycode key)
{
#ifndef __APPLE__
	if (key == SDLK_PRINTSCREEN) {
		static const uint8 keys[3] = { 0x37, 0x38, 0x14 };
		bool ours[3];
		for (int i = 0; i < 3; i++)
			if ((ours[i] = !ADBKeyIsDown(keys[i])))
				ADBKeyDown(keys[i]);
		for (int i = 2; i >= 0; i--)
			if (ours[i])
				ADBKeyUp(keys[i]);
		return true;
	}
#endif
	return false;
}

// The sign on the screen (host_hud.h) says where it is, a tick how loud it is
static bool sound_key(SDL_Keycode key)
{
#ifdef __linux__
	// The light keys: the system moves the lights (Fusion's touches-mac); not the Mac's
	const int light = key == SDLK_BRIGHTNESSUP || key == SDLK_BRIGHTNESSDOWN ? HUD_SCREEN
		: key == SDLK_KBDILLUMUP || key == SDLK_KBDILLUMDOWN || key == SDLK_KBDILLUMTOGGLE ? HUD_KEYS : -1;
	if (light >= 0) {
		if (hud_light_key(light))
			hud_again();
		return true;
	}
#endif
	const int step = key == SDLK_VOLUMEUP ? 16 : key == SDLK_VOLUMEDOWN ? -16 : 0;
	if (step) {
		const int v = SDL_max(0, SDL_min((int)(audio_get_main_volume() & 0xffff) + step, 0x100));
		audio_set_main_volume((uint32)v << 16 | v);
		audio_set_main_mute(false);
	} else if (key == SDLK_MUTE || key == SDLK_AUDIOMUTE)
		audio_set_main_mute(!audio_get_main_mute());
	else
		return false;
	hud_show(HUD_SOUND, audio_get_main_mute() ? -1 : (int)((audio_get_main_volume() & 0xffff) + 8) / 16);
	hud_again();
#ifdef USE_SDL_AUDIO
	audio_tick();
#endif
	return true;
}

#if defined(__linux__) && !defined(PTOLEMY_PORTS)
// Some desktops (Q4OS Trinity with a Mac's keys; Alex, 31 Dec) keep Super+W and
// Super+Q for themselves and close the window in front: ours. The key never comes,
// only the request to close, with Command held or just let go (r93). It was meant
// for Mac OS: it gets its Command-W or Command-Q, and our window stays. Since r94
// the keyboard is ours first (keyboard_care): this is for where that fails.
static bool x_key_down(unsigned long keysym)	// X11: is this key down, whoever has the keyboard?
{
	void *lib = dlopen("libX11.so.6", RTLD_LAZY);	// without its headers, as boot_keys_poll
	if (!lib)
		return false;
	void *(*xopen)(const char *) = (void *(*)(const char *))dlsym(lib, "XOpenDisplay");
	unsigned char (*code)(void *, unsigned long) = (unsigned char (*)(void *, unsigned long))dlsym(lib, "XKeysymToKeycode");
	int (*query)(void *, char *) = (int (*)(void *, char *))dlsym(lib, "XQueryKeymap");
	int (*xclose)(void *) = (int (*)(void *))dlsym(lib, "XCloseDisplay");
	void *d = xopen && code && query && xclose ? xopen(NULL) : NULL;
	char keys[32];
	memset(keys, 0, sizeof(keys));
	unsigned char k = 0;
	if (d) {
		k = code(d, keysym);
		query(d, keys);
		xclose(d);
	}
	dlclose(lib);
	return k && (keys[k >> 3] >> (k & 7) & 1);
}

static bool desktop_took_command_w(void)
{
	const bool held = ADBKeyIsDown(0x37);
	if (!held && (!cmd_up_us || GetTicks_usec() - cmd_up_us > 300000))
		return false;
	// With Alt too (Trinity: Super+Alt+W, all the windows): Option goes with it. But
	// where Alt is Command (a PC's keyboard), Alt+F4 is no Command-W
	const bool q = x_key_down('q');
	if ((SDL_GetModState() & KMOD_ALT) && !q && !x_key_down('w'))
		return false;
	SDL_KeyboardEvent w;
	memset(&w, 0, sizeof(w));
	w.keysym.sym = q ? SDLK_q : SDLK_w;		// the key with a W on it, wherever this keyboard has it
	w.keysym.scancode = SDL_GetScancodeFromKey(w.keysym.sym);
	int code = use_keycodes ? keycode_of(w.keysym.scancode) : CODE_INVALID;
	if (code == CODE_INVALID)
		code = event2keycode(w, true);
	if (code < 0 || ADBKeyIsDown(code))
		return true;
	if (!held) ADBKeyDown(0x37);
	ADBKeyDown(code);
	ADBKeyUp(code);
	if (!held) ADBKeyUp(0x37);
	return true;
}
#endif

static void force_complete_window_refresh()
{
	if (display_type == DISPLAY_WINDOW) {
#ifdef ENABLE_VOSF
		if (use_vosf) {	// VOSF refresh
			LOCK_VOSF;
			PFLAG_SET_ALL;
			UNLOCK_VOSF;
		}
#endif
		// Ensure each byte of the_buffer_copy differs from the_buffer to force a
		// full update; in step (0.1.26), at 256 colors and more, a flag makes
		// the next comparison take every box instead (no junk in the copy)
		const VIDEO_MODE &mode = VideoMonitors[0]->get_current_mode();
		if (frame_sync && (int)VIDEO_MODE_DEPTH >= VIDEO_DEPTH_8BIT) {
			full_refresh_pending = true;
			return;
		}
		const int len = VIDEO_MODE_ROW_BYTES * VIDEO_MODE_Y;
		for (int i = 0; i < len; i++)
			the_buffer_copy[i] = !the_buffer[i];
	}
}

/*
 *  Files dropped on the window (0.1.52): the copy's progress in the title,
 *  its problems in a box (outside SDL's event callback, where drops arrive)
 */

static void host_drop_show(void)
{
	if (const char *t = HostDropNotice())
		WarningAlert(t);
	if (const char *t = SysDiskNotice())	// a USB disk's message (0.1.61)
		WarningAlert(t);
	if (const char *t = DiskNotice())		// a drive shown read-only, to protect it
		WarningAlert(t);
	char st[256];
	if (HostDropTitle(st, sizeof(st))) {
		title_status = st;
		set_window_name();
	}
}


/*
 *  SDL event handling
 */

// possible return codes for SDL-registered event watches
enum {
	EVENT_DROP_FROM_QUEUE = 0,
	EVENT_ADD_TO_QUEUE    = 1
};

// Some events need to be processed in the host-app's main thread, due to
// host-OS requirements.
//
// This function is called by SDL, whenever it generates an SDL_Event.  It has
// the ability to process events, and optionally, to prevent them from being
// added to SDL's event queue (and retrieve-able via SDL_PeepEvents(), etc.)
static int SDLCALL on_sdl_event_generated(void *userdata, SDL_Event * event)
{
	if (video_events_held)
		return EVENT_ADD_TO_QUEUE;			// the settings window's (0.1.47)
	switch (event->type) {
		case SDL_CLIPBOARDUPDATE:	// a copy on the host: clip_sdl.cpp takes it at task level (0.1.58)
			clip_host_changed = true;
			return EVENT_DROP_FROM_QUEUE;

		case SDL_DROPFILE:		// a disk image: CD-ROM; anything else: into the shared folder (0.1.52)
			HostDropItem(event->drop.file);
			// A file let go over our window makes it the active one (r71): the
			// mouse goes to Mac OS from the moment the button is released
			{
				struct stat st;
				if (sdl_window && stat(event->drop.file, &st) == 0)
					SDL_RaiseWindow(sdl_window);
			}
			SDL_free(event->drop.file);
			return EVENT_DROP_FROM_QUEUE;
			break;

		case SDL_WINDOWEVENT: {
			if (sdl_aux_window_id && event->window.windowID == sdl_aux_window_id)
				break;						// not the Mac's screen (r72)
			switch (event->window.event) {
				case SDL_WINDOWEVENT_RESIZED: {
					if (!redraw_thread_active) break;
					// Handle changes of fullscreen.  This is done here, in
					// on_sdl_event_generated() and not the main SDL_Event-processing
					// loop, in order to perform this change on the main thread.
					// (Some os'es UI APIs, such as OSX's NSWindow, are not
					// thread-safe.)
					const bool is_full = is_fullscreen(sdl_window);
					const bool adjust_fullscreen = \
						(display_type == DISPLAY_WINDOW && is_full) ||
						(display_type == DISPLAY_SCREEN && !is_full);
					if (adjust_fullscreen) {
						do_toggle_fullscreen();
						
#if __MACOSX__
						// HACK-FIX: on OSX hosts, make sure that the OSX menu
						// bar does not show up in fullscreen mode, when the
						// cursor is near the top of the screen, lest the
						// guest OS' menu bar be obscured.
						if (is_full) {
							set_menu_bar_visible_osx(false);
						}
#endif
					}
				} break;
			}
		} break;
	}
	
	return EVENT_ADD_TO_QUEUE;
}


// Stuck modifier keys (0.1.24): a shortcut that another program takes (the
// macOS Shift-Cmd-4 screenshot) can swallow the key-ups, so SDL and Mac OS
// kept Shift and Command down until they were pressed again. Checked before
// a click or a key, and when the window gets the keyboard back: if SDL has a
// modifier down while the keyboard has none, Mac OS gets the key-ups first
// (before that click or key), then SDL forgets its keys (the key-ups it then
// sends find them already up: not sent twice).
static int host_held_modifiers(void);

static void fix_stuck_modifiers(void)
{
#if defined(__MACOSX__) && SDL_VERSION_ATLEAST(2,24,0)
	if (!(SDL_GetModState() & (KMOD_SHIFT | KMOD_CTRL | KMOD_ALT | KMOD_GUI)) || !host_modifiers_up())
		return;
	keys_forgotten();
	SDL_ResetKeyboard();
#elif defined(WIN32)
	// Windows (0.1.66, Alex 16 Dec: Command stuck, Ctrl and Command mixed up):
	// the same, Mac OS's side checked, as the Windows keys' events are made by
	// the hook (SDL does not count them in its modifier state)
	static const uint8 mods[7] = { 0x37, 0x36, 0x3a, 0x38, 0x7b, 0x7c, 0x7d };
	bool mac_down = false;
	for (int i = 0; i < 7 && !mac_down; i++)
		mac_down = ADBKeyIsDown(mods[i]);
	if (!mac_down || host_held_modifiers() != 0)
		return;
	keys_forgotten();
	SDL_ResetKeyboard();
#endif
}

// Modifier keys held on the host keyboard while Mac OS starts (0.1.34). Mac
// OS reads them then: Shift = extensions off, as on a real Mac. A key already
// down when the window appears never reaches SDL (it was pressed before: no
// key event), and a window that does not get the keyboard at once gets no key
// at all: Alex's Shift, held through a Restart, never reached Mac OS (9 Dec;
// lab: Shift pressed before the window = extensions loaded). So until Mac OS's
// first idle call (the Finder is up), 60 s at most, the keyboard itself is
// read: a modifier found down goes to Mac OS once, and its release when it
// comes (even after that time). Passed on: keys already down at the first
// read (held before the start or through a Restart: no window has to have
// the keyboard), and keys pressed while our window has it. Not keys typed in
// another program meanwhile (a capital letter there would turn the
// extensions off, Command-Option would ask to rebuild the desktop).
// Control (r96; Alex, 2 Jan): also the start of our own hot keys, and UX fixer
// does not load when it finds it down. Pressed after the start, it goes to Mac OS
// only once held alone for 1.5 s, and if our window got the key itself (not on the
// word of the system alone); down since before the start, at once as the others.
// Bits: Shift 1, Control 2, Option (Alt) 4, Command (Super, Windows key) 8.
static bool boot_keys_on = false;					// the poll below decides for Control
#ifdef SHEEPSHAVER
extern uint32 idle_calls;							// emul_op.cpp
extern char boot_keys_note[320];					// sheepshaver_glue.cpp: profile line
#endif
#if !defined(WIN32) && !defined(__MACOSX__) && !defined(__HAIKU__)
#define BOOT_KEYS_X11 1
static void *bk_dpy;								// own X11 connection (no X11 headers here)
static int (*bk_query)(void *, char *);
static int (*bk_close)(void *);
#endif

#ifdef __HAIKU__
extern uint32 modifiers(void);						// Haiku's libbe (InterfaceDefs.h has its own rgb_color)
#endif

static int host_held_modifiers(void)				// -1: this host cannot tell
{
#if defined(__MACOSX__)
	return host_modifier_bits();					// utils_macosx.mm
#elif defined(WIN32)
	// The Windows keys from the hook when it runs (0.1.66: an older version's
	// hook could leave GetAsyncKeyState with a Windows key down for good, and
	// Mac OS then got it "held" at every start)
	const bool win = winkey_hooked ? (winkey_down[0] || winkey_down[1])
								   : ((GetAsyncKeyState(VK_LWIN) | GetAsyncKeyState(VK_RWIN)) & 0x8000) != 0;
	return ((GetAsyncKeyState(VK_SHIFT) & 0x8000) ? 1 : 0) | ((GetAsyncKeyState(VK_CONTROL) & 0x8000) ? 2 : 0) |
		   ((GetAsyncKeyState(VK_MENU) & 0x8000) ? 4 : 0) | (win ? 8 : 0);
#elif defined(__HAIKU__)
	const uint32 m = modifiers();					// B_SHIFT_KEY 1, B_COMMAND_KEY 2 (Alt), B_CONTROL_KEY 4, B_OPTION_KEY 0x40
	return ((m & 1) ? 1 : 0) | ((m & 4) ? 2 : 0) | ((m & 2) ? 4 : 0) | ((m & 0x40) ? 8 : 0);
#else
	// X11: libX11 is already loaded (SDL's X11 driver, GTK); none (Wayland
	// only, no $DISPLAY): -1, Mac OS then gets keys from window events only
	static bool tried;
	static unsigned char codes[4][2];
	if (!tried) {
		tried = true;
		void *lib = dlopen("libX11.so.6", RTLD_LAZY);
		void *(*xopen)(const char *) = lib ? (void *(*)(const char *))dlsym(lib, "XOpenDisplay") : NULL;
		unsigned char (*k2c)(void *, unsigned long) =
			lib ? (unsigned char (*)(void *, unsigned long))dlsym(lib, "XKeysymToKeycode") : NULL;
		bk_query = lib ? (int (*)(void *, char *))dlsym(lib, "XQueryKeymap") : NULL;
		bk_close = lib ? (int (*)(void *))dlsym(lib, "XCloseDisplay") : NULL;
		bk_dpy = xopen && k2c && bk_query && bk_close ? xopen(NULL) : NULL;
		static const unsigned long syms[4][2] = {	// keysyms Shift, Control, Alt, Super
			{0xffe1, 0xffe2}, {0xffe3, 0xffe4}, {0xffe9, 0xffea}, {0xffeb, 0xffec}};
		for (int i = 0; bk_dpy && i < 4; i++)
			for (int j = 0; j < 2; j++)
				codes[i][j] = k2c(bk_dpy, syms[i][j]);
	}
	if (!bk_dpy)
		return -1;
	char keys[32];
	bk_query(bk_dpy, keys);
	int bits = 0;
	for (int i = 0; i < 4; i++)
		for (int j = 0; j < 2; j++)
			if (codes[i][j] && (keys[codes[i][j] >> 3] & (1 << (codes[i][j] & 7))))
				bits |= 1 << i;
	return bits;
#endif
}

static void boot_keys_poll(void)
{
	static bool done;
	static int sent, seen;							// keys Mac OS got from here: still down, ever
	static int early = -1;							// down since the first read, never let go
	static Uint32 start, last, down_ms[4], up_ms[4], held_since[4], told_ms[4];
	static bool by_event[4];						// our window got the key too
	static int from_before;							// for the profile
	if (done)
		return;
	const Uint32 now = SDL_GetTicks();
	if (!start) {
		start = now ? now : 1;
		if (getenv("SSS_NO_BOOTKEYS")) {			// off: window key events only (tests)
			done = true;
			return;
		}
	}
	if (now - last < 15)							// ~60 reads a second at most
		return;
	last = now;
#ifdef SHEEPSHAVER
	const bool booting = idle_calls == 0 && now - start < 60000;
#else
	const bool booting = now - start < 60000;
#endif
	const int held = host_held_modifiers();
	if (held < 0) {
		done = true;
		return;
	}
	boot_keys_on = booting;
	early = (early < 0 ? held : early & held);		// a key let go loses its early right
	const int allowed = early | (SDL_GetKeyboardFocus() ? 0xf : 0);	// our only window has the keyboard
	bool changed = false;
	for (int i = 0; i < 4; i++) {
		const int code = host_modifier_code(1 << i);	// Shift, Control, Option, Command, as a key event would
		const int bit = 1 << i;
		bool now_down;
		if (!(held & allowed & bit) || hotkey_key)
			held_since[i] = now | 1;
		static const int sdl_mods[4] = { KMOD_SHIFT, KMOD_CTRL, KMOD_ALT, KMOD_GUI };
		if (held & allowed & bit)
			by_event[i] = by_event[i] || (SDL_GetModState() & sdl_mods[i]);
		else if (!(held & bit) && !(sent & bit))
			by_event[i] = false;
		const bool control = code == 0x36 && !(early & bit);
		if (control && !(sent & bit) && (!by_event[i] || (booting && (Sint32)(now - held_since[i]) < 1500)))
			continue;
		if ((held & allowed & bit) && (booting || control) && !(sent & bit) && !ADBKeyIsDown(code)) {
			ADBKeyDown(code);
			sent |= bit;
			seen |= bit;
			from_before = (from_before & ~bit) | (early & bit);
			down_ms[i] = now - start;
			up_ms[i] = 0;
			now_down = true;
		} else if (!(held & bit) && (sent & bit)) {
			if (ADBKeyIsDown(code))					// (not if a key event released it)
				ADBKeyUp(code);
			sent &= ~bit;
			up_ms[i] = now - start;
			now_down = false;
		} else {
			// Mac OS forgets what came before its keyboard was ready (r96: Shift held
			// since before the start loaded the extensions all the same): told again
			if (booting && (held & sent & bit) && now - told_ms[i] >= 250) {
				told_ms[i] = now;
				ADBKeyDown(code);
			}
			continue;
		}
		changed = true;
	}
#ifdef SHEEPSHAVER
	if (changed) {
		// the host's key, and what Mac OS got for it (0.1.66: "Command" was the
		// host's fourth key whatever it gave, the Windows key giving Control too)
#if defined(WIN32)
		static const char *names[4] = { "Shift", "Ctrl", "Alt", "Windows key" };
#elif defined(__MACOSX__)
		static const char *names[4] = { "Shift", "Control", "Option", "Command" };
#else
		static const char *names[4] = { "Shift", "Ctrl", "Alt", "Super" };
#endif
		char note[320] = "";
		for (int i = 0; i < 4; i++) {
			if (!(seen & (1 << i)))
				continue;
			const int code = host_modifier_code(1 << i);
			const char *mac = code == 0x36 ? "Control" : code == 0x3a ? "Option" : code == 0x37 ? "Command" : "Shift";
			char key[40];
			if (strcmp(mac, names[i]))
				snprintf(key, sizeof(key), "%s (Mac OS: %s)", names[i], mac);
			else
				snprintf(key, sizeof(key), "%s", names[i]);
			size_t l = strlen(note);
			if (!(sent & (1 << i)))
				snprintf(note + l, sizeof(note) - l, "%s%s %.1f-%.1f s", l ? ", " : "", key,
						 down_ms[i] / 1000.0, up_ms[i] / 1000.0);
			else
				snprintf(note + l, sizeof(note) - l, "%s%s from %.1f s", l ? ", " : "", key,
						 down_ms[i] / 1000.0);
			l = strlen(note);
			snprintf(note + l, sizeof(note) - l, " (%s)", from_before & (1 << i) ? "since before the start" :
					 by_event[i] ? "pressed in our window" : "no key event: the system says it is down");
		}
		memcpy(boot_keys_note, note, sizeof(note));
	}
#endif
	if (!booting && !sent) {						// done: no more reads of the keyboard
		done = true;
#ifdef BOOT_KEYS_X11
		bk_close(bk_dpy);
		bk_dpy = NULL;
#endif
	}
}

// Mouse movements are passed on once per batch of events (ShapeShiftShaver
// 0.1.43): a mouse reporting 1,000-8,000 times a second gave one Mac
// interrupt per report. The last position (or the sum of the moves while the
// mouse is captured) goes to Mac OS before any other event, so a click still
// lands where the pointer was.
static bool motion_pending = false;
static int motion_x, motion_y;
static bool motion_rel;

static void motion_flush(void)
{
	if (motion_pending) {
		motion_pending = false;
		drv->mouse_moved(motion_x, motion_y);
	}
}

#ifdef __linux__
#include "super_wayland.h"
// Super's Mac key from here when the desktop has kept it (r86): down before
// the other keys of the batch, up after them
static void super_care(bool before)
{
	static int lent = -1;
	const bool on = super_held(sdl_window) && !(SDL_GetModState() & KMOD_GUI)
		&& (SDL_GetWindowFlags(sdl_window) & SDL_WINDOW_INPUT_FOCUS);
	if (before && on && lent < 0) {
		const int code = host_modifier_code(8);
		if (!ADBKeyIsDown(code))
			ADBKeyDown(lent = code);
	} else if (!before && !on && lent >= 0) {
		ADBKeyUp(lent);
		lent = -1;
	}
}
#else
static void super_care(bool) {}
#endif

static void handle_events(void)
{
	SDL_Event events[64];
	const int n_max_events = sizeof(events) / sizeof(events[0]);
	int n_events;

	if (video_events_held)
		return;								// the settings window takes them (0.1.47)
	boot_keys_poll();
	super_care(true);
	bool close_seen = false, quit_seen = false;	// r72: see sdl_aux_window_id

	while ((n_events = SDL_PeepEvents(events, n_max_events, SDL_GETEVENT, SDL_FIRSTEVENT, SDL_LASTEVENT)) > 0) {
		input_events += n_events;			// screen at rest: compare at every VBL again
		for (int i = 0; i < n_events; i++) {
			SDL_Event & event = events[i];
			if (event.type == SDL_QUIT)
				quit_seen = true;
			if (event.type == SDL_WINDOWEVENT && sdl_aux_window_id) {
				if (event.window.windowID == sdl_aux_window_id)
					continue;				// not the Mac's screen
				if (event.window.event == SDL_WINDOWEVENT_CLOSE)
					close_seen = true;
			}

			if (event.type != SDL_MOUSEMOTION)
				motion_flush();
			
			switch (event.type) {

			// Mouse button
			case SDL_MOUSEBUTTONDOWN: {
				{	// not ours to pass: window not active, or the click that made it so
					const Uint32 bit = SDL_BUTTON(event.button.button);
					const bool activating = (focus_click & bit) && GetTicks_usec() - focus_click_us < 300000;
					focus_click &= ~bit;
					if (!mouse_to_mac() || activating) {
						click_swallowed |= bit;
						break;
					}
				}
#ifdef SHEEPSHAVER
				if (video_startup_over())		// Mac OS may change the screen size now (video.cpp);
					video_user_acted = true;	// clicks during start-up do not count (0.1.35)
#endif
				fix_stuck_modifiers();
				if (display_type == DISPLAY_SCREEN && event.button.y <= 0)
					prof_top_clicks++;
				unsigned int button = event.button.button;
				if (button == SDL_BUTTON_LEFT) {
					left_held = true;			// profiles: drags
					ADBMouseDown(0);
				}
				else if (button == SDL_BUTTON_RIGHT)
					ADBMouseDown(right_button_adb);
				else if (button == SDL_BUTTON_MIDDLE) {
					if (!middle_f13)
						ADBMouseDown(2);
					else if (!middle_f13_held) {
						middle_f13_held = true;
						ADBKeyDown(MAC_KEY_F13);
					}
				}
				break;
			}
			case SDL_MOUSEBUTTONUP: {
				unsigned int button = event.button.button;
				if (click_swallowed & SDL_BUTTON(button)) {
					click_swallowed &= ~SDL_BUTTON(button);
					break;
				}
				if (button == SDL_BUTTON_LEFT) {
					left_held = false;
					ADBMouseUp(0);
				}
				else if (button == SDL_BUTTON_RIGHT)
					ADBMouseUp(right_button_adb);
				else if (button == SDL_BUTTON_MIDDLE) {
					if (middle_f13)
						middle_f13_release();
					else
						ADBMouseUp(2);
				}
				break;
			}

			// Mouse moved: kept until the batch ends or another event comes
			case SDL_MOUSEMOTION:
				if (!mouse_to_mac())
					break;
				if (left_held)
					drag_moved = true;
				if (motion_pending && motion_rel != mouse_grabbed)
					motion_flush();
				if (mouse_grabbed) {
					motion_x = (motion_pending ? motion_x : 0) + event.motion.xrel;
					motion_y = (motion_pending ? motion_y : 0) + event.motion.yrel;
				} else if (mouse_kept) {
					kept_move(event.motion.xrel, event.motion.yrel);
					motion_x = kept_x;
					motion_y = kept_y;
				} else {
					motion_x = event.motion.x;
					motion_y = event.motion.y;
				}
				motion_rel = mouse_grabbed;
				motion_pending = true;
				break;

			case SDL_MOUSEWHEEL:
				if (!event.wheel.y || !mouse_to_mac()) break;
				if (!mouse_wheel_mode) {
					int key = (event.wheel.y < 0) ^ mouse_wheel_reverse ? 0x79 : 0x74;	// Page up/down
					ADBKeyDown(key);
					ADBKeyUp(key);
				}
				else {
					int key = (event.wheel.y < 0) ^ mouse_wheel_reverse ? 0x3d : 0x3e;	// Cursor up/down
					for (int i = 0; i < mouse_wheel_lines; i++) {
						ADBKeyDown(key);
						ADBKeyUp(key);
					}
				}
			break;

			// Keyboard
			case SDL_KEYDOWN: {
#ifdef SHEEPSHAVER
				if (video_startup_over())		// see SDL_MOUSEBUTTONDOWN
					video_user_acted = true;
#endif
#ifdef WIN32
				hotkey_track(event.key.keysym.scancode, true);
#endif
				if ((!event.key.repeat || event.key.keysym.sym == SDLK_VOLUMEUP || event.key.keysym.sym == SDLK_VOLUMEDOWN)
					&& sound_key(event.key.keysym.sym))
					break;
				if (event.key.repeat || print_screen_key(event.key.keysym.sym))
					break;
				int code = chosen_modifier(event.key.keysym.scancode);
				const bool chosen = code >= 0;
				if (!chosen && use_keycodes && event2keycode(event.key, true) != CODE_HOTKEY)
					code = keycode_of(event.key.keysym.scancode);
				if (code == CODE_INVALID)
					code = event2keycode(event.key, true);
				const int tab = event.key.keysym.scancode == SDL_SCANCODE_TAB ? 2 : 0;
				for (int i = tab; i >= 0; i -= 2) {			// all keys, Tab
					prof_keys[i]++;
					prof_keys[i + 1] += code >= 0;
				}
				if (code >= 0) {
					if (!chosen)
						code = modify_opt_cmd(code);
					if (code != 0x36 && code != 0x37 && code != 0x38 && code != 0x3a &&
						code != 0x7b && code != 0x7c && code != 0x7d)
						fix_stuck_modifiers();	// not for a modifier itself
#ifdef SHEEPSHAVER
					// Option-Tab = Mac OS's Command-Tab, its application switch
					// (r72, Alex; setting opttabswitch, on under macOS, where
					// Command-Tab is the host's): Command takes Option's place
					// until Option is let go, so each Tab goes to the next one
					if (code == 0x30 && ADBKeyIsDown(0x3a) && !ADBKeyIsDown(0x37) && PrefsFindBool("opttabswitch")) {
						ADBKeyUp(0x3a);
						ADBKeyDown(0x37);
						opt_tab_cmd = true;
					}
#endif
					if (code == 0x36 && boot_keys_on)
						;								// boot_keys_poll gives it, if it lasts
					else if (code == 0x39)
						(SDL_GetModState() & KMOD_CAPS ? ADBKeyDown : ADBKeyUp)(code);
					else if (!((code == 0x36 || code == 0x37 || code == 0x38 || code == 0x3a) &&
							   ADBKeyIsDown(code)))	// (already sent by boot_keys_poll)
						ADBKeyDown(code);
				}
				break;
			}
			case SDL_KEYUP: {
#ifdef WIN32
				hotkey_track(event.key.keysym.scancode, false);
#endif
				int code = chosen_modifier(event.key.keysym.scancode);
				const bool chosen = code >= 0;
				if (!chosen && use_keycodes && event2keycode(event.key, false) != CODE_HOTKEY)
					code = keycode_of(event.key.keysym.scancode);
				if (code == CODE_INVALID)
					code = event2keycode(event.key, false);
				if (code >= 0) {
					if (!chosen)
						code = modify_opt_cmd(code);
					if (code == 0x3a && opt_tab_cmd) {		// Option let go after Option-Tab: our Command goes
						opt_tab_cmd = false;
						if (ADBKeyIsDown(0x37))
							ADBKeyUp(0x37);
					} else
					if (code != 0x39 && ADBKeyIsDown(code))	// (not again after fix_stuck_modifiers)
						ADBKeyUp(code);
					if (code == 0x37)
						cmd_up_us = GetTicks_usec();
				}
				if (event.key.keysym.sym == hotkey_key)
					hotkey_key = 0;
				break;
			}
			
			case SDL_WINDOWEVENT: {
				switch (event.window.event) {
					// Hidden parts exposed, force complete refresh of window
					case SDL_WINDOWEVENT_EXPOSED:
						force_complete_window_refresh();
						break;
					
					// Force a complete window refresh when activating, to avoid redraw artifacts otherwise.
					case SDL_WINDOWEVENT_RESTORED:
						force_complete_window_refresh();
						break;

					case SDL_WINDOWEVENT_FOCUS_GAINED:
						host_pointer_show(host_pointer_wanted);
						keys_focus_us = GetTicks_usec();
						keyboard_care();
						fix_stuck_modifiers();
						if (mouse_grabbed) update_mouse_grab();	// SDL drops it when focus goes (0.1.68)
						else {
							// Active again: where the pointer is, once (r71); and a
							// button held now is the click that activated the window
							int gx, gy, wx, wy, ww, wh;
							focus_click = SDL_GetGlobalMouseState(&gx, &gy);
							focus_click_us = GetTicks_usec();
							SDL_GetWindowPosition(sdl_window, &wx, &wy);
							SDL_GetWindowSize(sdl_window, &ww, &wh);
							gx -= wx; gy -= wy;
							if (gx >= 0 && gy >= 0 && gx < ww && gy < wh) {
#if SDL_VERSION_ATLEAST(2, 0, 18)
								float lx = gx, ly = gy;			// window points to Mac points, as SDL does for its events
								if (sdl_renderer)
									SDL_RenderWindowToLogical(sdl_renderer, gx, gy, &lx, &ly);
								gx = (int)lx; gy = (int)ly;
#endif
								motion_x = gx; motion_y = gy;
								motion_rel = false;
								motion_pending = true;
							}
						}
						break;

					case SDL_WINDOWEVENT_FOCUS_LOST:
						host_pointer_show(host_pointer_wanted);
						keyboard_care();
						middle_f13_release();	// its button-up may go elsewhere
						break;
				}
				break;
			}

			// Window "close" widget clicked
			case SDL_QUIT:
#if defined(__linux__) && !defined(PTOLEMY_PORTS)
				if (desktop_took_command_w()) break;	// not a window to close (r93)
#endif
				if (SDL_GetModState() & (KMOD_LALT | KMOD_RALT)) break;
#ifdef SHEEPSHAVER
				// No Mac OS volume mounted yet (the "?" disk screen, a boot
				// before its first disk): nothing to close or save, and Mac
				// OS ignores the Power key there: quit at once (0.1.22: "Save
				// and Quit" in the settings window did nothing there)
				if (!ReadMacInt32(0x358)) {		// VCBQHdr.qHead: first mounted volume
					SetQuitReason("window closed, or Save and Quit, before Mac OS had a disk", QUIT_OUTSIDE);
					emerg_quit = true;
					break;
				}
				{	// Mac OS not answering (a click or key waiting 2 s, or no VBL
					// for 2 s), or a second close within a minute: the emulator's
					// thread asks whether to quit at once (0.1.27). The Power key
					// goes too: if Mac OS answers again, it asks about shutting down.
					const uint64 now = GetTicks_usec();
					// The macOS Settings window pauses Mac OS (no VBL) and its Save
					// closes the window: not a Mac OS that stopped answering (0.1.39,
					// Alex: "Wait" every time after Settings)
					const bool paused = prof_settings_open || prof_box_open
						|| (video_settings_closed_us && now - video_settings_closed_us < 3000000);
					if (input_wait_ticks > 120 || (!paused && vbl_last_us && now - vbl_last_us > 2000000)
						|| (close_last_us && now - close_last_us < 60000000))
						video_quit_ask = true;
					else
						close_asked = true;
					close_last_us = now;
				}
#endif
				ADBReleaseModifiers();	// Command + Power would be the programmer's key: Mac OS stops in MicroBug (r93)
				ADBKeyDown(0x7f);	// Power key
				ADBKeyUp(0x7f);
				break;
			}
		}
	}
	motion_flush();
	super_care(false);
	// Our window's close box with the hidden second window alive: SDL sent
	// no SDL_QUIT (it does only for its last window; SDL 3 does not count
	// hidden ones, SDL 2 does): one is put in the queue, for the next turn
	if (close_seen && !quit_seen && !SDL_HasEvent(SDL_QUIT)) {
		SDL_Event q;
		memset(&q, 0, sizeof(q));
		q.type = SDL_QUIT;
		SDL_PushEvent(&q);
	}
}


/*
 *  Window display update
 */

// Static display update (fixed frame rate, but incremental)
static void update_display_static(driver_base *drv)
{
	// Incremental update code
	int wide = 0, high = 0;
	uint32 x1, x2, y1, y2;
	const VIDEO_MODE &mode = drv->mode;
	int bytes_per_row = VIDEO_MODE_ROW_BYTES;
	uint8 *p, *p2;
	uint32 x2_clipped, wide_clipped;

	// Check for first line from top and first line from bottom that have changed
	y1 = 0;
	for (uint32 j = 0; j < VIDEO_MODE_Y; j++) {
		if (memcmp(&the_buffer[j * bytes_per_row], &the_buffer_copy[j * bytes_per_row], bytes_per_row)) {
			y1 = j;
			break;
		}
	}
	y2 = y1 - 1;
	for (uint32 j = VIDEO_MODE_Y; j-- > y1; ) {
		if (memcmp(&the_buffer[j * bytes_per_row], &the_buffer_copy[j * bytes_per_row], bytes_per_row)) {
			y2 = j;
			break;
		}
	}
	high = y2 - y1 + 1;

	// Check for first column from left and first column from right that have changed
	if (high) {
		if ((int)VIDEO_MODE_DEPTH < (int)VIDEO_DEPTH_8BIT) {
			const int src_bytes_per_row = bytes_per_row;
			const int dst_bytes_per_row = drv->s->pitch;
			const int pixels_per_byte = 8/mac_depth_of_video_depth(VIDEO_MODE_DEPTH);

			const uint32 line_len = TrivialBytesPerRow(VIDEO_MODE_X, VIDEO_MODE_DEPTH);
			
			x1 = line_len;
			for (uint32 j = y1; j <= y2; j++) {
				p = &the_buffer[j * bytes_per_row];
				p2 = &the_buffer_copy[j * bytes_per_row];
				for (uint32 i = 0; i < x1; i++) {
					if (*p != *p2) {
						x1 = i;
						break;
					}
					p++; p2++;
				}
			}
			x2 = x1;
			for (uint32 j = y1; j <= y2; j++) {
				p = &the_buffer[j * bytes_per_row];
				p2 = &the_buffer_copy[j * bytes_per_row];
				p += bytes_per_row;
				p2 += bytes_per_row;
				for (uint32 i = line_len; i > x2; i--) {
					p--; p2--;
					if (*p != *p2) {
						x2 = i;
						break;
					}
				}
			}

			x1 *= pixels_per_byte;
			x2 *= pixels_per_byte;
			wide = x2 - x1;
			x2_clipped = x2 > VIDEO_MODE_X? VIDEO_MODE_X : x2;
			wide_clipped = x2_clipped - x1;

			// Update copy of the_buffer
			if (high && wide) {

				// Lock surface, if required
				if (SDL_MUSTLOCK(drv->s))
					SDL_LockSurface(drv->s);

				// Blit to screen surface
				int si = y1 * src_bytes_per_row + (x1 / pixels_per_byte);
				int di = y1 * dst_bytes_per_row + x1;
				for (uint32 j = y1; j <= y2; j++) {
					memcpy(the_buffer_copy + si, the_buffer + si, wide / pixels_per_byte);
					Screen_blit((uint8 *)drv->s->pixels + di, the_buffer + si, wide / pixels_per_byte);
					si += src_bytes_per_row;
					di += dst_bytes_per_row;
				}

				// Unlock surface, if required
				if (SDL_MUSTLOCK(drv->s))
					SDL_UnlockSurface(drv->s);

				// Refresh display
				update_sdl_video(drv->s, x1, y1, wide_clipped, high);
			}

		} else {
			const int bytes_per_pixel = VIDEO_MODE_ROW_BYTES / VIDEO_MODE_X;
			const int dst_bytes_per_row = drv->s->pitch;

			x1 = VIDEO_MODE_X;
			for (uint32 j = y1; j <= y2; j++) {
				p = &the_buffer[j * bytes_per_row];
				p2 = &the_buffer_copy[j * bytes_per_row];
				for (uint32 i = 0; i < x1 * bytes_per_pixel; i++) {
					if (*p != *p2) {
						x1 = i / bytes_per_pixel;
						break;
					}
					p++; p2++;
				}
			}
			x2 = x1;
			for (uint32 j = y1; j <= y2; j++) {
				p = &the_buffer[j * bytes_per_row];
				p2 = &the_buffer_copy[j * bytes_per_row];
				p += bytes_per_row;
				p2 += bytes_per_row;
				for (uint32 i = VIDEO_MODE_X * bytes_per_pixel; i > x2 * bytes_per_pixel; i--) {
					p--;
					p2--;
					if (*p != *p2) {
						x2 = i / bytes_per_pixel;
						break;
					}
				}
			}
			wide = x2 - x1;

			// Update copy of the_buffer
			if (high && wide) {

				// Lock surface, if required
				if (SDL_MUSTLOCK(drv->s))
					SDL_LockSurface(drv->s);

				// Blit to screen surface
				for (uint32 j = y1; j <= y2; j++) {
					uint32 i = j * bytes_per_row + x1 * bytes_per_pixel;
					int dst_i = j * dst_bytes_per_row + x1 * bytes_per_pixel;
					memcpy(the_buffer_copy + i, the_buffer + i, bytes_per_pixel * wide);
					Screen_blit((uint8 *)drv->s->pixels + dst_i, the_buffer + i, bytes_per_pixel * wide);
				}

				// Unlock surface, if required
				if (SDL_MUSTLOCK(drv->s))
					SDL_UnlockSurface(drv->s);

				// Refresh display
				update_sdl_video(drv->s, x1, y1, wide, high);
			}
		}
	}
}

// Static display update (fixed frame rate, bounding boxes based)
// XXX use NQD bounding boxes to help detect dirty areas?
static void update_display_static_bbox(driver_base *drv)
{
	const VIDEO_MODE &mode = drv->mode;
	bool blit = (int)VIDEO_MODE_DEPTH == VIDEO_DEPTH_16BIT;

	// Boxes of 64 x 64 pixels
	const uint32 N_PIXELS = 64;

	// Lock surface, if required
	if (SDL_MUSTLOCK(drv->s))
		SDL_LockSurface(drv->s);

	// Update the surface from Mac screen. A changed box is copied whole, under
	// the lock VBLs take to show the update area (0.1.26: 16-bit conversion
	// and the area never seen half done)
	const uint32 bytes_per_row = VIDEO_MODE_ROW_BYTES;
	const uint32 bytes_per_pixel = bytes_per_row / VIDEO_MODE_X;
	const uint32 dst_bytes_per_row = drv->s->pitch;
	const bool all = full_refresh_pending;		// window exposed or restored
	full_refresh_pending = false;
	// Boxes at rest (0.1.66, see box_changed): the VBL count decides, not the
	// calls (the whole screen at rest already skips VBLs: never 6 x 6)
	const uint32 nbx = (VIDEO_MODE_X + N_PIXELS - 1) / N_PIXELS, nby = (VIDEO_MODE_Y + N_PIXELS - 1) / N_PIXELS;
	const uint32 now = vbl_ticks;
	if (box_changed.size() != nbx * nby) {
		box_changed.assign(nbx * nby, now);
		box_compared.assign(nbx * nby, now);
	}
	const bool every = all || compare_all_boxes;
	uint64 cmp_bytes = 0, cmp_boxes = 0, rested = 0;
	for (uint32 y = 0, by = 0; y < VIDEO_MODE_Y; y += N_PIXELS, by++) {
		uint32 h = N_PIXELS;
		if (h > VIDEO_MODE_Y - y)
			h = VIDEO_MODE_Y - y;
		for (uint32 x = 0, bx = 0; x < VIDEO_MODE_X; x += N_PIXELS, bx++) {
			uint32 w = N_PIXELS;
			if (w > VIDEO_MODE_X - x)
				w = VIDEO_MODE_X - x;
			const uint32 b = by * nbx + bx;
			if (!every) {
				const uint32 still = now - box_changed[b];
				const uint32 period = still >= 600 ? 6 : still >= 60 ? 3 : 1;
				if (now - box_compared[b] < period) {
					rested++;
					continue;
				}
			}
			box_compared[b] = now;
			cmp_boxes++;
			const int xs = w * bytes_per_pixel;
			const int xb = x * bytes_per_pixel;
			bool dirty = all;
			for (uint32 j = y; !dirty && j < (y + h); j++) {
				dirty = memcmp(&the_buffer[j * bytes_per_row + xb], &the_buffer_copy[j * bytes_per_row + xb], xs) != 0;
				cmp_bytes += 2 * xs;
			}
			if (!dirty)
				continue;
			box_changed[b] = now;
			refresh_changed = true;
			SDL_LockMutex(sdl_update_video_mutex);
			for (uint32 j = y; j < (y + h); j++) {
				const uint32 yb = j * bytes_per_row;
				memcpy(&the_buffer_copy[yb + xb], &the_buffer[yb + xb], xs);
				if (blit) Screen_blit((uint8 *)drv->s->pixels + j * dst_bytes_per_row + xb, the_buffer + yb + xb, xs);
			}
			SDL_Rect r = { (int)x, (int)y, (int)w, (int)h };
			SDL_UnionRect(&sdl_update_video_rect, &r, &sdl_update_video_rect);
			if (by < MAX_BANDS) {
				SDL_UnionRect(&band_rect[by], &r, &band_rect[by]);
				band_any = true;
			} else
				union_only = true;
			SDL_UnlockMutex(sdl_update_video_mutex);
		}
	}
	video_compare_bytes += cmp_bytes;
	video_boxes_compared += cmp_boxes;
	video_boxes_rested += rested;

	// Unlock surface, if required
	if (SDL_MUSTLOCK(drv->s))
		SDL_UnlockSurface(drv->s);

}


// We suggest the compiler to inline the next two functions so that it
// may specialise the code according to the current screen depth and
// display type. A clever compiler would do that job by itself though...

// NOTE: update_display_vosf is inlined too

static inline void possibly_ungrab_mouse()
{
	// Ungrab mouse if requested (something terrible has happened and we
	// want to give control back to the user)
	if (quit_full_screen) {
		quit_full_screen = false;
		if (drv)
			drv->ungrab_mouse();
	}
}

static inline void handle_palette_changes(void)
{
	LOCK_PALETTE;

	if (sdl_palette_changed) {
		sdl_palette_changed = false;
		drv->update_palette();
	}

	UNLOCK_PALETTE;
}

#ifdef ENABLE_VOSF
#if REAL_ADDRESSING || DIRECT_ADDRESSING
static void video_refresh_dga_vosf(void)
{
	// Ungrab mouse if requested
	possibly_ungrab_mouse();
	
	// Update display (VOSF variant)
	static uint32 tick_counter = 0;
	if (++tick_counter >= frame_skip) {
		tick_counter = 0;
		if (mainBuffer.dirty) {
			LOCK_VOSF;
			update_display_dga_vosf(drv);
			UNLOCK_VOSF;
		}
	}
}
#endif

static void video_refresh_window_vosf(void)
{
	// Ungrab mouse if requested
	possibly_ungrab_mouse();
	
	// Update display (VOSF variant)
	static uint32 tick_counter = 0;
	if (++tick_counter >= frame_skip) {
		tick_counter = 0;
		if (mainBuffer.dirty) {
			LOCK_VOSF;
			update_display_window_vosf(drv);
			UNLOCK_VOSF;
		}
	}
}
#endif // def ENABLE_VOSF

static void video_refresh_window_static(void)
{
	// Ungrab mouse if requested
	possibly_ungrab_mouse();

	// Update display (static variant)
	static uint32 tick_counter = 0;
	if (++tick_counter < frame_skip)
		refresh_changed = true;				// not compared: not "still" (no screen rest)
	else {
		tick_counter = 0;
		const VIDEO_MODE &mode = drv->mode;
		if ((int)VIDEO_MODE_DEPTH >= VIDEO_DEPTH_8BIT)
			update_display_static_bbox(drv);
		else {
			update_display_static(drv);
			refresh_changed = true;			// 1 to 4 bits: no rest (no change test here)
		}
	}
}


/*
 *  Thread for screen refresh, input handling etc.
 */

static void VideoRefreshInit(void)
{
	// TODO: set up specialised 8bpp VideoRefresh handlers ?
	if (display_type == DISPLAY_SCREEN) {
#if ENABLE_VOSF && (REAL_ADDRESSING || DIRECT_ADDRESSING)
		if (use_vosf)
			video_refresh = video_refresh_dga_vosf;
		else
#endif
			video_refresh = video_refresh_window_static;
	}
	else {
#ifdef ENABLE_VOSF
		if (use_vosf)
			video_refresh = video_refresh_window_vosf;
		else
#endif
			video_refresh = video_refresh_window_static;
	}
}

static inline void do_video_refresh(void)
{
	// Handle SDL events
	handle_events();

	// Update display
	video_refresh();


	// Set new palette if it was changed
	handle_palette_changes();
}

// This function is called on non-threaded platforms from a timer interrupt
void VideoRefresh(void)
{
	// We need to check redraw_thread_active to inhibit refreshed during
	// mode changes on non-threaded platforms
	if (!redraw_thread_active)
		return;

	// Process pending events and update display
	do_video_refresh();
}

const int VIDEO_REFRESH_HZ = 60;
const int VIDEO_REFRESH_DELAY = 1000000 / VIDEO_REFRESH_HZ;

#ifndef USE_CPU_EMUL_SERVICES
// Mac OS's VBL period (60.15 Hz)
const int32 MAC_VBL_US = 16625;

static int redraw_func(void *arg)
{
	uint64 start = GetTicks_usec();
	int64 ticks = 0;
	uint64 next = start + VIDEO_REFRESH_DELAY;
	uint32 compare_us = 2000;				// recent time to compare the screen
	uint32 still = 0;						// comparisons in a row without a change
	uint32 hot_vbls = 0, rest_vbls = 0;		// screen at rest (0.1.57)

	while (!redraw_thread_cancel) {

		// Wait: right after Mac OS's next VBL (20 ms at most: input and the
		// screen go on when Mac OS takes no VBL), or on our own 60 Hz clock
		bool after_vbl = false;
		if (frame_sync) {
			after_vbl = SDL_SemWaitTimeout(vbl_sem, 20) == 0;
			while (SDL_SemTryWait(vbl_sem) == 0)
				;							// VBLs missed meanwhile: one comparison
		} else {
			next += VIDEO_REFRESH_DELAY;
			int32 delay = int32(next - GetTicks_usec());
			if (delay > 0)
				Delay_usec(delay);
			else if (delay < -VIDEO_REFRESH_DELAY)
				next = GetTicks_usec();
		}
		ticks++;

		// Pause if requested (during video mode switches)
		if (thread_stop_req) {
			thread_stop_ack = true;
			continue;
		}

		if (after_vbl) {
			vbl_ticks++;
			// Input first: Mac OS draws its answer (a menu item lit, a window
			// moved one step) right after this VBL. Then the screen is compared
			// LATE in the frame, so that the answer is complete when the next VBL
			// shows it. 0.1.26 compared at once: it caught the drawing half done
			// and showed it in pieces over 2-3 frames (menu items in chunks,
			// window drags torn, 15 % of frames late). (0.1.27)
			const uint64 t0 = GetTicks_usec();
			const uint32 ev0 = input_events;
			handle_events();
			if (screen_rest) {				// screen at rest: see screen_rest above
				if (input_events != ev0 || full_refresh_pending)
					hot_vbls = 30;
				bool compare = true;
				compare_all_boxes = hot_vbls > 0;	// boxes at rest too, after input
				if (hot_vbls)
					hot_vbls--;
				else if (still >= 60)
					compare = ++rest_vbls % (still >= 600 ? 6 : 3) == 0;
				if (!compare) {
					video_compares_skipped++;
					handle_palette_changes();
					continue;
				}
			}
			int32 at = MAC_VBL_US - 2 * (int32)compare_us - 1500;	// done ~1.5 ms before the VBL
			at = at < 2000 ? 2000 : at > 13000 ? 13000 : at;
			const int32 wait = at - (int32)(GetTicks_usec() - t0);
			if (wait > 0)
				Delay_usec(wait);
			if (thread_stop_req) {
				thread_stop_ack = true;
				continue;
			}
			const uint64 t1 = GetTicks_usec();
			refresh_changed = false;
			video_refresh();
			handle_palette_changes();
			const uint64 took = GetTicks_usec() - t1;
			compare_us = (compare_us * 7 + (uint32)(took < 8000 ? took : 8000)) / 8;
			video_compares_done++;
			video_compare_us += took;
			still = refresh_changed ? 0 : still + 1;
		} else {
			// Process pending events and update display
			compare_all_boxes = true;		// own 60 Hz clock: no rest box by box
			do_video_refresh();
		}
	}

#if DEBUG
	uint64 end = GetTicks_usec();
	D(bug("%lld refreshes in %lld usec = %f refreshes/sec\n", ticks, end - start, ticks * 1000000.0 / (end - start)));
#endif
	return 0;
}
#endif


/*
 *  Record dirty area from NQD
 */

#ifdef SHEEPSHAVER
void video_set_dirty_area(int x, int y, int w, int h)
{
#ifdef ENABLE_VOSF
	const VIDEO_MODE &mode = drv->mode;
	const unsigned screen_width = VIDEO_MODE_X;
	const unsigned screen_height = VIDEO_MODE_Y;
	const unsigned bytes_per_row = VIDEO_MODE_ROW_BYTES;

	if (use_vosf) {
		vosf_set_dirty_area(x, y, w, h, screen_width, screen_height, bytes_per_row);
		return;
	}
#endif

	// XXX handle dirty bounding boxes for non-VOSF modes
}
#endif

#endif	// ends: SDL version check
