/*
 *  what_file.h - what is a file or a folder given to the settings window?
 *
 *  ShapeShiftShaver (C) 2026 alollini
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
 *  Told by what is in it, not by where it was let go (r86; its own file since
 *  r87, for the two windows: ImGui's, and GTK's when no SDL window can open).
 *  Needs host_drop.cpp. Tests: tools/hostdrop.
 */

#ifndef WHAT_FILE_H
#define WHAT_FILE_H

#include <string>
#include <vector>
#include <algorithm>
#include "prefs_check.h"
#include "host_drop.h"

namespace what_file {

enum Kind { NOTHING, DISK, CD, FOLDER, ROM, KEYMAP, WAV };

static inline bool ends(const std::string &s, const char *end)		// (end: small letters)
{
	const size_t n = strlen(end);
	for (size_t i = 0; i < n; i++)
		if (s.size() < n || tolower((unsigned char)s[s.size() - n + i]) != end[i])
			return false;
	return true;
}

static inline bool cd_name(const std::string &p)
{
	return ends(p, ".iso") || ends(p, ".cdr") || ends(p, ".toast") || ends(p, ".cue");
}

// A disk or CD image by what it holds (host_drop.cpp) or by its name's end, a
// drive of this computer, a PC's disk (File Exchange opens it), or a blank
// file: a new disk, which Mac OS offers to initialize
static inline bool is_disk(const std::string &path)
{
	const char *p = path.c_str();
	if (prefs_check::is_device(p))
		return true;
	if (prefs_check::never_a_disk(p))		// a folder: before any opening, which Windows refuses for it
		return false;
	if (prefs_check::is_dir(p) || cd_name(path) || hostdrop_is_disk_image(p))
		return true;
	FILE *f = fopen(p, "rb");
	if (f == NULL)				// held, so not judged (Windows, during a session: the disk Mac OS runs from)
		return true;
	std::vector<char> b(34 * 1024);
	const bool read = fread(&b[0], 1, b.size(), f) == b.size();
	fclose(f);
	static const char *const names[] = { ".dsk", ".img", ".image", ".hfv", ".hda" };
	for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
		if (ends(path, names[i]))
			return true;
	return read && ((b[510] == 0x55 && (b[511] & 0xff) == 0xaa) || std::count(b.begin(), b.end(), b[0]) == (long)b.size());
}

// A Mac's ROM: 'p' of a PowerPC Mac (Mac OS 9's "Mac OS ROM" file, or 4 MB), 'k' of a 68k one, 0 none
static inline char rom_of(const std::string &path, bool sheepshaver)
{
	FILE *f = fopen(path.c_str(), "rb");
	if (f == NULL)
		return 0;
	fseek(f, 0, SEEK_END);
	const long size = ftell(f);
	char kind = 0;
	uint8 b[16];
	if (prefs_check::read_at(f, 0, b, 11) && !memcmp(b, "<CHRP-BOOT>", 11))
		kind = 'p';
	else if (size == 4 << 20) {
		if (prefs_check::read_at(f, 0x30d064, b, 8) && (!memcmp(b, "Boot ", 5) || !memcmp(b, "NewWorld", 8)))	// its name (rom_patches.cpp)
			kind = 'p';
	} else if (size >= 64 << 10 && size <= 1 << 20 && !(size & (size - 1))) {
		std::vector<uint8> r((size_t)size);
		if (prefs_check::read_at(f, 0, &r[0], r.size())) {			// its first four bytes: the sum of the words after them
			uint32 sum = 0;
			for (size_t i = 4; i < r.size(); i += 2)
				sum += prefs_check::be16(&r[i]);
			if (sum == prefs_check::be32(&r[0]))
				kind = 'k';
		}
	}
	fclose(f);
	if (!kind && size >= 64 << 10 && size <= 4 << 20) {			// by its name: the check before Start says more
		std::string name = path.substr(path.find_last_of("/\\") + 1);
		std::transform(name.begin(), name.end(), name.begin(), tolower);
		if (name.find("rom") != std::string::npos)
			kind = sheepshaver ? 'p' : 'k';
	}
	return kind;
}

// What it is; NOTHING: 'why' ends a sentence that begins with its name
static inline Kind of(const std::string &path, bool sheepshaver, std::string &why)
{
	const char *p = path.c_str();
	why.clear();
	if (prefs_check::is_dir(p)) {
		if (!prefs_check::never_a_disk(p))
			return DISK;						// macOS's sparse bundle
		if (!ends(path, ".app") && !ends(path, ".sheepvm"))
			return FOLDER;
		why = " is a program or a virtual machine, not a folder to share.";
		return NOTHING;
	}
	uint8 b[12] = { 0 };
	FILE *f = fopen(p, "rb");
	if (f == NULL) {
		why = " cannot be read (is another program using it?).";
		return NOTHING;
	}
	const bool head = prefs_check::read_at(f, 0, b, 12);
	fclose(f);
	if (prefs_check::is_keymap(p))
		return KEYMAP;
	if (head && !memcmp(b, "RIFF", 4) && !memcmp(b + 8, "WAVE", 4))
		return WAV;
	if (head && ((!memcmp(b, "FORM", 4) && !memcmp(b + 8, "AIF", 3)) || !memcmp(b, "ID3", 3) || !memcmp(b, "OggS", 4) || !memcmp(b, "fLaC", 4))) {
		why = " is a sound, but the startup chime needs a WAV file.";
		return NOTHING;
	}
	if (is_disk(path))
		return cd_name(path) ? CD : DISK;
	const char rom = rom_of(path, sheepshaver);
	if (rom == (sheepshaver ? 'p' : 'k'))
		return ROM;
	if (rom)
		why = sheepshaver ? " is the ROM of a 68k Mac: it is for Basilisk II. Here, the \"Mac OS ROM\" file of Mac OS 9.0.4."
		                  : " is the ROM of a PowerPC Mac: it is for ShapeShiftShaver. Here, the ROM of a 68k Mac.";
	else
		why = " is not a disk or CD image, a ROM, a keyboard map or a WAV sound.\n"
		      "To give a file to Mac OS itself, drop it on the Mac's own window while Mac OS runs.";
	return NOTHING;
}

// For a list that takes disks and CDs only (the GTK 2 window): empty, or the alert
static inline std::string not_a_disk(const std::string &path, bool sheepshaver)
{
	std::string why;
	const Kind kind = of(path, sheepshaver, why);
	if (kind == DISK || kind == CD)
		return "";
	return "\"" + path.substr(path.find_last_of("/\\") + 1) + "\"" + (kind == NOTHING ? why : " is not a disk or CD image: it has its own field, in this window.") + "\nNothing is changed.";
}

}

#endif
