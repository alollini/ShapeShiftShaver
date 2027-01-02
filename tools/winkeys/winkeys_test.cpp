// winkeys_test.cpp - keyboard_windows.cpp (r84) without a keyboard: Windows'
// events are made here, and the other programs' hooks (one that exchanges Ctrl
// and the Windows key, as PowerToys does), the registry, the list of keyboards.
// Built with MinGW, run on Windows or Wine: run.sh. Exit 1 on a fault.
#include "sysdeps.h"
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <SDL.h>
#undef main						// (sdl2-config: -Dmain=SDL_main)

SDL_Window *sdl_window = (SDL_Window *)1;
static bool focus = true;
static int pushed_key[8], pushed_down[8], n_pushed;
static int test_push(SDL_Event *e) { pushed_key[n_pushed & 7] = e->key.keysym.scancode; pushed_down[n_pushed++ & 7] = e->type == SDL_KEYDOWN; return 1; }
static Uint32 test_flags(SDL_Window *) { return focus ? SDL_WINDOW_INPUT_FOCUS : 0; }

static const char *keyboard_name;				// the one keyboard of this computer
static UINT test_list(RAWINPUTDEVICELIST *l, UINT *n, UINT) { if (!l) { *n = 2; return 0; } l[0].hDevice = 0; l[0].dwType = RIM_TYPEMOUSE; l[1].hDevice = (HANDLE)1; l[1].dwType = RIM_TYPEKEYBOARD; return 2; }
static UINT test_info(HANDLE, UINT, char *name, UINT *size) { strncpy(name, keyboard_name, *size); return (UINT)strlen(keyboard_name) + 1; }
static BYTE map[64]; static DWORD map_len;		// "Scancode Map"
static LONG test_open(HKEY, const char *, DWORD, REGSAM, HKEY *k) { *k = (HKEY)1; return ERROR_SUCCESS; }
static LONG test_query(HKEY, const char *, DWORD *, DWORD *type, BYTE *b, DWORD *n)
{
	if (!map_len) return ERROR_FILE_NOT_FOUND;
	*type = REG_BINARY; memcpy(b, map, map_len); *n = map_len; return ERROR_SUCCESS;
}

static LRESULT next_hook(WPARAM w, LPARAM l);		// the other programs' hooks
#define SDL_PushEvent test_push
#define SDL_GetWindowFlags test_flags
#define GetRawInputDeviceList test_list
#define GetRawInputDeviceInfoA test_info
#define RegOpenKeyExA test_open
#define RegQueryValueExA test_query
#define RegCloseKey(k)
#define CallNextHookEx(h, code, w, l) next_hook(w, l)
static bool ctrl_held, shift_held;
#define GetAsyncKeyState(k) ((SHORT)(((k) == VK_CONTROL ? ctrl_held : shift_held) ? 0x8000 : 0))
#define SDL_GetModState() KMOD_NONE
static bool all_ours = false, escape_out = false;	// the two settings
static int threads = 0;								// no real hook here
#define PrefsFindBool(x) (strcmp(x, "winescape") ? all_ours : escape_out)
#define CreateThread(a, b, c, d, e, f) (threads++, (HANDLE)0)
#include "../../BasiliskII/src/Windows/keyboard_windows.cpp"

enum { NONE, NESTED, LATER };
static int swapper = NONE;						// Ctrl and Windows exchanged by another program: its key comes
static DWORD now = 100000;						// inside our CallNextHookEx, or after
static KBDLLHOOKSTRUCT later; static WPARAM later_w; static bool waits;
static int to_windows[256];						// what Windows gets: down or up

static LRESULT event(DWORD vk, bool down, DWORD flags = 0, DWORD scan = 0)
{
	KBDLLHOOKSTRUCT k; memset(&k, 0, sizeof(k));
	k.vkCode = vk; k.scanCode = scan; k.flags = flags; k.time = now;
	const LRESULT r = low_level_keyboard_hook(HC_ACTION, down ? WM_KEYDOWN : WM_KEYUP, (LPARAM)&k);
	if (!r) to_windows[vk] = down;
	return r;
}
static LRESULT next_hook(WPARAM w, LPARAM l)
{
	const KBDLLHOOKSTRUCT *p = (const KBDLLHOOKSTRUCT *)l;
	if (swapper == NONE || (p->flags & LLKHF_INJECTED)) return 0;
	const DWORD vk = p->vkCode == VK_LCONTROL ? VK_LWIN : p->vkCode == VK_LWIN ? VK_LCONTROL : 0;
	if (!vk) return 0;
	if (swapper == NESTED) event(vk, w == WM_KEYDOWN, LLKHF_INJECTED);
	else { later.vkCode = vk; later_w = w; waits = true; }
	return 1;
}
static void press(DWORD vk, bool down)			// a person's
{
	now += 30;
	event(vk, down);
	if (waits) { waits = false; event(later.vkCode, later_w == WM_KEYDOWN, LLKHF_INJECTED); }
}

static int checks, faults;
static void is(const char *what, int got, int wanted) { checks++; if (got != wanted) { faults++; printf("%s: %#x, not %#x\n", what, got, wanted); } }
static void again(void) { for (int i = 0; i < 6; i++) in_registry[i] = behind[i] = i; n_pushed = 0; memset(to_windows, 0, sizeof(to_windows)); }

int main()
{
	enum { CONTROL = 0x36, OPTION = 0x3a, COMMAND = 0x37 };
	keyboard_name = "\\\\?\\HID#VID_046D&PID_C31C&MI_00#8&1&0&0000#{884b96c3-56ef-11d1-bc8c-00a0c91405dd}";
	WindowsKeyboardInit();
	is("setting off: no hook", threads, 0);
	all_ours = true; WindowsKeyboardCare(); WindowsKeyboardCare(); is("turned on in the session: one hook", threads, 1);
	is("not Apple's", host_keyboard_is_apple(), 0);
	is("another keyboard: the map decides", apple_modifier(0), -1);
	static const char *apples[] = { "\\\\?\\HID#VID_05AC&PID_020C&MI_00#8&1", "\\\\?\\hid#vid_05ac&pid_024f#1",
		"\\\\?\\HID#{00001124-0000-1000-8000-00805f9b34fb}_VID&000205ac_PID&0255#8", "\\\\?\\HID#{00001812}_Dev_VID&0001004c_PID&0267#9" };
	for (int i = 0; i < 4; i++) { keyboard_name = apples[i]; WindowsKeyboardInit(); is(apples[i], host_keyboard_is_apple(), 1); }

	for (swapper = NONE; swapper <= LATER; swapper++) {
		again();
		for (int turn = 0; turn < 2; turn++) {
			// the key with the apple
			press(VK_LWIN, true);
			const int as = swapper == NONE ? 4 : 0;			// how it comes: the Windows key, or Ctrl
			is("Command key", apple_modifier(as), COMMAND);
			is("  taken by us", n_pushed & 1, swapper == NONE);
			is("  Ctrl in Windows", to_windows[VK_LCONTROL], swapper != NONE);
			is("  no Windows key in Windows", to_windows[VK_LWIN], 0);
			press(VK_LWIN, false);
			is("  let go", to_windows[VK_LCONTROL], 0);
			is("  pushes", n_pushed, swapper == NONE ? 2 : 0);
			n_pushed = 0;
			// the key marked ctrl
			press(VK_LCONTROL, true);
			is("ctrl key", apple_modifier(swapper == NONE ? 0 : 4), CONTROL);
			is("  taken by us", n_pushed, swapper != NONE);
			press(VK_LCONTROL, false);
			is("  pushes", n_pushed, swapper == NONE ? 0 : 2);
			if (n_pushed) is("  up last", pushed_down[1], 0);
			is("  winkey_down", winkey_down[0], 0);
			n_pushed = 0;
		}
		press(VK_LMENU, true); press(VK_LMENU, false);
		is("option key", apple_modifier(2), OPTION); is("right option key", apple_modifier(3), OPTION);
		is("right ctrl", apple_modifier(1), CONTROL); is("right Command", apple_modifier(5), COMMAND);
		// AltGr: a left Ctrl that nobody pressed, scan code 21d, before the right Alt
		event(VK_LCONTROL, true, 0, 0x21d);
		is("AltGr's Ctrl kept from Windows", to_windows[VK_LCONTROL], 0); is("  and from Mac OS", n_pushed, 0);
		event(VK_RMENU, true, LLKHF_EXTENDED, 0x38); is("  the right Alt goes", to_windows[VK_RMENU], 1);
		event(VK_LCONTROL, false, 0, 0x21d); event(VK_RMENU, false, LLKHF_EXTENDED, 0x38);
		is("  nothing left", to_windows[VK_LCONTROL] | to_windows[VK_RMENU] | n_pushed, 0);
	}

	// Windows' own shortcuts (r94)
	again(); swapper = NONE;
	event(VK_TAB, true, LLKHF_ALTDOWN); event(VK_TAB, true, LLKHF_ALTDOWN);
	is("Alt+Tab, held: once to us", n_pushed, 1); is("  not Windows'", to_windows[VK_TAB], 0);
	event(VK_TAB, false); is("  its up too, Alt gone", n_pushed, 2); is("  a down then an up", pushed_down[0] && !pushed_down[1], 1);
	event(VK_TAB, true); is("Tab alone: the window's", to_windows[VK_TAB], 1); event(VK_TAB, false); is("  its up too", to_windows[VK_TAB], 0); is("  not pushed", n_pushed, 2);
	ctrl_held = true; event(VK_ESCAPE, true); is("Ctrl+Esc: ours", n_pushed, 3); is("  not Windows'", to_windows[VK_ESCAPE], 0); event(VK_ESCAPE, false); is("  its up too", n_pushed, 4);
	shift_held = true; event(VK_ESCAPE, true); is("Ctrl+Shift+Esc: Windows'", to_windows[VK_ESCAPE], 1); event(VK_ESCAPE, false); ctrl_held = shift_held = false; is("  not ours", n_pushed, 4);
	focus = false; event(VK_TAB, true, LLKHF_ALTDOWN); is("Alt+Tab elsewhere: Windows'", to_windows[VK_TAB], 1); focus = true; event(VK_TAB, false); is("  its up too", to_windows[VK_TAB], 0); is("  not ours", n_pushed, 4);

	// Print Screen, the sound keys; the two settings changed in the session (r96, issues 21 to 24)
	again();
	event(VK_SNAPSHOT, true); event(VK_SNAPSHOT, false); is("Print Screen: ours", n_pushed, 2); is("  its name", pushed_key[0], SDL_SCANCODE_PRINTSCREEN); is("  not Windows'", to_windows[VK_SNAPSHOT], 0);
	n_pushed = 0; event(VK_VOLUME_UP, true); event(VK_VOLUME_UP, true); event(VK_VOLUME_UP, false); is("sound key, held: goes on", n_pushed, 3); is("  its name", pushed_key[0], SDL_SCANCODE_VOLUMEUP);
	n_pushed = 0; focus = false; event(VK_VOLUME_MUTE, true); event(VK_VOLUME_MUTE, false); is("elsewhere: Windows'", n_pushed, 0); focus = true;
	escape_out = true; WindowsKeyboardCare();
	ctrl_held = true; event(VK_ESCAPE, true); is("winescape, Ctrl+Esc: Windows'", to_windows[VK_ESCAPE], 1); event(VK_ESCAPE, false); ctrl_held = false;
	event(VK_ESCAPE, true, LLKHF_ALTDOWN); is("  Alt+Esc too", to_windows[VK_ESCAPE], 1); event(VK_ESCAPE, false); is("  nothing to us", n_pushed, 0);
	event(VK_TAB, true, LLKHF_ALTDOWN); event(VK_TAB, false); is("  Alt+Tab stays ours", n_pushed, 2);
	escape_out = false; n_pushed = 0; press(VK_LWIN, true); all_ours = false; WindowsKeyboardCare(); press(VK_LWIN, false); is("turned off with a key down: its up is ours too", n_pushed, 2);
	press(VK_LWIN, true); is("  then Windows'", to_windows[VK_LWIN], 1); press(VK_LWIN, false); n_pushed = 0;
	event(VK_VOLUME_UP, true); event(VK_VOLUME_UP, false); is("  the sound keys too", n_pushed, 0);
	all_ours = true; WindowsKeyboardCare(); is("  on again: still one hook", threads, 1);

	// The exchange is turned off during the session
	swapper = NONE;
	press(VK_LCONTROL, true); press(VK_LCONTROL, false); is("exchange off: ctrl", apple_modifier(0), CONTROL);
	press(VK_LWIN, true); press(VK_LWIN, false); is("exchange off: Command", apple_modifier(4), COMMAND);

	// Another window has the keyboard: all to Windows; the up follows its down
	again(); focus = false;
	press(VK_LWIN, true); is("elsewhere: Windows' key", to_windows[VK_LWIN], 1); focus = true;
	press(VK_LWIN, false); is("  its up too", to_windows[VK_LWIN], 0); is("  not ours", n_pushed, 0);
	press(VK_LWIN, true); focus = false; press(VK_LWIN, false); is("begun here, ended elsewhere", n_pushed, 2); is("  not Windows'", to_windows[VK_LWIN], 0);
	event(VK_LCONTROL, true, 0, 0x21d); is("AltGr elsewhere: Windows'", to_windows[VK_LCONTROL], 1); focus = true;
	event(VK_LCONTROL, false, 0, 0x21d); is("  its up too", to_windows[VK_LCONTROL], 0);

	// A program types a Ctrl long after a Windows key that was taken: no exchange
	again(); swapper = LATER;
	now += 30; event(VK_LWIN, true); waits = false; now += 1000; event(VK_LCONTROL, true, LLKHF_INJECTED);
	is("a second later: not the same key", apple_modifier(0), CONTROL);
	event(VK_LCONTROL, false, LLKHF_INJECTED); event(VK_LWIN, false); waits = false;

	// Exchanged in the registry: Ctrl gives the Windows key and the reverse, Alt and right Windows
	static const BYTE m[] = { 0,0,0,0, 0,0,0,0, 4,0,0,0, 0x5b,0xe0,0x1d,0, 0x1d,0,0x5b,0xe0, 0x38,0,0x5c,0xe0, 0,0,0,0 };
	again(); swapper = NONE; memcpy(map, m, sizeof(m)); map_len = sizeof(m); WindowsKeyboardInit();
	is("registry: Ctrl is the Command key", apple_modifier(0), COMMAND); is("registry: Windows is ctrl", apple_modifier(4), CONTROL);
	is("registry: Alt is the right Command", apple_modifier(2), COMMAND);
	press(VK_LCONTROL, true); press(VK_LCONTROL, false); is("  still, after a press", apple_modifier(0), COMMAND);
	swapper = NESTED;						// and exchanged back by a program: ctrl as printed again
	press(VK_LCONTROL, true); press(VK_LCONTROL, false); is("both: Windows is the Command key", apple_modifier(4), COMMAND);
	press(VK_LWIN, true); press(VK_LWIN, false); is("both: Ctrl is ctrl", apple_modifier(0), CONTROL);
	printf("%s\n", WindowsKeyboardNote());
	printf("winkeys: %d checks, %d faults\n", checks, faults);
	return faults != 0;
}
