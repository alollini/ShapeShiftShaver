/*
 *	$Id$
 *
 *	prefs_macosx.mm - Enables access to SheepShaver preferences while
 *                    SheepShaver is running (on Mac OS X).
 *
 *  Copyright (C) 2007 Alexei Svitkine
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


#include "sysdeps.h"

// The _UINT64 define is needed to guard against a typedef mismatch with Snow Leopard headers.
#define _UINT64

#include <Cocoa/Cocoa.h>
#include "VMSettingsController.h"
#include "sss_version.h"
#include "prefs.h"
#include <string.h>

// Set while the window is open before Mac OS starts (0.1.42): Save then
// starts Mac OS instead of quitting (VMSettingsController saveChanges)
bool prefs_before_boot = false;

#ifdef USE_SDL_VIDEO
#include <SDL.h>

extern volatile bool prof_settings_open;	// sheepshaver_glue.cpp: Mac OS paused (profiles, 0.1.25)
extern volatile uint64 video_settings_closed_us;	// video_sdl2.cpp: Save's quit is no freeze (0.1.39)
#else
#define SDL_VERSION_ATLEAST(a,b,c)	0
#endif

@interface SheepShaverMain : NSObject
{
	NSArray *nibObjects;
	NSWindow *prefsWindow;
}
@end

// Opens the settings window, from the menu and before boot: one window,
// loaded once (0.1.42)
static SheepShaverMain *settings_opener = nil;

@implementation SheepShaverMain


- (NSArray*) loadPrefsNibFile
{
	NSNib *nib = [[NSNib alloc] initWithNibNamed:@"VMSettingsWindow" bundle:nil];
	NSArray *objects = nil;
 
	if (![nib instantiateNibWithOwner:[VMSettingsController sharedInstance] topLevelObjects:&objects]) {
		NSLog(@"Could not load Prefs NIB file!\n");
		return nil;
	}

	NSLog(@"%lu objects loaded\n", [objects count]);

	// Release the raw nib data.
	[nib release];
 
	// Release the top-level objects so that they are just owned by the array.
	[objects makeObjectsPerformSelector:@selector(release)];

	prefsWindow = nil;
 	for (int i = 0; i < [objects count]; i++) {
		NSObject *object = [objects objectAtIndex:i];
		NSLog(@"Got %@", object);

		if ([object isKindOfClass:[NSWindow class]]) {
			prefsWindow = (NSWindow *) object;
			break;
		}
	}

	if (prefsWindow == nil) {
		NSLog(@"Could not find NSWindow in Prefs NIB file!\n");
		return nil;
	}

	return objects;
}


- (void) openPreferences:(id)sender
{
	NSAutoreleasePool *pool;

	if (nibObjects == nil) {
		nibObjects = [self loadPrefsNibFile];
		if (nibObjects == nil)
			return;
		[nibObjects retain];
	}

	pool = [[NSAutoreleasePool alloc] init];
	[prefsWindow setTitle: @"ShapeShiftShaver " SSS_VERSION " prefs"];	// the nib said "Virtual Machine Settings"
	[[VMSettingsController sharedInstance] setupGUI];
	prof_settings_open = true;		// modal on the emulator's thread: Mac OS waits meanwhile
	[NSApp runModalForWindow:prefsWindow];
	video_settings_closed_us = GetTicks_usec();
	prof_settings_open = false;
	[pool release];
}

// "New Settings Window at Start" (0.1.45): the window that is the same on
// every system opens before Mac OS starts (main_unix.cpp); the setting
// "settingswindow" is saved at once, it counts at the next start
- (void) toggleNewSettingsWindow:(id)sender
{
	const char *w = PrefsFindString("settingswindow");
	const bool on = !(w && !strcmp(w, "new"));
	PrefsReplaceString("settingswindow", on ? "new" : "classic");
	if (on)
		PrefsReplaceBool("nogui", false);		// so that it shows
	SavePrefs();
	[(NSMenuItem *)sender setState: on ? NSControlStateValueOn : NSControlStateValueOff];
}

- (BOOL)validateMenuItem:(NSMenuItem *)menuItem
{
	return YES;
}

@end

/*
 *  Settings window before Mac OS starts (0.1.42): what the check before
 *  boot found (prefs_check.h), then the window. True when saved: the
 *  settings in memory are the new ones and Mac OS starts with them
 */

bool PrefsEditorBeforeBoot(const char *notice)
{
	NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
	if (settings_opener == nil)
		settings_opener = [[SheepShaverMain alloc] init];
	NSAlert *alert = [[NSAlert alloc] init];
	[alert setMessageText: @"ShapeShiftShaver " SSS_VERSION " prefs"];
	[alert setInformativeText: [NSString stringWithUTF8String: notice]];
	[alert addButtonWithTitle: @"Open Settings"];
	[alert addButtonWithTitle: @"Quit"];
	[NSApp activateIgnoringOtherApps: YES];
	const NSModalResponse r = [alert runModal];
	[alert release];
	bool saved = false;
	if (r == NSAlertFirstButtonReturn) {
		prefs_before_boot = true;
		[settings_opener openPreferences: nil];
		prefs_before_boot = false;
		saved = ![[VMSettingsController sharedInstance] cancelWasClicked];
	}
	[pool release];
	return saved;
}

/*
 *  Initialization
 */

void prefs_init(void)
{
	NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
#if SDL_VERSION_ATLEAST(2,0,0)
	NSMenu *app_menu = [NSApp mainMenu].itemArray[0].submenu;
	for (NSMenuItem *sub_item in app_menu.itemArray) {
		if ([sub_item.title isEqualToString:@"Preferences…"] || [sub_item.title isEqualToString:@"Settings…"]) {
			if (settings_opener == nil)
				settings_opener = [[SheepShaverMain alloc] init];
			sub_item.target = settings_opener;
			sub_item.action = @selector(openPreferences:);
			// Below it: the new settings window at start, on or off (0.1.45)
			NSMenuItem *n = [[NSMenuItem alloc] initWithTitle:@"New Settings Window at Start (test)"
			                                           action:@selector(toggleNewSettingsWindow:) keyEquivalent:@""];
			n.target = settings_opener;
			const char *w = PrefsFindString("settingswindow");
			[n setState: (w && !strcmp(w, "new")) ? NSControlStateValueOn : NSControlStateValueOff];
			[app_menu insertItem:n atIndex:[app_menu indexOfItem:sub_item] + 1];
			[n release];
			break;
		}
	}
#else
	NSMenu *appMenu;
	NSMenuItem *menuItem;

	appMenu = [[[NSApp mainMenu] itemAtIndex:0] submenu];
	menuItem = [[NSMenuItem alloc] initWithTitle:@"Preferences..." action:@selector(openPreferences:) keyEquivalent:@","];
	[appMenu insertItem:menuItem atIndex:2];
	[appMenu insertItem:[NSMenuItem separatorItem] atIndex:3];
	[menuItem release];
	
	[NSApp setDelegate:[[SheepShaverMain alloc] init]];
#endif
	[pool release];
}

/*
 *  Deinitialization
 */

void prefs_exit(void)
{
}
