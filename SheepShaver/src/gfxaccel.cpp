/*
 *  gfxaccel.cpp - Generic Native QuickDraw acceleration
 *
 *  SheepShaver (C) 1997-2008 Marc Hellwig and Christian Bauer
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

#include <algorithm>
#include <vector>

#include "prefs.h"
#include "video.h"
#include "video_defs.h"
#include "cpu_emulation.h"
#include "macos_util.h"
#include "thunks.h"

#define DEBUG 0
#include "debug.h"


/*
 *	What Mac OS's QuickDraw hands to us (0.1.30, profiles; Alex: "native
 *	CopyBits"). Its blits and fills come here one by one: we either do them
 *	natively or let QuickDraw's own PowerPC code do them. The counts say how
 *	much is already native and what the rest is, before anything new is added.
 */

uint32 nqd_blit_calls, nqd_blit_native, nqd_fill_calls, nqd_fill_native;
uint32 nqd_other_calls;			// the other hooks (masked blits and fills, lines...): all left to QuickDraw (0.1.65)
uint32 nqd_blit_refused[5];		// shape (mask/region), depth, direction, transfer mode, other
uint32 nqd_fill_refused[3];		// unknown flag at +0x284 clear, depth, transfer mode
uint32 nqd_blit_refused_mode[64];	// by transfer mode (srcCopy 0 .. hilite 50; 63 = 63 and up)
uint32 nqd_fill_refused_mode[64];
static inline int mode_slot(uint32 mode) { return mode < 63 ? (int)mode : 63; }
uint64 nqd_blit_native_bytes, nqd_fill_native_bytes;


/*
 *	Utility functions
 */

// Return bytes per pixel for requested depth
static inline int bytes_per_pixel(int depth)
{
	int bpp;
	switch (depth) {
	case 8:
		bpp = 1;
		break;
	case 15: case 16:
		bpp = 2;
		break;
	case 24: case 32:
		bpp = 4;
		break;
	default:
		abort();
	}
	return bpp;
}

// Pass-through dirty areas to redraw functions
static inline void NQD_set_dirty_area(uint32 p)
{
	if (ReadMacInt32(p + acclDestBaseAddr) == screen_base) {
		int16 x = (int16)ReadMacInt16(p + acclDestRect + 2) - (int16)ReadMacInt16(p + acclDestBoundsRect + 2);
		int16 y = (int16)ReadMacInt16(p + acclDestRect + 0) - (int16)ReadMacInt16(p + acclDestBoundsRect + 0);
		int16 w  = (int16)ReadMacInt16(p + acclDestRect + 6) - (int16)ReadMacInt16(p + acclDestRect + 2);
		int16 h = (int16)ReadMacInt16(p + acclDestRect + 4) - (int16)ReadMacInt16(p + acclDestRect + 0);
		video_set_dirty_area(x, y, w, h);
	}
}


/*
 *	Rectangle inversion
 */

template< int bpp >
static inline void do_invrect(uint8 *dest, uint32 length)
{
#define INVERT_1(PTR, OFS) ((uint8  *)(PTR))[OFS] = ~((uint8  *)(PTR))[OFS]
#define INVERT_2(PTR, OFS) ((uint16 *)(PTR))[OFS] = ~((uint16 *)(PTR))[OFS]
#define INVERT_4(PTR, OFS) ((uint32 *)(PTR))[OFS] = ~((uint32 *)(PTR))[OFS]
#define INVERT_8(PTR, OFS) ((uint64 *)(PTR))[OFS] = ~((uint64 *)(PTR))[OFS]

#ifndef UNALIGNED_PROFITABLE
	// Align on 16-bit boundaries
	if (bpp < 16 && (((uintptr)dest) & 1)) {
		INVERT_1(dest, 0);
		dest += 1; length -= 1;
	}

	// Align on 32-bit boundaries
	if (bpp < 32 && (((uintptr)dest) & 2) && length >= 2) {
		INVERT_2(dest, 0);
		dest += 2; length -= 2;
	}
#endif

	// Invert 8-byte words
	if (length >= 8) {
		const int r = (length / 8) % 8;
		dest += r * 8;

		int n = ((length / 8) + 7) / 8;
		switch (r) {
		case 0: do {
				dest += 64;
				INVERT_8(dest, -8);
		case 7: INVERT_8(dest, -7);
		case 6: INVERT_8(dest, -6);
		case 5: INVERT_8(dest, -5);
		case 4: INVERT_8(dest, -4);
		case 3: INVERT_8(dest, -3);
		case 2: INVERT_8(dest, -2);
		case 1: INVERT_8(dest, -1);
				} while (--n > 0);
		}
	}

	// 32-bit cell to invert?
	if (length & 4) {
		INVERT_4(dest, 0);
		if (bpp <= 16)
			dest += 4;
	}

	// 16-bit cell to invert?
	if (bpp <= 16 && (length & 2)) {
		INVERT_2(dest, 0);
		if (bpp <= 8)
			dest += 2;
	}

	// 8-bit cell to invert?
	if (bpp <= 8 && (length & 1))
		INVERT_1(dest, 0);

#undef INVERT_1
#undef INVERT_2
#undef INVERT_4
#undef INVERT_8
}

void NQD_invrect(uint32 p)
{
	D(bug("accl_invrect %08x\n", p));

	// Get inversion parameters
	int16 dest_X = (int16)ReadMacInt16(p + acclDestRect + 2) - (int16)ReadMacInt16(p + acclDestBoundsRect + 2);
	int16 dest_Y = (int16)ReadMacInt16(p + acclDestRect + 0) - (int16)ReadMacInt16(p + acclDestBoundsRect + 0);
	int width  = (int16)ReadMacInt16(p + acclDestRect + 6) - (int16)ReadMacInt16(p + acclDestRect + 2);
	int height = (int16)ReadMacInt16(p + acclDestRect + 4) - (int16)ReadMacInt16(p + acclDestRect + 0);
	if (width <= 0 || height <= 0)		// (r77; and the width in bytes no longer cut to 16 bits)
		return;
	D(bug(" dest X %d, dest Y %d\n", dest_X, dest_Y));
	D(bug(" width %d, height %d, bytes_per_row %d\n", width, height, (int32)ReadMacInt32(p + acclDestRowBytes)));

	//!!?? pen_mode == 14

	// And perform the inversion
	const int bpp = bytes_per_pixel(ReadMacInt32(p + acclDestPixelSize));
	const int dest_row_bytes = (int32)ReadMacInt32(p + acclDestRowBytes);
	uint8 *dest = Mac2HostAddr(ReadMacInt32(p + acclDestBaseAddr) + (dest_Y * dest_row_bytes) + (dest_X * bpp));
	width *= bpp;
	switch (bpp) {
	case 1:
		for (int i = 0; i < height; i++) {
			do_invrect<8>(dest, width);
			dest += dest_row_bytes;
		}
		break;
	case 2:
		for (int i = 0; i < height; i++) {
			do_invrect<16>(dest, width);
			dest += dest_row_bytes;
		}
		break;
	case 4:
		for (int i = 0; i < height; i++) {
			do_invrect<32>(dest, width);
			dest += dest_row_bytes;
		}
		break;
	}
}


/*
 *	Rectangle filling
 */

// Stores of 2, 4 and 8 bytes: through memcpy, the same single store, since
// the 8-byte cells are only 4-byte aligned (a misaligned uint64 pointer is
// undefined in C++; a compiler may vectorise that loop with aligned SIMD
// stores). (0.1.50)
template< class T >
static inline void fill_cell(uint8 *p, int ofs, T v) { __builtin_memcpy(p + ofs * (int)sizeof(T), &v, sizeof(T)); }

template< int bpp >
static inline void do_fillrect(uint8 *dest, uint32 color, uint32 length)
{
#define FILL_1(PTR, OFS, VAL) ((uint8  *)(PTR))[OFS] = (VAL)
#define FILL_2(PTR, OFS, VAL) fill_cell<uint16>((uint8 *)(PTR), (OFS), (uint16)(VAL))
#define FILL_4(PTR, OFS, VAL) fill_cell<uint32>((uint8 *)(PTR), (OFS), (uint32)(VAL))
#define FILL_8(PTR, OFS, VAL) fill_cell<uint64>((uint8 *)(PTR), (OFS), (uint64)(VAL))

#ifndef UNALIGNED_PROFITABLE
	// Align on 16-bit boundaries
	if (bpp < 16 && (((uintptr)dest) & 1)) {
		FILL_1(dest, 0, color);
		dest += 1; length -= 1;
	}

	// Align on 32-bit boundaries
	if (bpp < 32 && (((uintptr)dest) & 2) && length >= 2) {
		FILL_2(dest, 0, color);
		dest += 2; length -= 2;
	}
#endif

	// Fill 8-byte words
	if (length >= 8) {
		const uint64 c = (((uint64)color) << 32) | color;
		const int r = (length / 8) % 8;
		dest += r * 8;

		int n = ((length / 8) + 7) / 8;
		switch (r) {
		case 0: do {
				dest += 64;
				FILL_8(dest, -8, c);
		case 7: FILL_8(dest, -7, c);
		case 6: FILL_8(dest, -6, c);
		case 5: FILL_8(dest, -5, c);
		case 4: FILL_8(dest, -4, c);
		case 3: FILL_8(dest, -3, c);
		case 2: FILL_8(dest, -2, c);
		case 1: FILL_8(dest, -1, c);
				} while (--n > 0);
		}
	}

	// 32-bit cell to fill?
	if (length & 4) {
		FILL_4(dest, 0, color);
		if (bpp <= 16)
			dest += 4;
	}

	// 16-bit cell to fill?
	if (bpp <= 16 && (length & 2)) {
		FILL_2(dest, 0, color);
		if (bpp <= 8)
			dest += 2;
	}

	// 8-bit cell to fill?
	if (bpp <= 8 && (length & 1))
		FILL_1(dest, 0, color);

#undef FILL_1
#undef FILL_2
#undef FILL_4
#undef FILL_8
}

void NQD_fillrect(uint32 p)
{
	D(bug("accl_fillrect %08x\n", p));

	// Get filling parameters
	int16 dest_X = (int16)ReadMacInt16(p + acclDestRect + 2) - (int16)ReadMacInt16(p + acclDestBoundsRect + 2);
	int16 dest_Y = (int16)ReadMacInt16(p + acclDestRect + 0) - (int16)ReadMacInt16(p + acclDestBoundsRect + 0);
	int width  = (int16)ReadMacInt16(p + acclDestRect + 6) - (int16)ReadMacInt16(p + acclDestRect + 2);
	int height = (int16)ReadMacInt16(p + acclDestRect + 4) - (int16)ReadMacInt16(p + acclDestRect + 0);
	if (width <= 0 || height <= 0)		// (r77; and the width in bytes no longer cut to 16 bits)
		return;
	uint32 color = htonl(ReadMacInt32(p + acclPenMode) == 8 ? ReadMacInt32(p + acclForePen) : ReadMacInt32(p + acclBackPen));
	D(bug(" dest X %d, dest Y %d\n", dest_X, dest_Y));
	D(bug(" width %d, height %d\n", width, height));
	D(bug(" bytes_per_row %d color %08x\n", (int32)ReadMacInt32(p + acclDestRowBytes), color));

	// And perform the fill
	const int bpp = bytes_per_pixel(ReadMacInt32(p + acclDestPixelSize));
	const int dest_row_bytes = (int32)ReadMacInt32(p + acclDestRowBytes);
	uint8 *dest = Mac2HostAddr(ReadMacInt32(p + acclDestBaseAddr) + (dest_Y * dest_row_bytes) + (dest_X * bpp));
	width *= bpp;
	nqd_fill_native_bytes += (uint32)width * (uint32)height;
	switch (bpp) {
	case 1:
		for (int i = 0; i < height; i++) {
			memset(dest, color, width);
			dest += dest_row_bytes;
		}
		break;
	case 2:
		for (int i = 0; i < height; i++) {
			do_fillrect<16>(dest, color, width);
			dest += dest_row_bytes;
		}
		break;
	case 4:
		for (int i = 0; i < height; i++) {
			do_fillrect<32>(dest, color, width);
			dest += dest_row_bytes;
		}
		break;
	}
}

bool NQD_fillrect_hook(uint32 p)
{
	D(bug("accl_fillrect_hook %08x\n", p));
	NQD_set_dirty_area(p);
	nqd_fill_calls++;

	// Check if we can accelerate this fillrect (same tests as always; a
	// refusal is counted under its first reason)
	const uint32 transfer_mode = ReadMacInt32(p + acclTransferMode);
	if (ReadMacInt32(p + 0x284) == 0)
		nqd_fill_refused[0]++;
	else if (ReadMacInt32(p + acclDestPixelSize) < 8)
		nqd_fill_refused[1]++;
	else if (transfer_mode == 8) {
		// Fill
		WriteMacInt32(p + acclDrawProc, NativeTVECT(NATIVE_NQD_FILLRECT));
		nqd_fill_native++;
		return true;
	}
	else if (transfer_mode == 10) {
		// Invert
		WriteMacInt32(p + acclDrawProc, NativeTVECT(NATIVE_NQD_INVRECT));
		nqd_fill_native++;
		return true;
	}
	else
		nqd_fill_refused[2]++;
	nqd_fill_refused_mode[mode_slot(transfer_mode)]++;
	return false;
}


/*
 *	Isomorphic rectangle blitting
 */

void NQD_bitblt(uint32 p)
{
	D(bug("accl_bitblt %08x\n", p));

	// Get blitting parameters
	int16 src_X  = (int16)ReadMacInt16(p + acclSrcRect + 2) - (int16)ReadMacInt16(p + acclSrcBoundsRect + 2);
	int16 src_Y  = (int16)ReadMacInt16(p + acclSrcRect + 0) - (int16)ReadMacInt16(p + acclSrcBoundsRect + 0);
	int16 dest_X = (int16)ReadMacInt16(p + acclDestRect + 2) - (int16)ReadMacInt16(p + acclDestBoundsRect + 2);
	int16 dest_Y = (int16)ReadMacInt16(p + acclDestRect + 0) - (int16)ReadMacInt16(p + acclDestBoundsRect + 0);
	int width  = (int16)ReadMacInt16(p + acclDestRect + 6) - (int16)ReadMacInt16(p + acclDestRect + 2);
	int height = (int16)ReadMacInt16(p + acclDestRect + 4) - (int16)ReadMacInt16(p + acclDestRect + 0);
	if (width <= 0 || height <= 0)		// (r77; and the width in bytes no longer cut to 16 bits)
		return;
	D(bug(" src addr %08x, dest addr %08x\n", ReadMacInt32(p + acclSrcBaseAddr), ReadMacInt32(p + acclDestBaseAddr)));
	D(bug(" src X %d, src Y %d, dest X %d, dest Y %d\n", src_X, src_Y, dest_X, dest_Y));
	D(bug(" width %d, height %d\n", width, height));

	// And perform the blit
	const int bpp = bytes_per_pixel(ReadMacInt32(p + acclSrcPixelSize));
	width *= bpp;
	nqd_blit_native_bytes += (uint32)width * (uint32)height;
	if ((int32)ReadMacInt32(p + acclSrcRowBytes) > 0) {
		const int src_row_bytes = (int32)ReadMacInt32(p + acclSrcRowBytes);
		const int dst_row_bytes = (int32)ReadMacInt32(p + acclDestRowBytes);
		uint8 *src = Mac2HostAddr(ReadMacInt32(p + acclSrcBaseAddr) + (src_Y * src_row_bytes) + (src_X * bpp));
		uint8 *dst = Mac2HostAddr(ReadMacInt32(p + acclDestBaseAddr) + (dest_Y * dst_row_bytes) + (dest_X * bpp));
		for (int i = 0; i < height; i++) {
			memmove(dst, src, width);
			src += src_row_bytes;
			dst += dst_row_bytes;
		}
	}
	else {
		const int src_row_bytes = -(int32)ReadMacInt32(p + acclSrcRowBytes);
		const int dst_row_bytes = -(int32)ReadMacInt32(p + acclDestRowBytes);
		uint8 *src = Mac2HostAddr(ReadMacInt32(p + acclSrcBaseAddr) + ((src_Y + height - 1) * src_row_bytes) + (src_X * bpp));
		uint8 *dst = Mac2HostAddr(ReadMacInt32(p + acclDestBaseAddr) + ((dest_Y + height - 1) * dst_row_bytes) + (dest_X * bpp));
		for (int i = height - 1; i >= 0; i--) {
			memmove(dst, src, width);
			src -= src_row_bytes;
			dst -= dst_row_bytes;
		}
	}
}

/*
  BitBlt transfer modes:
  0 : srcCopy
  1 : srcOr
  2 : srcXor
  3 : srcBic
  4 : notSrcCopy
  5 : notSrcOr
  6 : notSrcXor
  7 : notSrcBic
  32 : blend
  33 : addPin
  34 : addOver
  35 : subPin
  36 : transparent
  37 : adMax
  38 : subOver
  39 : adMin
  50 : hilite
*/

bool NQD_bitblt_hook(uint32 p)
{
	D(bug("accl_draw_hook %08x\n", p));
	NQD_set_dirty_area(p);
	nqd_blit_calls++;

	// Check if we can accelerate this bitblt (the same tests as always, one
	// by one so that a refusal is counted under its first reason)
	const uint32 mode = ReadMacInt32(p + acclTransferMode);
	int why = -1;
	if (ReadMacInt32(p + 0x018) + ReadMacInt32(p + 0x128) != 0 || ReadMacInt32(p + 0x130) != 0)
		why = 0;																			// mask or region
	else if (ReadMacInt32(p + acclSrcPixelSize) < 8 ||
			 ReadMacInt32(p + acclSrcPixelSize) != ReadMacInt32(p + acclDestPixelSize))
		why = 1;																			// depth
	else if ((int32)(ReadMacInt32(p + acclSrcRowBytes) ^ ReadMacInt32(p + acclDestRowBytes)) < 0)
		why = 2;																			// directions differ
	else if (mode != 0)
		why = 3;																			// not srcCopy
	else if ((int32)ReadMacInt32(p + 0x15c) <= 0)
		why = 4;
	if (why < 0) {
		// Yes, set function pointer
		WriteMacInt32(p + acclDrawProc, NativeTVECT(NATIVE_NQD_BITBLT));
		nqd_blit_native++;
		return true;
	}
	nqd_blit_refused[why]++;
	nqd_blit_refused_mode[mode_slot(mode)]++;
	return false;
}

/*
 *	CopyBits stretched by a whole factor, done by the host (r70)
 *
 *	QuickDraw shows none of its stretched copies to the hooks above (lab,
 *	20 Dec), so this one is taken earlier, the way BlockMove is: PowerPC
 *	programs reach CopyBits through InterfaceLib's transition vector, which
 *	is pointed at a few instructions of ours; Mac OS's routine stays where it
 *	is and serves everything we leave to it. Taken here only when the result
 *	cannot differ from QuickDraw's: srcCopy, no mask, two 32-bit pixel maps,
 *	a whole factor each way, into the current port, black on white (no
 *	colouring), the pointer not shown in the way. Each
 *	source point is repeated: byte for byte QuickDraw's result (lab, 20 Dec:
 *	x2, x3, 2x3, 4x1 on a 32-bit screen; manual section 15). What the port
 *	shows (visRgn, clipRgn) may be of any shape since r79: a window over the
 *	whole screen, whose corners Mac OS rounds, was left to QuickDraw, six
 *	times slower (tools/lab/stretchcheck: its result, point by point).
 *	Copied point for point (factor 1), QuickDraw is quick with a rectangle,
 *	through the hooks above; cut by such a region it is not (Gaia: 10 to 30
 *	times slower over the whole screen): that case is ours too (r86).
 *	Setting gfxstretch.
 */

uint32 nqd_stretch_native, nqd_stretch_clipped, nqd_stretch_left[8];	// profile
uint64 nqd_stretch_bytes;
uint32 nqd_copybits_macos;						// Mac OS's own CopyBits (its code), 0 = not installed

static inline bool cb_ram(uint32 a, uint32 n)
{
	return a - RAMBase < RAMSize && n <= RAMSize - (a - RAMBase);
}

// What CopyBits is given as a "BitMap": a pixel map, or a colour port's
// portBits (a PixMapHandle sits there). False for an old 1-bit BitMap.
static bool cb_pixmap(uint32 bits, uint32 &pm)
{
	if (!cb_ram(bits, 14))
		return false;
	const uint16 rb = ReadMacInt16(bits + 4);
	if ((rb & 0xc000) == 0xc000) {
		const uint32 h = ReadMacInt32(bits);
		if (!cb_ram(h, 4))
			return false;
		pm = ReadMacInt32(h);
	} else if (rb & 0x8000)
		pm = bits;
	else
		return false;
	return cb_ram(pm, 50)
		&& ReadMacInt16(pm + 32) == 32 && ReadMacInt16(pm + 30) == 16	// 32 bits, direct
		// baseAddr is a pointer: 0 (the screen), or 1, a GWorld's pixels while
		// locked (2 = unlocked: a handle sits there; r71: 1 was refused, so
		// no GWorld was ever taken); 4 = 32-bit addressing
		&& (ReadMacInt16(pm + 14) & ~5) == 0;
}

// A QuickDraw region, line by line (r79). In memory: its size, its box, then,
// unless it is a plain rectangle (size 10), for each line where its shape
// changes: y, the x where inside and outside are swapped compared with the
// line above, 0x7fff; and 0x7fff after the last
struct cb_region {
	enum { MAX = 512 };
	uint32 p, end;			// what is still to read
	int top, left, bottom, right;
	int next;				// the next line where the shape changes
	int n, x[MAX];			// this line's spans: from x[0] to x[1], x[2] to x[3]...

	bool word(int &v)
	{
		if (p + 2 > end)
			return false;
		v = (int16)ReadMacInt16(p);
		p += 2;
		return true;
	}

	bool open(uint32 handle)
	{
		if (!cb_ram(handle, 4) || !cb_ram(ReadMacInt32(handle), 10))
			return false;
		p = ReadMacInt32(handle);
		const uint32 size = ReadMacInt16(p);
		if (size < 10 || !cb_ram(p, size))
			return false;
		end = p + size;
		top = (int16)ReadMacInt16(p + 2);
		left = (int16)ReadMacInt16(p + 4);
		bottom = (int16)ReadMacInt16(p + 6);
		right = (int16)ReadMacInt16(p + 8);
		p += 10;
		n = 0;
		if (size > 10)
			return word(next);
		x[0] = left; x[1] = right;		// a rectangle: the caller keeps to its lines
		n = 2;
		next = 0x7fff;
		return true;
	}

	bool holds(int t, int l, int b, int r) const { return p == end && t >= top && l >= left && b <= bottom && r <= right; }

	bool line(int y)					// y goes up from one call to the next
	{
		while (next <= y) {
			int m[MAX], k = 0, i = 0, v;
			do {
				if (!word(v))
					return false;
				for (; i < n && x[i] < v; k++) {
					if (k == MAX)
						return false;
					m[k] = x[i++];
				}
				if (i < n && x[i] == v)
					i++;				// twice swapped: gone
				else if (v != 0x7fff) {
					if (k == MAX)
						return false;
					m[k++] = v;
				}
			} while (v != 0x7fff);
			memcpy(x, m, k * sizeof(int));
			n = k;
			if (!word(next))
				return false;
		}
		return (n & 1) == 0;
	}
};

bool NQD_copybits_stretch(uint32 srcBits, uint32 dstBits, uint32 srcRect, uint32 dstRect, uint32 mode, uint32 maskRgn)
{
	if (!cb_ram(srcRect, 8) || !cb_ram(dstRect, 8))
		return false;
	const int st = (int16)ReadMacInt16(srcRect), sl = (int16)ReadMacInt16(srcRect + 2);
	const int sh = (int16)ReadMacInt16(srcRect + 4) - st, sw = (int16)ReadMacInt16(srcRect + 6) - sl;
	const int dt = (int16)ReadMacInt16(dstRect), dl = (int16)ReadMacInt16(dstRect + 2);
	const int dh = (int16)ReadMacInt16(dstRect + 4) - dt, dw = (int16)ReadMacInt16(dstRect + 6) - dl;
	if (sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0 || dw % sw || dh % sh)
		return false;									// not a whole factor: not ours, not counted
	const int fx = dw / sw, fy = dh / sh;
	const bool same = fx == 1 && fy == 1;				// (r86) left without a count: that is the usual copy
#define CB_LEAVE(n) do { if (!same) nqd_stretch_left[n]++; return false; } while (0)
	if ((int16)mode != 0 || maskRgn != 0)
		CB_LEAVE(0);
	uint32 spm, dpm;
	if (fx > 16 || fy > 16 || !cb_pixmap(srcBits, spm) || !cb_pixmap(dstBits, dpm))
		CB_LEAVE(1);

	// The current port (thePort, through A5), and the destination must be its pixel map
	const uint32 a5 = ReadMacInt32(0x904);
	if (!cb_ram(a5, 4) || !cb_ram(ReadMacInt32(a5), 4))
		CB_LEAVE(2);
	const uint32 port = ReadMacInt32(ReadMacInt32(a5));
	if (!cb_ram(port, 108) || (ReadMacInt16(port + 6) & 0xc000) != 0xc000 || !cb_ram(ReadMacInt32(port + 2), 4))
		CB_LEAVE(2);
	// More than drawing: recorded in a picture (picSave), given to the port's own
	// routines (grafProcs: a printer's...), or the pen hidden (r90: the image was
	// drawn and missing from the picture; tools/lab/portcheck)
	if (ReadMacInt32(port + 92) | ReadMacInt32(port + 104) || (int16)ReadMacInt16(port + 66) < 0)
		CB_LEAVE(2);
	if (same) {		// two plain rectangles let it through: QuickDraw's
		const uint32 v = ReadMacInt32(port + 24), c = ReadMacInt32(port + 28);
		if (!cb_ram(v, 4) || !cb_ram(c, 4) || !cb_ram(ReadMacInt32(v), 2) || !cb_ram(ReadMacInt32(c), 2)
			|| (ReadMacInt16(ReadMacInt32(v)) == 10 && ReadMacInt16(ReadMacInt32(c)) == 10))
			return false;
	}
	const uint32 ppm = ReadMacInt32(ReadMacInt32(port + 2));
	if (ppm != dpm && (!cb_ram(ppm, 50) || ReadMacInt32(ppm) != ReadMacInt32(dpm)
					   || ReadMacInt32(ppm + 6) != ReadMacInt32(dpm + 6) || ReadMacInt32(ppm + 10) != ReadMacInt32(dpm + 10)))
		CB_LEAVE(2);
	// srcCopy colours the picture unless the port draws black on white
	if (ReadMacInt16(port + 36) | ReadMacInt16(port + 38) | ReadMacInt16(port + 40))
		CB_LEAVE(3);
	if ((ReadMacInt16(port + 42) & ReadMacInt16(port + 44) & ReadMacInt16(port + 46)) != 0xffff)
		CB_LEAVE(3);

	// Both rectangles inside their pixel maps, the destination inside the
	// port's rectangle; its two regions: "whole" when they hide nothing
	const int sbt = (int16)ReadMacInt16(spm + 6), sbl = (int16)ReadMacInt16(spm + 8);
	const int dbt = (int16)ReadMacInt16(dpm + 6), dbl = (int16)ReadMacInt16(dpm + 8);
	if (st < sbt || sl < sbl || st + sh > (int16)ReadMacInt16(spm + 10) || sl + sw > (int16)ReadMacInt16(spm + 12)
		|| dt < dbt || dl < dbl || dt + dh > (int16)ReadMacInt16(dpm + 10) || dl + dw > (int16)ReadMacInt16(dpm + 12)
		|| dt < (int16)ReadMacInt16(port + 16) || dl < (int16)ReadMacInt16(port + 18)
		|| dt + dh > (int16)ReadMacInt16(port + 20) || dl + dw > (int16)ReadMacInt16(port + 22))
		CB_LEAVE(4);
	cb_region vis, clip;
	if (!vis.open(ReadMacInt32(port + 24)) || !clip.open(ReadMacInt32(port + 28)))
		CB_LEAVE(4);
	const bool whole = vis.holds(dt, dl, dt + dh, dl + dw) && clip.holds(dt, dl, dt + dh, dl + dw);
	if (same && whole)
		return false;

	const uint32 sbase = ReadMacInt32(spm), dbase = ReadMacInt32(dpm);
	const uint32 srb = ReadMacInt16(spm + 4) & 0x3fff, drb = ReadMacInt16(dpm + 4) & 0x3fff;
	const int gx = dl - dbl, gy = dt - dbt;				// on the screen: global coordinates
	if ((dbase == screen_base || sbase == screen_base) && ReadMacInt8(0x8cc)) {
		// The pointer is drawn into the screen by Mac OS, which hides it
		// before drawing there or reading from there: when it is shown near
		// either rectangle, QuickDraw does the copy. (Nothing of Mac OS runs
		// during ours.)
		const int my = (int16)ReadMacInt16(0x830), mx = (int16)ReadMacInt16(0x832);
		const int hx = sl - sbl, hy = st - sbt;
		if (dbase == screen_base && mx + 40 > gx && mx - 40 < gx + dw && my + 40 > gy && my - 40 < gy + dh)
			CB_LEAVE(5);
		if (sbase == screen_base && mx + 40 > hx && mx - 40 < hx + sw && my + 40 > hy && my - 40 < hy + sh)
			CB_LEAVE(5);
	}
	const uint32 s0 = sbase + (st - sbt) * srb + (sl - sbl) * 4, d0 = dbase + gy * drb + gx * 4;
	const uint32 slen = (sh - 1) * srb + sw * 4, dlen = (dh - 1) * drb + dw * 4;
	if (srb < (uint32)sw * 4 || drb < (uint32)dw * 4 || (sbase != screen_base && !cb_ram(s0, slen))
		|| (dbase != screen_base && !cb_ram(d0, dlen))
		|| (s0 < d0 + dlen && d0 < s0 + slen))			// the two overlap
		CB_LEAVE(6);

	// Each source point fx times along the line, each line fy times
	const uint8 *s = Mac2HostAddr(s0);
	uint8 *d = Mac2HostAddr(d0);
	static std::vector<uint32> line;					// (a hidden part: the line is made here first)
	if (!whole && !same)
		line.resize(dw);
	for (int y = 0; y < sh; y++, s += srb) {
		const uint32 *sp = (const uint32 *)s;
		uint32 *dp = whole ? (uint32 *)d : line.data();
		const uint32 *const made = same ? sp : dp;
		if (fx == 2)
			for (int x = 0; x < sw; x++, dp += 2)
				dp[0] = dp[1] = sp[x];
		else if (!same)
			for (int x = 0; x < sw; x++)
				for (int k = 0; k < fx; k++)
					*dp++ = sp[x];
		for (int k = whole ? 1 : 0; k < fy; k++) {
			if (whole) {
				memcpy(d + k * drb, d, dw * 4);
				continue;
			}
			const int v = dt + y * fy + k;				// the parts of this line that both regions show
			if (v < vis.top || v < clip.top || v >= vis.bottom || v >= clip.bottom)
				continue;
			if (!vis.line(v) || !clip.line(v))
				CB_LEAVE(4);							// (not a region: QuickDraw does it all again)
			for (int i = 0, j = 0; i < vis.n && j < clip.n; ) {
				const int l = std::max(std::max(vis.x[i], clip.x[j]), dl) - dl;
				const int r = std::min(std::min(vis.x[i + 1], clip.x[j + 1]), dl + dw) - dl;
				if (l < r)
					memcpy(d + k * drb + l * 4, made + l, (r - l) * 4);
				if (vis.x[i + 1] < clip.x[j + 1])
					i += 2;
				else
					j += 2;
			}
		}
		d += fy * drb;
	}
	nqd_stretch_clipped += !whole;
	nqd_stretch_native++;
	nqd_stretch_bytes += (uint64)dw * 4 * dh;
	if (dbase == screen_base)
		video_set_dirty_area(gx, gy, dw, dh);
	return true;
#undef CB_LEAVE
}

// At the end of start-up, with BlockMove's: InterfaceLib's transition vector
// for CopyBits goes through us. Only ROM 1.6's routine (its place and first
// words checked): an extension that replaced it, or another ROM, keeps its own.
static void InstallNativeCopyBits(void)
{
	if (!PrefsFindBool("gfxstretch"))
		return;
	const uint32 tv = FindLibSymbol("\014InterfaceLib", "\010CopyBits");
	if (!tv)
		return;
	const uint32 code = ReadMacInt32(tv);
	if (code != ROMBase + 0x12011c || ReadMacInt32(code) != 0x7ce90734 || ReadMacInt32(code + 4) != 0x7c0802a6) {
		printf("CopyBits: Mac OS's routine left as it is (not ROM 1.6's)\n");
		return;
	}
	const uint32 w[6] = {
		NativeOpcode(NATIVE_COPYBITS),			// done here: cr0.eq
		0x4d820020,								// beqlr
		0x3d800000 | (code >> 16),				// lis r12,code@h
		0x618c0000 | (code & 0xffff),			// ori r12,r12,code@l
		0x7d8903a6,								// mtctr r12
		0x4e800420 };							// bctr: Mac OS's routine (r2 is its TOC)
	const uint32 t = SheepMem::ReserveProc(sizeof(w));
	for (int k = 0; k < 6; k++)
		WriteMacInt32(t + 4 * k, w[k]);
	FlushCodeCache(t, t + sizeof(w));
	nqd_copybits_macos = code;
	WriteMacInt32(tv, t);
}

// Unknown hook
bool NQD_unknown_hook(uint32 arg)
{
	D(bug("accl_unknown_hook %08x\n", arg));
	NQD_set_dirty_area(arg);
	nqd_other_calls++;

	return false;
}

// Wait for graphics operation to finish
bool NQD_sync_hook(uint32 arg)
{
	D(bug("accl_sync_hook %08x\n", arg));
	return true;
}


/*
 *	Install Native QuickDraw acceleration hooks
 */

extern void InstallNativeBlockMove(void);	// sheepshaver_glue.cpp (0.1.46)

void VideoInstallAccel(void)
{
	InstallNativeBlockMove();				// at the same moment: end of start-up
	InstallNativeCopyBits();				// r70

	// Install acceleration hooks
	if (PrefsFindBool("gfxaccel")) {
		D(bug("Video: Installing acceleration hooks\n"));
		uint32 base;

		SheepVar bitblt_hook_info(sizeof(accl_hook_info));
		base = bitblt_hook_info.addr();
		WriteMacInt32(base + 0, NativeTVECT(NATIVE_NQD_BITBLT_HOOK));
		WriteMacInt32(base + 4, NativeTVECT(NATIVE_NQD_SYNC_HOOK));
		WriteMacInt32(base + 8, ACCL_BITBLT);
		NQDMisc(6, bitblt_hook_info.addr());

		SheepVar fillrect_hook_info(sizeof(accl_hook_info));
		base = fillrect_hook_info.addr();
		WriteMacInt32(base + 0, NativeTVECT(NATIVE_NQD_FILLRECT_HOOK));
		WriteMacInt32(base + 4, NativeTVECT(NATIVE_NQD_SYNC_HOOK));
		WriteMacInt32(base + 8, ACCL_FILLRECT);
		NQDMisc(6, fillrect_hook_info.addr());

		for (int op = 0; op < 8; op++) {
			switch (op) {
			case ACCL_BITBLT:
			case ACCL_FILLRECT:
				continue;
			}
			SheepVar unknown_hook_info(sizeof(accl_hook_info));
			base = unknown_hook_info.addr();
			WriteMacInt32(base + 0, NativeTVECT(NATIVE_NQD_UNKNOWN_HOOK));
			WriteMacInt32(base + 4, NativeTVECT(NATIVE_NQD_SYNC_HOOK));
			WriteMacInt32(base + 8, op);
			NQDMisc(6, unknown_hook_info.addr());
		}
	}
}


/*
 *	RAVE (3D) for Mac OS's programs, drawn by the host's graphics card through
 *	OpenGL (r72, setting raveaccel, off by default: nothing of it then exists
 *	in Mac memory, no OpenGL is touched and no routine of Mac OS is changed).
 *
 *	One module, in rave/, built with this file (no build file names it):
 *	  rave_host      the OpenGL context (never shown) and the way of a
 *	                 finished frame into the Mac's memory     ShapeShiftShaver
 *	  rave_engine    the engine offered to Apple's RAVE library,
 *	  rave_dispatch  its routines' entry from PowerPC code,
 *	  rave_draw_context  the draw contexts       (C) 2026 Sierra Burkhart
 *	  rave_gl_renderer   the drawing             (C) 2026 RandoOnSteam
 *	  gl_guest       Mac OS's own OpenGL, handed to the host's (r87, setting
 *	                 glaccel)                                 ShapeShiftShaver
 *	The four before it come from asvitkine/macemu, branch feat/gfxaccel-rave-sdl2
 *	(GPL 2 or later); what was changed is said at the head of each file.
 *	The renderer sits behind rave_renderer.h: another one (Metal on the Macs)
 *	can take its place without touching the engine.
 */

#if EMULATED_PPC
#define ENABLE_GFXACCEL 1			// (the name the four files are written under)
#include "rave/rave_host.cpp"
#include "rave/rave_engine.cpp"
#include "rave/rave_dispatch.cpp"
#include "rave/rave_draw_context.cpp"
#include "rave/rave_gl_renderer.cpp"
#include "rave/gl_guest.cpp"
#else
// A PowerPC host runs Mac OS's code itself: no engine there
void RaveThunksInit(void) {}
void RaveTaskTick(void) {}
void RaveResetForReboot(void) {}
#endif
