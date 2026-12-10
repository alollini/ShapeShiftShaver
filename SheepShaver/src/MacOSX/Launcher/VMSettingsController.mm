/*
 *  VMSettingsController.mm - Preferences editing in Cocoa on Mac OS X
 *
 *  Copyright (C) 2006-2010 Alexei Svitkine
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

#import "sysdeps.h"
#import "prefs.h"
#import "sss_version.h"

// The _UINT64 define is needed to guard against a typedef mismatch with Snow Leopard headers.
#define _UINT64

#import "VMSettingsController.h"
#include <algorithm>
#include <vector>

#import "DiskType.h"

#include <unistd.h>

#ifdef USE_SDL_VIDEO
#include <SDL.h>
#endif
#ifndef STANDALONE_PREFS
extern void SetQuitReason(const char *why);	// main.cpp: for the profile
#ifndef STANDALONE_PREFS
extern bool prefs_before_boot;		// prefs_macosx.mm: window shown before Mac OS starts (0.1.42)
#endif
extern void Address0State(char *state, size_t sn, char *cmd, size_t cn);	// main_unix.cpp
#endif

// NSInteger was added in 10.5 SDK.
#if MAC_OS_X_VERSION_MIN_REQUIRED < 1050
  #if __LP64__ || NS_BUILD_32_LIKE_64
    typedef long NSInteger;
  #else
    typedef int NSInteger;
  #endif
#endif

const int CDROMRefNum = -62;			// RefNum of driver

#ifdef STANDALONE_PREFS
void prefs_init()
{
}

void prefs_exit()
{
}
#endif

@implementation VMSettingsController

+ (id) sharedInstance
{
  static VMSettingsController *_sharedInstance = nil;
  if (!_sharedInstance) {
    _sharedInstance = [[VMSettingsController allocWithZone:[self zone]] init];
  }
  return _sharedInstance;
}

- (id) init
{
  self = [super initWithWindowNibName:@"VMSettingsWindow"];

  cancelWasClicked = NO;

  return self;
}

- (NSInteger) numberOfRowsInTableView: (NSTableView *) table
{
  return [diskArray count];
}

- (id) tableView: (NSTableView *) table objectValueForTableColumn: (NSTableColumn *) col row: (NSInteger) row
{
  DiskType *d = (DiskType*)[diskArray objectAtIndex:row];

  if ([[col identifier] isEqualTo:@"isCDROMcol"]) {
    return [NSString stringWithFormat:@"%d", [d isCDROM]];
  }

  return [d path];
}

- (void) tableView: (NSTableView *) table setObjectValue: (id) object forTableColumn: (NSTableColumn *) tableColumn row: (NSInteger) row
{
  if ([[tableColumn identifier] isEqual:@"isCDROMcol"]) {
    DiskType *d = (DiskType*)[diskArray objectAtIndex:row];
    [d setIsCDROM:![d isCDROM]];
  }
}

static NSString *getStringFromPrefs(const char *key)
{
  const char *value = PrefsFindString(key);
  if (value == NULL)
    return @"";
  return [NSString stringWithUTF8String: value];
}

- (void) setupGUI
{
  diskArray = [[NSMutableArray alloc] init];

  const char *dsk;
  int index = 0;
  while ((dsk = PrefsFindString("disk", index++)) != NULL) {
    DiskType *disk = [[[DiskType alloc] init] autorelease];
    [disk setPath:[NSString stringWithUTF8String: dsk ]];
    [disk setIsCDROM:NO];

    [diskArray addObject:disk];
  }

  /* Fetch all CDROMs */
  index = 0;
  while ((dsk = PrefsFindString("cdrom", index++)) != NULL) {
    NSString *path = [NSString stringWithUTF8String: dsk ];
    if (![path hasPrefix:@"/dev/"]) {
        DiskType *disk = [[[DiskType alloc] init] autorelease];
        [disk setPath:[NSString stringWithUTF8String: dsk ]];
        [disk setIsCDROM:YES];

        [diskArray addObject:disk];
    }
  }

  [disks setDataSource: self];
  [disks reloadData];

  int bootdriver = PrefsFindInt32("bootdriver"), active = 0;
  switch (bootdriver) {
    case 0: active = 0; break;
    case CDROMRefNum: active = 1; break;
  }
  [bootFrom selectItemAtIndex: active ];

  [romFile setStringValue: getStringFromPrefs("rom") ];
  [unixRoot setStringValue: getStringFromPrefs("extfs") ];
  [disableCdrom setIntValue: PrefsFindBool("nocdrom") ];
  int ramsize = PrefsFindInt32("ramsize");
  if (ramsize > 1000) ramsize >>= 20;
  [ramSize setIntValue: ramsize ];
  [ramSizeStepper setIntValue: ramsize ];

  int display_type = 0;
  int dis_width = 640;
  int dis_height = 480;

  const char *str = PrefsFindString("screen");
  if (str != NULL) {
    if (sscanf(str, "win/%d/%d", &dis_width, &dis_height) == 2)
      display_type = 0;
    else if (sscanf(str, "dga/%d/%d", &dis_width, &dis_height) == 2)
      display_type = 1;
  }

  [videoType selectItemAtIndex: display_type ];
  [width setStringValue:[NSString stringWithFormat:@"%d", dis_width]];
  [height setStringValue:[NSString stringWithFormat:@"%d", dis_height]];

  int frameskip = PrefsFindInt32("frameskip");
  int item = -1;
  switch (frameskip) {
    case 12: item = 0; break;
    case 8: item = 1; break;
    case 6: item = 2; break;
    case 4: item = 3; break;
    case 2: item = 4; break;
    case 1: item = 5; break;
    case 0: item = 6; break;
  }
  if (item >= 0)
    [refreshRate selectItemAtIndex: item ];

  [qdAccel setIntValue: PrefsFindBool("gfxaccel") ];

  [disableSound setIntValue: PrefsFindBool("nosound") ];
  [self setupChimeControls];
  [playChime setIntValue: PrefsFindBool("chime") ];
  [outDevice setStringValue: getStringFromPrefs("chimefile") ];

  [useRawKeyCodes setIntValue: PrefsFindBool("keycodes") ];
  [rawKeyCodes setStringValue: getStringFromPrefs("keycodefile") ];
  [rawKeyCodes setEnabled:[useRawKeyCodes intValue]];
  [browseRawKeyCodesButton setEnabled:[useRawKeyCodes intValue]];

  int wheelmode = PrefsFindInt32("mousewheelmode"), wheel = 0;
  switch (wheelmode) {
    case 0: wheel = 0; break;
    case 1: wheel = 1; break;
  }
  [mouseWheel selectItemAtIndex: wheel ];

  [scrollLines setIntValue: PrefsFindInt32("mousewheellines") ];
  [scrollLinesStepper setIntValue: PrefsFindInt32("mousewheellines") ];

  [ignoreIllegalMemoryAccesses setIntValue: PrefsFindBool("ignoresegv") ];
  [ignoreIllegalInstructions setIntValue: PrefsFindBool("ignoreillegal") ];
  [dontUseCPUWhenIdle setIntValue: PrefsFindBool("idlewait") ];
  [enableJIT setIntValue: PrefsFindBool("jit") ];
  [self setupProfileControls];
  [self setupAddress0Label];
  [self setupSizeMenu];
  [self setupRightButtonMenu];
  const char *rb = PrefsFindString("rightbutton");
  [rightButton selectItemAtIndex: rb && !strcmp(rb, "button2") ? 1 : 0];
  [self setupMiddleButtonMenu];
  const char *mb = PrefsFindString("middlebutton");
  [middleButton selectItemAtIndex: mb && !strcmp(mb, "button3") ? 1 : 0];
  [self setupScalingMenu];
  const char *sc = PrefsFindString("scaling");
  [scalingMenu selectItemAtIndex: sc && !strcmp(sc, "smooth") ? 1 : 0];
  [profileMode selectItemAtIndex: PrefsFindBool("profile") ? 2 : PrefsFindBool("profilenext") ? 1 : 0];
  [enable68kDREmulator setIntValue: PrefsFindBool("jit68k") ];

  [modemPort setStringValue: getStringFromPrefs("seriala") ];
  [printerPort setStringValue: getStringFromPrefs("serialb") ];
  [ethernetInterface setStringValue: getStringFromPrefs("ether") ];
}

static NSString *makeRelativeIfNecessary(NSString *path);

// Startup chime (ShapeShiftShaver). The nib's "Output Device" and "Mixer
// Device" rows are for Linux sound devices, not used on macOS: the first one
// becomes the startup sound file (with a Browse button), the second is
// hidden, and a "Play startup chime" checkbox goes beside "Disable Audio
// Output". Made once, in code (the nib is compiled).
- (void) setupChimeControls
{
  if (playChime)
    return;
  NSView *box = [disableSound superview];
  NSRect r = [disableSound frame];
  playChime = [[NSButton alloc] initWithFrame: NSMakeRect(r.origin.x + 200, r.origin.y, 220, r.size.height)];
  [playChime setButtonType: NSButtonTypeSwitch];
  [playChime setTitle: @"Play startup chime"];
  [playChime setAutoresizingMask: NSViewMinYMargin];
  [box addSubview: playChime];

  for (NSView *v in [box subviews]) {			// the two rows' labels
    if (![v isKindOfClass: [NSTextField class]] || [(NSTextField *)v isEditable])
      continue;
    NSString *label = [(NSTextField *)v stringValue];
    if ([label isEqualToString: @"Output Device:"])
      [(NSTextField *)v setStringValue: @"Startup sound:"];
    else if ([label isEqualToString: @"Mixer Device:"])
      [v setHidden: YES];
  }
  [mixDevice setHidden: YES];

  NSRect f = [outDevice frame];
  f.size.width -= 96;
  [outDevice setFrame: f];
  [[outDevice cell] setPlaceholderString: @"startup.wav (next to the app or the ROM)"];
  browseChimeButton = [[NSButton alloc] initWithFrame: NSMakeRect(f.origin.x + f.size.width + 8, f.origin.y - 6, 88, 32)];
  [browseChimeButton setTitle: @"Browse..."];
  [browseChimeButton setBezelStyle: NSBezelStyleRounded];
  [browseChimeButton setTarget: self];
  [browseChimeButton setAction: @selector(browseForChimeFileClicked:)];
  [browseChimeButton setAutoresizingMask: NSViewMinXMargin | NSViewMinYMargin];
  [box addSubview: browseChimeButton];
}

// Profiles: one pop-up made in code (the nib is compiled) in the only free
// place of "CPU Options": right of the 68k emulator checkbox, under the two
// "Ignore" checkboxes (0.1.13's two checkboxes overlapped them, Alex 5 Dec).
// The 68k checkbox gets a shorter title (same meaning) so its row has room.
- (void) setupProfileControls
{
  if (profileMode)
    return;
  NSView *box = [enable68kDREmulator superview];
  [enable68kDREmulator setTitle: @"68k DR Emulator (experimental)"];
#if defined(__x86_64__)
  // 0.1.38: allowed again on Intel processors, for tests (main_unix.cpp)
  [enable68kDREmulator setToolTip: @"Experimental, Intel processors above all: for tests on a copy of your disk; leave it off for real work. The window title says when it is on."];
#endif
  NSRect dr = [enable68kDREmulator frame];
  const CGFloat textEnd = dr.origin.x + [enable68kDREmulator fittingSize].width + 12;
  CGFloat x = [ignoreIllegalInstructions frame].origin.x;
  if (x < textEnd)
    x = textEnd;
  CGFloat w = [box frame].size.width - x - 8;
  if (w > 220)
    w = 220;
  if (w < 150)
    w = 150;
  const CGFloat h = 22;
  NSRect f = NSMakeRect(x, dr.origin.y + (dr.size.height - h) / 2, w, h);
  profileMode = [[NSPopUpButton alloc] initWithFrame: f pullsDown: NO];
  [[profileMode cell] setControlSize: NSControlSizeSmall];
  [profileMode setFont: [NSFont systemFontOfSize: [NSFont systemFontSizeForControlSize: NSControlSizeSmall]]];
  [profileMode addItemsWithTitles: @[@"No profile", @"Profile the next session", @"Profile every session"]];
  [profileMode setAutoresizingMask: NSViewMinYMargin];
  [box addSubview: profileMode];
}

// Memory at address 0 (0.1.30, Alex): shown, never switched. macOS has
// nothing to switch (Apple silicon does not need it; Intel Macs redirect Mac
// OS's low memory), so one bold line: in the free row between the ROM file
// and the Volumes box (y 104-121 of the first tab), made in code.
- (void) setupAddress0Label
{
#ifndef STANDALONE_PREFS
  if (address0Label)
    return;
  char state[200], cmd[200];
  Address0State(state, sizeof(state), cmd, sizeof(cmd));
  NSView *v = [romFile superview];
  address0Label = [[NSTextField alloc] initWithFrame: NSMakeRect(14, 104, [v frame].size.width - 28, 17)];
  [address0Label setStringValue: [NSString stringWithUTF8String: state]];
  [address0Label setFont: [NSFont boldSystemFontOfSize: [NSFont systemFontSizeForControlSize: NSControlSizeSmall]]];
  [address0Label setBezeled: NO];
  [address0Label setDrawsBackground: NO];
  [address0Label setEditable: NO];
  [address0Label setSelectable: YES];
  [address0Label setToolTip: @"Linux computers can let ShapeShiftShaver put Mac OS's low memory at address 0 (fastest). On a Mac there is nothing to set."];
  [address0Label setAutoresizingMask: NSViewMinYMargin];
  [v addSubview: address0Label];
#endif
}

// Common window sizes (0.1.20, Alex): a pull-down right of Width and Height
// that fills both; any other size can still be typed in them (1365 x 768).
// Apple's classic sizes, this screen's own shape at 624, 720, 768 and 870
// lines (screens wider than 4:3, width to the nearest multiple of 8), half
// this screen; only sizes that fit (the same list as on Linux). Free place:
// the Video box ends its controls at x 347 of 516.
- (void) setupSizeMenu
{
  if (sizeMenu)
    return;
  NSView *box = [width superview];
  NSRect wf = [width frame];
  NSRect f = NSMakeRect(wf.origin.x + wf.size.width + 10, wf.origin.y, 150, wf.size.height);
  const CGFloat room = [box frame].size.width - 6 - f.origin.x;
  if (room < 90)
    return;							// no room: typing still works
  if (f.size.width > room)
    f.size.width = room;
  sizeMenu = [[NSPopUpButton alloc] initWithFrame: f pullsDown: YES];
  [sizeMenu addItemWithTitle: @"Common sizes"];	// a pull-down shows its first item as title
  NSRect scr = [[NSScreen mainScreen] frame];		// points, as SDL sees the desktop
  const int sw = (int)scr.size.width, sh = (int)scr.size.height;
  static const int apple[][2] = { {640, 480}, {800, 600}, {832, 624}, {1024, 768}, {1152, 870}, {1280, 1024}, {1600, 1200} };
  std::vector<std::pair<int, int> > v;			// height, width
  for (size_t i = 0; i < sizeof(apple) / sizeof(apple[0]); i++)
    if (apple[i][0] <= sw && apple[i][1] <= sh)
      v.push_back(std::make_pair(apple[i][1], apple[i][0]));
  if (sh > 0 && sw * 10 > sh * 14) {
    static const int wide_h[4] = { 624, 720, 768, 870 };
    for (int i = 0; i < 4; i++) {
      const int h = wide_h[i];
      const int w = (int)(((long long)h * sw + 4 * sh) / (8 * sh)) * 8;
      if (w <= sw && h <= sh)
        v.push_back(std::make_pair(h, w));
    }
  }
  if (sw / 2 >= 640)
    v.push_back(std::make_pair(sh / 2, (sw / 2) & ~7));
  std::sort(v.begin(), v.end());
  v.erase(std::unique(v.begin(), v.end()), v.end());
  for (size_t i = 0; i < v.size(); i++)
    [sizeMenu addItemWithTitle: [NSString stringWithFormat: @"%d x %d", v[i].second, v[i].first]];
  [sizeMenu setTarget: self];
  [sizeMenu setAction: @selector(sizeChosen:)];
  [sizeMenu setAutoresizingMask: NSViewMinYMargin];
  [box addSubview: sizeMenu];
}

// Right mouse button (0.1.23, Alex): "Ctrl-click" (default: Mac OS's
// contextual menus: Empty Trash, Show Original...) or "Button 2" (a second
// ADB button, SheepShaver's way, for programs and drivers that read it).
// In code, like the menus above: right of "Lines to Scroll", where the
// Mouse/Keyboard box has room (its controls end at x 223 of 516 there).
- (void) setupRightButtonMenu
{
  if (rightButton)
    return;
  NSView *box = [mouseWheel superview];
  const NSRect st = [scrollLinesStepper frame], lines = [scrollLines frame];
  NSTextField *label = [[NSTextField alloc] initWithFrame: NSZeroRect];
  [label setStringValue: @"Right Mouse Button:"];
  [label setEditable: NO];
  [label setSelectable: NO];
  [label setBordered: NO];
  [label setDrawsBackground: NO];
  [label setFont: [NSFont systemFontOfSize: [NSFont systemFontSize]]];
  const NSSize ls = [label fittingSize];
  const CGFloat x = st.origin.x + st.size.width + 16;
  const CGFloat px = x + ls.width + 4;
  CGFloat pw = [box frame].size.width - 8 - px;
  if (pw > 150)
    pw = 150;
  if (pw < 100)
    return;							// no room: the settings file still has it
  [label setFrame: NSMakeRect(x, lines.origin.y + (lines.size.height - ls.height) / 2, ls.width, ls.height)];
  [label setAutoresizingMask: NSViewMinYMargin];
  [box addSubview: label];
  rightButton = [[NSPopUpButton alloc] initWithFrame:
    NSMakeRect(px, lines.origin.y + (lines.size.height - 26) / 2, pw, 26) pullsDown: NO];
  [rightButton addItemsWithTitles: @[@"Ctrl-click", @"Button 2"]];
  [rightButton setToolTip: @"Ctrl-click opens Mac OS's contextual menus (Empty Trash, Show Original...). "
                           @"Button 2 is SheepShaver's way: a second mouse button, for programs that read it."];
  [rightButton setAutoresizingMask: NSViewMinYMargin];
  [box addSubview: rightButton];
}

// Middle button (0.1.25): on the mouse wheel row, right of its menu (free
// in the nib from x 330 to 516); the longest label leaving the menu 90 points
- (void) setupMiddleButtonMenu
{
  if (middleButton)
    return;
  NSView *box = [mouseWheel superview];
  const NSRect wheel = [mouseWheel frame];
  const CGFloat x = wheel.origin.x + wheel.size.width + 12;
  NSTextField *label = [[NSTextField alloc] initWithFrame: NSZeroRect];
  [label setEditable: NO];
  [label setSelectable: NO];
  [label setBordered: NO];
  [label setDrawsBackground: NO];
  [label setFont: [NSFont systemFontOfSize: [NSFont systemFontSize]]];
  NSSize ls = NSZeroSize;
  CGFloat px = 0, pw = 0;
  for (NSString *t in @[@"Middle Mouse Button:", @"Middle Button:", @"Middle:"]) {
    [label setStringValue: t];
    ls = [label fittingSize];
    px = x + ls.width + 4;
    pw = [box frame].size.width - 8 - px;
    if (pw >= 90)
      break;
  }
  if (pw > 150)
    pw = 150;
  if (pw < 90)
    return;							// no room: the settings file still has it
  [label setFrame: NSMakeRect(x, wheel.origin.y + (wheel.size.height - ls.height) / 2, ls.width, ls.height)];
  [label setAutoresizingMask: NSViewMinYMargin];
  [box addSubview: label];
  middleButton = [[NSPopUpButton alloc] initWithFrame:
    NSMakeRect(px, wheel.origin.y, pw, wheel.size.height) pullsDown: NO];
  [middleButton addItemsWithTitles: @[@"F13 Key", @"Button 3"]];
  [middleButton setToolTip: @"F13 is a key Mac OS programs can use as a hot key (DragThing, QuicKeys...). "
                            @"Button 3 is SheepShaver's way: a third mouse button."];
  [middleButton setAutoresizingMask: NSViewMinYMargin];
  [box addSubview: middleButton];
}

// Scaling (0.1.39, 0.1.40; Alex: full screen looked bad at every size but
// the whole multiples): Sharp or Smooth for the other sizes, on the Video
// Type row right of its menu (free in the nib from x 347 to 516 in the Video
// Settings box), and a short note on the Refresh Rate row below it
- (void) setupScalingMenu
{
  if (scalingMenu)
    return;
  NSView *box = [videoType superview];
  const NSRect vt = [videoType frame];
  const CGFloat x = vt.origin.x + vt.size.width + 12;
  NSTextField *label = [[NSTextField alloc] initWithFrame: NSZeroRect];
  [label setStringValue: @"Scaling:"];
  [label setEditable: NO];
  [label setSelectable: NO];
  [label setBordered: NO];
  [label setDrawsBackground: NO];
  [label setFont: [NSFont systemFontOfSize: [NSFont systemFontSize]]];
  const NSSize ls = [label fittingSize];
  const CGFloat px = x + ls.width + 4;
  CGFloat pw = [box frame].size.width - 8 - px;
  if (pw > 150)
    pw = 150;
  if (pw < 80)
    return;							// no room: the settings file still has it
  [label setFrame: NSMakeRect(x, vt.origin.y + (vt.size.height - ls.height) / 2, ls.width, ls.height)];
  [label setAutoresizingMask: NSViewMinYMargin];
  [box addSubview: label];
  scalingMenu = [[NSPopUpButton alloc] initWithFrame:
    NSMakeRect(px, vt.origin.y, pw, vt.size.height) pullsDown: NO];
  [scalingMenu addItemsWithTitles: @[@"Sharp", @"Smooth"]];
  [scalingMenu setToolTip: @"How the Mac screen is enlarged in full screen (or a bigger window) when the size "
                           @"is not an exact multiple. Sharp: whole pixels, then smoothly to the screen's size: "
                           @"even and crisp. Smooth: one soft step, for games and pictures."];
  [scalingMenu setAutoresizingMask: NSViewMinYMargin];
  [box addSubview: scalingMenu];
  if (refreshRate && [refreshRate superview] == box) {
    const NSRect rr = [refreshRate frame];
    NSTextField *note = [[NSTextField alloc] initWithFrame:
      NSMakeRect(x, rr.origin.y - 1, [box frame].size.width - 8 - x, rr.size.height + 2)];	// two lines
    [note setStringValue: @"Exact multiples (x1, x2, x3) always use whole pixels."];
    [note setEditable: NO];
    [note setSelectable: NO];
    [note setBordered: NO];
    [note setDrawsBackground: NO];
    [note setFont: [NSFont systemFontOfSize: 10]];
    [note setTextColor: [NSColor secondaryLabelColor]];
    [[note cell] setWraps: YES];
    [[note cell] setLineBreakMode: NSLineBreakByWordWrapping];
    [note setAutoresizingMask: NSViewMinYMargin];
    [box addSubview: note];
  }
}

- (void) sizeChosen: (id) sender
{
  int w, h;
  if (sscanf([[[sizeMenu selectedItem] title] UTF8String], "%d x %d", &w, &h) == 2) {
    [width setStringValue: [NSString stringWithFormat: @"%d", w]];
    [height setStringValue: [NSString stringWithFormat: @"%d", h]];
  }
}

- (IBAction) browseForChimeFileClicked: (id) sender
{
  NSOpenPanel *open = [NSOpenPanel openPanel];
  [open setCanChooseDirectories:NO];
  [open setAllowsMultipleSelection:NO];
  if ([open runModal] == NSModalResponseOK)
    [outDevice setStringValue: makeRelativeIfNecessary([[open URL] path])];
}

- (void) editSettingsFor: (NSString *) vmdir sender: (id) sender
{
  chdir([vmdir fileSystemRepresentation]);
  AddPrefsDefaults();
  AddPlatformPrefsDefaults();
  LoadPrefs([vmdir fileSystemRepresentation]);
  NSWindow *window = [self window];
  [window setTitle: @"ShapeShiftShaver " SSS_VERSION " prefs"];
  [self setupGUI];
  [NSApp runModalForWindow:window];
}

- (void) editSettingsForNewVM: (NSString *) vmdir sender: (id) sender
{
  chdir([vmdir fileSystemRepresentation]);
  AddPrefsDefaults();
  AddPlatformPrefsDefaults();
  LoadPrefs([vmdir fileSystemRepresentation]);
  PrefsReplaceString("screen", "win/800/600");
  PrefsReplaceString("extfs", "");
  PrefsReplaceString("ether", "slirp");
  PrefsReplaceInt32("ramsize", 64 << 20);
  PrefsReplaceInt32("frameskip", 2);
  PrefsReplaceBool("jit", true);
  NSWindow *window = [self window];
  [window setTitle: @"ShapeShiftShaver " SSS_VERSION " prefs"];
  [self setupGUI];
  [NSApp runModalForWindow:window];
}

static NSString *makeRelativeIfNecessary(NSString *path)
{
  char cwd[1024], filename[1024];
  int cwdlen;
  strlcpy(filename, [path fileSystemRepresentation], sizeof(filename));
  getcwd(cwd, sizeof(cwd));
  cwdlen = strlen(cwd);
  if (!strncmp(cwd, filename, cwdlen)) {
    if (cwdlen >= 0 && cwd[cwdlen-1] != '/')
      cwdlen++;
    return [NSString stringWithUTF8String: filename + cwdlen];
  }
  return path;
}

- (IBAction) addDisk: (id) sender
{
  NSOpenPanel *open = [NSOpenPanel openPanel];
  [open setCanChooseDirectories:YES];
  [open setAccessoryView:isCDROM];
  [open setAllowsMultipleSelection:NO];
  [open setTreatsFilePackagesAsDirectories:YES];
  [open beginSheetForDirectory: [[NSFileManager defaultManager] currentDirectoryPath]
                          file: @"Unknown"
                modalForWindow: [self window]
                 modalDelegate: self
                didEndSelector: @selector(_addDiskEnd: returnCode: contextInfo:)
                   contextInfo: nil];
}

- (void) _addDiskEnd: (NSOpenPanel *) open returnCode: (int) theReturnCode contextInfo: (void *) theContextInfo
{
  if (theReturnCode == NSOKButton) {
    DiskType *d = [[[DiskType alloc] init] autorelease];
    [d setPath:makeRelativeIfNecessary([open filename])];

    [d setIsCDROM:([isCDROMcheckbox state] == NSOnState)];

    [diskArray addObject: d]; 
    [disks reloadData];
  }
}

- (IBAction) removeDisk: (id) sender
{
  int selectedRow = [disks selectedRow];
  if (selectedRow >= 0) {
    [diskArray removeObjectAtIndex: selectedRow];
    [disks reloadData];
  }
}

- (IBAction) createDisk: (id) sender
{
  NSSavePanel *save = [NSSavePanel savePanel];
  [save setAccessoryView: diskSaveSize];
  [save setTreatsFilePackagesAsDirectories:YES];
  [save beginSheetForDirectory: [[NSFileManager defaultManager] currentDirectoryPath]
                          file: @"New.dsk"
                modalForWindow: [self window]
                 modalDelegate: self
                didEndSelector: @selector(_createDiskEnd: returnCode: contextInfo:)
                   contextInfo: nil];
}

- (void) _createDiskEnd: (NSSavePanel *) save returnCode: (int) theReturnCode contextInfo: (void *) theContextInfo
{
  if (theReturnCode == NSOKButton) {
    int size = [diskSaveSizeField intValue];
    if (size >= 0 && size <= 10000) {
      char cmd[1024];
      snprintf(cmd, sizeof(cmd), "dd if=/dev/zero \"of=%s\" bs=1024k count=%d", [[save filename] UTF8String], [diskSaveSizeField intValue]);
      int ret = system(cmd);
      if (ret == 0) {
        DiskType *d = [[[DiskType alloc] init] autorelease];
        [d setPath:makeRelativeIfNecessary([save filename])];
        [d setIsCDROM:NO];

        [diskArray addObject: d];
        [disks reloadData];
      }
    }
  }
  [(NSData *)theContextInfo release];
}

- (IBAction) useRawKeyCodesClicked: (id) sender
{
  [rawKeyCodes setEnabled:[useRawKeyCodes intValue]];
  [browseRawKeyCodesButton setEnabled:[useRawKeyCodes intValue]];
}

- (IBAction) browseForROMFileClicked: (id) sender
{
  NSOpenPanel *open = [NSOpenPanel openPanel];
  [open setCanChooseDirectories:NO];
  [open setAllowsMultipleSelection:NO];
  [open setTreatsFilePackagesAsDirectories:YES];
  [open beginSheetForDirectory: @""
                          file: [romFile stringValue]
                modalForWindow: [self window]
                 modalDelegate: self
                didEndSelector: @selector(_browseForROMFileEnd: returnCode: contextInfo:)
                   contextInfo: nil];
}

- (void) _browseForROMFileEnd: (NSOpenPanel *) open returnCode: (int) theReturnCode contextInfo: (void *) theContextInfo
{
  if (theReturnCode == NSOKButton) {
    [romFile setStringValue: makeRelativeIfNecessary([open filename])];
  }
}

- (IBAction) browseForUnixRootClicked: (id) sender
{
  NSOpenPanel *open = [NSOpenPanel openPanel];
  [open setCanChooseDirectories:YES];
  [open setCanChooseFiles:NO];
  [open setAllowsMultipleSelection:NO];
  [open beginSheetForDirectory: @""
                          file: [unixRoot stringValue]
                modalForWindow: [self window]
                 modalDelegate: self
                didEndSelector: @selector(_browseForUnixRootEnd: returnCode: contextInfo:)
                   contextInfo: nil];
}

- (void) _browseForUnixRootEnd: (NSOpenPanel *) open returnCode: (int) theReturnCode contextInfo: (void *) theContextInfo
{
  if (theReturnCode == NSOKButton) {
    [unixRoot setStringValue: makeRelativeIfNecessary([open filename])];
  }
}

- (IBAction) browseForKeyCodesFileClicked: (id) sender
{
  NSOpenPanel *open = [NSOpenPanel openPanel];
  [open setCanChooseDirectories:NO];
  [open setAllowsMultipleSelection:NO];
  [open setTreatsFilePackagesAsDirectories:YES];
  [open beginSheetForDirectory: @""
                          file: [unixRoot stringValue]
                modalForWindow: [self window]
                 modalDelegate: self
                didEndSelector: @selector(_browseForKeyCodesFileEnd: returnCode: contextInfo:)
                   contextInfo: nil];
}

- (void) _browseForKeyCodesFileEnd: (NSOpenPanel *) open returnCode: (int) theReturnCode contextInfo: (void *) theContextInfo
{
  if (theReturnCode == NSOKButton) {
    [rawKeyCodes setStringValue: makeRelativeIfNecessary([open filename])];
  }
}

- (void) cancelEdit: (id) sender
{
#ifdef STANDALONE_PREFS
  PrefsExit();
#endif
  [[self window] close];
  [NSApp stopModal];
  cancelWasClicked = YES;
}

- (void) saveChanges: (id) sender
{
  // Remove all disks
  while (PrefsFindString("disk"))
    PrefsRemoveItem("disk");
  // Remove all cdroms (but keep the ones in /dev/)
  const char *path;
  int index = 0;
  while ((path = PrefsFindString("cdrom", index)) != NULL) {
    NSString *p = [NSString stringWithUTF8String: path];
    if (![p hasPrefix:@"/dev/"]) {
      PrefsRemoveItem("cdrom", index);
    } else {
      // only increase the index if the current entry has not been deleted
      // if it has been deleted, the next entry is on the current entrys index
      index++;
    }
  }

  // Write all disks
  for (int i = 0; i < [diskArray count]; i++) {
    DiskType *d = [diskArray objectAtIndex:i];
    PrefsAddString([d isCDROM] ? "cdrom" : "disk", [[d path] UTF8String]);
  }

  PrefsReplaceInt32("bootdriver", ([bootFrom indexOfSelectedItem] == 1 ? CDROMRefNum : 0));
  PrefsReplaceString("rom", [[romFile stringValue] UTF8String]);
  PrefsReplaceString("extfs", [[unixRoot stringValue] UTF8String]);
  PrefsReplaceBool("nocdrom", [disableCdrom intValue]);
  PrefsReplaceInt32("ramsize", [ramSize intValue] << 20);

  char pref[256];
  snprintf(pref, sizeof(pref), "%s/%d/%d", [videoType indexOfSelectedItem] == 0 ? "win" : "dga", [width intValue], [height intValue]);
  PrefsReplaceString("screen", pref);

  int rate = 8;
  switch ([refreshRate indexOfSelectedItem]) {
    case 0: rate = 12; break;
    case 1: rate = 8; break;
    case 2: rate = 6; break;
    case 3: rate = 4; break;
    case 4: rate = 2; break;
    case 5: rate = 1; break;
    case 6: rate = 0; break;
  }
  PrefsReplaceInt32("frameskip", rate);
  PrefsReplaceBool("gfxaccel", [qdAccel intValue]);

  PrefsReplaceBool("nosound", [disableSound intValue]);
  PrefsReplaceBool("chime", [playChime intValue]);
  if ([[outDevice stringValue] length])
    PrefsReplaceString("chimefile", [[outDevice stringValue] UTF8String]);
  else
    PrefsRemoveItem("chimefile");

  PrefsReplaceBool("keycodes", [useRawKeyCodes intValue]);
  PrefsReplaceString("keycodefile", [[rawKeyCodes stringValue] UTF8String]);

  PrefsReplaceInt32("mousewheelmode", [mouseWheel indexOfSelectedItem]);
  PrefsReplaceInt32("mousewheellines", [scrollLines intValue]);
  if (rightButton)
    PrefsReplaceString("rightbutton", [rightButton indexOfSelectedItem] == 1 ? "button2" : "ctrlclick");
  if (middleButton)
    PrefsReplaceString("middlebutton", [middleButton indexOfSelectedItem] == 1 ? "button3" : "f13");
  if (scalingMenu) {
    PrefsReplaceString("scaling", [scalingMenu indexOfSelectedItem] == 1 ? "smooth" : "sharp");
    PrefsReplaceBool("scale_nearest", false);	// old nearest-neighbour line: ignored since 0.1.40
  }

  PrefsReplaceBool("ignoresegv", [ignoreIllegalMemoryAccesses intValue]);
  PrefsReplaceBool("ignoreillegal", [ignoreIllegalInstructions intValue]);
  PrefsReplaceBool("idlewait", [dontUseCPUWhenIdle intValue]);
  PrefsReplaceBool("jit", [enableJIT intValue]);
  PrefsReplaceBool("jit68k", [enable68kDREmulator intValue]);
  if (profileMode) {
    const NSInteger m = [profileMode indexOfSelectedItem];
    PrefsReplaceBool("profilenext", m == 1);
    PrefsReplaceBool("profile", m == 2);
  }

  PrefsReplaceString("seriala", [[modemPort stringValue] UTF8String]);
  PrefsReplaceString("serialb", [[printerPort stringValue] UTF8String]);
  PrefsReplaceString("ether", [[ethernetInterface stringValue] UTF8String]);
  SavePrefs();
#ifdef STANDALONE_PREFS
  PrefsExit();
#endif

  [[self window] close];
  [NSApp stopModal];
  cancelWasClicked = NO;

  // quit (the profile says why: the session looked stopped otherwise),
  // except before Mac OS starts: it then starts with these settings (0.1.42)
#ifndef STANDALONE_PREFS
  if (prefs_before_boot)
    return;
  SetQuitReason("settings saved: ShapeShiftShaver quits so they apply at the next start");
#endif
#ifdef USE_SDL_VIDEO
  SDL_Event event;
#if SDL_VERSION_ATLEAST(3, 0, 0)
  event.type = SDL_EVENT_QUIT;
#else
  event.type = SDL_QUIT;
#endif
  SDL_PushEvent(&event);
#endif
}

- (BOOL) cancelWasClicked
{
  return cancelWasClicked;
}

- (void) dealloc
{
  [super dealloc];
}

@end

