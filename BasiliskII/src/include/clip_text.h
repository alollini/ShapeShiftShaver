/*
 *  clip_text.h - clipboard text between Mac OS and the host
 *
 *  ShapeShiftShaver (C) 2026 Alexandre Lollini (alollini) and contributors
 *  Part of Basilisk II / SheepShaver (C) 1997-2008 Christian Bauer et al.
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

/*
 *  One text conversion for every host (0.1.58): MacRoman <-> Unicode with the
 *  shared folder's table (extfs_ad_core.h: Apple's ROMAN.TXT, 0xdb = euro),
 *  a combining accent joined to its letter, line ends CR <-> LF (CR LF on
 *  Windows), '?' for what MacRoman lacks. Before, Windows went through ISO
 *  Latin-1 (no euro, oe, curly quotes or ellipsis) and Linux had no
 *  clipboard at all. Needs sysdeps.h first.
 */

#ifndef CLIP_TEXT_H
#define CLIP_TEXT_H

#include <string>
#include <vector>
#include "extfs_defs.h"
#include "extfs_ad_core.h"

// Most host text taken into Mac OS (TextEdit holds 32 KB; more costs time and
// memory at each host copy for nothing)
const size_t CLIP_TEXT_MAX = 64 * 1024;

// Mac text -> UTF-8 with the host's line ends
static inline std::string clip_mac_to_utf8(const uint8 *p, size_t n, bool crlf)
{
	std::string out;
	out.reserve(n + n / 4);
	for (size_t i = 0; i < n; i++) {
		const uint8 c = p[i];
		if (c == 13) {					// Mac line end
			if (crlf)
				out += '\r';
			out += '\n';
		} else if (c != 0) {			// (host text ends at a NUL)
			char b[4];
			const uint32 u = c < 0x80 ? c : ad_macroman_hi[c - 0x80];
			out.append(b, ad_put_utf8(b, b + sizeof(b), u) - b);
		}
	}
	return out;
}

// UTF-8 (ends at a NUL) -> Mac text, at most max bytes
static inline std::vector<uint8> clip_utf8_to_mac(const char *s, size_t max)
{
	std::vector<uint8> out;
	const uint8 *p = (const uint8 *)s;
	while (*p && out.size() < max) {
		if (*p == '\r' || *p == '\n') {	// CR LF, LF or CR -> CR
			out.push_back(13);
			p += (p[0] == '\r' && p[1] == '\n') ? 2 : 1;
			continue;
		}
		uint32 u;
		const int n = ad_get_utf8(p, u);
		if (n == 0) {					// not UTF-8: that byte becomes '?'
			out.push_back('?');
			p++;
			continue;
		}
		p += n;
		int c = ad_mac_of(u);
		if (c < 0) {
			if (u == 0xfeff)			// byte order mark
				continue;
			bool joined = false;		// combining accent: onto the letter before
			if (!out.empty())
				for (size_t i = 0; i < sizeof(ad_compose) / sizeof(ad_compose[0]); i++)
					if (ad_compose[i].mark == u && ad_compose[i].base == out.back()) {
						out.back() = ad_compose[i].mac;
						joined = true;
						break;
					}
			if (joined)
				continue;
			c = '?';
		}
		out.push_back((uint8)c);
	}
	return out;
}

#endif
