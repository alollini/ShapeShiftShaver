/*
 *  clip_windows.cpp - Clipboard handling, Windows implementation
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

#include "sysdeps.h"

#include <vector>

#include "macos_util.h"
#include "clip.h"
#include "prefs.h"
#include "cpu_emulation.h"
#include "main.h"
#include "emul_op.h"
#include "clip_text.h"

#define DEBUG 0
#include "debug.h"

#ifndef NO_STD_NAMESPACE
using std::vector;
#endif


/*
 *  0.1.58: text goes as CF_UNICODETEXT, converted by clip_text.h (the same
 *  MacRoman table as everywhere: euro, oe, curly quotes and ellipsis survive;
 *  CF_TEXT went through ISO Latin-1, and since 0.1.44's UTF-8 manifest the
 *  program's own code page is UTF-8). The clipboard's sequence number tells
 *  what Mac OS already has: our own text, or host text taken in before, is not
 *  taken in again, so a Mac scrap with styles or pictures stays whole.
 */

// Flag: Don't convert clipboard text (setting "noclipconversion": raw bytes)
static bool no_clip_conversion;

// Flag for PutScrap(): the data was put by our own import, don't bounce it back
static bool we_put_this_data = false;

// Host clipboard state Mac OS already has (sequence number after our own
// SetClipboardData, or of the host text last taken in)
static DWORD seen_seq = 0;

// From main_windows.cpp
extern HWND GetMainWindowHandle(void);


/*
 *  Initialization
 */

void ClipInit(void)
{
	no_clip_conversion = PrefsFindBool("noclipconversion");
}


/*
 *  Deinitialization
 */

void ClipExit(void)
{
}


/*
 *  Mac application wrote to clipboard
 */

void PutScrap(uint32 type, void *scrap, int32 length)
{
	D(bug("PutScrap type %08lx, data %p, length %ld\n", type, scrap, length));
	if (we_put_this_data) {
		we_put_this_data = false;
		return;
	}
	if (type != FOURCC('T','E','X','T') || length <= 0)
		return;

	HANDLE hData = NULL;
	UINT uFormat = CF_UNICODETEXT;
	if (no_clip_conversion) {
		vector<uint8> raw;				// as before: bytes as they are, CR -> CR LF
		const uint8 *p = (const uint8 *)scrap;
		for (int32 i = 0; i < length; i++) {
			raw.push_back(p[i]);
			if (p[i] == 13)
				raw.push_back(10);
		}
		raw.push_back(0);
		uFormat = CF_TEXT;
		if ((hData = GlobalAlloc(GMEM_MOVEABLE, raw.size())) != NULL) {
			memcpy(GlobalLock(hData), &raw[0], raw.size());
			GlobalUnlock(hData);
		}
	} else {
		const std::string u8 = clip_mac_to_utf8((const uint8 *)scrap, length, true);
		const int n = MultiByteToWideChar(CP_UTF8, 0, u8.c_str(), -1, NULL, 0);	// with the NUL
		if (n > 0 && (hData = GlobalAlloc(GMEM_MOVEABLE, n * sizeof(WCHAR))) != NULL) {
			MultiByteToWideChar(CP_UTF8, 0, u8.c_str(), -1, (WCHAR *)GlobalLock(hData), n);
			GlobalUnlock(hData);
		}
	}
	if (hData == NULL)
		return;

	// Transfer data to the native clipboard
	HWND hMainWindow = GetMainWindowHandle();
	if (!hMainWindow || !OpenClipboard(hMainWindow)) {
		GlobalFree(hData);
		return;
	}
	EmptyClipboard();
	if (!SetClipboardData(uFormat, hData))
		GlobalFree(hData);
	CloseClipboard();
	seen_seq = GetClipboardSequenceNumber();
}


/*
 * Mac application zeroes clipboard
 */

void ZeroScrap()
{

}


/*
 *  Host text -> Mac scrap, by a little 68k routine (ZeroScrap + PutScrap)
 *  copied into Mac memory: run from a static array through Host2MacAddr, the
 *  address was cut on 64-bit Windows (more than 4 GB from Mac memory) and
 *  every program that read a text clipboard crashed (0.1.48)
 */

static void import_host_text(void)
{
	const DWORD seq = GetClipboardSequenceNumber();
	if (seq == seen_seq)				// ours, or taken in already
		return;
	HWND hMainWindow = GetMainWindowHandle();
	if (!hMainWindow || !OpenClipboard(hMainWindow))
		return;
	seen_seq = seq;
	vector<uint8> mac;
	if (no_clip_conversion) {
		HANDLE hData = GetClipboardData(CF_TEXT);
		const uint8 *d = hData ? (const uint8 *)GlobalLock(hData) : NULL;
		if (d) {
			const size_t len = GlobalSize(hData);
			for (size_t i = 0; i < len && d[i] && mac.size() < CLIP_TEXT_MAX; i++)
				if (!(d[i] == 10 && i > 0 && d[i - 1] == 13))	// CR LF -> CR
					mac.push_back(d[i] == 10 ? 13 : d[i]);
			GlobalUnlock(hData);
		}
	} else {
		HANDLE hData = GetClipboardData(CF_UNICODETEXT);
		const WCHAR *w = hData ? (const WCHAR *)GlobalLock(hData) : NULL;
		if (w) {
			const size_t wmax = GlobalSize(hData) / sizeof(WCHAR);
			size_t wl = 0;
			while (wl < wmax && wl < CLIP_TEXT_MAX && w[wl])
				wl++;
			const int n = wl ? WideCharToMultiByte(CP_UTF8, 0, w, (int)wl, NULL, 0, NULL, NULL) : 0;
			if (n > 0) {
				std::string u8(n, '\0');
				WideCharToMultiByte(CP_UTF8, 0, w, (int)wl, &u8[0], n, NULL, NULL);
				mac = clip_utf8_to_mac(u8.c_str(), CLIP_TEXT_MAX);
			}
			GlobalUnlock(hData);
		}
	}
	CloseClipboard();
	if (mac.empty())
		return;

	// Allocate space for new scrap in MacOS side
	M68kRegisters r;
	r.d[0] = (uint32)mac.size();
	Execute68kTrap(0xa71e, &r);			// NewPtrSysClear()
	const uint32 scrap_area = r.a[0];
	if (!scrap_area)
		return;
	Host2Mac_memcpy(scrap_area, &mac[0], mac.size());

	// Add new data to clipboard
	static const uint8 proc[] = {
		0x59, 0x8f,					// subq.l	#4,sp
		0xa9, 0xfc,					// ZeroScrap()
		0x2f, 0x3c, 0, 0, 0, 0,		// move.l	#length,-(sp)
		0x2f, 0x3c, 0, 0, 0, 0,		// move.l	#type,-(sp)
		0x2f, 0x3c, 0, 0, 0, 0,		// move.l	#outbuf,-(sp)
		0xa9, 0xfe,					// PutScrap()
		0x58, 0x8f,					// addq.l	#4,sp
		uint8(M68K_RTS >> 8), uint8(M68K_RTS)
	};
	r.d[0] = sizeof(proc);
	Execute68kTrap(0xa71e, &r);			// NewPtrSysClear()
	const uint32 proc_area = r.a[0];
	if (proc_area) {
		Host2Mac_memcpy(proc_area, proc, sizeof(proc));
		WriteMacInt32(proc_area +  6, (uint32)mac.size());
		WriteMacInt32(proc_area + 12, FOURCC('T','E','X','T'));
		WriteMacInt32(proc_area + 18, scrap_area);
		we_put_this_data = true;
		Execute68k(proc_area, &r);
		we_put_this_data = false;
		r.a[0] = proc_area;
		Execute68kTrap(0xa01f, &r);		// DisposePtr
	}

	// We are done with scratch memory
	r.a[0] = scrap_area;
	Execute68kTrap(0xa01f, &r);			// DisposePtr
}


/*
 *  Mac application reads clipboard
 */

void GetScrap(void **handle, uint32 type, int32 offset)
{
	D(bug("GetScrap handle %p, type %08x, offset %d\n", handle, type, offset));
	if (type == FOURCC('T','E','X','T'))
		import_host_text();
}


/*
 *  Host clipboard check at task level, every half second (sony.cpp; 0.1.58 on
 *  Windows): text copied on the host since, into the Mac scrap now, so that
 *  the first paste already has it. GetClipboardSequenceNumber costs nothing.
 */

void ClipHostCheck(void)
{
	if (GetClipboardSequenceNumber() != seen_seq)
		import_host_text();
}
