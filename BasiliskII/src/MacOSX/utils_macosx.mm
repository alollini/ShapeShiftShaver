/*
 *	utils_macosx.mm - Mac OS X utility functions.
 *
 *  Copyright (C) 2011 Alexei Svitkine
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

#include <Cocoa/Cocoa.h>
#include "sysdeps.h"
#include <SDL.h>
#include "utils_macosx.h"

#if SDL_VERSION_ATLEAST(2, 0, 0) && !SDL_VERSION_ATLEAST(3, 0, 0)
#include <SDL_syswm.h>
#endif

#include <sys/sysctl.h>

#if SDL_VERSION_ATLEAST(2, 0, 0)
#include <Metal/Metal.h>

bool MetalIsAvailable() {
	const int EL_CAPITAN = 15; // Darwin major version of El Capitan
	char s[16];
	size_t size = sizeof(s);
	int v;
	if (sysctlbyname("kern.osrelease", s, &size, NULL, 0) || sscanf(s, "%d", &v) != 1 || v < EL_CAPITAN) return false;
	id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
	bool r = dev != nil;
	[dev release];
	return r;
}

void disable_SDL2_macosx_menu_bar_keyboard_shortcuts() {
	for (NSMenuItem * menu_item in [NSApp mainMenu].itemArray) {
		if (menu_item.hasSubmenu) {
			for (NSMenuItem * sub_item in menu_item.submenu.itemArray) {
				sub_item.keyEquivalent = @"";
				sub_item.keyEquivalentModifierMask = 0;
			}
		}
		if ([menu_item.title isEqualToString:@"View"]) {
			[[NSApp mainMenu] removeItem:menu_item];
			break;
		}
	}
}

static NSWindow *get_nswindow(SDL_Window *window) {
#if SDL_VERSION_ATLEAST(3, 0, 0)
	SDL_PropertiesID props = SDL_GetWindowProperties(window);
	return (NSWindow *)SDL_GetPointerProperty(props, "SDL.window.cocoa.window", NULL);
#else
	SDL_SysWMinfo wmInfo;
	SDL_VERSION(&wmInfo.version);
	return SDL_GetWindowWMInfo(window, &wmInfo) ? wmInfo.info.cocoa.window : nil;
#endif
}

bool is_fullscreen_osx(SDL_Window * window)
{
	if (!window) {
		return false;
	}
	
	const NSWindowStyleMask styleMask = [get_nswindow(window) styleMask];
	return (styleMask & NSWindowStyleMaskFullScreen) != 0;
}

#if !SDL_VERSION_ATLEAST(3, 0, 0)
// SDL 2's invisible cursor (a category SDL adds to NSCursor), named here so
// that it can be asked for; checked with respondsToSelector before use
@interface NSCursor (SSSFromSDL2)
+ (NSCursor *)invisibleCursor;
@end

// The host arrow over the Mac's own pointer (0.1.50; Alex, 12 Dec: "two
// pointers" when the pointer comes into the window from a side, or fast).
// SDL 2.26 hides the host pointer with an invisible cursor rectangle over the
// window's content; macOS applies it only when it sees the pointer enter that
// rectangle, and it can miss that (SDL 2.30 added the same repair on mouse
// moves, for windows on screens with a notch). Called from the video VBL, on
// the main thread, while SDL's cursor is hidden: pointer over our content and
// our window frontmost at that point -> when it has just come in, or when the
// current cursor is not the invisible one, apply the rectangles again and set
// the invisible cursor. Returns 1 when the arrow was there to put away.
int host_cursor_keep_hidden(SDL_Window *window)
{
	static bool was_inside = false;
	NSWindow *w = window ? get_nswindow(window) : nil;
	if (!w || ![w isKeyWindow] || ![NSCursor respondsToSelector:@selector(invisibleCursor)]) {
		was_inside = false;
		return 0;
	}
	NSView *v = [w contentView];
	const NSPoint p = [v convertPoint:[w mouseLocationOutsideOfEventStream] fromView:nil];
	const bool inside = NSPointInRect(p, [v bounds]);
	const bool came_in = inside && !was_inside;
	was_inside = inside;
	if (!inside)
		return 0;
	NSCursor *inv = [NSCursor invisibleCursor];
	const bool wrong = [NSCursor currentCursor] != inv;
	if (!came_in && !wrong)
		return 0;
	// Another program's window above ours at that point: its pointer, not ours
	if ([NSWindow windowNumberAtPoint:[NSEvent mouseLocation] belowWindowWithWindowNumber:0] != [w windowNumber])
		return 0;
	[w invalidateCursorRectsForView:v];
	[inv set];
	return (wrong && !came_in) ? 1 : 0;
}

// No point of the window is in view (r71): covered whole by other windows,
// minimized, on another Space, or its program hidden. macOS's own word
// (occlusionState, macOS 10.9). Main thread.
bool host_window_unseen(SDL_Window *window)
{
	NSWindow *w = window ? get_nswindow(window) : nil;
	return w && !([w occlusionState] & NSWindowOcclusionStateVisible);
}

// The window's edges for resizing it, on or off. setStyleMask upsets the chain
// in which SDL's listener hears the mouse (SDL's own SetWindowStyle does the same)
static void set_resizable(NSWindow *w, bool on)
{
	NSView *v = [w contentView];
	NSResponder *first = [w firstResponder], *next = [v nextResponder];
	const bool sdl = (id)next == (id)[w delegate];
	if (sdl)
		[v setNextResponder:nil];
	[w setStyleMask:on ? [w styleMask] | NSWindowStyleMaskResizable : [w styleMask] & ~NSWindowStyleMaskResizable];
	if (sdl && [v nextResponder] != next)
		[v setNextResponder:next];
	if ([w firstResponder] != first)
		[w makeFirstResponder:first];
}

// Full screen: a press with the pointer pushed against an edge (r79). Alex, 23
// Dec: Mac OS's menus open from the first line of points, but not once the
// pointer is pushed on against the top: macOS counts parts of a point, and the
// very edge (0.0) is where a window is resized. Since 2.24 SDL leaves its full
// screen window "resizable" (so that macOS can tile it), and macOS keeps for
// itself the presses on that edge, all four of them (SDL's issue 6994). So the
// window is not resizable while in full screen, as with SDL up to 2.0.22; it is
// again before full screen is left (host_fullscreen_leave; SDL does it too, once
// macOS has begun). What is lost: another window put beside ours in the same
// full screen (Split View). Done two seconds after the window is there, never
// while macOS is still moving it. Main thread.
static void fullscreen_edges_ours(NSWindow *w)
{
	static int seen = 0;
	const NSUInteger both = NSWindowStyleMaskFullScreen | NSWindowStyleMaskResizable;
	if (([w styleMask] & both) != both)
		seen = 0;
	else if (++seen >= 4) {
		seen = 0;
		set_resizable(w, false);
	}
}

void host_fullscreen_leave(SDL_Window *window)
{
	NSWindow *w = window ? get_nswindow(window) : nil;
	if (w && ([w styleMask] & NSWindowStyleMaskFullScreen) && !([w styleMask] & NSWindowStyleMaskResizable))
		set_resizable(w, true);
}

// Has macOS kept a press for itself? The button is down, our window is the
// active one, SDL heard nothing (r79, for the profile). x, y: where, in the
// window, from its top left corner. Main thread.
bool host_press_unheard(SDL_Window *window, double *x, double *y)
{
	if (!([NSEvent pressedMouseButtons] & 1) || SDL_GetMouseState(NULL, NULL) != 0)
		return false;
	NSWindow *w = window ? get_nswindow(window) : nil;
	if (!w || ![w isKeyWindow] || ![NSApp isActive])
		return false;
	const NSPoint p = [NSEvent mouseLocation];
	const NSRect f = [w frame];
	*x = p.x - NSMinX(f);
	*y = NSMaxY(f) - p.y;
	return true;
}

// Full screen: the first line of points (r78; Alex: with the pointer pushed
// against the top edge, Mac OS's menus did not open). To a window in full
// screen macOS adds one of its own, invisible, over the top edge: it would
// bring down the title bar there. SDL has that bar hidden, the window stays,
// and takes the mouse on the points it covers (Apple's forum, thread 772169:
// programs with an event loop of their own, as SDL's). It is told to let the
// mouse through to ours. Main thread. Returns how many were told; the last one
// is described in note, for the profile. (r79: that window lies just above the
// screen, and telling it was not the cure: see above. Kept, harmless, until a
// profile shows that no press is lost any more.)
int host_fullscreen_top(SDL_Window *window, char *note, size_t size)
{
	NSWindow *w = window ? get_nswindow(window) : nil;
	if (w)
		fullscreen_edges_ours(w);
	if (!w || !([w styleMask] & NSWindowStyleMaskFullScreen))
		return 0;
	const NSRect f = [w frame];
	int n = 0;
	for (NSWindow *o in [NSApp windows]) {
		const NSRect r = [o frame];
		if (o == w || [o ignoresMouseEvents] || [o isKindOfClass:[w class]] || [o isKindOfClass:[NSPanel class]])
			continue;							// ours, a message box, or told already
		if (NSMaxY(r) < NSMaxY(f) - 1 || NSMinX(r) > NSMidX(f) || NSMaxX(r) < NSMidX(f))
			continue;							// not over the middle of the top edge
		[o setIgnoresMouseEvents:YES];
		snprintf(note, size, "%s, %.0f x %.0f at %.0f,%.0f, screen top %.0f, %s", [NSStringFromClass([o class]) UTF8String],
				 NSWidth(r), NSHeight(r), NSMinX(r), NSMinY(r), NSMaxY(f), [o isVisible] ? "visible" : "not visible");
		n++;
	}
	return n;
}

#ifndef SHEEPSHAVER
// Basilisk II's menu > Settings... (r78; Alex looked for it: only the hotkey
// with the comma opened the window). SDL puts an item "Preferences..." there
// that does nothing. ShapeShiftShaver has its own (prefs_macosx.mm).
static void (*settings_asked)(void);

@interface SettingsMenuTarget : NSObject
- (void)openSettings:(id)sender;
@end

@implementation SettingsMenuTarget
- (void)openSettings:(id)sender
{
	if (settings_asked)
		settings_asked();
}
@end

void host_settings_menu(void (*asked)(void))
{
	NSArray *items = [[NSApp mainMenu] itemArray];
	if (settings_asked || [items count] == 0)
		return;
	for (NSMenuItem *item in [[[items objectAtIndex:0] submenu] itemArray]) {
		if ([[item title] hasPrefix:@"Preferences"] || [[item title] hasPrefix:@"Settings"]) {
			settings_asked = asked;
			[item setTitle:@"Settings\u2026"];
			[item setTarget:[[SettingsMenuTarget alloc] init]];		// (for as long as the program runs)
			[item setAction:@selector(openSettings:)];
			break;
		}
	}
}
#endif
#endif

#endif // SDL_VERSION_ATLEAST(2, 0, 0)

#if SDL_VERSION_ATLEAST(3, 0, 0) && defined(VIDEO_CHROMAKEY)

// from https://github.com/zydeco/macemu/tree/rootless/

void make_window_transparent(SDL_Window *window)
{
	if (!window) {
		return;
	}
	NSWindow *cocoaWindow = get_nswindow(window);
	static bool observing;
    if (!observing) {
		cocoaWindow.level = NSMainMenuWindowLevel + 1;
        NSNotificationCenter *nc = [NSNotificationCenter defaultCenter];
        [nc addObserverForName:NSWindowDidBecomeKeyNotification object:cocoaWindow queue:[NSOperationQueue mainQueue] usingBlock:^(NSNotification * _Nonnull note) {
            NSWindow *window = (NSWindow *)note.object;
            window.level = NSMainMenuWindowLevel + 1;
        }];
        [nc addObserverForName:NSWindowDidResignKeyNotification object:cocoaWindow queue:[NSOperationQueue mainQueue] usingBlock:^(NSNotification * _Nonnull note) {
            NSWindow *window = (NSWindow *)note.object;
            // hack for window to be sent behind new key window
            [window setIsVisible:NO];
            [window setLevel:NSNormalWindowLevel];
            [window setIsVisible:YES];
        }];
        observing = true;
    }
}

void set_mouse_ignore(SDL_Window *window, int flag) {
	if (!window) {
		return;
	}
	dispatch_async(dispatch_get_main_queue(), ^{
		get_nswindow(window).ignoresMouseEvents = flag;
	});
}

#endif // SDL_VERSION_ATLEAST(3, 0, 0) && defined(VIDEO_CHROMAKEY)

void set_menu_bar_visible_osx(bool visible)
{
	[NSMenu setMenuBarVisible:(visible ? YES : NO)];
}

// The current folder is the app's own: files named in the settings without a
// full path (ROM, disks) are found next to it. A just-downloaded copy opened
// where it was unzipped runs from a hidden read-only copy instead (see below),
// where none of them are: then the folder of the last normal start is used,
// remembered at each normal start in the app's own preferences (0.1.28). Only
// a folder the user chose is remembered: a hidden copy never writes it.
static char borrowed_folder[1024];

void set_current_directory()
{
	NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
	NSString *dir = [[[NSBundle mainBundle] bundlePath] stringByDeletingLastPathComponent];
	NSUserDefaults *defaults = [NSUserDefaults standardUserDefaults];
	if (!app_is_translocated()) {
		[defaults setObject:dir forKey:@"LastAppFolder"];
		[defaults synchronize];
	} else {
		NSString *last = [defaults stringForKey:@"LastAppFolder"];
		BOOL is_dir = NO;
		if (last && [[NSFileManager defaultManager] fileExistsAtPath:last isDirectory:&is_dir] && is_dir) {
			dir = last;
			strlcpy(borrowed_folder, [last UTF8String], sizeof(borrowed_folder));
		}
	}
	chdir([dir UTF8String]);
	[pool release];
}

// Folder used instead of a hidden copy's own, or NULL
const char *app_borrowed_folder()
{
	return borrowed_folder[0] ? borrowed_folder : NULL;
}

// Another way to the same (the caller has already gone there with chdir)
void app_set_borrowed_folder(const char *dir)
{
	strlcpy(borrowed_folder, dir, sizeof(borrowed_folder));
}

// A just-downloaded app opened where it was unzipped runs from a hidden,
// read-only copy ("App Translocation"): files next to it are not there.
bool app_is_translocated()
{
	NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
	bool t = strstr([[[NSBundle mainBundle] bundlePath] UTF8String], "/AppTranslocation/") != NULL;
	[pool release];
	return t;
}

// No Shift, Control, Option or Command key held right now: the keyboard
// itself, whichever program has it (video_sdl2.cpp: stuck modifiers after a
// shortcut another program took, such as the Shift-Cmd-4 screenshot)
bool host_modifiers_up()
{
	const NSEventModifierFlags held = [NSEvent modifierFlags];
	return !(held & (NSEventModifierFlagShift | NSEventModifierFlagControl |
					 NSEventModifierFlagOption | NSEventModifierFlagCommand));
}

// Modifier keys held on the keyboard right now, whichever program has it
// (0.1.34, video_sdl2.cpp boot_keys_poll: Shift held while Mac OS starts):
// Shift 1, Control 2, Option 4, Command 8
int host_modifier_bits()
{
	const NSEventModifierFlags held = [NSEvent modifierFlags];
	return ((held & NSEventModifierFlagShift) ? 1 : 0) | ((held & NSEventModifierFlagControl) ? 2 : 0) |
		   ((held & NSEventModifierFlagOption) ? 4 : 0) | ((held & NSEventModifierFlagCommand) ? 8 : 0);
}

// No App Nap (0.1.58): with its window hidden or minimized and no sound
// playing, macOS naps the program: timers stretched to seconds, low processor
// priority. Mac OS then stalls in the background (a print job, a copy to a
// server, the Time Manager). This activity keeps it running at the normal
// rate and still lets the computer sleep when idle (no "LatencyCritical":
// that one costs power). The token lives as long as the program.
void macos_no_app_nap()
{
	static id activity = nil;
	NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];	// called before SDL makes one
	NSProcessInfo *pi = [NSProcessInfo processInfo];
	if (activity == nil && [pi respondsToSelector:@selector(beginActivityWithOptions:reason:)])
		activity = [[pi beginActivityWithOptions:NSActivityUserInitiatedAllowingIdleSystemSleep
										  reason:@"Mac OS runs in the emulator"] retain];
	[pool release];
}
