/*
 *  extfs_macosx.cpp - MacOS file system for access native file system access, MacOS X specific stuff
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

#include <sys/types.h>
#include <sys/stat.h>
#include <sys/attr.h>
#include <sys/syscall.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <dirent.h>
#include <errno.h>

#include "sysdeps.h"
#include "prefs.h"
#include "extfs.h"
#include "extfs_defs.h"

// XXX: don't clobber with native definitions
#define noErr	native_noErr
#define Point	native_Point
#define Rect	native_Rect
#define ProcPtr	native_ProcPtr
# include <CoreFoundation/CFString.h>
#undef ProcPtr
#undef Rect
#undef Point
#undef noErr

#define DEBUG 0
#include "debug.h"

const char *convert_string(const char *str, CFStringEncoding from, CFStringEncoding to);


// Default Finder flags
const uint16 DEFAULT_FINDER_FLAGS = kHasBeenInited;


/*
 *  Extended attributes (Tiger+)
 */

#define USE_XATTRS g_use_xattrs
static bool g_use_xattrs = false;

#define XATTR_TEST   "org.BasiliskII.TestAttr"
#define XATTR_FINFO  "org.BasiliskII.FinderInfo"
#define XATTR_FXINFO "org.BasiliskII.ExtendedFinderInfo"

static bool get_xattr(const char *path, const char *name, void *value, uint32 size)
{
	return syscall(SYS_getxattr, path, name, value, size, 0, 0) == size;
}

static bool set_xattr(const char *path, const char *name, const void *value, uint32 size)
{
	return syscall(SYS_setxattr, path, name, value, size, 0, 0) == 0;
}

static bool remove_xattr(const char *path, const char *name)
{
	return syscall(SYS_removexattr, path, name, 0) == 0;
}

static bool check_xattr(void)
{
	const char *path = PrefsFindString("extfs");
	if (path == NULL)
		return false;
	const uint32 sentinel = 0xdeadbeef;
	if (!set_xattr(path, XATTR_TEST, &sentinel, sizeof(sentinel)))
		return false;
	uint32 v;
	if (!get_xattr(path, XATTR_TEST, &v, sizeof(v)))
		return false;
	if (!remove_xattr(path, XATTR_TEST))
		return false;
	return v == sentinel;
}


/*
 *  Initialization
 */

void extfs_init(void)
{
	g_use_xattrs = check_xattr();
}


/*
 *  Deinitialization
 */

void extfs_exit(void)
{
}


/*
 *  Add component to path name
 */

void add_path_component(char *path, const char *component)
{
	size_t l = strlen(path);
	// r77: a path longer than our buffers (cut short, it named another file)
	// becomes one that names nothing: every call on it answers "not found"
	if (l + 1 + strlen(component) >= (size_t)MAX_PATH_LENGTH) {
		strcpy(path, EXTFS_NOWHERE);
		return;
	}
	if (l == 0 || path[l - 1] != '/')
		path[l++] = '/';
	strcpy(path + l, component);
}


/*
 *  Finder info manipulation helpers
 */

typedef uint8 FinderInfo[SIZEOF_FInfo];

struct FinderInfoAttrBuf {
	uint32 length;
	FinderInfo finderInfo;
	FinderInfo extendedFinderInfo;
};

static const FinderInfo kNativeFInfoMask  = {0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0x00,0x00,0x00,0x00,0x00,0x00};
static const FinderInfo kNativeFXInfoMask = {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xff,0xff,0x00,0x00,0x00,0x00,0x00,0x00};
static const FinderInfo kNativeDInfoMask  = {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xff,0xff,0x00,0x00,0x00,0x00,0x00,0x00};
static const FinderInfo kNativeDXInfoMask = {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xff,0xff,0x00,0x00,0x00,0x00,0x00,0x00}; /* XXX: keep frScroll? */

static void finfo_merge(FinderInfo dst, const FinderInfo emu, const FinderInfo nat, const FinderInfo mask)
{
	for (int i = 0; i < SIZEOF_FInfo; i++)
		dst[i] = (emu[i] & ~mask[i]) | (nat[i] & mask[i]);
}



/*
 *  Resource forks of macOS itself (read; moved into "._" files when Mac OS
 *  writes to them)
 *
 *  Resource fork:
 *    /path/file/..namedfork/rsrc
 */

static void make_rsrc_path(const char *src, char *dest)
{
	int l = strlen(src);
	if (l + 1 + 16 + 1 <= MAX_PATH_LENGTH)
		memcpy(dest, src, l + 1);
	else {
		// The rsrc component is copied as is, if there is not enough
		// space to add it. In that case, open() will fail gracefully
		// and this is what we want.
		dest[0] = '.';
		dest[1] = '\0';
	}

   	add_path_component(dest, "..namedfork/rsrc");
}


/*
 *  Storage: AppleDouble "._" companion files and portable names, the same on
 *  every host (extfs_ad.h). Here: what older versions and macOS itself
 *  wrote, and the dates.
 */

#include <fcntl.h>
#include "extfs_ad.h"

// Emulated Finder info from metadata (Tiger+), as older versions wrote it
static bool get_finfo_from_xattr(const char *path, uint8 *finfo, uint8 *fxinfo)
{
	if (!get_xattr(path, XATTR_FINFO, finfo, SIZEOF_FInfo))
		return false;
	if (fxinfo && !get_xattr(path, XATTR_FXINFO, fxinfo, SIZEOF_FXInfo))
		memset(fxinfo, 0, SIZEOF_FXInfo);
	return true;
}

// macOS's own Finder info
static bool get_finfo_from_native(const char *path, uint8 *finfo, uint8 *fxinfo)
{
	struct attrlist attrList;
	memset(&attrList, 0, sizeof(attrList));
	attrList.bitmapcount = ATTR_BIT_MAP_COUNT;
	attrList.commonattr  = ATTR_CMN_FNDRINFO;

	FinderInfoAttrBuf attrBuf;
	if (getattrlist(path, &attrList, &attrBuf, sizeof(attrBuf), 0) < 0)
		return false;

	memcpy(finfo, attrBuf.finderInfo, SIZEOF_FInfo);
	if (fxinfo)
		memcpy(fxinfo, attrBuf.extendedFinderInfo, SIZEOF_FXInfo);
	return true;
}

// Finder info as versions before 0.1.44 gave it: theirs (attributes, or
// .finf before Tiger or from Linux and Windows) merged with macOS's own
// (type, creator, flags)
static bool plat_old_finfo(const char *path, uint8 *fi, bool is_dir)
{
	FinderInfo emu_finfo, emu_fxinfo, nat_finfo, nat_fxinfo;
	memset(emu_finfo, 0, SIZEOF_FInfo);
	memset(emu_fxinfo, 0, SIZEOF_FXInfo);
	*((uint16 *)(emu_finfo + fdFlags)) = htons(DEFAULT_FINDER_FLAGS);
	*((uint32 *)(emu_finfo + fdLocation)) = htonl((uint32)-1);
	bool helper = false;
	if (!USE_XATTRS || !get_finfo_from_xattr(path, emu_finfo, emu_fxinfo)) {
		// .finf: before Tiger, or a folder older Linux or Windows versions
		// wrote (synced here)
		uint8 h[32];
		if (ad_helper_finfo(path, h)) {
			memcpy(emu_finfo, h, SIZEOF_FInfo);
			memcpy(emu_fxinfo, h + 16, SIZEOF_FXInfo);
			helper = true;
		}
	}
	static const uint8 none[SIZEOF_FInfo] = {0};
	if (!get_finfo_from_native(path, nat_finfo, nat_fxinfo))
		memset(nat_finfo, 0, SIZEOF_FInfo), memset(nat_fxinfo, 0, SIZEOF_FXInfo);
	if (helper && !memcmp(nat_finfo, none, SIZEOF_FInfo)) {
		memcpy(fi, emu_finfo, SIZEOF_FInfo);		// macOS knows nothing of it: the helper alone
		memcpy(fi + 16, emu_fxinfo, SIZEOF_FXInfo);
	} else {
		finfo_merge(fi, emu_finfo, nat_finfo, is_dir ? kNativeDInfoMask : kNativeFInfoMask);
		finfo_merge(fi + 16, emu_fxinfo, nat_fxinfo, is_dir ? kNativeDXInfoMask : kNativeFXInfoMask);
	}
	if (!is_dir && (ad_get32(fi + fdType) == 0 || ad_get32(fi + fdCreator) == 0))
		return false;		// as before: the extension's type and creator then
	return true;
}

// macOS's own resource fork, else a .rsrc helper file (a folder older Linux
// or Windows versions wrote, synced here)
static int plat_old_rfork_open(const char *path)
{
	char rsrc_path[MAX_PATH_LENGTH];
	make_rsrc_path(path, rsrc_path);
	int fd = open(rsrc_path, O_RDONLY);
	if (fd >= 0) {
		if (lseek(fd, 0, SEEK_END) > 0 && lseek(fd, 0, SEEK_SET) == 0)
			return fd;
		close(fd);
	}
	return ad_helper_rsrc_open(path);
}

static uint32 plat_old_rfork_size(const char *path)
{
	int fd = plat_old_rfork_open(path);
	if (fd < 0)
		return 0;
	off_t size = lseek(fd, 0, SEEK_END);
	close(fd);
	return size < 0 ? 0 : size;
}

// What moved into a "._" file: our own attributes, and macOS's resource
// fork (Dropbox does not sync files with one to Linux). macOS's own
// Finder info (labels, tags' colors) stays.
static void plat_old_forget(const char *path, bool fork_moved)
{
	remove_xattr(path, XATTR_FINFO);
	remove_xattr(path, XATTR_FXINFO);
	ad_helper_forget(path, fork_moved);
	if (fork_moved)
		remove_xattr(path, "com.apple.ResourceFork");
}

static void plat_old_rename(const char *from, const char *to)
{
	ad_helper_rename(from, to);		// .finf (before Tiger); attributes move with the file
}

static void plat_old_clean_dir(const char *dir)
{
	ad_helper_clean_dir(dir);
}

static void plat_hide(const char *path)
{
}

// How versions before 0.1.44 spelled a name (no stand-ins: ":" for the Mac's "/")
static bool plat_old_name(const char *mac, char *out)
{
	ad_strlcpy(out, convert_string(mac, PrefsFindInt32("name_encoding"), kCFStringEncodingUTF8), MAX_PATH_LENGTH);
	return true;
}

// Creation and modification dates the Mac set (a Finder copy keeps the
// original's): before, macOS hosts ignored them (copies dated "now").
// Only dates that changed are written: the Mac writes back the dates it
// read, and the hour repeated at the end of summer time does not convert
// back exactly. After Cat_7's macemu-cat7 fork (GPL v2 or later).
struct FileDatesAttrBuf {
	u_int32_t length;
	struct timespec crtime;
	struct timespec modtime;
} __attribute__((aligned(4), packed));

static void set_dates(const char *path, uint32 cr_date, uint32 mod_date)
{
	struct attrlist attrList;
	memset(&attrList, 0, sizeof(attrList));
	attrList.bitmapcount = ATTR_BIT_MAP_COUNT;
	attrList.commonattr  = ATTR_CMN_CRTIME | ATTR_CMN_MODTIME;

	FileDatesAttrBuf cur;
	if (getattrlist(path, &attrList, &cur, sizeof(cur), FSOPT_NOFOLLOW) < 0)
		return;

	// Values are packed in bit order: creation before modification
	struct timespec buf[2];
	int n = 0;
	attrList.commonattr = 0;
	if (cr_date != 0 && TimeToMacTime(cur.crtime.tv_sec) != cr_date) {
		time_t t = MacTimeToTime(cr_date);
		if (t != -1) {
			attrList.commonattr |= ATTR_CMN_CRTIME;
			buf[n].tv_sec = t;
			buf[n++].tv_nsec = 0;
		}
	}
	if (mod_date != 0 && TimeToMacTime(cur.modtime.tv_sec) != mod_date) {
		time_t t = MacTimeToTime(mod_date);
		if (t != -1) {
			attrList.commonattr |= ATTR_CMN_MODTIME;
			buf[n].tv_sec = t;
			buf[n++].tv_nsec = 0;
		}
	}
	if (n && setattrlist(path, &attrList, buf, n * sizeof(buf[0]), FSOPT_NOFOLLOW) < 0) {
		D(bug("setattrlist(dates) failed on %s\n", path));
	}
}

static void plat_set_dates(const char *path, uint32 finfo)
{
	set_dates(path, ReadMacInt32(finfo - ioFlFndrInfo + ioFlCrDat), ReadMacInt32(finfo - ioFlFndrInfo + ioFlMdDat));
}


/*
 *  Strings (filenames) conversion
 */

// Convert string in the specified source and target encodings
const char *convert_string(const char *str, CFStringEncoding from, CFStringEncoding to)
{
	const char *ostr = str;
	CFStringRef cfstr = CFStringCreateWithCString(NULL, str, from);
	if (cfstr) {
		static char buffer[MAX_PATH_LENGTH];
		memset(buffer, 0, sizeof(buffer));
		if (CFStringGetCString(cfstr, buffer, sizeof(buffer), to))
			ostr = buffer;
		CFRelease(cfstr);
	}
	return ostr;
}

// Host name (UTF-8) -> Mac name, and back: MacRoman by the shared tables (the
// same names as on Linux and Windows); other Mac scripts ("name_encoding",
// Japanese...) by CFString, with the same stand-ins for unsafe characters
const char *host_encoding_to_macroman(const char *filename)
{
	static char buf[MAX_PATH_LENGTH];
	CFStringEncoding enc = PrefsFindInt32("name_encoding");
	if (enc == kCFStringEncodingMacRoman) {
		ad_name_to_mac(filename, buf, sizeof(buf));
		return buf;
	}
	char tmp[MAX_PATH_LENGTH];
	ad_sfm_utf8_back(filename, tmp, sizeof(tmp));
	ad_strlcpy(buf, convert_string(tmp, kCFStringEncodingUTF8, enc), sizeof(buf));
	return buf;
}

const char *macroman_to_host_encoding(const char *filename)
{
	static char buf[MAX_PATH_LENGTH];
	CFStringEncoding enc = PrefsFindInt32("name_encoding");
	if (enc == kCFStringEncodingMacRoman) {
		ad_name_to_host(filename, buf, sizeof(buf));
		return buf;
	}
	ad_sfm_utf8(convert_string(filename, enc, kCFStringEncodingUTF8), buf, sizeof(buf));
	return buf;
}
