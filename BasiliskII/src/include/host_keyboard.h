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
extern bool host_keyboard_is_apple(void);
extern int apple_modifier(int i);				// Mac key printed on left/right Ctrl, Alt, Windows (0-5), -1: not Apple's
extern const char *WindowsKeyboardNote(void);	// for the profile
extern volatile bool winkey_hooked, winkey_down[2];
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
