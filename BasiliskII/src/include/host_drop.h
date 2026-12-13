/*
 *  host_drop.h - files and folders dropped on the Mac window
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

#ifndef HOST_DROP_H
#define HOST_DROP_H

// A file or folder dropped on the Mac window (SDL's event, emulator thread):
// a disk image is mounted as a CD-ROM, anything else copied into the shared
// folder (ShapeShiftShaver 0.1.52)
extern void HostDropItem(const char *path);

// Emulator thread, each frame: the window title's addition about copies
// ("" none); true when it changed since the last call
extern bool HostDropTitle(char *out, size_t size);

// A message for the user, once (NULL: none); shown outside SDL's event callback
extern const char *HostDropNotice(void);

// Quit: the copy under way stops, its unfinished copy is removed
extern void HostDropExit(void);

// The parts the tests use (tools/hostdrop)
extern bool hostdrop_is_disk_image(const char *path);
extern bool hostdrop_copy(const char *src, const char *dest_dir, char *mac_name, char *err, size_t err_size);

#endif
