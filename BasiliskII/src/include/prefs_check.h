/*
 *  prefs_check.h - settings checked before Mac OS starts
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
 *  Alex (10 Dec 2026): when the ROM, the startup disk, the shared folder or
 *  the keyboard map is not set, or not found (a disk moved or renamed), the
 *  settings window must come BEFORE Mac OS starts (grey screen with the
 *  floppy, "no ROM" alert). prefs_check::Problems() lists them in plain
 *  words, one per line; fatal = Mac OS cannot start (no ROM, no startup
 *  disk). Header only: one copy for both programs, no build file to touch.
 *  Read only: files are opened for reading, never changed.
 *  An image it cannot read as HFS/HFS+ (MFS floppy, Disk Copy file, CD) is
 *  given the benefit of the doubt: only a volume seen without a System
 *  Folder counts as "not a startup disk".
 */

#ifndef PREFS_CHECK_H
#define PREFS_CHECK_H

#include <string>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "prefs.h"

namespace prefs_check {

static inline uint32 be16(const uint8 *p) { return (p[0] << 8) | p[1]; }
static inline uint32 be32(const uint8 *p) { return ((uint32)p[0] << 24) | ((uint32)p[1] << 16) | ((uint32)p[2] << 8) | p[3]; }

static inline bool read_at(FILE *f, uint64 off, uint8 *buf, size_t len)
{
#if defined(_WIN32)
	if (_fseeki64(f, (long long)off, SEEK_SET) != 0)
#else
	if (fseeko(f, (off_t)off, SEEK_SET) != 0)
#endif
		return false;
	return fread(buf, 1, len, f) == len;
}

// HFS+ volume header at vol + 1024: 1 = a System Folder is blessed
// (finderInfo[0]), 0 = none, -1 = not HFS+
static inline int hfsplus_bootable(FILE *f, uint64 vol)
{
	uint8 h[0x60];
	if (!read_at(f, vol + 1024, h, sizeof(h)))
		return -1;
	if (be16(h) != 0x482b && be16(h) != 0x4858)		// "H+", "HX"
		return -1;
	return be32(h + 0x50) != 0;
}

// HFS or HFS+ volume at vol: 1 bootable, 0 not, -1 not recognized
static inline int volume_bootable(FILE *f, uint64 vol)
{
	uint8 h[0x82];
	if (!read_at(f, vol + 1024, h, sizeof(h)))
		return -1;
	if (be16(h) == 0x4244) {						// HFS ("BD")
		if (be16(h + 0x7c) == 0x482b) {				// wrapper: HFS+ inside
			const uint64 emb = vol + (uint64)be16(h + 0x1c) * 512
							 + (uint64)be16(h + 0x7e) * be32(h + 0x14);
			return hfsplus_bootable(f, emb);
		}
		return be32(h + 0x5c) != 0;					// drFndrInfo[0]
	}
	return hfsplus_bootable(f, vol);
}

// A disk image: 1 startup disk, 0 HFS/HFS+ without System Folder,
// -1 not recognized (assumed fine), -2 not found
static inline bool is_dir(const char *p);

static inline int disk_bootable(const char *path)
{
	if (is_dir(path))			// a sparse bundle (disk_sparsebundle.cpp): not looked into
		return -1;
	FILE *f = fopen(path, "rb");
	if (f == NULL)
		return -2;
	uint8 b[512];
	int r = -1;
	if (read_at(f, 0, b, sizeof(b)) && be16(b) == 0x4552) {	// "ER": Apple partition map
		uint32 n = 1;
		for (uint32 i = 1; i <= n && i < 64; i++) {
			if (!read_at(f, (uint64)i * 512, b, sizeof(b)) || be16(b) != 0x504d)	// "PM"
				break;
			n = be32(b + 4);
			if (strncmp((const char *)b + 48, "Apple_HFS", 9) == 0) {
				const int v = volume_bootable(f, (uint64)be32(b + 8) * 512);
				if (v > r)
					r = v;
			}
		}
	} else
		r = volume_bootable(f, 0);
	fclose(f);
	return r;
}

// A drive, not a file: not looked at (/dev/disk2; Windows \\.\PhysicalDrive1, D:)
static inline bool is_device(const char *p)
{
#ifdef _WIN32
	if (strncmp(p, "\\\\.\\", 4) == 0)
		return true;
	return ((p[0] | 0x20) >= 'a' && (p[0] | 0x20) <= 'z' && p[1] == ':'
			&& (p[2] == 0 || ((p[2] == '\\' || p[2] == '/') && p[3] == 0)));
#else
	return strncmp(p, "/dev/", 5) == 0;
#endif
}

static inline bool is_dir(const char *p)
{
	struct stat st;
	return stat(p, &st) == 0 && (st.st_mode & S_IFMT) == S_IFDIR;
}

static inline bool readable(const char *p)
{
	FILE *f = fopen(p, "rb");
	if (f == NULL)
		return false;
	fclose(f);
	return true;
}

// The ROM, as the program loads it: the "rom" setting, else default names
// in the current folder. sheepshaver: a "Mac OS ROM" file (CHRP-BOOT, LZSS
// = Mac OS 9.0.4 and older; parcels = 9.1 and later) or a 4 MB image;
// Basilisk II: a 64 KB to 1 MB image
static inline void check_rom(bool sheepshaver, std::string &out, bool &fatal)
{
	const char *set = PrefsFindString("rom");
	const char *names[3] = { set && *set ? set : "ROM", sheepshaver ? "Mac OS ROM" : NULL, NULL };
	FILE *f = NULL;
	const char *used = NULL;
	for (int i = 0; names[i] && f == NULL; i++)
		if ((f = fopen(names[i], "rb")) != NULL)
			used = names[i];
	if (set && *set && used != set) {
		out += "ROM file not found: ";
		out += set;
		out += f ? " (another one, found in the program's folder, is used)\n" : "\n";
	}
	if (f == NULL) {
		if (!set || !*set)
			out += sheepshaver ? "No ROM file is set: choose the \"Mac OS ROM\" file (from the System Folder of Mac OS 9.0.4).\n"
							   : "No ROM file is set: choose the ROM of a 68k Mac.\n";
		fatal = true;
		return;
	}
	fseek(f, 0, SEEK_END);
	const long size = ftell(f);
	std::string head(64 * 1024, '\0');				// the CHRP-BOOT script (10 KB in ROM 1.6)
	fseek(f, 0, SEEK_SET);
	head.resize(fread(&head[0], 1, head.size(), f));
	fclose(f);
	if (sheepshaver) {
		if (size == 4 * 1024 * 1024)
			return;
		if (head.compare(0, 11, "<CHRP-BOOT>") == 0) {
			if (head.find("constant lzss-offset") != std::string::npos)
				return;
			if (head.find("constant parcels-offset") != std::string::npos) {
				out += "The ROM file is from Mac OS 9.1 or later: ShapeShiftShaver needs the \"Mac OS ROM\" "
					   "of Mac OS 9.0.4 (version 1.6).\n";
				return;
			}
		}
		out += "The ROM file is not a Mac OS ROM: ";
		out += used;
		out += "\n";
		fatal = true;
	} else {
		if (size == 64 * 1024 || size == 128 * 1024 || size == 256 * 1024 || size == 512 * 1024 || size == 1024 * 1024)
			return;
		out += "The ROM file has a size no 68k Mac ROM has (64 KB to 1 MB): ";
		out += used;
		out += "\n";
		fatal = true;
	}
}

// A file smaller than any floppy is no disk (r84: Alex's keyboard map, dropped
// on the settings window with his disk, was one: Mac OS asked to initialize a
// disk of 12 KB, and as Windows opens a disk for one program only, the map could
// not be read any more). A folder neither (r87: "unix", dropped the same way
// before r86), but for macOS's sparse bundle. Left alone by both programs'
// drivers too, and taken out of the settings window's list
static inline bool never_a_disk(const char *p)
{
	if (is_device(p))
		return false;
	if (is_dir(p)) {
#ifndef _WIN32
		const std::string s = p;
		struct stat st;
		if (stat((s + "/Info.plist").c_str(), &st) == 0 && is_dir((s + "/bands").c_str()))
			return false;
#endif
		return true;
	}
	FILE *f = fopen(p, "rb");
	if (f == NULL)
		return false;
	uint8 b;
	const bool small = !read_at(f, 100 * 1024 - 1, &b, 1);
	fclose(f);
	return small;
}

// A keycodes file: lines that begin with "sdl " in its first kilobytes
static inline bool is_keymap(const char *p)
{
	FILE *f = fopen(p, "r");
	if (f == NULL)
		return false;
	bool table = false;
	char line[256];
	for (int i = 0; i < 400 && !table && fgets(line, sizeof(line), f); i++)
		table = strncmp(line, "sdl ", 4) == 0;
	fclose(f);
	return table;
}

// Disks (and floppies for Basilisk II): moved or renamed, startup disk.
// A CD set to start from (bootdriver -62) counts as a startup disk. session:
// asked while Mac OS runs (the settings window opened with the hotkey)
static inline void check_disks(bool sheepshaver, bool session, std::string &out, bool &fatal)
{
	int listed = 0, found = 0, startup = 0, unknown = 0;
	static const char *kinds[2] = { "disk", "floppy" };
	for (int k = 0; k < (sheepshaver ? 1 : 2); k++) {
		const char *d;
		for (int i = 0; (d = PrefsFindString(kinds[k], i)) != NULL; i++) {
			const char *p = d[0] == '*' ? d + 1 : d;		// "*": read-only
			if (!*p || never_a_disk(p))
				continue;
			listed++;
			if (is_device(p)) {								// a drive: not looked at
				found++;
				unknown++;
				continue;
			}
			const int b = disk_bootable(p);
			if (b == -2) {
				// r75 (issue 17): there, but it cannot be opened: on Windows a
				// disk another copy of the program still holds (started again
				// while the first one was closing) was called "not found"
				struct stat st;
				const bool there = stat(p, &st) == 0;
				if (there && session) {
					// r77 (issue 17): Windows opens a disk for one program only,
					// and Mac OS runs from this one. It was called "in use", and
					// nothing could be saved during a session
					found++;
					unknown++;
					continue;
				}
				if (there)
					out += "Disk in use by another program (is the emulator still running or closing?), or not readable: ";
				else
					out += "Disk not found (moved or renamed?): ";
				out += p;
				out += "\n";
				continue;
			}
			found++;
			if (b == 1)
				startup++;
			else if (b == -1)
				unknown++;
		}
	}
	const char *cd = PrefsFindString("cdrom");
	const bool cd_boot = cd && *cd && (int32)PrefsFindInt32("bootdriver") == -62
						 && (is_device(cd) || readable(cd));
	if (cd_boot)
		return;
	if (listed == 0) {
		out += "No disk is set: add your Mac OS disk image.\n";
		fatal = true;
	} else if (found == 0) {
		fatal = true;		// all missing: listed above
	} else if (startup == 0 && unknown == 0) {
		out += "None of the disks has a System Folder: Mac OS cannot start from them.\n";
		fatal = true;
	}
}

// Shared folder: a real folder, not the whole computer (Windows: a
// relative path is next to the .exe, and the folder itself is created by
// posix_emu.cpp, so only a missing parent is a problem there)
static inline void check_shared_folder(std::string &out)
{
	const char *p = PrefsFindString("extfs");
	if (p == NULL || !*p)
		return;
#ifdef _WIN32
	if (strcmp(p, "/") == 0 || strcmp(p, "\\") == 0 || is_device(p)) {
		out += "The shared folder is a whole drive: choose a folder.\n";
		return;
	}
	const bool relative = !(p[0] == '\\' || p[0] == '/' || (p[0] && p[1] == ':'));
	if (relative || is_dir(p))
		return;
	std::string parent(p);
	while (parent.size() > 1 && (parent[parent.size() - 1] == '\\' || parent[parent.size() - 1] == '/'))
		parent.erase(parent.size() - 1);
	const size_t cut = parent.find_last_of("\\/");
	if (cut != std::string::npos) {
		parent.erase(cut ? cut : 1);
		if (parent.size() == 2 && parent[1] == ':')
			parent += "\\";
		if (is_dir(parent.c_str()))
			return;
	}
	out += "Shared folder not found: ";
	out += p;
	out += "\n";
#else
	if (strcmp(p, "/") == 0)
		out += "The shared folder is the whole computer (\"/\"): choose a folder.\n";
	else if (!is_dir(p)) {
		out += "Shared folder not found: ";
		out += p;
		out += "\n";
	}
#endif
}

// Keyboard map: a file set in the settings must exist (else the program's
// own copy is used without a word)
static inline void check_keycodes(std::string &out)
{
	if (!PrefsFindBool("keycodes"))
		return;
	const char *p = PrefsFindString("keycodefile");
	if (!p || !*p)
		return;
	if (!readable(p)) {
		out += "Keyboard map file not found: ";
		out += p;
		out += "\n";
		return;
	}
	// Another file put there by mistake (r68: the ROM)
	if (!is_keymap(p)) {
		out += "Keyboard map: not a keycodes file (empty the field: the program has its own): ";
		out += p;
		out += "\n";
	}
}

// All of it: "" when everything looks right
static inline std::string Problems(bool sheepshaver, bool *fatal, bool session = false)
{
	std::string out;
	bool f = false;
	check_rom(sheepshaver, out, f);
	check_disks(sheepshaver, session, out, f);
	check_shared_folder(out);
	check_keycodes(out);
	if (fatal)
		*fatal = f;
	return out;
}

// The words shown above the list
static inline std::string Notice(const std::string &problems, bool fatal, const char *then)
{
	std::string s = PrefsFirstLaunch ? "First launch: drop a ROM, disks and a folder to share on this window, or choose them.\n"
									   "Mac OS needs these settings to start:\n\n"
				  : fatal ? "Mac OS cannot start with these settings:\n\n"
						  : "Please check these settings before Mac OS starts:\n\n";
	s += problems;
	if (then && *then) {
		s += "\n";
		s += then;
	}
	return s;
}

} // namespace prefs_check

#endif
