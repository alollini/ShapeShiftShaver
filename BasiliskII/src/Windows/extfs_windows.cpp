/*
 *  extfs_windows.cpp - MacOS file system for access native file system access, Windows specific stuff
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

#include "sysdeps.h"		// (first: the size of off_t is chosen there)
#include <string>			// before posix_emu.h: see extfs_ad.h
#include <vector>
#include "main.h"
#include "extfs.h"
#include "extfs_defs.h"
#include "posix_emu.h"

#include <sys/types.h>
#include <sys/stat.h>
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>


#define DEBUG 0
#include "debug.h"


// Constants
#define HOST_DIRSEP_CHAR '\\'
#define HOST_DIRSEP_STR  "\\"


/*
 *  Initialization
 */

void extfs_init(void)
{
	init_posix_emu();
}


/*
 *  Deinitialization
 */

void extfs_exit(void)
{
	final_posix_emu();
}


/*
 *  Add component to path name
 */

void add_path_component(char *path, const char *component)
{
	size_t l = strlen(path);
	// r77: a path longer than our buffers (strncat wrote past their end)
	// becomes one that names nothing: every call on it answers "not found"
	if (l + 1 + strlen(component) >= (size_t)MAX_PATH_LENGTH) {
		strcpy(path, EXTFS_NOWHERE);
		return;
	}
	if (l == 0 || path[l - 1] != HOST_DIRSEP_CHAR)
		path[l++] = HOST_DIRSEP_CHAR;
	strcpy(path + l, component);
}


/*
 *  Storage: AppleDouble "._" companion files and portable names, the same on
 *  every host (extfs_ad.h). Here: what older versions wrote (.finf/.rsrc
 *  helper folders, %XX names) and the dates. Names are UTF-8: the program
 *  runs with Windows' UTF-8 code page (SheepShaver.manifest).
 */

#include "extfs_ad.h"

static bool plat_old_finfo(const char *path, uint8 *fi, bool is_dir)
{
	return ad_helper_finfo(path, fi);
}

static int plat_old_rfork_open(const char *path)
{
	return ad_helper_rsrc_open(path);
}

static uint32 plat_old_rfork_size(const char *path)
{
	return ad_helper_rsrc_size(path);
}

static void plat_old_forget(const char *path, bool fork_moved)
{
	ad_helper_forget(path, fork_moved);
}

static void plat_old_rename(const char *from, const char *to)
{
	ad_helper_rename(from, to);
}

static void plat_old_clean_dir(const char *dir)
{
	ad_helper_clean_dir(dir);
}

// "._" files hidden in Explorer (Dropbox does not carry the attribute)
static void plat_hide(const char *path)
{
	my_hide(path);
}

// Versions before 0.1.44 wrote %XX for characters Windows refuses
static bool plat_old_name(const char *mac, char *out)
{
	char *o = out;
	for (const uint8 *s = (const uint8 *)mac; *s && o < out + MAX_PATH_LENGTH - 4; s++) {
		if (*s < ' ' || strchr("*?\"<>|%", *s))
			o += sprintf(o, "%%%02X", *s);
		else
			*o++ = *s;
	}
	*o = 0;
	return true;
}

// Modification date only if the Mac changed it, access time kept (see
// the Unix version). After Cat_7's fork.
static void plat_set_dates(const char *path, uint32 finfo)
{
	uint32 mod_date = ReadMacInt32(finfo - ioFlFndrInfo + ioFlMdDat);
	struct my_stat st;
	if (mod_date != 0 && stat(path, &st) == 0 && TimeToMacTime(st.st_mtime) != mod_date) {
		struct my_utimbuf times;
		times.actime = st.st_atime;
		times.modtime = MacTimeToTime(mod_date);
		if (times.modtime != -1 && utime(path, &times) < 0) {
			D(bug("utime failed on %s, error %d\n", path, GetLastError()));
		}
	}
}


// Host name (UTF-8) -> Mac name (MacRoman), and back (extfs_ad.h)
const char *host_encoding_to_macroman(const char *filename)
{
	static char buf[MAX_PATH_LENGTH];
	ad_name_to_mac(filename, buf, sizeof(buf));
	return buf;
}

const char *macroman_to_host_encoding(const char *filename)
{
	static char buf[MAX_PATH_LENGTH];
	ad_name_to_host(filename, buf, sizeof(buf));
	return buf;
}

