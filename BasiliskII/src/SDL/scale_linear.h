/*
 *  scale_linear.h - Mac screen scaled in linear light (ShapeShiftShaver 0.1.41)
 *
 *  Copyright (C) 2026 alollini (ShapeShiftShaver)
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  Why: a screen shows light that grows like the pixel value to the power
 *  ~2.2 (sRGB). Mixing two pixel VALUES half and half (what the GPU's
 *  smooth filter does) gives far less than half their light: a 1-pixel
 *  bright line on black loses ~19 % of its light with Sharp, ~38 % with
 *  Smooth (Alex, 10 Dec: Lunatic Fringe darker than at whole sizes). Here
 *  values become light first (table), are mixed, then go back (table): the
 *  light is kept, as a real enlarging lens would.
 *  sharp: each screen pixel = the Mac pixels under it, by area (box).
 *  smooth: bilinear, the same as the GPU's, but in light.
 *  Pixels: 4 bytes, memory order x R G B (SDL BGRA8888, the Mac's 32-bit
 *  layout), read as words on little-endian hosts; output's first byte 0xff.
 *  Only for scales of 1 or more (each screen pixel touches at most 2 x 2
 *  Mac pixels). Included once, by video_sdl2.cpp.
 */

#ifndef SCALE_LINEAR_H
#define SCALE_LINEAR_H

#include <math.h>
#include <string.h>
#include <stdlib.h>

namespace lin_scale {

enum { LBITS = 14, LMAX = (1 << LBITS) - 1 };	// light: 0..16383
static uint16 dec[256];						// value -> light
static uint8 enc[LMAX + 1];					// light -> value
static bool tables_ready = false;

static void init_tables(void)
{
	if (tables_ready)
		return;
	for (int v = 0; v < 256; v++) {
		const double s = v / 255.0;
		const double l = s <= 0.04045 ? s / 12.92 : pow((s + 0.055) / 1.055, 2.4);
		dec[v] = (uint16)floor(l * LMAX + 0.5);
	}
	for (int L = 0; L <= LMAX; L++) {
		const double l = (double)L / LMAX;
		const double s = l <= 0.0031308 ? l * 12.92 : 1.055 * pow(l, 1 / 2.4) - 0.055;
		int v = (int)floor(s * 255 + 0.5);
		enc[L] = (uint8)(v < 0 ? 0 : v > 255 ? 255 : v);
	}
	for (int v = 0; v < 256; v++)			// unmixed pixels come back unchanged
		enc[dec[v]] = (uint8)v;
	tables_ready = true;
}

// One axis: for each screen pixel, its first Mac pixel s0 and the weight
// (0..256) of the next one; lo[s] / hi[s]: the first screen pixel that
// touches Mac pixel s / that lies wholly past Mac pixels before s
struct axis {
	int n_src, n_out, mode;
	uint16 *s0, *w1;
	int *lo, *hi;
	axis() : n_src(0), n_out(0), mode(-1), s0(NULL), w1(NULL), lo(NULL), hi(NULL) {}
	~axis() { release(); }
	void release(void) { free(s0); free(w1); free(lo); free(hi); s0 = w1 = NULL; lo = hi = NULL; n_src = n_out = 0; }
	bool build(int src, int out, int m)
	{
		if (src == n_src && out == n_out && m == mode && s0)
			return true;
		release();
		s0 = (uint16 *)malloc(out * sizeof(uint16));
		w1 = (uint16 *)malloc(out * sizeof(uint16));
		lo = (int *)malloc((src + 1) * sizeof(int));
		hi = (int *)malloc((src + 1) * sizeof(int));
		if (!s0 || !w1 || !lo || !hi) {
			release();
			return false;
		}
		const double r = (double)src / out;		// Mac pixels per screen pixel (<= 1)
		for (int i = 0; i < out; i++) {
			int a;
			double w;
			if (m == 0) {						// sharp: area under the screen pixel
				const double x0 = i * r, x1 = (i + 1) * r;
				a = (int)floor(x0 + 1e-9);
				const double edge = a + 1;
				w = x1 > edge + 1e-9 ? (x1 - edge) / r : 0;
			} else {							// smooth: bilinear about the centre
				const double c = (i + 0.5) * r - 0.5;
				a = (int)floor(c);
				w = c - a;
				if (a < 0) { a = 0; w = 0; }
			}
			if (a >= src - 1) { a = src - 1; w = 0; }
			int wi = (int)floor(w * 256 + 0.5);
			if (wi >= 256) { a++; wi = 0; }		// all of the next one
			if (a >= src) { a = src - 1; wi = 0; }
			s0[i] = (uint16)a;
			w1[i] = (uint16)wi;
		}
		// s0 never decreases: one pass each
		int i = 0;
		for (int s = 0; s <= src; s++) {
			while (i < out && s0[i] + (w1[i] ? 1 : 0) < s)
				i++;
			lo[s] = i;
		}
		i = 0;
		for (int s = 0; s <= src; s++) {
			while (i < out && s0[i] < s)
				i++;
			hi[s] = i;
		}
		n_src = src; n_out = out; mode = m;
		return true;
	}
};

// Pixels as 32-bit words: memory x R G B read on a little-endian host
// (video_sdl2.cpp checks) = x | R << 8 | G << 16 | B << 24
// (not named OPAQUE/RGB_MASK: windows.h defines OPAQUE as a macro)
enum { PIX_RGB = 0xffffff00u, PIX_ALPHA = 0x000000ffu };

// Two pixels mixed in light, w = weight of b (1..255)
static inline uint32 mix2(uint32 a, uint32 b, uint32 w)
{
	uint32 o = PIX_ALPHA;
	for (int sh = 8; sh < 32; sh += 8) {
		const uint32 L = (dec[(a >> sh) & 0xff] * (256 - w) + dec[(b >> sh) & 0xff] * w + 128) >> 8;
		o |= (uint32)enc[L] << sh;
	}
	return o;
}

// Four pixels mixed in light (wx, wy: weights of the right and lower ones)
static inline uint32 mix4(uint32 p00, uint32 p01, uint32 p10, uint32 p11, uint32 wx, uint32 wy)
{
	uint32 o = PIX_ALPHA;
	for (int sh = 8; sh < 32; sh += 8) {
		const uint32 top = dec[(p00 >> sh) & 0xff] * (256 - wx) + dec[(p01 >> sh) & 0xff] * wx;
		const uint32 bot = dec[(p10 >> sh) & 0xff] * (256 - wx) + dec[(p11 >> sh) & 0xff] * wx;
		const uint32 L = (top * (256 - wy) + bot * wy + 32768) >> 16;
		o |= (uint32)enc[L > LMAX ? LMAX : L] << sh;
	}
	return o;
}

// Screen pixels [ox0, ox1) x [oy0, oy1) from the Mac screen src (pitch in
// bytes) into dst (the screen rectangle's first pixel, dpitch in bytes).
// Where all the Mac pixels under a screen pixel have one color (most of
// the screen) it is copied as it is; a screen row made of the same Mac row
// as the one before it is copied whole
static void scale_rect(const uint8 *src, int spitch, const axis &ax, const axis &ay,
					   int ox0, int ox1, int oy0, int oy1, uint8 *dst, int dpitch)
{
	const int n = ox1 - ox0;
	for (int y = oy0; y < oy1; y++) {
		uint32 *o = (uint32 *)(dst + (y - oy0) * dpitch);
		const int sy = ay.s0[y];
		const uint32 wy = ay.w1[y];
		if (y > oy0 && !wy && !ay.w1[y - 1] && ay.s0[y - 1] == sy) {
			memcpy(o, dst + (y - 1 - oy0) * dpitch, n * 4);
			continue;
		}
		const uint32 *r0 = (const uint32 *)(src + sy * spitch);
		const uint32 *r1 = wy ? (const uint32 *)(src + (sy + 1) * spitch) : r0;
		for (int x = ox0; x < ox1; x++, o++) {
			const int sx = ax.s0[x];
			const uint32 wx = ax.w1[x];
			const uint32 p00 = r0[sx];
			if (!wx) {
				if (!wy) { *o = p00 | PIX_ALPHA; continue; }
				const uint32 p10 = r1[sx];
				*o = ((p00 ^ p10) & PIX_RGB) ? mix2(p00, p10, wy) : p00 | PIX_ALPHA;
			} else {
				const uint32 p01 = r0[sx + 1];
				if (!wy) {
					*o = ((p00 ^ p01) & PIX_RGB) ? mix2(p00, p01, wx) : p00 | PIX_ALPHA;
					continue;
				}
				const uint32 p10 = r1[sx], p11 = r1[sx + 1];
				if (((p00 ^ p01) | (p00 ^ p10) | (p00 ^ p11)) & PIX_RGB)
					*o = mix4(p00, p01, p10, p11, wx, wy);
				else
					*o = p00 | PIX_ALPHA;
			}
		}
	}
}

} // namespace lin_scale

#endif
