/*
 *  extfs_ad.h - shared folder ("extfs") storage, the same on every host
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
 *  One format on Linux, macOS and Windows (ShapeShiftShaver 0.1.44), so that
 *  a shared folder copied or synced (Dropbox...) between them keeps Mac files
 *  whole:
 *
 *  - Resource fork and Finder info (type, creator, flags) go into an
 *    AppleDouble companion "._name" next to "name" (Apple's format, RFC 1740,
 *    laid out byte for byte as macOS writes it on FAT, exFAT and SMB disks,
 *    so macOS, Tiger and Samba read them too). The shared folder's own
 *    Finder info: "._" + U+F029 inside it ("._." as macOS writes it at a FAT
 *    disk's root, with the period's stand-in: Windows drops a final period).
 *  - A "._" file only when it holds something: a resource fork, a type or
 *    creator other than the name's extension gives, or a meaningful Finder
 *    flag (alias, invisible, custom icon, bundle, locked name, stationery,
 *    label, shared, no INITs). Icon positions and window sizes alone are not
 *    kept (they would add one file per item the Finder shows). Nor, for plain
 *    text and pictures (.txt .jpg .png..., r78), the creator, previews and
 *    icons. A "._" file left alone, its item deleted on the host, is put
 *    aside when Mac OS looks into the folder (extfs_tidy).
 *  - Names: UTF-8. Characters Windows or Dropbox refuse ("*:<>?\|, control
 *    characters, a final space or period; the Mac's "/" is ":" here) become
 *    the private-use characters U+F001-U+F029 that macOS's SMB client and
 *    Samba (fruit:encoding = private) use. A folder's custom icon file
 *    "Icon\r", which Dropbox never syncs, is thus "Icon" + U+F00D.
 *  - Read as before: old helper folders .finf/.rsrc (Linux, Windows), macOS's
 *    own resource forks and Finder info, and names written by older
 *    versions. Whatever Mac OS changes moves to the new format; the old
 *    copy of what moved is deleted then (macOS: only our own attributes and
 *    the resource fork, never macOS's Finder info).
 *
 *  Included once, by the host's extfs_*.cpp, after it defines the plat_*
 *  hooks declared below (old storage and dates differ per host).
 */

#ifndef EXTFS_AD_H
#define EXTFS_AD_H

#include <string.h>
#include <time.h>
#include <string>		// (included by the host's file BEFORE posix_emu.h, whose
#include <vector>		// "remove" and "rename" they would take back)

#ifdef _WIN32
# define AD_SEP '\\'
# define ad_pid() ((int)GetCurrentProcessId())
#else
# define AD_SEP '/'
# define ad_pid() ((int)getpid())
#endif
#ifdef O_BINARY
# define O_BINARY_AD O_BINARY
#else
# define O_BINARY_AD 0
#endif
#ifndef O_ACCMODE
# define O_ACCMODE (O_RDONLY | O_WRONLY | O_RDWR)
#endif

// Hooks the host file defines (static, after including this file)
static bool plat_old_finfo(const char *path, uint8 *fi, bool is_dir);	// old Finder info, 32 bytes
static int plat_old_rfork_open(const char *path);		// old resource fork, read only, or -1
static uint32 plat_old_rfork_size(const char *path);
static void plat_old_forget(const char *path, bool fork_moved);	// drop old copies of what moved
static void plat_old_rename(const char *from, const char *to);
static void plat_old_clean_dir(const char *dir);		// old helper folders inside a folder
static void plat_set_dates(const char *path, uint32 finfo);
static void plat_hide(const char *path);				// Windows: hidden attribute
static bool plat_old_name(const char *mac, char *out);	// older spelling of a name, if any

// The shared folder's path (extfs.cpp)
extern const char *extfs_root_path(void);


#include "extfs_ad_core.h"


// read/write at an offset, the file position kept (no pread on Windows)
static bool ad_pread(int fd, void *buf, size_t n, off_t off)
{
	off_t cur = lseek(fd, 0, SEEK_CUR);
	if (cur < 0 || lseek(fd, off, SEEK_SET) < 0)
		return false;
	ssize_t r = read(fd, buf, n);
	lseek(fd, cur, SEEK_SET);
	return r == (ssize_t)n;
}

static bool ad_pwrite(int fd, const void *buf, size_t n, off_t off)
{
	off_t cur = lseek(fd, 0, SEEK_CUR);
	if (cur < 0 || lseek(fd, off, SEEK_SET) < 0)
		return false;
	ssize_t w = write(fd, buf, n);
	lseek(fd, cur, SEEK_SET);
	return w == (ssize_t)n;
}

static bool ad_exists(const char *path)
{
	struct stat st;
	return stat(path, &st) == 0;
}

static bool ad_is_dir(const char *path)
{
	struct stat st;
	return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static int ad_rmdir(const char *path)
{
#ifdef _WIN32
	return remove(path);		// posix_emu removes folders too
#else
	return rmdir(path);
#endif
}

// dir + separator + name (out: MAX_PATH_LENGTH); false if too long
static bool ad_join(const char *dir, const char *name, char *out)
{
	size_t dl = strlen(dir), nl = strlen(name);
	bool sep = dl && dir[dl - 1] != AD_SEP;
	if (dl + sep + nl >= MAX_PATH_LENGTH)
		return false;
	memcpy(out, dir, dl);
	if (sep)
		out[dl++] = AD_SEP;
	memcpy(out + dl, name, nl + 1);
	return true;
}


// Names older versions gave the same Mac name, newest first: the bytes as
// they are (Linux, Windows), UTF-8 without stand-ins (macOS: ":" for the
// Mac's "/"), and the host's own older spelling (Windows: %XX escapes)
static int ad_old_names(const char *mac, char (*cand)[MAX_PATH_LENGTH], int max)
{
	int n = 0;
	if (n < max)
		ad_strlcpy(cand[n++], mac, MAX_PATH_LENGTH);
	if (n < max)
		ad_name_to_host(mac, cand[n++], MAX_PATH_LENGTH, false);
	if (n < max && plat_old_name(mac, cand[n]))
		n++;
	return n;
}


// The shared folder's own: "._." as macOS names it at a FAT disk's root,
// with the final period's stand-in (Windows drops a final period), which is
// what macOS's SMB client writes on a Samba share; "._." itself is read too
static const char ad_root_name[] = "._\xef\x80\xa9";

static void ad_sidecar_path(const char *path, char *out)
{
	const char *root = extfs_root_path();
	if (strcmp(path, root) == 0) {	// the shared folder itself
		if (!ad_join(path, ad_root_name, out))
			out[0] = 0;
		else if (!ad_exists(out)) {
			char mac_name[MAX_PATH_LENGTH];
			if (ad_join(path, "._.", mac_name) && ad_exists(mac_name))
				strcpy(out, mac_name);
		}
		return;
	}
	const char *name = strrchr(path, AD_SEP);
	name = name ? name + 1 : path;
	size_t dl = name - path;
	if (dl + 2 + strlen(name) >= MAX_PATH_LENGTH) {
		out[0] = 0;
		return;
	}
	memcpy(out, path, dl);
	out[dl] = '.';
	out[dl + 1] = '_';
	strcpy(out + dl + 2, name);
}

static bool ad_is_placeholder(int fd, uint32 off)
{
	char tag[sizeof(ad_empty_tag)];
	return ad_pread(fd, tag, sizeof(tag), off + 16) && memcmp(tag, ad_empty_tag, sizeof(tag)) == 0;
}

static bool ad_read_info(int fd, ad_info &ai)
{
	uint8 h[26 + 15 * 12];
	struct stat st;
	if (fstat(fd, &st) < 0 || st.st_size < 26 || !ad_pread(fd, h, 26, 0))
		return false;
	uint32 version = ad_get32(h + 4);
	int n = ad_header_count(h);
	if (n == 0 || !ad_pread(fd, h + 26, n * 12, 26))
		return false;
	int fi_i, rf_i;
	if (!ad_parse_entries(h, n, (uint32)st.st_size, ai, fi_i, rf_i))
		return false;
	if (ai.has_rf_entry && ai.rf_len == AD_EMPTY_RSRC && ad_is_placeholder(fd, ai.rf_off))
		ai.rf_len = 0;
	ai.ours = version == AD_V2 && n == 2 && fi_i == 0 && rf_i == 1 && ai.fi_off == AD_FINFO_OFF &&
			  ai.rf_off == AD_FINFO_OFF + ai.fi_len;
	if (fi_i >= 0 && ai.fi_len >= 0x78 - AD_FINFO_OFF) {	// macOS's "ATTR" block
		uint8 a[8];
		if (ad_pread(fd, a, 4, ai.fi_off + 34) && ad_pread(fd, a + 4, 2, ai.fi_off + 34 + 34))
			ai.attrs = ad_get32(a) == 0x41545452 && ad_get16(a + 4) != 0;
	}
	return true;
}

// Open an item's "._" file if it is one we can read; ai filled
static int ad_open_sidecar(const char *path, int flags, ad_info &ai, char *spath)
{
	ad_sidecar_path(path, spath);
	if (!spath[0])
		return -1;
	int fd = open(spath, flags);
	if (fd < 0)
		return -1;
	if (!ad_read_info(fd, ai)) {
		close(fd);
		return -1;
	}
	return fd;
}


// A temporary name in the folder of path (dot name: Mac OS never sees it)
static bool ad_temp_path(const char *path, char *tmp)
{
	static int serial = 0;
	const char *name = strrchr(path, AD_SEP);
	size_t dl = name ? name + 1 - path : 0;
	if (dl + 40 >= MAX_PATH_LENGTH)
		return false;
	memcpy(tmp, path, dl);
	sprintf(tmp + dl, ".sss-tmp-%d-%d", ad_pid(), __atomic_add_fetch(&serial, 1, __ATOMIC_RELAXED));
	return true;
}

// Write a new "._" file (temporary name, then renamed: never half written).
// The resource fork comes from rsrc_fd at rsrc_off, or from memory rsrc_mem
static bool ad_write_new(const char *spath, const uint8 *fi, int rsrc_fd, uint32 rsrc_off, uint32 rsrc_len,
						 const uint8 *rsrc_mem = NULL)
{
	char tmp[MAX_PATH_LENGTH];
	if (!ad_temp_path(spath, tmp))
		return false;

	uint8 *buf = new uint8[AD_FILE_MIN];
	ad_header_init(buf, fi);

	bool ok = false;
	int fd = open(tmp, O_RDWR | O_CREAT | O_TRUNC | O_BINARY_AD, 0666);
	if (fd >= 0) {
		ok = write(fd, buf, AD_FILE_MIN) == AD_FILE_MIN;
		if (ok && (rsrc_fd >= 0 || rsrc_mem) && rsrc_len) {	// the fork replaces the placeholder
			uint8 len[4];
			ad_put32(len, rsrc_len);
			ok = ftruncate(fd, AD_RSRC_OFF) == 0 && ad_pwrite(fd, len, 4, AD_RSRC_LEN_AT) &&
				 lseek(fd, AD_RSRC_OFF, SEEK_SET) == AD_RSRC_OFF;
			if (ok && rsrc_mem)
				ok = write(fd, rsrc_mem, rsrc_len) == (ssize_t)rsrc_len;
			else if (ok) {
				ok = lseek(rsrc_fd, rsrc_off, SEEK_SET) == (off_t)rsrc_off;
				for (uint32 done = 0; ok && done < rsrc_len; ) {
					ssize_t r = read(rsrc_fd, buf, rsrc_len - done < AD_FILE_MIN ? rsrc_len - done : AD_FILE_MIN);
					ok = r > 0 && write(fd, buf, r) == r;
					done += r > 0 ? r : 0;
				}
			}
		}
		close(fd);
		if (ok)
			ok = rename(tmp, spath) == 0;	// (in one step, on Windows too: r77)
		if (!ok)
			remove(tmp);
		else
			plat_hide(spath);
	}
	delete[] buf;
	return ok;
}

// Rewrite a "._" file in our layout (a foreign one: netatalk, version 1...).
// Read into memory and closed first (Windows replaces no open file)
static bool ad_convert(int fd, const ad_info &ai, const char *spath)
{
	uint8 fi[32];
	if (ai.fi_len < 32 || !ad_pread(fd, fi, 32, ai.fi_off))
		memset(fi, 0, 32);
	uint8 *rf = ai.rf_len ? new uint8[ai.rf_len] : NULL;
	bool ok = !rf || ad_pread(fd, rf, ai.rf_len, ai.rf_off);
	close(fd);
	if (ok)
		ok = ad_write_new(spath, fi, -1, 0, ai.rf_len, rf);
	delete[] rf;
	return ok;
}

// A plain file's resource fork (at base in fd) that is worth no "._" file: see
// ad_plain
static bool ad_fork_spare(int fd, uint32 base, uint32 len, int plain)
{
	uint8 h[16];
	if (!plain || len < 46 || !ad_pread(fd, h, 16, base))
		return false;
	const uint32 off = ad_get32(h + 4), ml = ad_get32(h + 12);
	if (off > len || ml > len - off || ml > 0xffff)
		return false;
	uint8 *map = new uint8[ml + 1];
	const bool spare = ad_pread(fd, map, ml, (off_t)base + off) && ad_map_spare(map, ml, plain);
	delete[] map;
	return spare;
}

// A "._" file (open, ai read) that holds nothing worth keeping
static bool ad_sidecar_spare(int fd, const ad_info &ai, const char *path, bool is_dir)
{
	uint8 fi[32];
	if (ai.attrs || ai.fi_len < 32 || !ad_pread(fd, fi, 32, ai.fi_off) || ad_finfo_meaningful(fi, is_dir, path))
		return false;
	return !ai.rf_len || (!is_dir && ad_fork_spare(fd, ai.rf_off, ai.rf_len, ad_plain(fi, path)));
}

// The shared folder itself: versions before 0.1.44 kept its Finder info
// outside it (in its parent's .finf folder); left alone
static bool ad_is_root(const char *path)
{
	return strcmp(path, extfs_root_path()) == 0;
}

// Finder info of an item: "._" file, else old storage, else defaults
static bool ad_get_finfo_raw(const char *path, uint8 *fi, bool is_dir)
{
	char spath[MAX_PATH_LENGTH];
	ad_info ai;
	int fd = ad_open_sidecar(path, O_RDONLY | O_BINARY_AD, ai, spath);
	if (fd >= 0) {
		bool ok = ai.fi_len >= 32 && ad_pread(fd, fi, 32, ai.fi_off);
		close(fd);
		if (ok) {
			if (!is_dir && ad_get32(fi + fdType) == 0 && ad_get32(fi + fdCreator) == 0) {
				uint32 t, c;	// a "._" from macOS with no type: the extension's
				ad_ext_default(path, t, c);
				ad_put32(fi + fdType, t);
				ad_put32(fi + fdCreator, c);
			}
			return true;
		}
	}
	if (!ad_is_root(path) && plat_old_finfo(path, fi, is_dir))
		return true;
	ad_default_finfo(path, fi, is_dir);
	return false;
}

// Move an item to a new "._" file: Finder info fi, resource fork from old storage
static bool ad_migrate(const char *path, const uint8 *fi)
{
	char spath[MAX_PATH_LENGTH];
	ad_sidecar_path(path, spath);
	if (!spath[0])
		return false;
	int rfd = ad_is_root(path) ? -1 : plat_old_rfork_open(path);
	uint32 rlen = 0;
	if (rfd >= 0) {
		off_t end = lseek(rfd, 0, SEEK_END);
		rlen = end > 0 ? (uint32)end : 0;
	}
	bool ok = ad_write_new(spath, fi, rfd, 0, rlen);
	if (rfd >= 0)
		close(rfd);
	if (ok && !ad_is_root(path))
		plat_old_forget(path, true);
	return ok;
}


/*
 *  Open resource forks: inside a "._" file the fork starts at its offset
 *  and ends at the length in the header; extfs.cpp sees offsets from 0
 */

struct ad_fork {
	int fd;					// -1: free slot
	uint32 base;			// fork's offset in the "._" file
	uint32 fixed_len;		// foreign layout, read only: its length
	bool ours, writable;
	bool changed;			// (r77) else the "._" file is left as it is, date included
};

static ad_fork ad_forks[512];			// open resource forks (Mac OS: a few dozen at most)
static int ad_nforks = 0;

static ad_fork *ad_find_fork(int fd)
{
	for (int i = 0; i < ad_nforks; i++)
		if (ad_forks[i].fd == fd)
			return &ad_forks[i];
	return NULL;
}

static ad_fork *ad_add_fork(int fd)
{
	ad_fork *f = ad_find_fork(-1);
	if (!f && ad_nforks < (int)(sizeof(ad_forks) / sizeof(ad_forks[0])))
		f = &ad_forks[ad_nforks++];
	if (f)
		f->fd = fd;
	return f;
}

// Is a program writing in one of them?
static bool ad_fork_written(void)
{
	for (int i = 0; i < ad_nforks; i++)
		if (ad_forks[i].fd >= 0 && ad_forks[i].writable)
			return true;
	return false;
}

static uint32 ad_fork_len(const ad_fork *f)
{
	if (!f->ours)
		return f->fixed_len;
	uint8 b[4];
	if (!ad_pread(f->fd, b, 4, AD_RSRC_LEN_AT))
		return 0;
	uint32 len = ad_get32(b);
	if (len == AD_EMPTY_RSRC && ad_is_placeholder(f->fd, f->base))
		return 0;
	return len;
}

static bool ad_set_fork_len(ad_fork *f, uint32 len)
{
	uint8 b[4];
	ad_put32(b, len);
	return ad_pwrite(f->fd, b, 4, AD_RSRC_LEN_AT);
}

// A resource fork in the old storage that the item's "._" file must take
static bool ad_old_fork_kept(const char *path, const uint8 *fi, bool is_dir)
{
	const uint32 len = plat_old_rfork_size(path);
	if (!len)
		return false;
	const int plain = is_dir ? 0 : ad_plain(fi, path);
	const int fd = plain ? plat_old_rfork_open(path) : -1;
	const bool spare = fd >= 0 && ad_fork_spare(fd, 0, len, plain);
	if (fd >= 0)
		close(fd);
	return !spare;
}

// Before the first change: Apple's placeholder is not fork data
static void ad_changing(ad_fork *f)
{
	if (!f->changed && ad_fork_len(f) == 0)
		ad_set_fork_len(f, 0);
	f->changed = true;
}


/*
 *  The extfs host interface (extfs.h)
 */

void get_finfo(const char *path, uint32 finfo, uint32 fxinfo, bool is_dir)
{
	uint8 fi[32];
	ad_get_finfo_raw(path, fi, is_dir);
	Host2Mac_memcpy(finfo, fi, SIZEOF_FInfo);
	if (fxinfo)
		Host2Mac_memcpy(fxinfo, fi + 16, SIZEOF_FXInfo);
}

void set_finfo(const char *path, uint32 finfo, uint32 fxinfo, bool is_dir)
{
	if (!ad_exists(path))
		return;
	plat_set_dates(path, finfo);

	uint8 fi[32];
	ad_get_finfo_raw(path, fi, is_dir);		// keeps FXInfo when none is given
	Mac2Host_memcpy(fi, finfo, SIZEOF_FInfo);
	if (fxinfo)
		Mac2Host_memcpy(fi + 16, fxinfo, SIZEOF_FXInfo);
	const bool meaningful = ad_finfo_meaningful(fi, is_dir, path);

	char spath[MAX_PATH_LENGTH];
	ad_info ai;
	int fd = ad_open_sidecar(path, O_RDWR | O_BINARY_AD, ai, spath);
	if (fd >= 0) {
		// Nothing left to keep. Not while a program writes in a fork (r78: what
		// it wrote then went into a deleted file): close_rfork sees to it
		if (!meaningful && !ai.attrs && !ad_fork_written() &&
			(!ai.rf_len || (!is_dir && ad_fork_spare(fd, ai.rf_off, ai.rf_len, ad_plain(fi, path))))) {
			close(fd);
			remove(spath);
			return;
		}
		if (ai.ours || (ai.fi_off == AD_FINFO_OFF && ai.fi_len >= 32))	// macOS's layouts: in place
			ad_pwrite(fd, fi, 32, ai.fi_off);
		else {
			ad_convert(fd, ai, spath);				// (closes fd)
			fd = ad_open_sidecar(path, O_RDWR | O_BINARY_AD, ai, spath);
			if (fd >= 0)
				ad_pwrite(fd, fi, 32, ai.fi_off);
		}
		if (fd >= 0)
			close(fd);
		return;
	}
	if (meaningful || (!ad_is_root(path) && ad_old_fork_kept(path, fi, is_dir)))
		ad_migrate(path, fi);
	else if (!ad_is_root(path))
		plat_old_forget(path, false);	// old Finder info with positions only
}

uint32 get_rfork_size(const char *path)
{
	char spath[MAX_PATH_LENGTH];
	ad_info ai;
	int fd = ad_open_sidecar(path, O_RDONLY | O_BINARY_AD, ai, spath);
	if (fd >= 0) {
		close(fd);
		return ai.rf_len;
	}
	return plat_old_rfork_size(path);
}

int open_rfork(const char *path, int flag)
{
	const bool writable = (flag & O_ACCMODE) != O_RDONLY;
	char spath[MAX_PATH_LENGTH];
	ad_info ai;
	int fd = ad_open_sidecar(path, (writable ? O_RDWR : O_RDONLY) | O_BINARY_AD, ai, spath);
	if (fd < 0) {
		if (!writable)
			return plat_old_rfork_open(path);	// old storage, read as it is
		uint8 fi[32];
		ad_get_finfo_raw(path, fi, false);
		if (!ad_migrate(path, fi))
			return -1;
		fd = ad_open_sidecar(path, O_RDWR | O_BINARY_AD, ai, spath);
		if (fd < 0)
			return -1;
	} else if (writable && !ai.ours) {
		if (!ad_convert(fd, ai, spath))		// (closes fd)
			return -1;
		fd = ad_open_sidecar(path, O_RDWR | O_BINARY_AD, ai, spath);
		if (fd < 0)
			return -1;
	}
	ad_fork *f = ad_add_fork(fd);
	if (!f) {
		close(fd);
		errno = EMFILE;
		return -1;
	}
	f->base = ai.rf_off;
	f->fixed_len = ai.rf_len;
	f->ours = ai.ours;
	f->writable = writable;
	f->changed = false;
	lseek(fd, f->base, SEEK_SET);
	return fd;
}

void close_rfork(const char *path, int fd)
{
	ad_fork *f = ad_find_fork(fd);
	if (!f) {
		if (fd >= 0)
			close(fd);
		return;
	}
	bool drop = false;
	if (f->writable) {
		uint32 len = ad_fork_len(f);
		ad_info ai;
		if (len && f->changed && ftruncate(fd, f->base + len) < 0)	// nothing after the fork
			D(bug("extfs: trimming %s failed\n", path));
		if (ad_read_info(fd, ai) && ad_sidecar_spare(fd, ai, path, false))
			drop = true;					// nothing left to keep
		else if (!len) {
			if (f->changed) {				// Apple's placeholder again
				uint8 rf[AD_EMPTY_RSRC];
				ad_fill_placeholder(rf);
				if (ad_pwrite(fd, rf, AD_EMPTY_RSRC, f->base) && ftruncate(fd, f->base + AD_EMPTY_RSRC) == 0)
					ad_set_fork_len(f, AD_EMPTY_RSRC);
			}
		}
	}
	f->fd = -1;
	close(fd);
	if (drop) {
		char spath[MAX_PATH_LENGTH];
		ad_sidecar_path(path, spath);
		remove(spath);
	}
}

ssize_t extfs_read(int fd, void *buffer, size_t length)
{
	ad_fork *f = ad_find_fork(fd);
	if (f) {
		off_t pos = lseek(fd, 0, SEEK_CUR) - f->base;
		uint32 len = ad_fork_len(f);
		if (pos < 0 || (uint32)pos >= len)
			return 0;
		if (length > (size_t)(len - pos))
			length = len - pos;
	}
	return read(fd, buffer, length);
}

ssize_t extfs_write(int fd, void *buffer, size_t length)
{
	ad_fork *f = ad_find_fork(fd);
	if (f && !f->writable) {
		errno = EBADF;
		return -1;
	}
	if (f)
		ad_changing(f);
	ssize_t w = write(fd, buffer, length);
	if (f && w > 0) {
		off_t end = lseek(fd, 0, SEEK_CUR) - f->base;
		if (end > 0 && (uint32)end > ad_fork_len(f))
			ad_set_fork_len(f, (uint32)end);
	}
	return w;
}

off_t extfs_lseek(int fd, off_t offset, int whence)
{
	ad_fork *f = ad_find_fork(fd);
	if (!f)
		return lseek(fd, offset, whence);
	off_t pos;
	switch (whence) {
		case SEEK_SET: pos = offset; break;
		case SEEK_CUR: pos = lseek(fd, 0, SEEK_CUR) - f->base + offset; break;
		case SEEK_END: pos = (off_t)ad_fork_len(f) + offset; break;
		default: errno = EINVAL; return -1;
	}
	if (pos < 0) {
		errno = EINVAL;
		return -1;
	}
	if (lseek(fd, f->base + pos, SEEK_SET) < 0)
		return -1;
	return pos;
}

bool extfs_fsize(int fd, off_t &size)
{
	ad_fork *f = ad_find_fork(fd);
	if (f) {
		size = ad_fork_len(f);
		return true;
	}
	struct stat st;
	if (fstat(fd, &st) < 0)
		return false;
	// (r77) Mac OS counts in 31 bits; Windows' off_t has no more
	size = st.st_size > 0x7fffffff ? 0x7fffffff : (off_t)st.st_size;
	return true;
}

int extfs_ftruncate(int fd, off_t size)
{
	ad_fork *f = ad_find_fork(fd);
	if (!f)
		return ftruncate(fd, size);
	if (!f->writable) {
		errno = EBADF;
		return -1;
	}
	ad_changing(f);
	if (ftruncate(fd, f->base + size) < 0)
		return -1;
	return ad_set_fork_len(f, (uint32)size) ? 0 : -1;
}

// Hide a host item (the shared folder's .macos, 0.1.56): Windows sets the
// hidden attribute; elsewhere a leading dot already hides it
void extfs_hide(const char *path)
{
	plat_hide(path);
}

// Get Info's "Locked" (r77): on macOS the Finder's own flag, elsewhere a file
// that is not writable. Unlocking undoes both
int extfs_lock(const char *path, bool on)
{
	struct stat st;
	if (stat(path, &st) < 0)
		return -1;
#ifdef UF_IMMUTABLE
	if (on)
		return chflags(path, st.st_flags | UF_IMMUTABLE);
	if ((st.st_flags & UF_IMMUTABLE) && chflags(path, st.st_flags & ~UF_IMMUTABLE) < 0)
		return -1;
#endif
	return chmod(path, on ? st.st_mode & 0555 : (st.st_mode & 0777) | 0200);
}

// A file or folder Mac OS just created: no "._" left by an item deleted on
// the host side may give it someone else's icon, type or fork
void extfs_new_item(const char *path)
{
	char spath[MAX_PATH_LENGTH];
	ad_sidecar_path(path, spath);
	if (spath[0])
		remove(spath);
	plat_old_forget(path, true);
}

bool extfs_remove(const char *path)
{
	char spath[MAX_PATH_LENGTH];
	ad_sidecar_path(path, spath);
	if (ad_is_dir(path)) {
		// Mac OS emptied it; "._" files and old helper folders may be left
		// (the Mac does not see them)
		DIR *d = opendir(path);
		if (d) {
			struct dirent *de;
			char sub[MAX_PATH_LENGTH];
			// Also the files the host's own file browser leaves in every folder it
			// shows (r77): a folder seen once on macOS could not be deleted, "in
			// use". Any other hidden file is somebody's: the folder then stays
			while ((de = readdir(d)) != NULL)
				if (((de->d_name[0] == '.' && de->d_name[1] == '_') || !strcmp(de->d_name, ".DS_Store")
					 || !strcmp(de->d_name, ".directory") || !strcmp(de->d_name, ".localized"))
					&& ad_join(path, de->d_name, sub))
					remove(sub);
			closedir(d);
		}
		plat_old_clean_dir(path);
		if (ad_rmdir(path) < 0)
			return false;
	} else if (remove(path) < 0)
		return false;
	if (spath[0])
		remove(spath);
	plat_old_forget(path, true);
	return true;
}

bool extfs_rename(const char *old_path, const char *new_path)
{
	char sold[MAX_PATH_LENGTH], snew[MAX_PATH_LENGTH], tmp[MAX_PATH_LENGTH];
	ad_sidecar_path(old_path, sold);
	ad_sidecar_path(new_path, snew);
	// The "._" file first, to a temporary name: if it cannot move (open, on
	// Windows), nothing moves; on a host that ignores case, "._a" and "._A"
	// are one file, which removing the stale one below would delete
	bool moved = false;
	if (sold[0] && snew[0] && ad_exists(sold)) {
		if (!ad_temp_path(sold, tmp) || rename(sold, tmp) != 0)
			return false;
		moved = true;
	}
	if (rename(old_path, new_path) != 0) {
		int e = errno;
		if (moved)
			rename(tmp, sold);
		errno = e;
		return false;
	}
	if (snew[0])
		remove(snew);				// a stale one would give its data to the item
	if (moved)
		rename(tmp, snew);
	plat_old_rename(old_path, new_path);
	// Without a "._" file the type came from the name: a name that gives another
	// one ("photo.jpg" renamed "photo") must not change it (r78)
	uint32 t, c, t2, c2;
	ad_ext_default(old_path, t, c);
	ad_ext_default(new_path, t2, c2);
	if (!moved && t && t != t2 && !ad_is_dir(new_path)) {
		uint8 fi[32];
		if (!ad_get_finfo_raw(new_path, fi, false)) {	// (else the old storage knows it)
			ad_put32(fi + fdType, t);
			ad_put32(fi + fdCreator, c);
			ad_migrate(new_path, fi);
		}
	}
	return true;
}

// "._" files in a folder of the shared folder that serve nothing any more
// (r78, Alex: files deleted on the modern Mac or under Linux left theirs).
// Those of plain files with nothing worth keeping are deleted. Those whose item
// is not there are never: Dropbox can bring a "._" file before its item, and
// Alex often quits it before he works here. After a week they go into "aside"
// (made when needed; NULL: they stay where they are)
void extfs_tidy(const char *dir, const char *aside, time_t now)
{
	DIR *d = opendir(dir);
	if (!d)
		return;
	std::vector<std::string> names;
	struct dirent *de;
	while ((de = readdir(d)) != NULL)
		if (de->d_name[0] == '.' && de->d_name[1] == '_' && de->d_name[2] && strcmp(de->d_name, ad_root_name) && strcmp(de->d_name, "._."))
			names.push_back(de->d_name);
	closedir(d);
	if (!now)
		now = time(NULL);		// (the tests give another day)
	for (const std::string &n : names) {
		char item[MAX_PATH_LENGTH], spath[MAX_PATH_LENGTH];
		struct stat st, ss;
		if (!ad_join(dir, n.c_str() + 2, item) || !ad_join(dir, n.c_str(), spath) || stat(spath, &ss) != 0 || !S_ISREG(ss.st_mode))
			continue;
		const bool there = stat(item, &st) == 0;
		if (there ? !S_ISREG(st.st_mode) : errno != ENOENT)
			continue;
		const int fd = open(spath, O_RDONLY | O_BINARY_AD);
		ad_info ai;
		const bool ok = fd >= 0 && ad_read_info(fd, ai);	// (else not a "._" file we know)
		const double age = difftime(now, ss.st_mtime > ss.st_ctime ? ss.st_mtime : ss.st_ctime);
		const bool spare = ok && there && ad_sidecar_spare(fd, ai, item, false);
		if (fd >= 0)
			close(fd);
		if (spare)
			remove(spath);
		else if (ok && !there && age > 7 * 86400 && aside) {
			mkdir(aside, 0777);
			for (int k = 1; k < 100; k++) {
				char to[MAX_PATH_LENGTH];
				const std::string name = n.substr(2) + (k > 1 ? " " + std::to_string(k) : "") + ".appledouble";
				if (!ad_join(aside, name.c_str(), to) || (!ad_exists(to) && rename(spath, to) == 0))
					break;
			}
		}
	}
}

// Host name for a Mac name in folder dir: the new spelling, or an older one
// that is there already (a folder written by an older version)
void extfs_host_name(const char *dir, const char *mac, char *out)
{
	char path[MAX_PATH_LENGTH];
	ad_strlcpy(out, macroman_to_host_encoding(mac), MAX_PATH_LENGTH);
	if (!ad_join(dir, out, path) || ad_exists(path))
		return;
	char cand[3][MAX_PATH_LENGTH];
	int n = ad_old_names(mac, cand, 3);
	for (int i = 0; i < n; i++) {
		if (strcmp(cand[i], out) != 0 && ad_join(dir, cand[i], path) && ad_exists(path)) {
			strcpy(out, cand[i]);
			return;
		}
	}
}


/*
 *  Old helper folders (.finf and .rsrc, Linux and Windows before 0.1.44;
 *  macOS before Tiger used .finf too)
 */

static void ad_helper_path(const char *path, char *out, const char *helper)
{
	const char *name = strrchr(path, AD_SEP);
	name = name ? name + 1 : path;
	size_t dl = name - path;
	if (dl + strlen(helper) + 1 + strlen(name) >= MAX_PATH_LENGTH) {
		out[0] = 0;
		return;
	}
	memcpy(out, path, dl);
	sprintf(out + dl, "%s%c%s", helper, AD_SEP, name);
}

static bool ad_helper_finfo(const char *path, uint8 *fi)
{
	char hp[MAX_PATH_LENGTH];
	ad_helper_path(path, hp, ".finf");
	int fd = hp[0] ? open(hp, O_RDONLY | O_BINARY_AD) : -1;
	if (fd < 0)
		return false;
	memset(fi, 0, 32);
	ssize_t n = read(fd, fi, 32);
	close(fd);
	return n >= 16;
}

static int ad_helper_rsrc_open(const char *path)
{
	char hp[MAX_PATH_LENGTH];
	ad_helper_path(path, hp, ".rsrc");
	return hp[0] ? open(hp, O_RDONLY | O_BINARY_AD) : -1;
}

static uint32 ad_helper_rsrc_size(const char *path)
{
	char hp[MAX_PATH_LENGTH];
	ad_helper_path(path, hp, ".rsrc");
	struct stat st;
	return (hp[0] && stat(hp, &st) == 0) ? (uint32)st.st_size : 0;
}

static void ad_helper_forget(const char *path, bool rsrc_too)
{
	char hp[MAX_PATH_LENGTH];
	ad_helper_path(path, hp, ".finf");
	if (hp[0])
		remove(hp);
	if (rsrc_too) {
		ad_helper_path(path, hp, ".rsrc");
		if (hp[0])
			remove(hp);
	}
}

static void ad_helper_rename(const char *from, const char *to)
{
	static const char *helpers[2] = {".finf", ".rsrc"};
	for (int i = 0; i < 2; i++) {
		char a[MAX_PATH_LENGTH], b[MAX_PATH_LENGTH], dir[MAX_PATH_LENGTH];
		ad_helper_path(from, a, helpers[i]);
		if (!a[0] || !ad_exists(a))
			continue;
		ad_helper_path(to, b, helpers[i]);
		if (!b[0])
			continue;
		ad_strlcpy(dir, b, sizeof(dir));
		char *s = strrchr(dir, AD_SEP);
		if (s) {
			*s = 0;
			mkdir(dir, 0777);
		}
		rename(a, b);
	}
}

static void ad_helper_clean_dir(const char *dir)
{
	static const char *helpers[2] = {".finf", ".rsrc"};
	for (int i = 0; i < 2; i++) {
		char hp[MAX_PATH_LENGTH], sub[MAX_PATH_LENGTH];
		if (!ad_join(dir, helpers[i], hp))
			continue;
		DIR *d = opendir(hp);			// files of items deleted on the host side
		if (d) {
			struct dirent *de;
			while ((de = readdir(d)) != NULL)
				if (strcmp(de->d_name, ".") && strcmp(de->d_name, "..") && ad_join(hp, de->d_name, sub))
					remove(sub);
			closedir(d);
		}
		ad_rmdir(hp);
	}
}

#endif
