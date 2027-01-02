/*
 *  host_keyboard.h - this computer's keyboard, ANSI or ISO: the default of
 *  the "keyboardtype" setting (r75, issue 16)
 *
 *  ShapeShiftShaver (C) 2026 Alexandre Lollini (alollini) and contributors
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

#ifndef HOST_KEYBOARD_H
#define HOST_KEYBOARD_H

#if defined(__APPLE__)
#include <dlfcn.h>
#elif defined(_WIN32)
#include <windows.h>

// keyboard_windows.cpp (r84)
extern void WindowsKeyboardInit(void);			// at start: the Windows keys' hook, an Apple keyboard?
extern void WindowsKeyboardCare(void);			// its settings as they are now (r96)
extern bool host_keyboard_is_apple(void);
extern int apple_modifier(int i);				// Mac key printed on left/right Ctrl, Alt, Windows (0-5), -1: not Apple's
extern const char *WindowsKeyboardNote(void);	// for the profile
extern volatile bool winkey_hooked, winkey_down[2];
#elif defined(__linux__)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifndef HOST_INPUT_DEVICES					// (the lab puts others there)
#define HOST_INPUT_DEVICES "/proc/bus/input/devices"
#define HOST_HID_APPLE "/sys/module/hid_apple/parameters/"
#define HOST_MADE_BY "/sys/class/dmi/id/sys_vendor"
#endif

// The Mac key printed on left/right Ctrl, Alt, Super (0-5) of an Apple keyboard,
// -1: not Apple's (r91, Alex: Command and Option exchanged on his Mac Pro; as on
// Windows since r84). The rule is Ptolemy-Ports' (host_sdl.c, pp_modkeys), in two
// steps: a computer made by Apple has a Mac's keyboard, whoever made that one (as
// macOS sees it); anywhere, a keyboard whose maker is Apple, 05ac on a cable,
// 004c on Bluetooth. A keyboard has an A key: not a mouse nor a remote control.
// (r91 left the first step out, and knew a keyboard by the word "sysrq" among its
// handlers, absent where kernel.sysrq is 0: it failed on two computers of Alex's.)
// Two options of Linux's own driver exchange an Apple keyboard's keys before us:
// undone. Looked for once a second until found, for a keyboard that comes later
static inline char host_first_char(const char *path, const char *option = "")
{
	char name[128];
	snprintf(name, sizeof(name), "%s%s", path, option);
	FILE *f = fopen(name, "r");
	const int c = f ? fgetc(f) : '0';
	if (f)
		fclose(f);
	return c == 'Y' ? '1' : c == EOF || c == 'N' ? '0' : (char)c;
}

static inline int apple_modifier(int i)
{
	static int apple = -1;									// 2: an Apple keyboard, 1: an Apple computer
	static char ctrl_cmd = '0', opt_cmd = '0';
	static time_t looked;
	const time_t now = time(NULL);
	if (apple < 2 && now != looked) {
		looked = now;
		char line[512] = "";
		FILE *f;
		if (apple < 0) {
			apple = 0;
			if ((f = fopen(HOST_MADE_BY, "r"))) {
				apple = fgets(line, sizeof(line), f) && strstr(line, "Apple");
				fclose(f);
			}
		}
		f = fopen(HOST_INPUT_DEVICES, "r");
		for (bool its = false; f && apple < 2 && fgets(line, sizeof(line), f); )
			if (line[0] == 'I')
				its = strstr(line, "Vendor=05ac") || strstr(line, "Vendor=004c");
			else if (its && !strncmp(line, "B: KEY=", 7)) {	// its keys, a bit each, the last word first: A is 30
				const char *last = strrchr(line, ' ');
				if (strtoull(last > line + 7 ? last : line + 7, NULL, 16) >> 30 & 1)
					apple = 2;
			}
		if (f)
			fclose(f);
		if (apple == 2) {
			ctrl_cmd = host_first_char(HOST_HID_APPLE, "swap_ctrl_cmd");
			opt_cmd = host_first_char(HOST_HID_APPLE, "swap_opt_cmd");	// 2: the left keys only
		}
	}
	if (apple <= 0)
		return -1;
	int k = i / 2;												// Ctrl, Alt, Super: Control, Option, Command
	if (ctrl_cmd != '0' && k != 1)
		k = 2 - k;
	else if (k && (opt_cmd == '1' || (opt_cmd == '2' && !(i & 1))))
		k = 3 - k;
	return k == 0 ? 0x36 : k == 1 ? 0x3a : 0x37;
}
#endif

// The ADB keyboard Mac OS should be told: 2 = ANSI (United States), 5 = ISO
// (Europe and others), 0 = not known (the setting's own default stays, 5).
// With the wrong kind the key left of "1" types the other kind's character
// (video_sdl2.cpp, keycode_keyboard_type). Used for a settings file without
// a "keyboardtype" line only; the settings window shows and changes it.
static inline int host_keyboard_type(void)
{
#if defined(__APPLE__)
	// macOS knows its keyboard (HIToolbox; SDL itself asks the same). Looked
	// up at run time, so that nothing more is linked
	void *h = dlopen("/System/Library/Frameworks/Carbon.framework/Carbon", RTLD_LAZY);
	if (h == 0)
		return 0;
	unsigned char (*kbd)(void) = (unsigned char (*)(void))dlsym(h, "LMGetKbdType");
	unsigned int (*layout)(short) = (unsigned int (*)(short))dlsym(h, "KBGetLayoutType");
	if (kbd == 0 || layout == 0)
		return 0;
	const unsigned int t = layout((short)kbd());
	return t == 0x414e5349 ? 2 : t == 0x49534f20 ? 5 : 0;		// 'ANSI', 'ISO '
#elif defined(_WIN32)
	// Windows' United States layouts mean an ANSI keyboard; any other says
	// nothing sure
	return LOWORD(GetKeyboardLayout(0)) == 0x0409 ? 2 : 0;
#else
	return 0;				// Linux: nothing reliable to ask
#endif
}

#endif
