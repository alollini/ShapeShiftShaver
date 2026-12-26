/*
 *  adb.cpp - ADB emulation (mouse/keyboard)
 *
 *  Basilisk II (C) Christian Bauer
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
 *  SEE ALSO
 *    Inside Macintosh: Devices, chapter 5 "ADB Manager"
 *    Technote HW 01: "ADB - The Untold Story: Space Aliens Ate My Mouse"
 */

#include <stdlib.h>
#include <atomic>

#include "sysdeps.h"
#include "cpu_emulation.h"
#include "emul_op.h"
#include "main.h"
#include "prefs.h"
#include "video.h"
#include "adb.h"

#ifdef POWERPC_ROM
#include "thunks.h"
#endif

#define DEBUG 0
#include "debug.h"


// Global variables
static int mouse_x = 0, mouse_y = 0;							// Mouse position
static int old_mouse_x = 0, old_mouse_y = 0;
static bool mouse_button[3] = {false, false, false};			// Mouse button states
static bool old_mouse_button[3] = {false, false, false};
static bool relative_mouse = false;
static bool place_is_new = false;			// back to places on the screen: the next is no way gone (r80)

static uint8 key_states[16];				// Key states (Mac keycodes)
#define MATRIX(code) (key_states[code >> 3] & (1 << (~code & 7)))

// Input event rings: written by the input thread, read by ADBInterrupt()
// (emulator thread). One writer, one reader; free-running counters, the
// writer publishes an entry with a release store and the reader takes it with
// an acquire load (arm64 hosts reorder plain stores: the reader could see the
// new index before the entry). A full ring drops the new event.
// Keyboard: Mac keycodes with up flag 0x80
const unsigned KEY_BUFFER_SIZE = 64;
static uint8 key_buffer[KEY_BUFFER_SIZE];
static std::atomic<unsigned> key_read_ptr(0), key_write_ptr(0);

// Mouse buttons (O2S: a tap on a trackpad is not lost): button with up flag
// 0x80, and the absolute position at that moment
struct button_event {
	uint8 code;
	int x, y;
};
const unsigned BUTTON_BUFFER_SIZE = 64;
static button_event button_buffer[BUTTON_BUFFER_SIZE];
static std::atomic<unsigned> button_read_ptr(0), button_write_ptr(0);

// Mac OS ticks (low memory Ticks) when each button was last pressed/released
// for Mac OS, see ADBInterrupt()
static uint32 button_down_ticks[3], button_up_ticks[3];

// Button code 3 = the right button as Control-click (setting rightbutton,
// 0.1.23): Mac OS gets Control, then button 0 (see ctrl_click_key)
const int CTRL_CLICK = 3;
static bool mac_ctrl_down;		// what Mac OS was last told about Control (key 0x36)
static bool ctrl_click_ctrl;	// that Control came from a Control-click

static uint8 mouse_reg_3[2] = {0x63, 0x01};	// Mouse ADB register 3

static uint8 key_reg_2[2] = {0xff, 0xff};	// Keyboard ADB register 2
static uint8 key_reg_3[2] = {0x62, 0x05};	// Keyboard ADB register 3

static uint8 m_keyboard_type = 0x05;

// ADB mouse motion lock (for platforms that use separate input thread)
static B2_mutex *mouse_lock;


/*
 *  Initialize ADB emulation
 */

void ADBInit(void)
{
	mouse_lock = B2_create_mutex();
	m_keyboard_type = (uint8)PrefsFindInt32("keyboardtype");
	key_reg_3[1] = m_keyboard_type;
}


/*
 *  Exit ADB emulation
 */

void ADBExit(void)
{
	if (mouse_lock) {
		B2_delete_mutex(mouse_lock);
		mouse_lock = NULL;
	}
}


/*
 *  ADBOp() replacement
 */

void ADBOp(uint8 op, uint8 *data)
{
	D(bug("ADBOp op %02x, data %02x %02x %02x\n", op, data[0], data[1], data[2]));

	// ADB reset?
	if ((op & 0x0f) == 0) {
		mouse_reg_3[0] = 0x63;
		mouse_reg_3[1] = 0x01;
		key_reg_2[0] = 0xff;
		key_reg_2[1] = 0xff;
		key_reg_3[0] = 0x62;
		key_reg_3[1] = m_keyboard_type;
		return;
	}

	// Cut op into fields
	uint8 adr = op >> 4;
	uint8 cmd = (op >> 2) & 3;
	uint8 reg = op & 3;

	// Check which device was addressed and act accordingly
	if (adr == (mouse_reg_3[0] & 0x0f)) {

		// Mouse
		if (cmd == 2) {

			// Listen
			switch (reg) {
				case 3:		// Address/HandlerID
					if (data[2] == 0xfe)			// Change address
						mouse_reg_3[0] = (mouse_reg_3[0] & 0xf0) | (data[1] & 0x0f);
					else if (data[2] == 1 || data[2] == 2 || data[2] == 4)	// Change device handler ID
						mouse_reg_3[1] = data[2];
					else if (data[2] == 0x00)		// Change address and enable bit
						mouse_reg_3[0] = (mouse_reg_3[0] & 0xd0) | (data[1] & 0x2f);
					break;
			}

		} else if (cmd == 3) {

			// Talk
			switch (reg) {
				case 1:		// Extended mouse protocol
					data[0] = 8;
					data[1] = 'a';				// Identifier
					data[2] = 'p';
					data[3] = 'p';
					data[4] = 'l';
					data[5] = 300 >> 8;			// Resolution (dpi)
					data[6] = 300 & 0xff;
					data[7] = 1;				// Class (mouse)
					data[8] = 3;				// Number of buttons
					break;
				case 3:		// Address/HandlerID
					data[0] = 2;
					data[1] = (mouse_reg_3[0] & 0xf0) | (rand() & 0x0f);
					data[2] = mouse_reg_3[1];
					break;
				default:
					data[0] = 0;
					break;
			}
		}
		D(bug(" mouse reg 3 %02x%02x\n", mouse_reg_3[0], mouse_reg_3[1]));

	} else if (adr == (key_reg_3[0] & 0x0f)) {

		// Keyboard
		if (cmd == 2) {

			// Listen
			switch (reg) {
				case 2:		// LEDs/Modifiers
					key_reg_2[0] = data[1];
					key_reg_2[1] = data[2];
					break;
				case 3:		// Address/HandlerID
					if (data[2] == 0xfe)			// Change address
							key_reg_3[0] = (key_reg_3[0] & 0xf0) | (data[1] & 0x0f);
					else if (data[2] == 0x00)		// Change address and enable bit
						key_reg_3[0] = (key_reg_3[0] & 0xd0) | (data[1] & 0x2f);
					break;
			}

		} else if (cmd == 3) {

			// Talk
			switch (reg) {
				case 2: {	// LEDs/Modifiers
					uint8 reg2hi = 0xff;
					uint8 reg2lo = key_reg_2[1] | 0xf8;
					if (MATRIX(0x6b))	// Scroll Lock
						reg2lo &= ~0x40;
					if (MATRIX(0x47))	// Num Lock
						reg2lo &= ~0x80;
					if (MATRIX(0x37))	// Command
						reg2hi &= ~0x01;
					if (MATRIX(0x3a))	// Option
						reg2hi &= ~0x02;
					if (MATRIX(0x38))	// Shift
						reg2hi &= ~0x04;
					if (MATRIX(0x36) || ctrl_click_ctrl)	// Control
						reg2hi &= ~0x08;
					if (MATRIX(0x39))	// Caps Lock
						reg2hi &= ~0x20;
					if (MATRIX(0x75))	// Delete
						reg2hi &= ~0x40;
					data[0] = 2;
					data[1] = reg2hi;
					data[2] = reg2lo;
					break;
				}
				case 3:		// Address/HandlerID
					data[0] = 2;
					data[1] = (key_reg_3[0] & 0xf0) | (rand() & 0x0f);
					data[2] = key_reg_3[1];
					break;
				default:
					data[0] = 0;
					break;
			}
		}
		D(bug(" keyboard reg 3 %02x%02x\n", key_reg_3[0], key_reg_3[1]));

	} else												// Unknown address
		if (cmd == 3)
			data[0] = 0;								// Talk: 0 bytes of data
}


/*
 *  Mouse was moved (x/y are absolute or relative, depending on ADBSetRelMouseMode())
 */

void ADBMouseMoved(int x, int y)
{
	B2_lock_mutex(mouse_lock);
	if (relative_mouse) {
		mouse_x += x; mouse_y += y;
	} else {
		mouse_x = x; mouse_y = y;
	}
	B2_unlock_mutex(mouse_lock);
	SetInterruptFlag(INTFLAG_ADB);
	TriggerInterrupt();
}


/*
 *  Mouse button pressed
 */

static void add_button_event(uint8 code)
{
	B2_lock_mutex(mouse_lock);
	const int x = mouse_x, y = mouse_y;		// where the change happened (absolute mode)
	B2_unlock_mutex(mouse_lock);
	const unsigned w = button_write_ptr.load(std::memory_order_relaxed);
	if (w - button_read_ptr.load(std::memory_order_acquire) < BUTTON_BUFFER_SIZE) {
		button_event &e = button_buffer[w % BUTTON_BUFFER_SIZE];
		e.code = code;
		e.x = x;
		e.y = y;
		button_write_ptr.store(w + 1, std::memory_order_release);
	}
	SetInterruptFlag(INTFLAG_ADB);
	TriggerInterrupt();
}

void ADBMouseDown(int button)
{
	add_button_event(button & 3);
}


/*
 *  Mouse button released
 */

void ADBMouseUp(int button)
{
	add_button_event((button & 3) | 0x80);
}


/*
 *  Set mouse mode (absolute or relative)
 */

void ADBSetRelMouseMode(bool relative)
{
	if (relative_mouse != relative) {
		B2_lock_mutex(mouse_lock);
		relative_mouse = relative;
		// Absolute again: the last place given, so nothing moves before the
		// mouse does (r80; 0,0 sent the pointer to the corner at the next key)
		mouse_x = relative ? 0 : old_mouse_x;
		mouse_y = relative ? 0 : old_mouse_y;
		place_is_new = !relative;
		B2_unlock_mutex(mouse_lock);
    }
}


/*
 *  Key pressed ("code" is the Mac key code)
 */

static void add_key_event(uint8 code)
{
	const unsigned w = key_write_ptr.load(std::memory_order_relaxed);
	if (w - key_read_ptr.load(std::memory_order_acquire) < KEY_BUFFER_SIZE) {
		key_buffer[w % KEY_BUFFER_SIZE] = code;
		key_write_ptr.store(w + 1, std::memory_order_release);
	}
	SetInterruptFlag(INTFLAG_ADB);
	TriggerInterrupt();
}

void ADBKeyDown(int code)
{
	// Set key in matrix
	key_states[code >> 3] |= (1 << (~code & 7));

	add_key_event(code & 0x7f);
}


/*
 *  Key released ("code" is the Mac key code)
 */

void ADBKeyUp(int code)
{
	// Clear key in matrix
	key_states[code >> 3] &= ~(1 << (~code & 7));

	add_key_event((code & 0x7f) | 0x80);	// Key-up flag
}


/*
 *  Release the modifier keys Mac OS still has down (0.1.24). A host shortcut
 *  that another program takes (macOS Shift-Cmd-4 screenshot) can swallow
 *  their key-ups: Shift and Command then stayed down in Mac OS. Control,
 *  Command, Shift, Option and the right-hand Shift, Option, Control; not
 *  Caps Lock (a lock). Returns how many were down.
 */

bool ADBKeyIsDown(int code)
{
	return MATRIX(code) != 0;
}

int ADBReleaseModifiers(void)
{
	static const uint8 mods[] = { 0x36, 0x37, 0x38, 0x3a, 0x7b, 0x7c, 0x7d };
	int n = 0;
	for (unsigned i = 0; i < sizeof(mods); i++)
		if (MATRIX(mods[i])) {
			ADBKeyUp(mods[i]);
			n++;
		}
	return n;
}


/*
 *  Who reads the mouse (r80). In Mac OS's table of ADB devices the mouse has
 *  the ROM's handler and, beside it, the Cursor Device Manager's record. A
 *  game that uses InputSprocket (Unreal) puts its own handler and data there:
 *  it wants moves as a mouse sends them, not places on the screen, and the
 *  pointer rests. Before r80 it got none of our places; worse, adb_move_to
 *  gave the game's data to the Cursor Device Manager as if they were a record.
 */
#ifdef POWERPC_ROM
static uint32 cursor_device = 0;	// the record seen beside the ROM's handler
static uint32 mouse_home = 0;		// the mouse's handler once Mac OS has started
static bool mouse_taken = false;	// a program has put its own there since
static bool mouse_lent = false;		// but a dialog is in front: Mac OS's again meanwhile (r81)

// The dialog in front, or 0 (r81; at every VBL). Unreal, its InputSprocket
// started, said "Unable to find DrawSprocket context": the pointer rested and
// OK could not be clicked. The front program's windows are in low memory only
// while it runs: a quarter of a second of grace. A dialog as large as the
// screen is a game's own window.
uint32 ADBFrontDialog(void)
{
	static uint32 dialog = 0, seen = 0;
	const uint32 ticks = ReadMacInt32(0x16a);
	uint32 w = ReadMacInt32(0x9d6);					// WindowList
	for (int i = 0; i < 100 && w && !(w & 1) && w - RAMBase < RAMSize - 160; i++, w = ReadMacInt32(w + 144))
		if (ReadMacInt8(w + 110)) {					// the first visible
			const uint32 h = ReadMacInt32(0x8a4);	// MainDevice
			const uint32 g = h - RAMBase < RAMSize - 4 ? ReadMacInt32(h) : 0;
			if ((int16)ReadMacInt16(w + 108) == 2 && g - RAMBase < RAMSize - 64) {	// dialogKind
				const int wide = (int16)ReadMacInt16(w + 22) - (int16)ReadMacInt16(w + 18);
				const int high = (int16)ReadMacInt16(w + 20) - (int16)ReadMacInt16(w + 16);
				const int sw = (int16)ReadMacInt16(g + 40) - (int16)ReadMacInt16(g + 36);
				const int sh = (int16)ReadMacInt16(g + 38) - (int16)ReadMacInt16(g + 34);
				if ((int64)wide * high * 10 < (int64)sw * sh * 6) {
					dialog = w;
					seen = ticks;
				}
			}
			break;
		}
	if (ticks - seen > 15)
		dialog = 0;
	return dialog;
}

bool ADBMouseTaken(bool started)	// at every VBL
{
	const uint32 adb_base = ReadMacInt32(0xcf8);
	if (!adb_base || adb_base == 0xffffffff)
		return mouse_lent = mouse_taken = false;
	const uint32 handler = ReadMacInt32(adb_base + 16);
	if (!started || handler - ROMBase < ROM_SIZE)
		mouse_home = handler;
	mouse_taken = handler && handler != mouse_home;	// (0: the table being made again)
	mouse_lent = mouse_taken && cursor_device && ADBFrontDialog();
	return mouse_taken = mouse_taken && !mouse_lent;
}
#else
static const bool mouse_taken = false;
#endif


/*
 *  ADB interrupt function (executed as part of 60Hz interrupt)
 */

// Absolute mouse position for Mac OS
static void adb_move_to(uint32 mouse_base, int mx, int my)
{
#ifdef POWERPC_ROM
	static const uint8 proc_template[] = {
		0x2f, 0x08,		// move.l a0,-(sp)
		0x2f, 0x00,		// move.l d0,-(sp)
		0x2f, 0x01,		// move.l d1,-(sp)
		0x70, 0x01,		// moveq #1,d0 (MoveTo)
		0xaa, 0xdb,		// CursorDeviceDispatch
		M68K_RTS >> 8, M68K_RTS & 0xff
	};
	BUILD_SHEEPSHAVER_PROCEDURE(proc);
	M68kRegisters r;
	if (ReadMacInt32(mouse_base) - ROMBase < ROM_SIZE || !cursor_device)
		cursor_device = ReadMacInt32(mouse_base + 4);
	r.a[0] = cursor_device;
	r.d[0] = mx;
	r.d[1] = my;
	Execute68k(proc, &r);
#else
	WriteMacInt16(0x82a, mx);
	WriteMacInt16(0x828, my);
	WriteMacInt16(0x82e, mx);
	WriteMacInt16(0x82c, my);
	WriteMacInt8(0x8ce, ReadMacInt8(0x8cf));	// CrsrCouple -> CrsrNew
#endif
	old_mouse_x = mx;
	old_mouse_y = my;
	place_is_new = false;
}

// Call the keyboard's ADB handler with a Talk 0 reply (one key change)
static void adb_key_talk(uint32 adb_base, uint8 mac_code)
{
	uint32 tmp_data = adb_base + 0x163;	// Temporary storage for faked ADB data
	uint32 key_base = adb_base + 4;
	M68kRegisters r;
	WriteMacInt8(tmp_data, 2);
	WriteMacInt8(tmp_data + 1, mac_code);
	WriteMacInt8(tmp_data + 2, mac_code == 0x7f ? 0x7f : 0xff);	// Power key is special
	r.a[0] = tmp_data;
	r.a[1] = ReadMacInt32(key_base);
	r.a[2] = ReadMacInt32(key_base + 4);
	r.a[3] = adb_base;
	r.d[0] = (key_reg_3[0] << 4) | 0x0c;	// Talk 0
	Execute68k(r.a[1], &r);
	if ((mac_code & 0x7f) == 0x36) {	// Control: a key of the user's own takes over
		mac_ctrl_down = !(mac_code & 0x80);
		ctrl_click_ctrl = false;
	}
}

// Control-click: Control down right before the press, up right after the
// release. Keys are otherwise handled after the buttons (ADBInterrupt), so a
// Control sent through the key ring would come after the click. Nothing is
// sent while Mac OS already has Control down (the user holds it).
static void ctrl_click_key(uint32 adb_base, bool down)
{
	if (down && !mac_ctrl_down) {
		adb_key_talk(adb_base, 0x36);
		ctrl_click_ctrl = true;
	} else if (!down && ctrl_click_ctrl)
		adb_key_talk(adb_base, 0x36 | 0x80);
}

// Call the mouse's ADB handler with a Talk 0 reply (button bits, moves)
static void adb_mouse_talk(uint32 adb_base, int mx, int my)
{
	uint32 tmp_data = adb_base + 0x163;	// Temporary storage for faked ADB data
	uint32 mouse_base = adb_base + 16;
	if (mouse_reg_3[1] == 4) {
		// Extended mouse protocol
		WriteMacInt8(tmp_data, 3);
		WriteMacInt8(tmp_data + 1, (my & 0x7f) | (mouse_button[0] ? 0 : 0x80));
		WriteMacInt8(tmp_data + 2, (mx & 0x7f) | (mouse_button[1] ? 0 : 0x80));
		WriteMacInt8(tmp_data + 3, ((my >> 3) & 0x70) | ((mx >> 7) & 0x07) | (mouse_button[2] ? 0x08 : 0x88));
	} else {
		// 100/200 dpi mode
		WriteMacInt8(tmp_data, 2);
		WriteMacInt8(tmp_data + 1, (my & 0x7f) | (mouse_button[0] ? 0 : 0x80));
		WriteMacInt8(tmp_data + 2, (mx & 0x7f) | (mouse_button[1] ? 0 : 0x80));
	}
	M68kRegisters r;
	r.a[0] = tmp_data;
	r.a[1] = ReadMacInt32(mouse_base);
	r.a[2] = ReadMacInt32(mouse_base + 4);
#ifdef POWERPC_ROM
	if (mouse_lent) {
		r.a[1] = mouse_home;
		r.a[2] = cursor_device;
	}
#endif
	r.a[3] = adb_base;
	r.d[0] = (mouse_reg_3[0] << 4) | 0x0c;    // Talk 0
	Execute68k(r.a[1], &r);
	old_mouse_button[0] = mouse_button[0];
	old_mouse_button[1] = mouse_button[1];
	old_mouse_button[2] = mouse_button[2];
}

// Next button change Mac OS can take now, or NULL. Mac OS's ADB mouse handler
// (ROM 1.6 at 0x00d8c2) ignores a press that comes less than 2 ticks after the
// release of the same button (debounce), and the press is lost with its
// release. Input that waited while the Mac was busy arrived in one interrupt,
// release and next press at the same tick: the second click of a double-click
// vanished. So a press waits 2 ticks after the release, and a release the tick
// after its press (real ADB never reports anything faster); the rest stays
// queued for the next interrupt.
static const button_event *next_button_event(unsigned r, unsigned w, uint32 ticks)
{
	if (r == w)
		return NULL;
	const button_event &e = button_buffer[r % BUTTON_BUFFER_SIZE];
	const int b = (e.code & 3) == CTRL_CLICK ? 0 : e.code & 3;	// Control-click: button 0
	if (!(e.code & 0x80)) {
		if (!mouse_button[b] && ticks - button_up_ticks[b] < 2)
			return NULL;
	} else if (mouse_button[b] && ticks == button_down_ticks[b])
		return NULL;
	return &e;
}

void ADBInterrupt(void)
{
	// Return if ADB is not initialized
	uint32 adb_base = ReadMacInt32(0xcf8);
	if (!adb_base || adb_base == 0xffffffff)
		return;
	uint32 tmp_data = adb_base + 0x163;	// Temporary storage for faked ADB data

	// Get mouse state
	B2_lock_mutex(mouse_lock);
	int mx = mouse_x;
	int my = mouse_y;
	if (relative_mouse)
		mouse_x = mouse_y = 0;
	B2_unlock_mutex(mouse_lock);
	const bool as_moves = relative_mouse || mouse_taken;
	if (mouse_taken && !relative_mouse) {	// the way gone since the last place
		const int x = mx, y = my;
		mx -= old_mouse_x;
		my -= old_mouse_y;
		old_mouse_x = x;
		old_mouse_y = y;
		if (place_is_new && (mx || my))
			mx = my = place_is_new = 0;
	}

	uint32 mouse_base = adb_base + 16;

	// Button changes, in order (see next_button_event)
	const uint32 ticks = ReadMacInt32(0x16a);
	unsigned br = button_read_ptr.load(std::memory_order_relaxed);
	const unsigned bw = button_write_ptr.load(std::memory_order_acquire);
	const button_event *e;

	if (as_moves) {
		bool moved = mx != 0 || my != 0;
		while ((e = next_button_event(br, bw, ticks)) != NULL || moved) {
			bool ctrl = false, down = false;
			if (e) {
				ctrl = (e->code & 3) == CTRL_CLICK;
				down = !(e->code & 0x80);
				const int b = ctrl ? 0 : e->code & 3;
				if (ctrl && down)
					ctrl_click_key(adb_base, true);
				mouse_button[b] = down;
				(mouse_button[b] ? button_down_ticks : button_up_ticks)[b] = ticks;
				br++;
			}
			// One report holds 7 bits (-64..63), 10 bits with the extended
			// protocol: a bigger move (a fast flick, a batch) wrapped round and
			// went the other way. It is sent in several reports (0.1.68)
			const int lim = mouse_reg_3[1] == 4 ? 511 : 63;
			const int cx = mx < -lim - 1 ? -lim - 1 : mx > lim ? lim : mx;
			const int cy = my < -lim - 1 ? -lim - 1 : my > lim ? lim : my;
			adb_mouse_talk(adb_base, cx, cy);	// moves go with the first report
			if (ctrl && !down)
				ctrl_click_key(adb_base, false);
			mx -= cx;
			my -= cy;
			moved = mx != 0 || my != 0;
		}

	} else {

		while ((e = next_button_event(br, bw, ticks)) != NULL) {
			const bool ctrl = (e->code & 3) == CTRL_CLICK, down = !(e->code & 0x80);
			const int b = ctrl ? 0 : e->code & 3;
			br++;
			if (ctrl && down)
				ctrl_click_key(adb_base, true);
			// Press or release where it happened, not where the mouse is now
			if (e->x != old_mouse_x || e->y != old_mouse_y)
				adb_move_to(mouse_base, e->x, e->y);
			mouse_button[b] = down;
			(mouse_button[b] ? button_down_ticks : button_up_ticks)[b] = ticks;
			if (mouse_button[b] != old_mouse_button[b])
				adb_mouse_talk(adb_base, 0, 0);
			if (ctrl && !down)
				ctrl_click_key(adb_base, false);
		}

		// Update mouse position (absolute)
		if (mx != old_mouse_x || my != old_mouse_y)
			adb_move_to(mouse_base, mx, my);
	}

	button_read_ptr.store(br, std::memory_order_release);
	if (br != bw)
		SetInterruptFlag(INTFLAG_ADB);	// changes Mac OS cannot take yet: next interrupt

	// Process accumulated keyboard events
	unsigned kr = key_read_ptr.load(std::memory_order_relaxed);
	const unsigned kw = key_write_ptr.load(std::memory_order_acquire);
	while (kr != kw) {
		const uint8 mac_code = key_buffer[kr % KEY_BUFFER_SIZE];
		kr++;
		adb_key_talk(adb_base, mac_code);		// keyboard's ADB handler
	}
	key_read_ptr.store(kr, std::memory_order_release);

	// Clear temporary data
	WriteMacInt32(tmp_data, 0);
	WriteMacInt32(tmp_data + 4, 0);
}
