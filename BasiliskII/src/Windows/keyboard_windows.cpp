/*
 *  keyboard_windows.cpp - the keyboard's modifier keys on Windows, for both programs
 *
 *  Basilisk II (C) 1997-2008 Christian Bauer
 *  SheepShaver (C) 1997-2008 Christian Bauer and Marc Hellwig
 *  (the hook: macemu, main_windows.cpp; ShapeShiftShaver 0.1.60 and 0.1.66)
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
 *  The hook (setting "reservewindowskey") takes the Windows keys for Mac OS
 *  before the Start menu does. r84, from Alex's Apple keyboard on a PC where
 *  another program exchanges Ctrl and the Windows key (27 Dec: both gave
 *  Command, and the right Option key gave Command and Option):
 *  - that program (PowerToys, AutoHotkey) works by a hook too, and the last
 *    one started is asked first: ours. It took the key before it could be
 *    exchanged. Now the others are asked first, and what they take is theirs:
 *    the key they send in its place comes here by itself;
 *  - AltGr comes with a left Ctrl that nobody pressed: kept from Mac OS;
 *  - an Apple keyboard's modifiers are Mac OS's as printed on its keys,
 *    whatever was exchanged, there or in Windows' registry (apple_modifier).
 *  r94 (ORCHESTRE 012): no shortcut leaves for Windows while the Mac's window
 *  has the keyboard: Alt+Tab, Alt+Esc and Ctrl+Esc are taken too. Left to
 *  Windows: Ctrl+Alt+Del and the Windows key + L (no program gets them), and
 *  Ctrl+Shift+Esc, the way out if all else fails.
 *  r96 (issues 21 to 24): Print Screen and the sound keys too; the setting works at
 *  once (the hook was decided before the settings window: two starts were needed);
 *  setting "winescape": Ctrl+Esc and Alt+Esc left to Windows, a way out of full screen.
 */

#include "sysdeps.h"

#include <windows.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>
#include <vector>

#include "my_sdl.h"
#include "prefs.h"
#include "host_keyboard.h"

#if !SDL_VERSION_ATLEAST(3, 0, 0)
#define SDL_EVENT_KEY_UP	SDL_KEYUP
#define SDL_EVENT_KEY_DOWN	SDL_KEYDOWN
#endif

#ifdef USE_SDL_VIDEO
extern SDL_Window *sdl_window;						// the Mac's screen
#endif

volatile bool winkey_hooked = false;				// the hook runs
volatile bool winkey_down[2] = { false, false };	// left and right Windows key: their real state, which
													// GetAsyncKeyState does not keep while the hook takes them
static HHOOK keyboard_hook;
static volatile bool keys_ours = false;				// setting reservewindowskey, now
static volatile bool escape_theirs = false;			// setting winescape, now

// The six modifier keys, in the order used here: left and right Ctrl, Alt, Windows
static const struct { DWORD vk, scan; } mod_keys[6] = {
	{ VK_LCONTROL, 0x1d }, { VK_RCONTROL, 0xe01d }, { VK_LMENU, 0x38 },
	{ VK_RMENU, 0xe038 }, { VK_LWIN, 0xe05b }, { VK_RWIN, 0xe05c } };
static uint8 in_registry[6] = { 0, 1, 2, 3, 4, 5 };	// the keyboard's key behind each: exchanged in Windows itself,
static volatile uint8 behind[6] = { 0, 1, 2, 3, 4, 5 };	// and by another program too
static bool apple = false;							// an Apple keyboard is there

static int by_vk(DWORD vk)
{
	if (vk == VK_CONTROL || vk == VK_MENU)		// a program may not say which side
		vk = vk == VK_CONTROL ? VK_LCONTROL : VK_LMENU;
	for (int i = 0; i < 6; i++)
		if (mod_keys[i].vk == vk)
			return i;
	return -1;
}

static int by_scan(DWORD scan)
{
	for (int i = 0; i < 6; i++)
		if (mod_keys[i].scan == scan)
			return i;
	return -1;
}

// A press goes whole to Mac OS or whole to Windows, decided at its first
// down: its up follows it, whatever has the keyboard then (0.1.66: a key
// stayed down on one side)
struct one_press {
	bool down, ours;
	bool taken(bool now)
	{
		if (now && !down) {
#ifdef USE_SDL_VIDEO
			ours = keys_ours && sdl_window && (SDL_GetWindowFlags(sdl_window) & SDL_WINDOW_INPUT_FOCUS);
#endif
		}
		down = now;
		const bool r = ours;
		if (!now)
			ours = false;
		return r;
	}
};

static LRESULT CALLBACK low_level_keyboard_hook(int nCode, WPARAM wParam, LPARAM lParam)
{
	if (nCode != HC_ACTION)
		return CallNextHookEx(keyboard_hook, nCode, wParam, lParam);

	const KBDLLHOOKSTRUCT *p = (const KBDLLHOOKSTRUCT *)lParam;
	const bool down = wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN;
	const int m = by_vk(p->vkCode);
	static one_press win[2], altgr;

	if (m == 0 && (p->scanCode & 0x200) && altgr.taken(down))	// AltGr's own left Ctrl (scan code 21d)
		return 1;

	// The other programs' hooks. A modifier pressed for real that one of them
	// takes, then a modifier made by a program: that one stands for it. (It may
	// come before CallNextHookEx returns)
	static int real = -1, made = -1;
	static bool real_taken;
	static DWORD real_time;
	const bool pressed = down && m >= 0 && !(p->scanCode & 0x200);
	const bool for_real = pressed && !(p->flags & LLKHF_INJECTED);
	if (for_real) {
		real = m;
		made = -1;
		real_taken = false;
		real_time = p->time;
	} else if (pressed)
		made = m;
	else if (down && !(p->flags & LLKHF_INJECTED))
		real = -1;
	const LRESULT theirs = CallNextHookEx(keyboard_hook, nCode, wParam, lParam);
	if (for_real) {
		real_taken = theirs != 0;
		if (!real_taken)
			behind[m] = in_registry[m];			// itself, again
	}
	if (real_taken && real >= 0 && made >= 0 && p->time - real_time < 200) {
		behind[made] = in_registry[real];
		real = made = -1;
	}
	if (theirs)
		return theirs;

	// Alt+Tab, Alt+Esc, Ctrl+Esc, and keys with a meaning of their own in Windows
	static const struct { DWORD vk; SDL_Keycode key; SDL_Scancode scan; } sys_keys[6] = {
		{ VK_TAB, SDLK_TAB, SDL_SCANCODE_TAB }, { VK_ESCAPE, SDLK_ESCAPE, SDL_SCANCODE_ESCAPE },
		{ VK_SNAPSHOT, SDLK_PRINTSCREEN, SDL_SCANCODE_PRINTSCREEN }, { VK_VOLUME_MUTE, SDLK_MUTE, SDL_SCANCODE_MUTE },
		{ VK_VOLUME_DOWN, SDLK_VOLUMEDOWN, SDL_SCANCODE_VOLUMEDOWN }, { VK_VOLUME_UP, SDLK_VOLUMEUP, SDL_SCANCODE_VOLUMEUP } };
	static one_press sys[6];
	int k = 5;
	while (k >= 0 && sys_keys[k].vk != p->vkCode)
		k--;
	if (k >= 0) {
		const bool first = down && !sys[k].down;
		const bool alt = (p->flags & LLKHF_ALTDOWN) != 0;
		const bool windows = k >= 2 || (alt && !(k == 1 && escape_theirs)) || (k == 1 && !escape_theirs && (GetAsyncKeyState(VK_CONTROL) & 0x8000) && !(GetAsyncKeyState(VK_SHIFT) & 0x8000));
		const bool ours = sys[k].taken(down);
		if (first && ours && !windows)
			sys[k].ours = false;				// the window gets it by the usual way
		else if (ours) {
			if (!down || first || k >= 4) {			// (a sound key held goes on)
				SDL_Event e;
				memset(&e, 0, sizeof(e));
				e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
#if SDL_VERSION_ATLEAST(3, 0, 0)
				e.key.key = sys_keys[k].key;
				e.key.scancode = sys_keys[k].scan;
				e.key.mod = SDL_GetModState();
#else
				e.key.keysym.sym = sys_keys[k].key;
				e.key.keysym.scancode = sys_keys[k].scan;
				e.key.keysym.mod = SDL_GetModState();
#endif
				SDL_PushEvent(&e);
			}
			return 1;
		}
	}

	if (m >= 4) {
		winkey_down[m - 4] = down;
		if (win[m - 4].taken(down)) {
			SDL_Event e;
			memset(&e, 0, sizeof(e));
			e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
#if SDL_VERSION_ATLEAST(3, 0, 0)
			e.key.key = m == 4 ? SDLK_LGUI : SDLK_RGUI;
			e.key.scancode = m == 4 ? SDL_SCANCODE_LGUI : SDL_SCANCODE_RGUI;
#else
			e.key.keysym.sym = m == 4 ? SDLK_LGUI : SDLK_RGUI;
			e.key.keysym.scancode = m == 4 ? SDL_SCANCODE_LGUI : SDL_SCANCODE_RGUI;
#endif
			SDL_PushEvent(&e);
			return 1;
		}
	}
	return 0;
}

// Every key of the whole system waits for a low-level hook, which runs in its
// thread's message loop: a thread of its own, never the emulator's (0.1.60)
static DWORD WINAPI winkey_thread(LPVOID)
{
	keyboard_hook = SetWindowsHookEx(WH_KEYBOARD_LL, low_level_keyboard_hook, GetModuleHandle(NULL), 0);
	winkey_hooked = keyboard_hook != NULL;
	MSG msg;
	while (keyboard_hook && GetMessage(&msg, NULL, 0, 0) > 0)
		;
	return 0;
}

// Keys exchanged in Windows itself ("Scancode Map": SharpKeys writes it): 8
// zero bytes, the number of entries, then for each what a key gives and the key
static void read_scancode_map(void)
{
	HKEY key;
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Control\\Keyboard Layout", 0, KEY_READ, &key) != ERROR_SUCCESS)
		return;
	BYTE b[1024];
	DWORD n = sizeof(b), type = 0;
	const bool ok = RegQueryValueExA(key, "Scancode Map", NULL, &type, b, &n) == ERROR_SUCCESS && type == REG_BINARY;
	RegCloseKey(key);
	for (DWORD i = 12; ok && i + 4 <= n; i += 4) {
		const int gives = by_scan(b[i] | b[i + 1] << 8), from = by_scan(b[i + 2] | b[i + 3] << 8);
		if (gives >= 0 && from >= 0)
			behind[gives] = in_registry[gives] = from;
	}
}

// An Apple keyboard, by its maker's number: USB 05AC, Bluetooth 05AC or 004C
static bool find_apple_keyboard(void)
{
	UINT n = 0;
	if (GetRawInputDeviceList(NULL, &n, sizeof(RAWINPUTDEVICELIST)) != 0 || n == 0)
		return false;
	std::vector<RAWINPUTDEVICELIST> list(n);
	const UINT got = GetRawInputDeviceList(&list[0], &n, sizeof(RAWINPUTDEVICELIST));
	for (UINT i = 0; got != (UINT)-1 && i < got; i++) {
		char name[512] = "";
		UINT size = sizeof(name) - 1;
		if (list[i].dwType != RIM_TYPEKEYBOARD || (int)GetRawInputDeviceInfoA(list[i].hDevice, RIDI_DEVICENAME, name, &size) <= 0)
			continue;
		for (char *c = name; *c; c++)
			*c = toupper((unsigned char)*c);
		if (strstr(name, "VID_05AC") || strstr(name, "VID&000205AC") || strstr(name, "VID&0001004C"))
			return true;
	}
	return false;
}

// The two settings as they are now: at every VBL, from the thread of the settings
void WindowsKeyboardCare(void)
{
	static bool started = false;
	keys_ours = PrefsFindBool("reservewindowskey");
	escape_theirs = PrefsFindBool("winescape");
	if (keys_ours && !started) {
		started = true;
		HANDLE t = CreateThread(NULL, 0, winkey_thread, NULL, 0, NULL);
		if (t)
			CloseHandle(t);					// it lives until the program quits
	}
}

void WindowsKeyboardInit(void)
{
	apple = find_apple_keyboard();
	read_scancode_map();
	WindowsKeyboardCare();
}

bool host_keyboard_is_apple(void)
{
	return apple;
}

// The Mac key printed on the key behind a modifier (0-5, the order above); -1:
// not an Apple keyboard
int apple_modifier(int i)
{
	static const uint8 mac[3] = { 0x36, 0x3a, 0x37 };	// Control, Option, Command
	return apple ? mac[behind[i] / 2] : -1;
}

// For the profile
const char *WindowsKeyboardNote(void)
{
	static char s[160];
	snprintf(s, sizeof(s), "%s keyboard; keys behind Windows' left Ctrl, right Ctrl, Alt, Alt, Windows, Windows: %d %d %d %d %d %d%s",
			 apple ? "Apple" : "not an Apple", behind[0], behind[1], behind[2], behind[3], behind[4], behind[5],
			 winkey_hooked ? "" : " (hook not running)");
	return s;
}
