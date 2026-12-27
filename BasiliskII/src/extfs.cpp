/*
 *  extfs.cpp - MacOS file system for native file system access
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

/*
 *  SEE ALSO
 *    Guide to the File System Manager (from FSM 1.2 SDK)
 *
 *  TODO
 *    LockRng
 *    UnlockRng
 *    (CatSearch)
 *    (MakeFSSpec)
 *    (GetVolMountInfoSize)
 *    (GetVolMountInfo)
 *    (GetForeignPrivs)
 *    (SetForeignPrivs)
 */

#include "sysdeps.h"

#include <sys/types.h>
#include <sys/stat.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <errno.h>
#include <algorithm>
#include <string>
#include <vector>
#include <set>

#ifndef WIN32
#include <unistd.h>
#include <dirent.h>
#include <sys/statvfs.h>
#endif

#if defined __APPLE__ && defined __MACH__
#include <sys/attr.h>
#endif

#include "cpu_emulation.h"
#include "emul_op.h"
#include "main.h"
#include "disk.h"
#include "prefs.h"
#include "user_strings.h"
#include "extfs.h"
#include "extfs_defs.h"
#ifndef AMIGA						// (no threads there: nothing is tidied)
# include "extfs_ad_core.h"
# include "extfs_alone.h"		// (before posix_emu.h)
#endif

#ifdef WIN32
# include "posix_emu.h"
#endif

#define DEBUG 0
#include "debug.h"


// File system global data and 68k routines
enum {
	fsCommProcStub = 0,
	fsHFSProcStub = 6,
	fsDrvStatus = 12,				// Drive Status record
	fsFSD = 42,						// File system descriptor
	fsPB = 238,						// IOParam (for mounting and renaming), also used for temporary storage
	fsVMI = 288,					// VoumeMountInfoHeader (for mounting)
	fsParseRec = 296,				// ParsePathRec struct
	fsReturn = 306,					// Area for return data of 68k routines
	fsAllocateVCB = 562,			// UTAllocateVCB(uint16 *sysVCBLength{a0}, uint32 *vcb{a1})
	fsAddNewVCB = 578,				// UTAddNewVCB(int drive_number{d0}, int16 *vRefNum{a1}, uint32 vcb{a1})
	fsDetermineVol = 594,			// UTDetermineVol(uint32 pb{a0}, int16 *status{a1}, int16 *more_matches{a2}, int16 *vRefNum{a3}, uint32 *vcb{a4})
	fsResolveWDCB = 614,			// UTResolveWDCB(uint32 procID{d0}, int16 index{d1}, int16 vRefNum{d0}, uint32 *wdcb{a0})
	fsGetDefaultVol = 632,			// UTGetDefaultVol(uint32 wdpb{a0})
	fsGetPathComponentName = 644,	// UTGetPathComponentName(uint32 rec{a0})
	fsParsePathname = 656,			// UTParsePathname(uint32 *start{a0}, uint32 name{a1})
	fsDisposeVCB = 670,				// UTDisposeVCB(uint32 vcb{a0})
	fsCheckWDRefNum = 682,			// UTCheckWDRefNum(int16 refNum{d0})
	fsSetDefaultVol = 694,			// UTSetDefaultVol(uint32 dummy{d0}, int32 dirID{d1}, int16 refNum{d2})
	fsAllocateFCB = 710,			// UTAllocateFCB(int16 *refNum{a0}, uint32 *fcb{a1})
	fsReleaseFCB = 724,				// UTReleaseFCB(int16 refNum{d0})
	fsIndexFCB = 736,				// UTIndexFCB(uint32 vcb{a0}, int16 *refNum{a1}, uint32 *fcb{a2})
	fsResolveFCB = 752,				// UTResolveFCB(int16 refNum{d0}, uint32 *fcb{a0})
	fsAdjustEOF = 766,				// UTAdjustEOF(int16 refNum{d0})
	fsAllocateWDCB = 778,			// UTAllocateWDCB(uint32 pb{a0})
	fsReleaseWDCB = 790,			// UTReleaseWDCB(int16 vRefNum{d0})
	SIZEOF_fsdat = 802
};

static uint32 fs_data = 0;		// Mac address of global data


// File system and volume name
static char FS_NAME[32], VOLUME_NAME[32];

// This directory is our root (read from prefs)
static char RootPath[MAX_PATH_LENGTH];

const char *extfs_root_path(void)
{
	return RootPath;
}
static bool ready = false;
static struct stat root_stat;

// The volume's modification date as Mac OS sees it (0.1.52). The Finder
// reads again the folders it shows only when this date changes (Apple's
// technote: it looks about every 10 s); a real HFS disk changes it at every
// write. It stayed at the host folder's date of start-up: files added from
// the host side, or dropped on the window, showed only after their window
// was closed and opened again (lab, 0.1.51: still unseen after 60 s).
static uint32 vol_mod_date = 0;
static uint32 vol_vcb = 0;				// our VCB (Mac address), 0 = not mounted
static uint32 host_changes = 0;			// other threads: something was added (atomic)

// Folders Mac OS listed lately (the ones its Finder windows likely show):
// their host dates are looked at once a second, with the shared folder's own
struct WatchedDir {
	char path[MAX_PATH_LENGTH];
	time_t mtime;
};
static WatchedDir watched[8];
static int watched_n = 0, watched_next = 0;
static time_t root_mtime_seen = 0;

// Absolute host path of the shared folder for files dropped on the window
// (written once at mount on the emulator thread, read by the copy thread)
static char drop_root[MAX_PATH_LENGTH];
static int drop_root_ready = 0;			// atomic

// File system ID/media type
const int16 MY_FSID = EMULATOR_ID_2;
const uint32 MY_MEDIA_TYPE = EMULATOR_ID_4;

// CNID of root and root's parent
const uint32 ROOT_ID = 2;
const uint32 ROOT_PARENT_ID = 1;

// File system stack size
const int STACK_SIZE = 0x10000;

// Allocation block and clump size as reported to MacOS (these are of course
// not the real values and have no meaning on the host OS)
const int AL_BLK_SIZE = 0x4000;
const int CLUMP_SIZE = 0x4000;

// Drive number of our pseudo-drive
static int drive_number;


// Disk/drive icon
const uint8 ExtFSIcon[256] = {
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x7f, 0xff, 0xff, 0xfe,
	0x80, 0x00, 0x00, 0x91, 0x80, 0x00, 0x00, 0x91, 0x80, 0x00, 0x01, 0x21, 0x80, 0x00, 0x01, 0x21,
	0x80, 0x00, 0x02, 0x41, 0x8c, 0x00, 0x02, 0x41, 0x80, 0x00, 0x04, 0x81, 0x80, 0x00, 0x04, 0x81,
	0x7f, 0xff, 0xff, 0xfe, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,

	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x7f, 0xff, 0xff, 0xfe,
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
	0x7f, 0xff, 0xff, 0xfe, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
};


// These objects are used to map CNIDs to path names
struct FSItem {
	FSItem *next;			// Pointer to next FSItem in list
	uint32 id;				// CNID of this file/dir
	uint32 parent_id;		// CNID of parent file/dir
	FSItem *parent;			// Pointer to parent
	char *name;				// Object name (C string) - Host OS
	char guest_name[32];	// Object name (C string) - Guest OS
	time_t mtime;			// Modification time for get_cat_info caching
	int cache_dircount;		// Cached number of files in directory
};

static FSItem *first_fs_item, *last_fs_item;

static uint32 next_cnid = fsUsrCNID;	// Next available CNID


/*
 *  Get object creation time
 */

#if defined __APPLE__ && defined __MACH__
struct crtimebuf {
    u_int32_t length;
    struct timespec crtime;
} __attribute__((aligned(4), packed));

static uint32 do_get_creation_time(const char *path)
{
	struct attrlist attr;
	memset(&attr, 0, sizeof(attr));
	attr.bitmapcount = ATTR_BIT_MAP_COUNT;
	attr.commonattr = ATTR_CMN_CRTIME;

	crtimebuf buf;
	if (getattrlist(path, &attr, &buf, sizeof(buf), FSOPT_NOFOLLOW) < 0)
		return 0;
	return TimeToMacTime(buf.crtime.tv_sec);
}

static uint32 get_creation_time(const char *path)
{
	if (path == NULL)
		return 0;
	if (!strcmp(path, RootPath)) {
		static uint32 root_crtime = UINT_MAX;
		if (root_crtime == UINT_MAX)
			root_crtime = do_get_creation_time(path);
		return root_crtime;
	}
	return do_get_creation_time(path);
}
#endif

// Creation date of an item, st = its stat()
static uint32 creation_date(const char *path, const struct stat &st)
{
#if defined(__BEOS__) || defined(__HAIKU__) || defined(WIN32)
	return TimeToMacTime(st.st_crtime);
#elif defined __APPLE__ && defined __MACH__
	return get_creation_time(path);
#else
	time_t made = st.st_mtime;		// Linux gave 0 before r77 ("1 January 1904")
#ifdef STATX_BTIME
	struct statx sx;
	if (statx(AT_FDCWD, path, 0, STATX_BTIME, &sx) == 0 && (sx.stx_mask & STATX_BTIME))
		made = std::min(made, (time_t)sx.stx_btime.tv_sec);
#endif
	return TimeToMacTime(made);
#endif
}

// Sizes as Mac OS holds them, 31 bits: more is shown as the most (r77; the
// size was cut to its low 32 bits, a file of 4 GB and a bit looked tiny)
static uint32 mac_size(uint64 size)
{
	return size > 0x7fffffff ? 0x7fffffff : (uint32)size;
}

static uint32 mac_phys_size(uint64 size)
{
	return mac_size((mac_size(size) | (uint64)(AL_BLK_SIZE - 1)) + 1);
}


/*
 *  Find FSItem for given CNID
 */

static FSItem *find_fsitem_by_id(uint32 cnid)
{
	FSItem *p = first_fs_item;
	while (p) {
		if (p->id == cnid)
			return p;
		p = p->next;
	}
	return NULL;
}

/*
 *  Create FSItem with the given parameters
 */

static FSItem *create_fsitem(const char *name, const char *guest_name, FSItem *parent)
{
	FSItem *p = new FSItem;
	last_fs_item->next = p;
	p->next = NULL;
	last_fs_item = p;
	p->id = next_cnid++;
	p->parent_id = parent->id;
	p->parent = parent;
	p->name = new char[strlen(name) + 1];
	strcpy(p->name, name);
	strncpy(p->guest_name, guest_name, 31);
	p->guest_name[31] = 0;
	p->mtime = 0;
	p->cache_dircount = -1;		// not counted yet
	return p;
}

/*
 *  Names as HFS compares and sorts them (r77): letters without their case,
 *  an accented letter after the plain one. Mac names are MacRoman here
 */

static uint16 name_key(uint8 c)
{
	static uint16 key[256];
	if (key['a'] == 0) {
		// lower case, its capital, the letter it is sorted under
		static const char letters[] =
			"\x87\xe7""A\x88\xcb""A\x89\xe5""A\x8a\x80""A\x8b\xcc""A\x8c\x81""A\xbe\xae""A\x8d\x82""C"
			"\x8e\x83""E\x8f\xe9""E\x90\xe6""E\x91\xe8""E\x92\xea""I\x93\xed""I\x94\xeb""I\x95\xec""I"
			"\x96\x84""N\x97\xee""O\x98\xf1""O\x99\xef""O\x9a\x85""O\x9b\xcd""O\xbf\xaf""O\xcf\xce""O"
			"\x9c\xf2""U\x9d\xf4""U\x9e\xf3""U\x9f\x86""U\xd8\xd9""Y";
		for (int i = 0; i < 256; i++) {
			const int up = i >= 'a' && i <= 'z' ? i - 0x20 : i;
			key[i] = up << 8 | up;
		}
		for (const char *l = letters; *l; l += 3)
			key[(uint8)l[0]] = key[(uint8)l[1]] = (uint8)l[2] << 8 | (uint8)l[1];
	}
	return key[c];
}

// < 0, 0 (the same name for HFS) or > 0
static int name_cmp(const char *a, const char *b)
{
	while (*a && *b && name_key(*a) == name_key(*b))
		a++, b++;
	return (int)(*a ? name_key(*a) : 0) - (int)(*b ? name_key(*b) : 0);
}

/*
 *  The Finder's own items at the top of the shared folder (desktop and trash
 *  folders, window settings, the volume's icon...) are kept in its hidden
 *  folder ".macos", so they do not clutter the folder on the host (0.1.56,
 *  GitHub issue #6; the idea, the folder's name and the list of names come
 *  from Basilisk68k by nerdistmonk, GPL v2). Mac OS still sees them at the
 *  top. An item of that name at the top itself is used where it is.
 */

static const char EXTFS_MACOS_DIR[] = ".macos";

// Folders (true) and files (false) the Finder makes at a volume's top.
// "Desktop" (System 6's desktop file, which Mac OS 9 still makes) only as a
// file since 0.1.59: a "Desktop" folder, on Linux often the desktop folder
// of a home folder shared whole, never moves. Not "Icon\r" (the shared
// folder's own custom icon, which the host shows only beside it).
static const struct { const char *name; bool dir; } finder_items[] = {
	{ "Desktop Folder", true }, { "Trash", true }, { "Temporary Items", true },
	{ "Network Trash Folder", true }, { "TheVolumeSettingsFolder", true },
	{ "TheFindByContentFolder", true },
	{ "Cleanup At Startup", true },		// programs' work files (Photoshop's scratch file; r78)
	{ "Desktop DB", false }, { "Desktop DF", false }, { "DesktopPrinters DB", false },
	{ "OpenFolderListDF\r", false }, { "Desktop", false }
};

static bool is_finder_name(const char *guest_name)
{
	for (const auto &it : finder_items)
		if (!strcmp(guest_name, it.name))
			return true;
	return false;
}

static void top_path(char *buf, const char *name)
{
	strncpy(buf, RootPath, MAX_PATH_LENGTH-1);
	buf[MAX_PATH_LENGTH-1] = 0;
	if (!name)
		return;
	if (buf[0] == 0) {			// Windows: root "", "\name" is mapped into the shared folder
		snprintf(buf, MAX_PATH_LENGTH, "\\%s", name);
		return;
	}
	add_path_component(buf, name);
}

// The hidden folder, created if needed (Windows: hidden attribute; elsewhere
// its dot hides it). False if there is none (the whole disk shared, or the
// top cannot be written): the items then stay at the top, as before
static bool macos_dir_path(char *buf)
{
#ifdef _WIN32
	const char *ext = PrefsFindString("extfs");	// a folder, not the drives' list
	if (!ext || !*ext || PrefsFindBool("enableextfs"))
		return false;
#else
	if (!strcmp(RootPath, "/"))
		return false;
#endif
	top_path(buf, EXTFS_MACOS_DIR);
	struct stat st;
	if (stat(buf, &st) == 0)
		return S_ISDIR(st.st_mode);
	if (mkdir(buf, 0777) != 0)
		return false;
	extfs_hide(buf);
	return true;
}

// Host path of a Finder item of the top (host_name: its host spelling)
static void finder_item_path(const char *host_name, char *buf)
{
	struct stat st;
	top_path(buf, host_name);
	if (stat(buf, &st) == 0 || !macos_dir_path(buf)) {
		top_path(buf, host_name);
		return;
	}
	add_path_component(buf, host_name);
}

// Neither a file nor a folder: a pipe, a socket, a link that leads nowhere
// (r77). Mac OS stopped at such an item: what came after it in the folder was
// never shown; and opening a pipe waits for ever
static bool not_for_mac(const char *dir, const struct dirent *de)
{
#ifdef DT_UNKNOWN
	if (de->d_type == DT_REG || de->d_type == DT_DIR)
		return false;
	char path[MAX_PATH_LENGTH];
	struct stat st;
	snprintf(path, sizeof(path), "%s", dir);
	add_path_component(path, de->d_name);
	return stat(path, &st) != 0 || !(S_ISREG(st.st_mode) || S_ISDIR(st.st_mode));
#else
	return false;
#endif
}

// Calls f(host name) for each item Mac OS sees in a host folder, until f
// returns false: names starting with '.' are left out (Mac OS could take them
// for driver names); the top also shows the Finder's items kept in .macos.
// Returns false if the folder cannot be read.
template <typename F>
static bool for_each_mac_entry(const char *dir, bool top, F f)
{
	DIR *d = opendir(dir);
	if (d == NULL)
		return false;
	struct dirent *de;
	while ((de = readdir(d)) != NULL) {
		if (de->d_name[0] == '.' || not_for_mac(dir, de))
			continue;
		if (!f((const char *)de->d_name)) {
			closedir(d);
			return true;
		}
	}
	closedir(d);
	if (!top)
		return true;
	char buf[MAX_PATH_LENGTH];
	top_path(buf, EXTFS_MACOS_DIR);
	if ((d = opendir(buf)) == NULL)
		return true;
	while ((de = readdir(d)) != NULL) {
		struct stat st;
		if (de->d_name[0] == '.' || !is_finder_name(host_encoding_to_macroman(de->d_name)))
			continue;
		top_path(buf, de->d_name);
		if (stat(buf, &st) == 0)
			continue;			// the one at the top is used
		if (!f((const char *)de->d_name))
			break;
	}
	closedir(d);
	return true;
}

// The first time in a session that Mac OS looks into a folder: "._" files that
// serve nothing go (r78, extfs_ad.h)
static void tidy_once(const char *dir)
{
	static std::set<std::string> done;
	if (done.insert(dir).second)
		extfs_tidy(dir);
}

// "._" files whose file is gone: the whole shared folder is looked at once at
// each start, on a thread of its own (r83, extfs_alone.h). Its small note goes
// next to the settings file: two programs on one folder each keep their own
#ifdef AMIGA
static void alone_start(void) {}
static void alone_stop(void) {}
void ExtFSProfile(char *out, size_t size) { snprintf(out, size, "\"._\" files without their file: not looked for"); }
#else
static ad_alone alone;

static void alone_start(void)
{
	extern const char *PrefsFilePath(void);
	char path[MAX_PATH_LENGTH];
	if (!macos_dir_path(path))		// (the whole disk shared: never)
		return;
#ifdef _WIN32
	extern bool posix_emu_root_path(char *out, size_t size);
	if (!posix_emu_root_path(path, sizeof(path)))
		return;
#else
	strcpy(path, RootPath);
#endif
	ad_alone_start(alone, path, std::string(PrefsFilePath()) + "_companions");
}

static void alone_stop(void)
{
	ad_alone_stop(alone);
	if (alone.aside || alone.back || alone.erased || alone.failed) {
		char line[512];
		ad_alone_line(alone, line, sizeof(line));
		printf("Shared folder: %s\n", line);
	}
}

void ExtFSProfile(char *out, size_t size)
{
	ad_alone_line(alone, out, size);
}
#endif

/*
 *  The folders Mac OS reads item after item (index 1, 2, 3...), their names
 *  in HFS's order (r77). For each item the folder was read again from its
 *  start, in the host's order (4,000 files = 8 million names read). A listing
 *  is used again while the folder's date stays the same, if that date was
 *  already 3 seconds old when it was read: a change may come within the same
 *  second as the one before, and leave the date as it is
 */

struct ListedItem {
	std::string mac, host;
	signed char dir;			// 1 folder, 0 file, -1 not looked at yet
};

struct Listing {
	std::string path;
	time_t date;				// 0: read it again next time
	std::vector<ListedItem> items;
};
static Listing listings[4];		// a few: the Finder copies folders in folders

static Listing *get_listing(const char *dir, bool top)
{
	struct stat st;
	if (stat(dir, &st) != 0 || !S_ISDIR(st.st_mode))
		return NULL;
	time_t date = st.st_mtime;
	if (top) {					// .macos is part of it
		char buf[MAX_PATH_LENGTH];
		top_path(buf, EXTFS_MACOS_DIR);
		if (stat(buf, &st) == 0)
			date = std::max(date, st.st_mtime);
	}
	static int next = 0;
	Listing *l = NULL;
	for (Listing &x : listings)
		if (x.path == dir)
			l = &x;
	if (l && l->date != 0 && l->date == date)
		return l;
	if (l == NULL)
		l = &listings[next++ & 3];
	tidy_once(dir);
	const time_t now = time(NULL);
	l->path = dir;
	l->date = now - date >= 3 ? date : 0;
	l->items.clear();
	if (!for_each_mac_entry(dir, top, [&](const char *name) {
		ListedItem it;
		it.host = name;
		it.mac = std::string(host_encoding_to_macroman(name)).substr(0, 31);
		it.dir = -1;
		l->items.push_back(it);
		return true;
	})) {
		l->path.clear();
		return NULL;
	}
	std::stable_sort(l->items.begin(), l->items.end(), [](const ListedItem &a, const ListedItem &b) {
		return name_cmp(a.mac.c_str(), b.mac.c_str()) < 0;
	});
	return l;
}

// The n'th (from 1) item Mac OS sees in a host folder, or the n'th file:
// noErr and its host name in name, fnfErr past the last, dirNFErr if the
// folder cannot be read
static int16 nth_mac_entry(const char *dir, bool top, int n, bool files_only, char *name, size_t size)
{
	Listing *l = get_listing(dir, top);
	if (l == NULL)
		return dirNFErr;
	if (files_only) {
		for (ListedItem &it : l->items) {
			if (it.dir < 0) {
				char path[MAX_PATH_LENGTH];
				struct stat st;
				if (top)
					finder_item_path(it.host.c_str(), path);	// (it may be in .macos)
				else {
					snprintf(path, sizeof(path), "%s", dir);
					add_path_component(path, it.host.c_str());
				}
				it.dir = stat(path, &st) == 0 && S_ISDIR(st.st_mode);
			}
			if (it.dir == 0 && --n == 0) {
				snprintf(name, size, "%s", it.host.c_str());
				return noErr;
			}
		}
		return fnfErr;
	}
	if (n > (int)l->items.size())
		return fnfErr;
	snprintf(name, size, "%s", l->items[n - 1].host.c_str());
	return noErr;
}

// "name 2", "name 3"... (before the extension of a file: "Photo 2.jpg")
static bool free_name_in(const char *dir, const std::string &name, bool is_dir, char *out)
{
	struct stat st;
	std::string base = name, ext;
	const size_t dot = name.rfind('.');
	if (!is_dir && dot != std::string::npos && dot > 0 && name.size() - dot <= 6) {
		base = name.substr(0, dot);
		ext = name.substr(dot);
	}
	for (int k = 2; k < 1000; k++) {
		snprintf(out, MAX_PATH_LENGTH, "%s", dir);
		add_path_component(out, (base + " " + std::to_string(k) + ext).c_str());
		if (stat(out, &st) != 0)
			return true;
	}
	return false;
}

// A Finder folder both at the top and in .macos: an older version, run on the
// same shared folder (Alex, 14 Dec: 0.1.38 and 0.1.55 beside 0.1.58, through
// Dropbox), made a new one at the top. Its contents go into the one in
// .macos (a name already there gets " 2"...), then the emptied folder goes.
// Nothing is lost: a desktop or trash item stays where Mac OS shows it.
// "._" files move with their items; host clutter (.DS_Store, .directory)
// goes where it is not yet, else is dropped. (0.1.59)
// Not moved one by one: ".", "..", "._" files (they move with their item)
// and the old helper folders .finf/.rsrc (their entries move with their
// item too; extfs_remove clears what is left)
static bool merge_skips(const char *n)
{
	return !strcmp(n, ".") || !strcmp(n, "..") || (n[0] == '.' && n[1] == '_')
		|| !strcmp(n, ".finf") || !strcmp(n, ".rsrc");
}

static void merge_finder_folder(const char *from, const char *to)
{
	DIR *d = opendir(from);
	if (d == NULL)
		return;
	std::vector<std::string> names;
	struct dirent *de;
	while ((de = readdir(d)) != NULL)
		if (!merge_skips(de->d_name))
			names.push_back(de->d_name);
	closedir(d);
	for (const std::string &n : names) {
		char src[MAX_PATH_LENGTH], dst[MAX_PATH_LENGTH];
		struct stat st;
		snprintf(src, sizeof(src), "%s", from);
		add_path_component(src, n.c_str());
		snprintf(dst, sizeof(dst), "%s", to);
		add_path_component(dst, n.c_str());
		if (n[0] == '.') {
			if (stat(dst, &st) == 0)
				remove(src);
			else
				rename(src, dst);
			continue;
		}
		if (stat(src, &st) != 0)
			continue;
		const bool is_dir = S_ISDIR(st.st_mode);
		if (stat(dst, &st) == 0 && !free_name_in(to, n, is_dir, dst))
			continue;
		if (!extfs_rename(src, dst))
			D(bug("extfs: could not move %s into %s\n", src, to));
	}
	// Removed only when nothing but "._" files of absent items is left
	// (extfs_remove drops those first): an item that could not move keeps
	// its folder, and its "._" file
	bool left = false;
	if ((d = opendir(from)) != NULL) {
		while ((de = readdir(d)) != NULL)
			if (!merge_skips(de->d_name))
				left = true;
		closedir(d);
	}
	if (left || !extfs_remove(from))
		D(bug("extfs: %s not empty, left at the top\n", from));
}

// Finder items an older version left at the top go into .macos, before Mac
// OS mounts the folder (with their "._" files). A folder already in .macos
// takes the contents of the one at the top (0.1.59); a file already there
// wins, and the one at the top then stays where it is and is used.
static void move_finder_items_in(void)
{
	char host[MAX_PATH_LENGTH], from[MAX_PATH_LENGTH], to[MAX_PATH_LENGTH];
	for (const auto &it : finder_items) {
		struct stat st;
		extfs_host_name(RootPath, it.name, host);
		top_path(from, host);
		if (stat(from, &st) != 0 || S_ISDIR(st.st_mode) != it.dir)
			continue;		// absent, or not what the Finder makes: left alone
		if (!macos_dir_path(to))
			return;
		add_path_component(to, host);
		if (stat(to, &st) == 0) {
			if (it.dir && S_ISDIR(st.st_mode))
				merge_finder_folder(from, to);
			continue;
		}
		if (!extfs_rename(from, to))
			D(bug("extfs: could not move %s into %s\n", from, EXTFS_MACOS_DIR));
	}
}

/*
 *  Full host path of an FSItem into buf (the global full_path is left alone)
 */

static void get_path_for_fsitem_to(FSItem *p, char *buf)
{
	if (p->id == ROOT_PARENT_ID) {
		buf[0] = 0;
	} else if (p->id == ROOT_ID) {
		strncpy(buf, RootPath, MAX_PATH_LENGTH-1);
		buf[MAX_PATH_LENGTH-1] = 0;
	} else if (p->parent && p->parent->id == ROOT_ID && is_finder_name(p->guest_name)) {
		finder_item_path(p->name, buf);
	} else {
		get_path_for_fsitem_to(p->parent, buf);
		add_path_component(buf, p->name);
	}
}

/*
 *  Find FSItem for given name and parent, construct new FSItem if not found
 */

static FSItem *find_fsitem(const char *name, FSItem *parent)
{
	FSItem *p = first_fs_item;
	while (p) {
		if (p->parent == parent && !strcmp(p->name, name))
			return p;
		p = p->next;
	}

	// Not found, construct new FSItem
	return create_fsitem(name, host_encoding_to_macroman(name), parent);
}

/*
 *  Find FSItem for given guest_name and parent, construct new FSItem if not found
 */

static bool same_file(const char *a, const char *b)
{
#ifdef WIN32
	return _stricmp(a, b) == 0;		// (Windows gives no file number)
#else
	struct stat sa, sb;
	return stat(a, &sa) == 0 && stat(b, &sb) == 0 && sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino;
#endif
}

static FSItem *find_fsitem_guest(const char *guest_name, FSItem *parent)
{
	FSItem *other = NULL;			// the same name for HFS: in other letters (r77)
	for (FSItem *p = first_fs_item; p; p = p->next)
		if (p->parent == parent && name_cmp(p->guest_name, guest_name) == 0) {
			if (!strcmp(p->guest_name, guest_name))
				return p;
			if (other == NULL)
				other = p;
		}

	// Not found: the host spelling of the name, or an older one already in
	// the folder (extfs_ad.h)
	char dir[MAX_PATH_LENGTH], host_name[MAX_PATH_LENGTH], path[MAX_PATH_LENGTH], opath[MAX_PATH_LENGTH];
	struct stat st;
	get_path_for_fsitem_to(parent, dir);
	extfs_host_name(dir, guest_name, host_name);
	snprintf(path, sizeof(path), "%s", dir);
	add_path_component(path, host_name);
	const bool there = stat(path, &st) == 0;
	if (other) {
		get_path_for_fsitem_to(other, opath);
		if (there ? same_file(path, opath) : stat(opath, &st) == 0)
			return other;
	}
	if (!there && parent->id >= ROOT_ID) {
		if (const Listing *l = get_listing(dir, parent->id == ROOT_ID)) {
			const auto it = std::lower_bound(l->items.begin(), l->items.end(), guest_name,
				[](const ListedItem &i, const char *n) { return name_cmp(i.mac.c_str(), n) < 0; });
			if (it != l->items.end() && name_cmp(it->mac.c_str(), guest_name) == 0)
				return find_fsitem(it->host.c_str(), parent);
		}
	}
	return create_fsitem(host_name, guest_name, parent);
}

/*
 *  Open forks (r77): what HFS keeps in its file control blocks and asks
 *  before it opens, deletes or describes a file. Mac OS's own HFS is the
 *  model: tools/lab/fscheck asks both the same questions. Above all, only one
 *  path may write to a fork: asked for a second one, HFS answers opWrErr with
 *  the number of the first. The Resource Manager counts on it; without it, two
 *  maps of one file were open at once, and the last one closed wrote over what
 *  the other had saved
 */

enum { opWrErr = -49, wrPermErr = -61, badMovErr = -122, fileBoundsErr = -1309 };

struct OpenFork {
	uint32 id;				// the file's CNID
	int16 ref;				// Mac OS's reference number
	bool rsrc, writes, shared;
};
static std::vector<OpenFork> open_forks;

// "Locked" for Mac OS: not writable, or marked so (root may write everything)
static bool is_locked(const char *path, const struct stat &st)
{
	return access(path, W_OK) != 0 || !(st.st_mode & 0222);
}

// ioFlAttrib's bits for an open file, and the number of its first path
static uint8 open_attrib(uint32 id, int16 &ref)
{
	uint8 a = 0;
	ref = 0;
	for (const OpenFork &o : open_forks)
		if (o.id == id) {
			a |= faOpen | (o.rsrc ? 0x04 : 0x08);
			if (ref == 0)
				ref = o.ref;
		}
	return a;
}

static void retire_fsitem(FSItem *p)
{
	if (p == NULL || p->id <= ROOT_ID)
		return;
	int saved_errno = errno;
	for (FSItem *c = first_fs_item; c != NULL; ) {
		if (c->parent == p) {
			retire_fsitem(c);
			c = first_fs_item;
		} else {
			c = c->next;
		}
	}
	if (p->parent)
		p->parent->cache_dircount = -1;
	for (FSItem *prev = first_fs_item; prev->next != NULL; prev = prev->next) {
		if (prev->next == p) {
			prev->next = p->next;
			if (last_fs_item == p)
				last_fs_item = prev;
			delete[] p->name;
			delete p;
			break;
		}
	}
	errno = saved_errno;
}

// The item is not there: is it only the item (fnfErr), or its folder too?
static int16 item_not_found(FSItem *p)
{
	char dir[MAX_PATH_LENGTH];
	struct stat st;
	bool dir_there = false;
	if (p->parent) {
		get_path_for_fsitem_to(p->parent, dir);
		dir_there = stat(dir, &st) == 0 && S_ISDIR(st.st_mode);
	}
	retire_fsitem(p);
	return dir_there ? fnfErr : dirNFErr;
}

/*
 *  Get full path (->full_path) for given FSItem
 */

static char full_path[MAX_PATH_LENGTH];

static void add_path_comp(const char *s)
{
	add_path_component(full_path, s);
}

/*
 *  The volume's date follows the host (0.1.52): see vol_mod_date
 */

// A folder Mac OS starts listing (index 1): watch its date
static void watch_listed_dir(const char *path)
{
	if (strcmp(path, RootPath) == 0)		// looked at anyway
		return;
	for (int i = 0; i < watched_n; i++)
		if (strcmp(watched[i].path, path) == 0)
			return;
	struct stat st;
	if (strlen(path) >= MAX_PATH_LENGTH || stat(path, &st) < 0)
		return;
	WatchedDir &w = watched[watched_next];
	strcpy(w.path, path);
	w.mtime = st.st_mtime;
	watched_next = (watched_next + 1) % (int)(sizeof(watched) / sizeof(watched[0]));
	if (watched_n < (int)(sizeof(watched) / sizeof(watched[0])))
		watched_n++;
}

static void bump_vol_mod_date(void)
{
	uint32 now = TimeToMacTime(time(NULL));
	vol_mod_date = now > vol_mod_date ? now : vol_mod_date + 1;
	if (vol_vcb)
		WriteMacInt32(vol_vcb + vcbLsMod, vol_mod_date);
}

// Something was put into the shared folder from outside Mac OS (any thread)
void ExtFSNoteHostChange(void)
{
	__atomic_add_fetch(&host_changes, 1, __ATOMIC_RELEASE);
}

// Once a second (emulator thread): a watched folder changed on the host
// side, or a dropped file arrived -> new volume date, the Finder looks again
void ExtFSInterrupt(void)
{
	if (!vol_vcb)
		return;
	bool changed = false;
	static uint32 changes_seen = 0;
	uint32 c = __atomic_load_n(&host_changes, __ATOMIC_ACQUIRE);
	if (c != changes_seen) {
		changes_seen = c;
		changed = true;
	}
	struct stat st;
#ifdef _WIN32
	extern time_t posix_emu_root_mtime(void);	// posix_emu.cpp: the real folder's date
	time_t rm = posix_emu_root_mtime();
	if (rm != root_mtime_seen) {
		root_mtime_seen = rm;
		changed = true;
	}
#else
	if (stat(RootPath, &st) == 0 && st.st_mtime != root_mtime_seen) {
		root_mtime_seen = st.st_mtime;
		changed = true;
	}
#endif
	for (int i = 0; i < watched_n; ) {
		if (stat(watched[i].path, &st) < 0) {		// gone: forget it
			watched[i] = watched[--watched_n];
			watched_next = watched_n;
			changed = true;
			continue;
		}
		if (st.st_mtime != watched[i].mtime) {
			watched[i].mtime = st.st_mtime;
			changed = true;
		}
		i++;
	}
	if (changed)
		bump_vol_mod_date();
}

// Where files dropped on the window go: the shared folder's absolute host
// path, if the volume is mounted (any thread)
bool ExtFSDropFolder(char *out, size_t size)
{
	if (!__atomic_load_n(&drop_root_ready, __ATOMIC_ACQUIRE) || strlen(drop_root) >= size)
		return false;
	strcpy(out, drop_root);
	return true;
}

static void set_drop_root(void)
{
#ifdef _WIN32
	extern bool posix_emu_root_path(char *out, size_t size);	// posix_emu.cpp: the real folder
	bool ok = posix_emu_root_path(drop_root, sizeof(drop_root));
#else
	char *real = realpath(RootPath, NULL);
	bool ok = real && strlen(real) < sizeof(drop_root);
	if (ok)
		strcpy(drop_root, real);
	free(real);
#endif
	__atomic_store_n(&drop_root_ready, ok ? 1 : 0, __ATOMIC_RELEASE);
}

static void get_path_for_fsitem(FSItem *p)
{
	if (p->id == ROOT_PARENT_ID) {
		full_path[0] = 0;
	} else if (p->id == ROOT_ID) {
		strncpy(full_path, RootPath, MAX_PATH_LENGTH-1);
		full_path[MAX_PATH_LENGTH-1] = 0;
	} else if (p->parent && p->parent->id == ROOT_ID && is_finder_name(p->guest_name)) {
		finder_item_path(p->name, full_path);	// in .macos (0.1.56)
	} else {
		get_path_for_fsitem(p->parent);
		add_path_comp(p->name);
	}
}


/*
 *  A renamed or moved item: a new name (host and Mac) or folder, the same
 *  CNID, and so the items inside it keep theirs (r77). The IDs of two FSItems
 *  were exchanged instead, and the folders inside went on leading to the old
 *  name: a window open on one, a document saved from it, were "not found"
 */

static void rename_fsitem(FSItem *p, const char *host_name, const char *guest_name, FSItem *parent)
{
	for (FSItem *q = first_fs_item; q; )		// what was known under that name is gone
		if (q != p && q->parent == parent && (!strcmp(q->name, host_name) || !strcmp(q->guest_name, guest_name))) {
			retire_fsitem(q);
			q = first_fs_item;
		} else
			q = q->next;
	p->parent->cache_dircount = parent->cache_dircount = -1;	// to count again
	std::string host = host_name, guest = guest_name;	// (may be p's own)
	delete[] p->name;
	p->name = new char[host.size() + 1];
	strcpy(p->name, host.c_str());
	snprintf(p->guest_name, sizeof(p->guest_name), "%s", guest.c_str());
	p->parent = parent;
	p->parent_id = parent->id;
}


/*
 *  String handling functions
 */

// Copy pascal string
static void pstrcpy(char *dst, const char *src)
{
	int size = (uint8)(*dst++ = *src++);	// unsigned: a length byte >= 128 was negative (0.1.58)
	while (size--)
		*dst++ = *src++;
}

// Convert C string to pascal string
static void cstr2pstr(char *dst, const char *src)
{
	*dst++ = char(strlen(src));
	char c;
	while ((c = *src++) != 0) {
		// Note: we are converting host ':' characters to Mac '/' characters here
		// '/' is not a path separator as this function is only used on object names
		if (c == ':')
			c = '/';
		*dst++ = c;
	}
}

// Convert string (no length byte) to C string, length given separately
static void strn2cstr(char *dst, const char *src, int size)
{
	while (size--) {
		char c = *src++;
		// Note: we are converting Mac '/' characters to host ':' characters here
		// '/' is not a path separator as this function is only used on object names
		if (c == '/')
			c = ':';
		*dst++ = c;
	}
	*dst = 0;
}


/*
 *  Convert errno to MacOS error code
 */

static int16 errno2oserr(void)
{
	D(bug(" errno %08x\n", errno));
	switch (errno) {
		case ENOTDIR:
			return dirNFErr;
		case ENOENT:
		case EISDIR:
			return fnfErr;
		case ENAMETOOLONG:
			return bdNamErr;
		case EINVAL:
			return paramErr;
		case EACCES:
		case EPERM:
			return permErr;
		case EEXIST:
			return dupFNErr;
		case EBUSY:
		case ENOTEMPTY:
			return fBsyErr;
		case ENOSPC:
			return dskFulErr;
		case EROFS:
			return wPrErr;
		case EMFILE:
		case ENFILE:
			return tmfoErr;
		case ENOMEM:
			return memFullErr;
		case EIO:
		default:
			return ioErr;
	}
}


/*
 *  Initialization
 */

void ExtFSInit(void)
{
	// System specific initialization
	extfs_init();

	// Get file system and volume name
	cstr2pstr(FS_NAME, GetString(STR_EXTFS_NAME));
	cstr2pstr(VOLUME_NAME, GetString(STR_EXTFS_VOLUME_NAME));

	// Create root's parent FSItem
	FSItem *p = new FSItem;
	first_fs_item = last_fs_item = p;
	p->next = NULL;
	p->id = ROOT_PARENT_ID;
	p->parent_id = 0;
	p->parent = NULL;
	p->name = new char[1];
	p->name[0] = 0;
	p->guest_name[0] = 0;

	// Create root FSItem
	p = new FSItem;
	last_fs_item->next = p;
	p->next = NULL;
	last_fs_item = p;
	p->id = ROOT_ID;
	p->parent_id = ROOT_PARENT_ID;
	p->parent = first_fs_item;
	const char *volume_name = GetString(STR_EXTFS_VOLUME_NAME);
	p->name = new char[strlen(volume_name) + 1];
	strcpy(p->name, volume_name);
	strncpy(p->guest_name, host_encoding_to_macroman(p->name), 32);
	p->guest_name[31] = 0;

	// Find path for root
	*RootPath = 0;
	const char *path = PrefsFindString("extfs");
#ifdef _WIN32
	if (path != NULL)
		path = "";		// Windows: posix_emu maps "" to the shared folder itself
#endif
	if (path != NULL) {
		strncpy(RootPath, path, MAX_PATH_LENGTH - 1);
		RootPath[MAX_PATH_LENGTH - 1] = 0;
		if (stat(RootPath, &root_stat))
			return;
		if (!S_ISDIR(root_stat.st_mode))
			return;
		ready = true;
		move_finder_items_in();		// older versions kept them at the top (0.1.56)
		tidy_once(RootPath);
		char debug_dir[MAX_PATH_LENGTH];
		top_path(debug_dir, "debug");	// profiles and test results: seen from the host more than from Mac OS
		struct stat st;
		if (stat(debug_dir, &st) == 0 && S_ISDIR(st.st_mode))
			tidy_once(debug_dir);
		alone_start();
	}
}


/*
 *  Deinitialization
 */

void ExtFSExit(void)
{
	alone_stop();

	// Delete all FSItems
	FSItem *p = first_fs_item, *next;
	while (p) {
		next = p->next;
		delete[] p->name;
		delete p;
		p = next;
	}
	first_fs_item = last_fs_item = NULL;

	// System specific deinitialization
	extfs_exit();
}


/*
 *  Install file system
 */

void InstallExtFS(void)
{
	int num_blocks = 0xffff;	// Fake number of blocks of our drive
	M68kRegisters r;

	D(bug("InstallExtFS\n"));
	if (!ready)
		return;

	// FSM present?
	r.d[0] = gestaltFSAttr;
	Execute68kTrap(0xa1ad, &r);	// Gestalt()
	D(bug("FSAttr %d, %08x\n", r.d[0], r.a[0]));
	if ((r.d[0] & 0xffff) || !(r.a[0] & (1 << gestaltHasFileSystemManager))) {
		printf("WARNING: No FSM present, disabling ExtFS\n");
		return;
	}

	// Yes, version >=1.2?
	r.d[0] = gestaltFSMVersion;
	Execute68kTrap(0xa1ad, &r);	// Gestalt()
	D(bug("FSMVersion %d, %08x\n", r.d[0], r.a[0]));
	if ((r.d[0] & 0xffff) || (r.a[0] < 0x0120)) {
		printf("WARNING: FSM <1.2 found, disabling ExtFS\n");
		return;
	}

	D(bug("FSM present\n"));

	// Yes, allocate file system stack
	r.d[0] = STACK_SIZE;
	Execute68kTrap(0xa71e, &r);		// NewPtrSysClear()
	if (r.a[0] == 0)
		return;
	uint32 fs_stack = r.a[0];

	// Allocate memory for our data structures and 68k code
	r.d[0] = SIZEOF_fsdat;
	Execute68kTrap(0xa71e, &r);		// NewPtrSysClear()
	if (r.a[0] == 0)
		return;
	fs_data = r.a[0];

	// Set up 68k code fragments
	int p = fs_data + fsCommProcStub;
	WriteMacInt16(p, M68K_EMUL_OP_EXTFS_COMM); p += 2;
	WriteMacInt16(p, M68K_RTD); p += 2;
	WriteMacInt16(p, 10); p += 2;
	if (p - fs_data != fsHFSProcStub)
		goto fsdat_error;
	WriteMacInt16(p, M68K_EMUL_OP_EXTFS_HFS); p += 2;
	WriteMacInt16(p, M68K_RTD); p += 2;
	WriteMacInt16(p, 16);
	p = fs_data + fsAllocateVCB;
	WriteMacInt16(p, 0x4267); p+= 2;	// clr.w -(sp)
	WriteMacInt16(p, 0x2f08); p+= 2;	// move.l a0,-(sp)
	WriteMacInt16(p, 0x2f09); p+= 2;	// move.l a1,-(sp)
	WriteMacInt16(p, 0x4267); p+= 2;	// clr.w -(sp)
	WriteMacInt16(p, 0x7006); p+= 2;	// UTAllocateVCB
	WriteMacInt16(p, 0xa824); p+= 2;	// FSMgr
	WriteMacInt16(p, 0x301f); p+= 2;	// move.w (sp)+,d0
	WriteMacInt16(p, M68K_RTS); p+= 2;
	if (p - fs_data != fsAddNewVCB)
		goto fsdat_error;
	WriteMacInt16(p, 0x4267); p+= 2;	// clr.w -(sp)
	WriteMacInt16(p, 0x3f00); p+= 2;	// move.w d0,-(sp)
	WriteMacInt16(p, 0x2f08); p+= 2;	// move.l a0,-(a7)
	WriteMacInt16(p, 0x2f09); p+= 2;	// move.l a1,-(a7)
	WriteMacInt16(p, 0x7007); p+= 2;	// UTAddNewVCB
	WriteMacInt16(p, 0xa824); p+= 2;	// FSMgr
	WriteMacInt16(p, 0x301f); p+= 2;	// move.w (sp)+,d0
	WriteMacInt16(p, M68K_RTS); p+= 2;
	if (p - fs_data != fsDetermineVol)
		goto fsdat_error;
	WriteMacInt16(p, 0x4267); p+= 2;	// clr.w -(sp)
	WriteMacInt16(p, 0x2f08); p+= 2;	// move.l a0,-(sp)
	WriteMacInt16(p, 0x2f09); p+= 2;	// move.l a1,-(sp)
	WriteMacInt16(p, 0x2f0a); p+= 2;	// move.l a2,-(sp)
	WriteMacInt16(p, 0x2f0b); p+= 2;	// move.l a3,-(sp)
	WriteMacInt16(p, 0x2f0c); p+= 2;	// move.l a4,-(sp)
	WriteMacInt16(p, 0x701d); p+= 2;	// UTDetermineVol
	WriteMacInt16(p, 0xa824); p+= 2;	// FSMgr
	WriteMacInt16(p, 0x301f); p+= 2;	// move.w (sp)+,d0
	WriteMacInt16(p, M68K_RTS); p+= 2;
	if (p - fs_data != fsResolveWDCB)
		goto fsdat_error;
	WriteMacInt16(p, 0x4267); p+= 2;	// clr.w -(sp)
	WriteMacInt16(p, 0x2f00); p+= 2;	// move.l d0,-(sp)
	WriteMacInt16(p, 0x3f01); p+= 2;	// move.w d1,-(sp)
	WriteMacInt16(p, 0x3f02); p+= 2;	// move.w d2,-(sp)
	WriteMacInt16(p, 0x2f08); p+= 2;	// move.l a0,-(sp)
	WriteMacInt16(p, 0x700e); p+= 2;	// UTResolveWDCB
	WriteMacInt16(p, 0xa824); p+= 2;	// FSMgr
	WriteMacInt16(p, 0x301f); p+= 2;	// move.w (sp)+,d0
	WriteMacInt16(p, M68K_RTS); p+= 2;
	if (p - fs_data != fsGetDefaultVol)
		goto fsdat_error;
	WriteMacInt16(p, 0x4267); p+= 2;	// clr.w -(sp)
	WriteMacInt16(p, 0x2f08); p+= 2;	// move.l a0,-(sp)
	WriteMacInt16(p, 0x7012); p+= 2;	// UTGetDefaultVol
	WriteMacInt16(p, 0xa824); p+= 2;	// FSMgr
	WriteMacInt16(p, 0x301f); p+= 2;	// move.w (sp)+,d0
	WriteMacInt16(p, M68K_RTS); p+= 2;
	if (p - fs_data != fsGetPathComponentName)
		goto fsdat_error;
	WriteMacInt16(p, 0x4267); p+= 2;	// clr.w -(sp)
	WriteMacInt16(p, 0x2f08); p+= 2;	// move.l a0,-(sp)
	WriteMacInt16(p, 0x701c); p+= 2;	// UTGetPathComponentName
	WriteMacInt16(p, 0xa824); p+= 2;	// FSMgr
	WriteMacInt16(p, 0x301f); p+= 2;	// move.w (sp)+,d0
	WriteMacInt16(p, M68K_RTS); p+= 2;
	if (p - fs_data != fsParsePathname)
		goto fsdat_error;
	WriteMacInt16(p, 0x4267); p+= 2;	// clr.w -(sp)
	WriteMacInt16(p, 0x2f08); p+= 2;	// move.l a0,-(sp)
	WriteMacInt16(p, 0x2f09); p+= 2;	// move.l a1,-(sp)
	WriteMacInt16(p, 0x701b); p+= 2;	// UTParsePathname
	WriteMacInt16(p, 0xa824); p+= 2;	// FSMgr
	WriteMacInt16(p, 0x301f); p+= 2;	// move.w (sp)+,d0
	WriteMacInt16(p, M68K_RTS); p+= 2;
	if (p - fs_data != fsDisposeVCB)
		goto fsdat_error;
	WriteMacInt16(p, 0x4267); p+= 2;	// clr.w -(sp)
	WriteMacInt16(p, 0x2f08); p+= 2;	// move.l a0,-(sp)
	WriteMacInt16(p, 0x7008); p+= 2;	// UTDisposeVCB
	WriteMacInt16(p, 0xa824); p+= 2;	// FSMgr
	WriteMacInt16(p, 0x301f); p+= 2;	// move.w (sp)+,d0
	WriteMacInt16(p, M68K_RTS); p+= 2;
	if (p - fs_data != fsCheckWDRefNum)
		goto fsdat_error;
	WriteMacInt16(p, 0x4267); p+= 2;	// clr.w -(sp)
	WriteMacInt16(p, 0x3f00); p+= 2;	// move.w d0,-(sp)
	WriteMacInt16(p, 0x7013); p+= 2;	// UTCheckWDRefNum
	WriteMacInt16(p, 0xa824); p+= 2;	// FSMgr
	WriteMacInt16(p, 0x301f); p+= 2;	// move.w (sp)+,d0
	WriteMacInt16(p, M68K_RTS); p+= 2;
	if (p - fs_data != fsSetDefaultVol)
		goto fsdat_error;
	WriteMacInt16(p, 0x4267); p+= 2;	// clr.w -(sp)
	WriteMacInt16(p, 0x2f00); p+= 2;	// move.l d0,-(sp)
	WriteMacInt16(p, 0x2f01); p+= 2;	// move.l d1,-(sp)
	WriteMacInt16(p, 0x3f02); p+= 2;	// move.w d2,-(sp)
	WriteMacInt16(p, 0x7011); p+= 2;	// UTSetDefaultVol
	WriteMacInt16(p, 0xa824); p+= 2;	// FSMgr
	WriteMacInt16(p, 0x301f); p+= 2;	// move.w (sp)+,d0
	WriteMacInt16(p, M68K_RTS); p+= 2;
	if (p - fs_data != fsAllocateFCB)
		goto fsdat_error;
	WriteMacInt16(p, 0x4267); p+= 2;	// clr.w -(sp)
	WriteMacInt16(p, 0x2f08); p+= 2;	// move.l a0,-(sp)
	WriteMacInt16(p, 0x2f09); p+= 2;	// move.l a1,-(sp)
	WriteMacInt16(p, 0x7000); p+= 2;	// UTAllocateFCB
	WriteMacInt16(p, 0xa824); p+= 2;	// FSMgr
	WriteMacInt16(p, 0x301f); p+= 2;	// move.w (sp)+,d0
	WriteMacInt16(p, M68K_RTS); p+= 2;
	if (p - fs_data != fsReleaseFCB)
		goto fsdat_error;
	WriteMacInt16(p, 0x4267); p+= 2;	// clr.w -(sp)
	WriteMacInt16(p, 0x3f00); p+= 2;	// move.w d0,-(sp)
	WriteMacInt16(p, 0x7001); p+= 2;	// UTReleaseFCB
	WriteMacInt16(p, 0xa824); p+= 2;	// FSMgr
	WriteMacInt16(p, 0x301f); p+= 2;	// move.w (sp)+,d0
	WriteMacInt16(p, M68K_RTS); p+= 2;
	if (p - fs_data != fsIndexFCB)
		goto fsdat_error;
	WriteMacInt16(p, 0x4267); p+= 2;	// clr.w -(sp)
	WriteMacInt16(p, 0x2f08); p+= 2;	// move.l a0,-(sp)
	WriteMacInt16(p, 0x2f09); p+= 2;	// move.l a1,-(sp)
	WriteMacInt16(p, 0x2f0a); p+= 2;	// move.l a2,-(sp)
	WriteMacInt16(p, 0x7004); p+= 2;	// UTIndexFCB
	WriteMacInt16(p, 0xa824); p+= 2;	// FSMgr
	WriteMacInt16(p, 0x301f); p+= 2;	// move.w (sp)+,d0
	WriteMacInt16(p, M68K_RTS); p+= 2;
	if (p - fs_data != fsResolveFCB)
		goto fsdat_error;
	WriteMacInt16(p, 0x4267); p+= 2;	// clr.w -(sp)
	WriteMacInt16(p, 0x3f00); p+= 2;	// move.w d0,-(sp)
	WriteMacInt16(p, 0x2f08); p+= 2;	// move.l a0,-(sp)
	WriteMacInt16(p, 0x7005); p+= 2;	// UTResolveFCB
	WriteMacInt16(p, 0xa824); p+= 2;	// FSMgr
	WriteMacInt16(p, 0x301f); p+= 2;	// move.w (sp)+,d0
	WriteMacInt16(p, M68K_RTS); p+= 2;
	if (p - fs_data != fsAdjustEOF)
		goto fsdat_error;
	WriteMacInt16(p, 0x4267); p+= 2;	// clr.w -(sp)
	WriteMacInt16(p, 0x3f00); p+= 2;	// move.w d0,-(sp)
	WriteMacInt16(p, 0x7010); p+= 2;	// UTAdjustEOF
	WriteMacInt16(p, 0xa824); p+= 2;	// FSMgr
	WriteMacInt16(p, 0x301f); p+= 2;	// move.w (sp)+,d0
	WriteMacInt16(p, M68K_RTS); p+= 2;
	if (p - fs_data != fsAllocateWDCB)
		goto fsdat_error;
	WriteMacInt16(p, 0x4267); p+= 2;	// clr.w -(sp)
	WriteMacInt16(p, 0x2f08); p+= 2;	// move.l a0,-(sp)
	WriteMacInt16(p, 0x700c); p+= 2;	// UTAllocateWDCB
	WriteMacInt16(p, 0xa824); p+= 2;	// FSMgr
	WriteMacInt16(p, 0x301f); p+= 2;	// move.w (sp)+,d0
	WriteMacInt16(p, M68K_RTS); p+= 2;
	if (p - fs_data != fsReleaseWDCB)
		goto fsdat_error;
	WriteMacInt16(p, 0x4267); p+= 2;	// clr.w -(sp)
	WriteMacInt16(p, 0x3f00); p+= 2;	// move.w d0,-(sp)
	WriteMacInt16(p, 0x700d); p+= 2;	// UTReleaseWDCB
	WriteMacInt16(p, 0xa824); p+= 2;	// FSMgr
	WriteMacInt16(p, 0x301f); p+= 2;	// move.w (sp)+,d0
	WriteMacInt16(p, M68K_RTS); p+= 2;
	if (p - fs_data != SIZEOF_fsdat)
		goto fsdat_error;

	// Set up drive status
	WriteMacInt8(fs_data + fsDrvStatus + dsDiskInPlace, 8);	// Fixed disk
	WriteMacInt8(fs_data + fsDrvStatus + dsInstalled, 1);
	WriteMacInt16(fs_data + fsDrvStatus + dsQType, hard20);
	WriteMacInt16(fs_data + fsDrvStatus + dsDriveSize, num_blocks & 0xffff);
	WriteMacInt16(fs_data + fsDrvStatus + dsDriveS1, num_blocks >> 16);
	WriteMacInt16(fs_data + fsDrvStatus + dsQFSID, MY_FSID);

	// Add drive to drive queue
	drive_number = FindFreeDriveNumber(1);
	D(bug(" adding drive %d\n", drive_number));
	r.d[0] = (drive_number << 16) | (DiskRefNum & 0xffff);
	r.a[0] = fs_data + fsDrvStatus + dsQLink;
	Execute68kTrap(0xa04e, &r);	// AddDrive()

	// Init FSDRec and install file system
	D(bug(" installing file system\n"));
	WriteMacInt16(fs_data + fsFSD + fsdLength, SIZEOF_FSDRec);
	WriteMacInt16(fs_data + fsFSD + fsdVersion, fsdVersion1);
	WriteMacInt16(fs_data + fsFSD + fileSystemFSID, MY_FSID);
	Host2Mac_memcpy(fs_data + fsFSD + fileSystemName, FS_NAME, 32);
	WriteMacInt32(fs_data + fsFSD + fileSystemCommProc, fs_data + fsCommProcStub);
	WriteMacInt32(fs_data + fsFSD + fsdHFSCI + compInterfProc, fs_data + fsHFSProcStub);
	WriteMacInt32(fs_data + fsFSD + fsdHFSCI + stackTop, fs_stack + STACK_SIZE);
	WriteMacInt32(fs_data + fsFSD + fsdHFSCI + stackSize, STACK_SIZE);
	WriteMacInt32(fs_data + fsFSD + fsdHFSCI + idSector, (uint32)-1);
	r.a[0] = fs_data + fsFSD;
	r.d[0] = 0;					// InstallFS
	Execute68kTrap(0xa0ac, &r);	// FSMDispatch()
	D(bug(" InstallFS() returned %d\n", r.d[0]));

	// Enable HFS component
	D(bug(" enabling HFS component\n"));
	WriteMacInt32(fs_data + fsFSD + fsdHFSCI + compInterfMask, ReadMacInt32(fs_data + fsFSD + fsdHFSCI + compInterfMask) | (fsmComponentEnableMask | hfsCIResourceLoadedMask | hfsCIDoesHFSMask));
	r.a[0] = fs_data + fsFSD;
	r.d[3] = SIZEOF_FSDRec;
	r.d[4] = MY_FSID;
	r.d[0] = 5;					// SetFSInfo
	Execute68kTrap(0xa0ac, &r);	// FSMDispatch()
	D(bug(" SetFSInfo() returned %d\n", r.d[0]));

	// Mount volume
	D(bug(" mounting volume\n"));
	WriteMacInt32(fs_data + fsPB + ioBuffer, fs_data + fsVMI);
	WriteMacInt16(fs_data + fsVMI + vmiLength, SIZEOF_VolumeMountInfoHeader);
	WriteMacInt32(fs_data + fsVMI + vmiMedia, MY_MEDIA_TYPE);
	r.a[0] = fs_data + fsPB;
	r.d[0] = 0x41;				// PBVolumeMount
	Execute68kTrap(0xa260, &r);	// HFSDispatch()
	D(bug(" PBVolumeMount() returned %d\n", r.d[0]));
	return;

fsdat_error:
	printf("FATAL: ExtFS data block initialization error\n");
	QuitEmulator();
}


/*
 *  FS communications function
 */

int16 ExtFSComm(uint16 message, uint32 paramBlock, uint32 globalsPtr)
{
	D(bug("ExtFSComm(%d, %08lx, %08lx)\n", message, paramBlock, globalsPtr));

	switch (message) {
		case ffsNopMessage:
		case ffsLoadMessage:
		case ffsUnloadMessage:
			return noErr;

		case ffsGetIconMessage: {		// Get disk/drive icon
			if (ReadMacInt8(paramBlock + iconType) == kLargeIcon && ReadMacInt32(paramBlock + requestSize) >= sizeof(ExtFSIcon)) {
				Host2Mac_memcpy(ReadMacInt32(paramBlock + iconBufferPtr), ExtFSIcon, sizeof(ExtFSIcon));
				WriteMacInt32(paramBlock + actualSize, sizeof(ExtFSIcon));
				return noErr;
			} else
				return -5012;	// afpItemNotFound
		}

		case ffsIDDiskMessage: {		// Check if volume is handled by our FS
			if ((int16)ReadMacInt16(paramBlock + ioVRefNum) == drive_number)
				return noErr;
			else
				return extFSErr;
		}

		case ffsIDVolMountMessage: {	// Check if volume can be mounted by our FS
			if (ReadMacInt32(ReadMacInt32(paramBlock + ioBuffer) + vmiMedia) == MY_MEDIA_TYPE)
				return noErr;
			else
				return extFSErr;
		}

		default:
			return fsmUnknownFSMMessageErr;
	}
}


/*
 *  Get current directory specified by given ParamBlock/dirID
 */

static int16 get_current_dir(uint32 pb, uint32 dirID, uint32 &current_dir, bool no_vol_name = false)
{
	M68kRegisters r;
	int16 result;

	// Determine volume
	D(bug("  determining volume, dirID %d\n", dirID));
	r.a[0] = pb;
	r.a[1] = fs_data + fsReturn;
	r.a[2] = fs_data + fsReturn + 2;
	r.a[3] = fs_data + fsReturn + 4;
	r.a[4] = fs_data + fsReturn + 6;
	uint32 name_ptr = 0;
	if (no_vol_name) {
		name_ptr = ReadMacInt32(pb + ioNamePtr);
		WriteMacInt32(pb + ioNamePtr, 0);
	}
	Execute68k(fs_data + fsDetermineVol, &r);
	if (no_vol_name)
		WriteMacInt32(pb + ioNamePtr, name_ptr);
	int16 status = ReadMacInt16(fs_data + fsReturn);
	D(bug("  UTDetermineVol() returned %d, status %d\n", r.d[0], status));
	result = (int16)(r.d[0] & 0xffff);

	if (result == noErr) {
		switch (status) {
			case dtmvFullPathname:	// Determined by full pathname
				current_dir = ROOT_ID;
				break;

			case dtmvVRefNum:		// Determined by refNum or by drive number
			case dtmvDriveNum:
				current_dir = dirID ? dirID : ROOT_ID;
				break;

			case dtmvWDRefNum:		// Determined by working directory refNum
				if (dirID) {
					current_dir = dirID;
				} else {
					D(bug("  resolving WDCB\n"));
					r.d[0] = 0;
					r.d[1] = 0;
					r.d[2] = ReadMacInt16(pb + ioVRefNum);
					r.a[0] = fs_data + fsReturn;
					Execute68k(fs_data + fsResolveWDCB, &r);
					uint32 wdcb = ReadMacInt32(fs_data + fsReturn);
					D(bug("  UTResolveWDCB() returned %d, dirID %d\n", r.d[0], ReadMacInt32(wdcb + wdDirID)));
					result = (int16)(r.d[0] & 0xffff);
					if (result == noErr)
						current_dir = ReadMacInt32(wdcb + wdDirID);
				}
				break;

			case dtmvDefault:		// Determined by default volume
				if (dirID) {
					current_dir = dirID;
				} else {
					uint32 wdpb = fs_data + fsReturn;
					WriteMacInt32(wdpb + ioNamePtr, 0);
					D(bug("  getting default volume\n"));
					r.a[0] = wdpb;
					Execute68k(fs_data + fsGetDefaultVol, &r);
					D(bug("  UTGetDefaultVol() returned %d, dirID %d\n", r.d[0], ReadMacInt32(wdpb + ioWDDirID)));
					result = (int16)(r.d[0] & 0xffff);
					if (result == noErr)
						current_dir = ReadMacInt32(wdpb + ioWDDirID);
				}
				break;

			default:
				result = paramErr;
				break;
		}
	}
	return result;
}


/*
 *  Get path component name
 */

static int16 get_path_component_name(uint32 rec)
{
//	D(bug("  getting path component\n"));
	M68kRegisters r;
	r.a[0] = rec;
	Execute68k(fs_data + fsGetPathComponentName, &r);
//	D(bug("  UTGetPathComponentName returned %d\n", r.d[0]));
	return (int16)(r.d[0] & 0xffff);
}


/*
 *  Get FSItem and full path (->full_path) for file/dir specified in ParamBlock
 */

// "Folder ID not known": dirNFErr when something is made there, fnfErr when
// something is looked for (as HFS; r77)
static bool unknown_dir;
static int16 looked_for(int16 result)
{
	return unknown_dir ? (int16)fnfErr : result;
}

static int16 get_item_and_path(uint32 pb, uint32 dirID, FSItem *&item, bool no_vol_name = false)
{
	M68kRegisters r;
	unknown_dir = false;

	// Find FSItem for parent directory
	int16 result;
	uint32 current_dir;
	if ((result = get_current_dir(pb, dirID, current_dir, no_vol_name)) != noErr)
		return result;
	D(bug("  current dir %08x\n", current_dir));
	FSItem *p = find_fsitem_by_id(current_dir);
	if (p == NULL) {
		unknown_dir = true;
		return dirNFErr;
	}

	// Start parsing
	uint32 parseRec = fs_data + fsParseRec;
	WriteMacInt32(parseRec + ppNamePtr, ReadMacInt32(pb + ioNamePtr));
	WriteMacInt16(parseRec + ppStartOffset, 0);
	WriteMacInt16(parseRec + ppComponentLength, 0);
	WriteMacInt8(parseRec + ppMoreName, false);
	WriteMacInt8(parseRec + ppFoundDelimiter, false);

	// Get length of volume name
	D(bug("  parsing pathname\n"));
	r.a[0] = parseRec + ppStartOffset;
	r.a[1] = ReadMacInt32(parseRec + ppNamePtr);
	Execute68k(fs_data + fsParsePathname, &r);
	D(bug("  UTParsePathname() returned %d, startOffset %d\n", r.d[0], ReadMacInt16(parseRec + ppStartOffset)));
	result = (int16)(r.d[0] & 0xffff);
	if (result == noErr) {

		// Check for leading delimiter of the partial pathname
		result = get_path_component_name(parseRec);
		if (result == noErr) {
			if (ReadMacInt16(parseRec + ppComponentLength) == 0 && ReadMacInt8(parseRec + ppFoundDelimiter)) {
				// Get past initial delimiter
				WriteMacInt16(parseRec + ppStartOffset, ReadMacInt16(parseRec + ppStartOffset) + 1);
			}

			// Parse until there is no more pathname to parse
			while ((result == noErr) && ReadMacInt8(parseRec + ppMoreName)) {

				// Search for the next delimiter from startOffset
				result = get_path_component_name(parseRec);
				if (result == noErr) {
					if (ReadMacInt16(parseRec + ppComponentLength) > 31) {
						result = bdNamErr;		// (r77) longer than "name" below

					} else if (ReadMacInt16(parseRec + ppComponentLength) == 0) {

						// Delimiter immediately following another delimiter, get parent
						if (current_dir != ROOT_ID) {
							p = p->parent;
							current_dir = p->id;
						} else
							result = bdNamErr;

						// startOffset = start of next component
						WriteMacInt16(parseRec + ppStartOffset, ReadMacInt16(parseRec + ppStartOffset) + 1);

					} else if (ReadMacInt8(parseRec + ppMoreName)) {

						// Component found and isn't the last, so it must be a directory, enter it
						char name[32];
						strn2cstr(name, (char *)Mac2HostAddr(ReadMacInt32(parseRec + ppNamePtr)) + ReadMacInt16(parseRec + ppStartOffset) + 1, ReadMacInt16(parseRec + ppComponentLength));
						D(bug("  entering %s\n", name));
						p = find_fsitem_guest(name, p);
						current_dir = p->id;

						// startOffset = start of next component
						WriteMacInt16(parseRec + ppStartOffset, ReadMacInt16(parseRec + ppStartOffset) + ReadMacInt16(parseRec + ppComponentLength) + 1);
					}
				}
			}

			if (result == noErr) {

				// There is no more pathname to parse
				if (ReadMacInt16(parseRec + ppComponentLength) == 0) {

					// Pathname ended with '::' or was simply a volume name, so current directory is the object
					item = p;

				} else if (ReadMacInt16(parseRec + ppComponentLength) > 31)
					result = bdNamErr;

				else {

					// Pathname ended with 'name:' or 'name', so name is the object
					char name[32];
					strn2cstr(name, (char *)Mac2HostAddr(ReadMacInt32(parseRec + ppNamePtr)) + ReadMacInt16(parseRec + ppStartOffset) + 1, ReadMacInt16(parseRec + ppComponentLength));
					D(bug("  object is %s\n", name));
					item = find_fsitem_guest(name, p);
				}
			}
		}

	} else {

		// Default to bad name
		result = bdNamErr;

		if (ReadMacInt32(pb + ioNamePtr) == 0 || ReadMacInt8(ReadMacInt32(pb + ioNamePtr)) == 0) {

			// Pathname was NULL or a zero length string, so we found a directory at the end of the string
			item = p;
			result = noErr;
		}
	}

	// Eat the path
	if (result == noErr) {
		get_path_for_fsitem(item);
		D(bug("  path %s\n", full_path));
	}
	return result;
}


/*
 *  Find FCB for given file RefNum
 */

static uint32 find_fcb(int16 refNum)
{
	D(bug("  finding FCB\n"));
	M68kRegisters r;
	r.d[0] = refNum;
	r.a[0] = fs_data + fsReturn;
	Execute68k(fs_data + fsResolveFCB, &r);
	uint32 fcb = ReadMacInt32(fs_data + fsReturn);
	D(bug("  UTResolveFCB() returned %d, fcb %08lx\n", r.d[0], fcb));
	if (r.d[0] & 0xffff)
		return 0;
	else
		return fcb;
}


/*
 *  HFS interface functions
 */

// Check if volume belongs to our FS
static int16 fs_mount_vol(uint32 pb)
{
	D(bug(" fs_mount_vol(%08lx), vRefNum %d\n", pb, ReadMacInt16(pb + ioVRefNum)));
	if ((int16)ReadMacInt16(pb + ioVRefNum) == drive_number)
		return noErr;
	else
		return extFSErr;
}

// Mount volume
static int16 fs_volume_mount(uint32 pb)
{
	D(bug(" fs_volume_mount(%08lx)\n", pb));
	M68kRegisters r;

	// Create new VCB
	D(bug("  creating VCB\n"));
	r.a[0] = fs_data + fsReturn;
	r.a[1] = fs_data + fsReturn + 2;
	Execute68k(fs_data + fsAllocateVCB, &r);
#if DEBUG
	uint16 sysVCBLength = ReadMacInt16(fs_data + fsReturn);
#endif
	uint32 vcb = ReadMacInt32(fs_data + fsReturn + 2);
	D(bug("  UTAllocateVCB() returned %d, vcb %08lx, size %d\n", r.d[0], vcb, sysVCBLength));
	if (r.d[0] & 0xffff)
		return (int16)r.d[0];

	// Init VCB
	WriteMacInt16(vcb + vcbSigWord, 0x4244);
	WriteMacInt32(vcb + vcbCrDate, creation_date(RootPath, root_stat));
	vol_mod_date = TimeToMacTime(root_stat.st_mtime);
	root_mtime_seen = root_stat.st_mtime;
	WriteMacInt32(vcb + vcbLsMod, vol_mod_date);
	WriteMacInt32(vcb + vcbVolBkUp, 0);
	WriteMacInt16(vcb + vcbNmFls, 1);			//!!
	WriteMacInt16(vcb + vcbNmRtDirs, 1);		//!!
	WriteMacInt16(vcb + vcbNmAlBlks, 0xffff);	//!!
	WriteMacInt32(vcb + vcbAlBlkSiz, AL_BLK_SIZE);
	WriteMacInt32(vcb + vcbClpSiz, CLUMP_SIZE);
	WriteMacInt32(vcb + vcbNxtCNID, next_cnid);
	WriteMacInt16(vcb + vcbFreeBks, 0xffff);	//!!
	Host2Mac_memcpy(vcb + vcbVN, VOLUME_NAME, 28);
	WriteMacInt16(vcb + vcbFSID, MY_FSID);
	WriteMacInt32(vcb + vcbFilCnt, 1);			//!!
	WriteMacInt32(vcb + vcbDirCnt, 1);			//!!

	// Add VCB to VCB queue
	D(bug("  adding VCB to queue\n"));
	r.d[0] = drive_number;
	r.a[0] = fs_data + fsReturn;
	r.a[1] = vcb;
	Execute68k(fs_data + fsAddNewVCB, &r);
	int16 vRefNum = (int16)ReadMacInt16(fs_data + fsReturn);
	D(bug("  UTAddNewVCB() returned %d, vRefNum %d\n", r.d[0], vRefNum));
	if (r.d[0] & 0xffff)
		return (int16)r.d[0];

	// Post diskInsertEvent
	D(bug("  posting diskInsertEvent\n"));
	r.d[0] = drive_number;
	r.a[0] = 7;	// diskEvent
	Execute68kTrap(0xa02f, &r);		// PostEvent()

	// Return volume RefNum
	WriteMacInt16(pb + ioVRefNum, vRefNum);
	vol_vcb = vcb;					// its date follows the host from now on (0.1.52)
	set_drop_root();
	return noErr;
}

// Unmount volume
static int16 fs_unmount_vol(uint32 vcb)
{
	D(bug(" fs_unmount_vol(%08lx), vRefNum %d\n", vcb, ReadMacInt16(vcb + vcbVRefNum)));
	M68kRegisters r;

	// Remove and free VCB
	D(bug("  freeing VCB\n"));
	if (vcb == vol_vcb) {
		vol_vcb = 0;
		__atomic_store_n(&drop_root_ready, 0, __ATOMIC_RELEASE);
	}
	r.a[0] = vcb;
	Execute68k(fs_data + fsDisposeVCB, &r);
	D(bug("  UTDisposeVCB() returned %d\n", r.d[0]));
	return (int16)r.d[0];
}

// Room on the computer's disk where the shared folder is (r79: 1 GB in all and
// 1 GB free were said, whatever it had: the Finder refused a bigger copy, and
// a full disk was found out in the middle of one). Asked once a second at most
static void host_room(uint64 &total, uint64 &avail)
{
	static uint64 all = 0, room = 0;
	static time_t asked = 0;
	const time_t now = time(NULL);
	if (now != asked) {
		asked = now;
#ifdef WIN32
		ULARGE_INTEGER a, t;
		const bool known = GetDiskFreeSpaceExA(RootPath, &a, &t, NULL) && t.QuadPart;
		all = known ? t.QuadPart : 0;
		room = known ? a.QuadPart : 0;
#else
		struct statvfs sv;
		const bool known = statvfs(RootPath, &sv) == 0 && sv.f_blocks;
		all = known ? (uint64)sv.f_blocks * sv.f_frsize : 0;
		room = known ? (uint64)sv.f_bavail * sv.f_frsize : 0;
#endif
		if (!known)						// a network folder may not say: as before
			all = room = (uint64)0xffff * AL_BLK_SIZE;
	}
	total = all;
	avail = room;
}

// Get information about a volume (HVolumeParam)
static int16 fs_get_vol_info(uint32 pb, bool hfs, uint32 vcb)
{
//	D(bug(" fs_get_vol_info(%08lx)\n", pb));
	uint64 total, avail;				// 16-bit counts here: 1 GB at most
	host_room(total, avail);
	if (vcb)
		WriteMacInt16(pb + ioVRefNum, ReadMacInt16(vcb + vcbVRefNum));

	// Fill in struct
	if (ReadMacInt32(pb + ioNamePtr))
		pstrcpy((char *)Mac2HostAddr(ReadMacInt32(pb + ioNamePtr)), VOLUME_NAME);
	WriteMacInt32(pb + ioVCrDate, creation_date(RootPath, root_stat));
	WriteMacInt32(pb + ioVLsMod, vol_mod_date ? vol_mod_date : TimeToMacTime(root_stat.st_mtime));
	WriteMacInt16(pb + ioVAtrb, 0);
	WriteMacInt16(pb + ioVNmFls, 1);			//!!
	WriteMacInt16(pb + ioVBitMap, 0);
	WriteMacInt16(pb + ioAllocPtr, 0);
	WriteMacInt16(pb + ioVNmAlBlks, std::min(total / AL_BLK_SIZE, (uint64)0xffff));
	WriteMacInt32(pb + ioVAlBlkSiz, AL_BLK_SIZE);
	WriteMacInt32(pb + ioVClpSiz, CLUMP_SIZE);
	WriteMacInt16(pb + ioAlBlSt, 0);
	WriteMacInt32(pb + ioVNxtCNID, next_cnid);
	WriteMacInt16(pb + ioVFrBlk, std::min(avail / AL_BLK_SIZE, (uint64)0xffff));
	if (hfs) {
		WriteMacInt16(pb + ioVSigWord, 0x4244);
		WriteMacInt16(pb + ioVDrvInfo, drive_number);
		WriteMacInt16(pb + ioVDRefNum, ReadMacInt16(fs_data + fsDrvStatus + dsQRefNum));
		WriteMacInt16(pb + ioVFSID, MY_FSID);
		WriteMacInt32(pb + ioVBkUp, 0);
		WriteMacInt16(pb + ioVSeqNum, 0);
		WriteMacInt32(pb + ioVWrCnt, 0);
		WriteMacInt32(pb + ioVFilCnt, 1);			//!!
		WriteMacInt32(pb + ioVDirCnt, 1);			//!!
		Mac_memset(pb + ioVFndrInfo, 0, 32);
	}
	return noErr;
}

// The same with the sizes in 64 bits (XVolumeParam), what Mac OS 8.1 and later
// ask first (r79: not answered before)
static int16 fs_get_xvol_info(uint32 pb, uint32 vcb)
{
	uint64 total, avail;
	fs_get_vol_info(pb, true, vcb);
	host_room(total, avail);
	WriteMacInt32(pb + ioXVersion, 0);
	WriteMacInt32(pb + ioVTotalBytes, total >> 32);
	WriteMacInt32(pb + ioVTotalBytes + 4, (uint32)total);
	WriteMacInt32(pb + ioVFreeBytes, avail >> 32);
	WriteMacInt32(pb + ioVFreeBytes + 4, (uint32)avail);
	return noErr;
}

// Change volume information (HVolumeParam)
static int16 fs_set_vol_info(uint32 pb)
{
	D(bug(" fs_set_vol_info(%08lx)\n", pb));

	//!! times
	return noErr;
}

// Get volume parameter block
static int16 fs_get_vol_parms(uint32 pb)
{
//	D(bug(" fs_get_vol_parms(%08lx)\n", pb));

	// Return parameter block
	uint32 actual = ReadMacInt32(pb + ioReqCount);
	if (actual > SIZEOF_GetVolParmsInfoBuffer)
		actual = SIZEOF_GetVolParmsInfoBuffer;
	WriteMacInt32(pb + ioActCount, actual);
	uint32 p = ReadMacInt32(pb + ioBuffer);
	if (p == 0 && actual > 0)
		return paramErr;
	if (actual >= 2) WriteMacInt16(p + vMVersion, 2);
	if (actual >= 6) WriteMacInt32(p + vMAttrib, kNoMiniFndr | kNoVNEdit | kNoLclSync | kTrshOffLine | kNoSwitchTo | kNoBootBlks | kNoSysDir | kHasExtFSVol);
	if (actual >= 10) WriteMacInt32(p + vMLocalHand, 0);
	if (actual >= 14) WriteMacInt32(p + vMServerAdr, 0);
	if (actual >= 18) WriteMacInt32(p + vMVolumeGrade, 0);
	if (actual >= 20) WriteMacInt16(p + vMForeignPrivID, 0);
	return noErr;
}

// Get default volume (WDParam)
static int16 fs_get_vol(uint32 pb, bool hfs)
{
	D(bug(" fs_get_vol(%08lx)\n", pb));
	M68kRegisters r;

	// Non-HFS PBGetVol passes a 50-byte IOParam; use scratch WDParam so UTGetDefaultVol doesn't overflow ioWDDirID
	uint32 wdpb = hfs ? pb : (fs_data + fsReturn);
	if (!hfs) {
		Mac_memset(wdpb, 0, SIZEOF_WDParam);
		WriteMacInt32(wdpb + ioNamePtr, ReadMacInt32(pb + ioNamePtr));
	}

	D(bug("  getting default volume\n"));
	r.a[0] = wdpb;
	Execute68k(fs_data + fsGetDefaultVol, &r);
	D(bug("  UTGetDefaultVol() returned %d\n", r.d[0]));
	int16 err = (int16)r.d[0];
	if (!hfs && err == noErr)
		WriteMacInt16(pb + ioVRefNum, ReadMacInt16(wdpb + ioVRefNum));
	return err;
}

// Set default volume (WDParam)
static int16 fs_set_vol(uint32 pb, bool hfs, uint32 vcb)
{
	D(bug(" fs_set_vol(%08lx), vRefNum %d, name %.31s, dirID %d\n", pb, ReadMacInt16(pb + ioVRefNum), Mac2HostAddr(ReadMacInt32(pb + ioNamePtr) + 1), ReadMacInt32(pb + ioWDDirID)));
	M68kRegisters r;

	// Determine parameters
	uint32 dirID;
	int16 refNum;
	if (hfs) {

		// Find FSItem for given dir
		FSItem *fs_item;
		int16 result = get_item_and_path(pb, ReadMacInt32(pb + ioWDDirID), fs_item);
		if (result != noErr)
			return result;

		// Is it a directory?
		struct stat st;
		if (stat(full_path, &st))
			return dirNFErr;
		if (!S_ISDIR(st.st_mode))
			return dirNFErr;

		// Get dirID and refNum
		dirID = fs_item->id;
		refNum = ReadMacInt16(vcb + vcbVRefNum);

	} else {

		// Is the given vRefNum a working directory number?
		D(bug("  checking for WDRefNum\n"));
		r.d[0] = ReadMacInt16(pb + ioVRefNum);
		Execute68k(fs_data + fsCheckWDRefNum, &r);
		D(bug("  UTCheckWDRefNum() returned %d\n", r.d[0]));
		if (r.d[0] & 0xffff) {
			// Volume refNum
			dirID = ROOT_ID;
			refNum = ReadMacInt16(vcb + vcbVRefNum);
		} else {
			// WD refNum
			dirID = 0;
			refNum = ReadMacInt16(pb + ioVRefNum);
		}
	}

	// Setting default volume
	D(bug("  setting default volume\n"));
	r.d[0] = 0;
	r.d[1] = dirID;
	r.d[2] = refNum;
	Execute68k(fs_data + fsSetDefaultVol, &r);
	D(bug("  UTSetDefaultVol() returned %d\n", r.d[0]));
	return (int16)r.d[0];
}

// Query file attributes (HFileParam)
static int16 fs_get_file_info(uint32 pb, uint32 dirID)
{
	D(bug(" fs_get_file_info(%08lx), vRefNum %d, name %.31s, idx %d, dirID %d\n", pb, ReadMacInt16(pb + ioVRefNum), Mac2HostAddr(ReadMacInt32(pb + ioNamePtr) + 1), ReadMacInt16(pb + ioFDirIndex), dirID));

	FSItem *fs_item;
	int16 dir_index = ReadMacInt16(pb + ioFDirIndex);
	if (dir_index <= 0) {		// Query item specified by ioDirID and ioNamePtr

		// Find FSItem for given file
		int16 result = get_item_and_path(pb, dirID, fs_item);
		if (result != noErr)
			return looked_for(result);

	} else {					// Query file in directory specified by ioDirID by index (folders do not count)

		// Find FSItem for parent directory
		int16 result;
		uint32 current_dir;
		if ((result = get_current_dir(pb, dirID, current_dir, true)) != noErr)
			return result;
		FSItem *p = find_fsitem_by_id(current_dir);
		if (p == NULL)
			return fnfErr;
		get_path_for_fsitem(p);

		// Look for nth item in directory (the top also shows the Finder's items
		// kept in .macos, 0.1.56), then its path
		if (dir_index == 1)
			watch_listed_dir(full_path);	// Mac OS lists it: a window may show it
		char ename[MAX_PATH_LENGTH];
		int16 found = nth_mac_entry(full_path, p->id == ROOT_ID, dir_index, true, ename, sizeof(ename));
		if (found != noErr)
			return found;

		// Get FSItem for queried item
		fs_item = find_fsitem(ename, p);
		get_path_for_fsitem(fs_item);
	}

	// Get stats
	struct stat st;
	if (stat(full_path, &st) < 0)
		return errno == ENOENT || errno == ENOTDIR ? item_not_found(fs_item) : errno2oserr();
	if (S_ISDIR(st.st_mode))
		return fnfErr;

	// Fill in struct from fs_item and stats
	if (dir_index > 0 && ReadMacInt32(pb + ioNamePtr))
		cstr2pstr((char *)Mac2HostAddr(ReadMacInt32(pb + ioNamePtr)), fs_item->guest_name);
	int16 open_ref;
	WriteMacInt8(pb + ioFlAttrib, open_attrib(fs_item->id, open_ref) | (is_locked(full_path, st) ? faLocked : 0));
	WriteMacInt16(pb + ioFRefNum, open_ref);
	WriteMacInt32(pb + ioDirID, fs_item->id);

	WriteMacInt32(pb + ioFlCrDat, creation_date(full_path, st));
	WriteMacInt32(pb + ioFlMdDat, TimeToMacTime(st.st_mtime));

	get_finfo(full_path, pb + ioFlFndrInfo, 0, false);

	WriteMacInt16(pb + ioFlStBlk, 0);
	WriteMacInt32(pb + ioFlLgLen, mac_size(st.st_size));
	WriteMacInt32(pb + ioFlPyLen, mac_phys_size(st.st_size));
	WriteMacInt16(pb + ioFlRStBlk, 0);
	uint32 rf_size = get_rfork_size(full_path);
	WriteMacInt32(pb + ioFlRLgLen, mac_size(rf_size));
	WriteMacInt32(pb + ioFlRPyLen, mac_phys_size(rf_size));
	return noErr;
}

// Set file attributes (HFileParam)
static int16 fs_set_file_info(uint32 pb, uint32 dirID)
{
	D(bug(" fs_set_file_info(%08lx), vRefNum %d, name %.31s, idx %d, dirID %d\n", pb, ReadMacInt16(pb + ioVRefNum), Mac2HostAddr(ReadMacInt32(pb + ioNamePtr) + 1), ReadMacInt16(pb + ioFDirIndex), dirID));

	// Find FSItem for given file/dir
	FSItem *fs_item;
	int16 result = get_item_and_path(pb, dirID, fs_item);
	if (result != noErr)
		return looked_for(result);

	// Get stats
	struct stat st;
	if (stat(full_path, &st) < 0)
		return errno == ENOENT || errno == ENOTDIR ? item_not_found(fs_item) : errno2oserr();
	if (S_ISDIR(st.st_mode))
		return fnfErr;

	// Set Finder info
	set_finfo(full_path, pb + ioFlFndrInfo, 0, false);

	//!! times
	return noErr;
}

// Query file/directory attributes
static int16 fs_get_cat_info(uint32 pb)
{
	D(bug(" fs_get_cat_info(%08lx), vRefNum %d, name %.31s, idx %d, dirID %d\n", pb, ReadMacInt16(pb + ioVRefNum), Mac2HostAddr(ReadMacInt32(pb + ioNamePtr) + 1), ReadMacInt16(pb + ioFDirIndex), ReadMacInt32(pb + ioDirID)));

	FSItem *fs_item;
	int16 dir_index = ReadMacInt16(pb + ioFDirIndex);
	if (dir_index < 0) {			// Query directory specified by ioDirID

		// Find FSItem for directory. 0: the one ioVRefNum stands for (volume,
		// working directory, default), as Mac OS's HFS (r80: -43 before, and
		// Distiller, climbing up the path of its file, never came back)
		uint32 dir = ReadMacInt32(pb + ioDrDirID);
		if (dir == 0) {
			int16 result = get_current_dir(pb, 0, dir, true);
			if (result != noErr)
				return result;
		}
		fs_item = find_fsitem_by_id(dir);
		if (fs_item == NULL)
			return fnfErr;
		get_path_for_fsitem(fs_item);

	} else if (dir_index == 0) {	// Query item specified by ioDirID and ioNamePtr

		// Find FSItem for given file/dir
		int16 result = get_item_and_path(pb, ReadMacInt32(pb + ioDirID), fs_item);
		if (result != noErr)
			return looked_for(result);

	} else {							// Query item in directory specified by ioDirID by index

		// Find FSItem for parent directory
		int16 result;
		uint32 current_dir;
		if ((result = get_current_dir(pb, ReadMacInt32(pb + ioDirID), current_dir, true)) != noErr)
			return result;
		FSItem *p = find_fsitem_by_id(current_dir);
		if (p == NULL)
			return fnfErr;
		get_path_for_fsitem(p);

		// Look for nth item in directory (the top also shows the Finder's items
		// kept in .macos, 0.1.56), then its path
		if (dir_index == 1)
			watch_listed_dir(full_path);	// Mac OS lists it: a window may show it
		char ename[MAX_PATH_LENGTH];
		int16 found = nth_mac_entry(full_path, p->id == ROOT_ID, dir_index, false, ename, sizeof(ename));
		if (found != noErr)
			return found;

		// Get FSItem for queried item
		fs_item = find_fsitem(ename, p);
		get_path_for_fsitem(fs_item);
	}
	D(bug("  path %s\n", full_path));

	// Get stats
	struct stat st;
	if (stat(full_path, &st) < 0) {
		if (errno != ENOENT && errno != ENOTDIR)
			return errno2oserr();
		const int16 err = item_not_found(fs_item);
		return dir_index < 0 ? (int16)fnfErr : err;
	}
	if (dir_index < 0 && !S_ISDIR(st.st_mode))
		return fnfErr;

	// Fill in struct from fs_item and stats
	if (dir_index != 0 && ReadMacInt32(pb + ioNamePtr))
		cstr2pstr((char *)Mac2HostAddr(ReadMacInt32(pb + ioNamePtr)), fs_item->guest_name);
	int16 open_ref;
	WriteMacInt8(pb + ioFlAttrib, open_attrib(fs_item->id, open_ref) | (S_ISDIR(st.st_mode) ? faIsDir : 0)
	             | (is_locked(full_path, st) ? faLocked : 0));
	WriteMacInt16(pb + ioFRefNum, open_ref);
	WriteMacInt8(pb + ioACUser, 0);
	WriteMacInt32(pb + ioDirID, fs_item->id);
	WriteMacInt32(pb + ioFlParID, fs_item->parent_id);
	WriteMacInt32(pb + ioFlCrDat, creation_date(full_path, st));
	time_t mtime = st.st_mtime;
	if (fs_item->id == ROOT_ID) {
		// the top's listing includes .macos: a change there counts too (0.1.56)
		char mdir[MAX_PATH_LENGTH];
		struct stat mst;
		top_path(mdir, EXTFS_MACOS_DIR);
		if (stat(mdir, &mst) == 0 && mst.st_mtime > mtime)
			mtime = mst.st_mtime;
	}
	WriteMacInt32(pb + ioFlMdDat, TimeToMacTime(mtime));
	WriteMacInt32(pb + ioFlBkDat, 0);

	get_finfo(full_path, pb + ioFlFndrInfo, pb + ioFlXFndrInfo, S_ISDIR(st.st_mode));

	if (S_ISDIR(st.st_mode)) {

		// Number of items in the folder: counted again when its date is another
		// one, or too fresh to tell two changes apart (r77: an item added in the
		// same second as the one before was not counted)
		if (fs_item->cache_dircount < 0 || mtime != fs_item->mtime || time(NULL) - mtime < 3) {
			int count = 0;
			for_each_mac_entry(full_path, fs_item->id == ROOT_ID, [&](const char *) { count++; return true; });
			fs_item->cache_dircount = count;
			fs_item->mtime = mtime;
		}
		WriteMacInt16(pb + ioDrNmFls, std::min(fs_item->cache_dircount, 0x7fff));
	} else {
		WriteMacInt16(pb + ioFlStBlk, 0);
		WriteMacInt32(pb + ioFlLgLen, mac_size(st.st_size));
		WriteMacInt32(pb + ioFlPyLen, mac_phys_size(st.st_size));
		WriteMacInt16(pb + ioFlRStBlk, 0);
		uint32 rf_size = get_rfork_size(full_path);
		WriteMacInt32(pb + ioFlRLgLen, mac_size(rf_size));
		WriteMacInt32(pb + ioFlRPyLen, mac_phys_size(rf_size));
		WriteMacInt32(pb + ioFlClpSiz, 0);
	}
	return noErr;
}

// Set file/directory attributes
static int16 fs_set_cat_info(uint32 pb)
{
	D(bug(" fs_set_cat_info(%08lx), vRefNum %d, name %.31s, idx %d, dirID %d\n", pb, ReadMacInt16(pb + ioVRefNum), Mac2HostAddr(ReadMacInt32(pb + ioNamePtr) + 1), ReadMacInt16(pb + ioFDirIndex), ReadMacInt32(pb + ioDirID)));

	// Find FSItem for given file/dir
	FSItem *fs_item;
	int16 result = get_item_and_path(pb, ReadMacInt32(pb + ioDirID), fs_item);
	if (result != noErr)
		return looked_for(result);

	// Get stats
	struct stat st;
	if (stat(full_path, &st) < 0)
		return errno == ENOENT || errno == ENOTDIR ? item_not_found(fs_item) : errno2oserr();

	// Set Finder info
	set_finfo(full_path, pb + ioFlFndrInfo, pb + ioFlXFndrInfo, S_ISDIR(st.st_mode));

	//!! times
	return noErr;
}

static int16 fs_make_fsspec(uint32 pb, uint32 dirID, uint32 vcb)
{
	uint32 spec = ReadMacInt32(pb + ioMisc);
	if (spec == 0)
		return paramErr;
	Mac_memset(spec, 0, SIZEOF_FSSpec);

	uint32 name_ptr = ReadMacInt32(pb + ioNamePtr);
	uint8 plen = name_ptr ? ReadMacInt8(name_ptr) : 0;
	bool dir_target = (plen == 0 || ReadMacInt8(name_ptr + plen) == ':');

	FSItem *fs_item = NULL;
	int16 result = get_item_and_path(pb, dirID, fs_item);
	if (result != noErr)
		return result;
	if (fs_item == NULL || fs_item->id < ROOT_ID || (fs_item->parent_id == ROOT_PARENT_ID && fs_item->id != ROOT_ID)) {
		retire_fsitem(fs_item);
		return dirNFErr;
	}

	int16 vol_ref_num = vcb ? (int16)ReadMacInt16(vcb + vcbVRefNum) : 0;
	struct stat st;
	if (stat(full_path, &st) == 0) {
		if (dir_target && !S_ISDIR(st.st_mode))
			return dirNFErr;
		WriteMacInt16(spec + fsSpecVRefNum, vol_ref_num);
		WriteMacInt32(spec + fsSpecParID, fs_item->parent_id);
		cstr2pstr((char *)Mac2HostAddr(spec + fsSpecName), fs_item->guest_name);
		return noErr;
	}
	if (errno != ENOENT && errno != ENOTDIR)
		return errno2oserr();

	FSItem *parent_item = fs_item->parent;
	char leaf[32];
	strcpy(leaf, fs_item->guest_name);
	retire_fsitem(fs_item);
	for (bool check_leaf_parent = !dir_target; parent_item != NULL && parent_item->id >= ROOT_ID; check_leaf_parent = false) {
		get_path_for_fsitem(parent_item);
		if (stat(full_path, &st) == 0) {
			if (check_leaf_parent && S_ISDIR(st.st_mode)) {
				WriteMacInt16(spec + fsSpecVRefNum, vol_ref_num);
				WriteMacInt32(spec + fsSpecParID, parent_item->id);
				cstr2pstr((char *)Mac2HostAddr(spec + fsSpecName), leaf);
				return fnfErr;
			}
			break;
		}
		if (parent_item->id <= ROOT_ID || (errno != ENOENT && errno != ENOTDIR))
			break;
		FSItem *anc = parent_item->parent;
		retire_fsitem(parent_item);
		parent_item = anc;
	}
	return dirNFErr;
}

// Open file
static int16 fs_open(uint32 pb, uint32 dirID, uint32 vcb, bool resource_fork)
{
	const int perm = ReadMacInt8(pb + ioPermssn);
	D(bug(" fs_open(%08lx), %s, vRefNum %d, name %.31s, dirID %d, perm %d\n", pb, resource_fork ? "rsrc" : "data", ReadMacInt16(pb + ioVRefNum), Mac2HostAddr(ReadMacInt32(pb + ioNamePtr) + 1), dirID, perm));
	M68kRegisters r;

	// Find FSItem for given file
	FSItem *fs_item;
	int16 result = get_item_and_path(pb, dirID, fs_item);
	if (result != noErr)
		return looked_for(result);
	struct stat st;
	if (stat(full_path, &st) < 0)
		return errno == ENOENT || errno == ENOTDIR ? item_not_found(fs_item) : errno2oserr();
	if (!S_ISREG(st.st_mode))
		return fnfErr;			// a folder
	if (!resource_fork && (uint64)st.st_size > 0x7fffffff)
		return fileBoundsErr;	// (r77) more than Mac OS 9's calls can count: a copy ended early, without a word

	// The permission asked for (fsWrPerm: HFS lets it read too)
	const bool write_ok = !is_locked(full_path, st);
	int flag = O_RDWR;
	if (perm == fsRdPerm || (perm == fsCurPerm && !write_ok))
		flag = O_RDONLY;
	else if (!write_ok)
		return permErr;
	if (flag != O_RDONLY)
		for (const OpenFork &o : open_forks)
			if (o.id == fs_item->id && o.rsrc == resource_fork && o.writes && !(o.shared && perm == fsRdWrShPerm)) {
				WriteMacInt16(pb + ioRefNum, o.ref);
				return opWrErr;
			}

	// Open the file
	int fd;
	off_t size = 0;
	if (resource_fork) {
		fd = open_rfork(full_path, flag);
		if (fd < 0 && flag != O_RDONLY) {
			// (r77) No place for what would be written: a folder that is not
			// writable, a full disk. It was "written" and lost, without an error
			if (perm != fsCurPerm)
				return errno2oserr();
			flag = O_RDONLY;
			fd = open_rfork(full_path, flag);
		}
		if (fd < 0 && (errno == EMFILE || errno == ENFILE))
			return tmfoErr;		// not "no resource fork"
	} else {
		fd = open(full_path, flag);
		if (fd < 0)
			return errno2oserr();
	}
	if (fd >= 0 && !extfs_fsize(fd, size)) {
		result = errno2oserr();
		close_rfork(full_path, fd);
		return result;
	}

	// File open, allocate FCB
	D(bug("  allocating FCB\n"));
	r.a[0] = pb + ioRefNum;
	r.a[1] = fs_data + fsReturn;
	Execute68k(fs_data + fsAllocateFCB, &r);
	uint32 fcb = ReadMacInt32(fs_data + fsReturn);
	D(bug("  UTAllocateFCB() returned %d, fRefNum %d, fcb %08lx\n", r.d[0], ReadMacInt16(pb + ioRefNum), fcb));
	if (r.d[0] & 0xffff) {
		close_rfork(full_path, fd);
		return (int16)r.d[0];
	}

	// Initialize FCB, fd is stored in fcbCatPos
	WriteMacInt32(fcb + fcbFlNm, fs_item->id);
	WriteMacInt8(fcb + fcbFlags, (flag != O_RDONLY ? fcbWriteMask : 0) | (resource_fork ? fcbResourceMask : 0)
	             | (perm == fsRdWrShPerm ? fcbSharedWriteMask : 0) | (write_ok ? 0 : fcbFileLockedMask));
	WriteMacInt32(fcb + fcbEOF, mac_size(size));
	WriteMacInt32(fcb + fcbPLen, mac_phys_size(size));
	WriteMacInt32(fcb + fcbCrPs, 0);
	WriteMacInt32(fcb + fcbVPtr, vcb);
	WriteMacInt32(fcb + fcbClmpSize, CLUMP_SIZE);

	get_finfo(full_path, fs_data + fsPB, 0, false);
	WriteMacInt32(fcb + fcbFType, ReadMacInt32(fs_data + fsPB + fdType));

	WriteMacInt32(fcb + fcbCatPos, fd);
	WriteMacInt32(fcb + fcbDirID, fs_item->parent_id);
	cstr2pstr((char *)Mac2HostAddr(fcb + fcbCName), fs_item->guest_name);
	const OpenFork o = { fs_item->id, (int16)ReadMacInt16(pb + ioRefNum), resource_fork, flag != O_RDONLY, perm == fsRdWrShPerm };
	open_forks.push_back(o);
	return noErr;
}

// Close file
static int16 fs_close(uint32 pb)
{
	D(bug(" fs_close(%08lx), refNum %d\n", pb, ReadMacInt16(pb + ioRefNum)));
	M68kRegisters r;

	// Find FCB and fd for file
	uint32 fcb = find_fcb(ReadMacInt16(pb + ioRefNum));
	if (fcb == 0)
		return rfNumErr;
	if (ReadMacInt32(fcb + fcbFlNm) == 0)
		return fnOpnErr;
	int fd = ReadMacInt32(fcb + fcbCatPos);

	// Close file (r77: what the host could not write until now is said, and
	// the fork of a file deleted on the host side is closed too)
	int16 err = noErr;
	if (ReadMacInt8(fcb + fcbFlags) & fcbResourceMask) {
		FSItem *item = find_fsitem_by_id(ReadMacInt32(fcb + fcbFlNm));
		if (item)
			get_path_for_fsitem(item);
		else
			strcpy(full_path, EXTFS_NOWHERE);
		close_rfork(full_path, fd);
	} else if (close(fd) < 0 && errno != EINTR)
		err = errno2oserr();
	WriteMacInt32(fcb + fcbCatPos, (uint32)-1);
	const int16 ref = ReadMacInt16(pb + ioRefNum);
	for (size_t i = 0; i < open_forks.size(); i++)
		if (open_forks[i].ref == ref) {
			open_forks.erase(open_forks.begin() + i);
			break;
		}

	// Release FCB
	D(bug("  releasing FCB\n"));
	r.d[0] = ReadMacInt16(pb + ioRefNum);
	Execute68k(fs_data + fsReleaseFCB, &r);
	D(bug("  UTReleaseFCB() returned %d\n", r.d[0]));
	return err != noErr ? err : (int16)r.d[0];
}

// Query information about FCB (FCBPBRec)
static int16 fs_get_fcb_info(uint32 pb, uint32 vcb)
{
	D(bug(" fs_get_fcb_info(%08lx), vRefNum %d, refNum %d, idx %d\n", pb, ReadMacInt16(pb + ioVRefNum), ReadMacInt16(pb + ioRefNum), ReadMacInt16(pb + ioFCBIndx)));
	M68kRegisters r;

	uint32 fcb = 0;
	if (ReadMacInt16(pb + ioFCBIndx) == 0) {	// Get information about single file

		// Find FCB for file
		fcb = find_fcb(ReadMacInt16(pb + ioRefNum));

	} else {					// Get information about file specified by index

		// Find FCB by index
		WriteMacInt16(pb + ioRefNum, 0);
		for (int i=0; i<(int)ReadMacInt16(pb + ioFCBIndx); i++) {
			D(bug("  indexing FCBs\n"));
			r.a[0] = vcb;
			r.a[1] = pb + ioRefNum;
			r.a[2] = fs_data + fsReturn;
			Execute68k(fs_data + fsIndexFCB, &r);
			fcb = ReadMacInt32(fs_data + fsReturn);
			D(bug("  UTIndexFCB() returned %d, fcb %p\n", r.d[0], fcb));
			if (r.d[0] & 0xffff)
				return (int16)r.d[0];
		}
	}
	if (fcb == 0)
		return rfNumErr;

	// Copy information from FCB
	if (ReadMacInt32(pb + ioNamePtr))
		pstrcpy((char *)Mac2HostAddr(ReadMacInt32(pb + ioNamePtr)), (char *)Mac2HostAddr(fcb + fcbCName));
	WriteMacInt32(pb + ioFCBFlNm, ReadMacInt32(fcb + fcbFlNm));
	WriteMacInt8(pb + ioFCBFlags, ReadMacInt8(fcb + fcbFlags));
	WriteMacInt16(pb + ioFCBStBlk, ReadMacInt16(fcb + fcbSBlk));
	WriteMacInt32(pb + ioFCBEOF, ReadMacInt32(fcb + fcbEOF));
	WriteMacInt32(pb + ioFCBPLen, ReadMacInt32(fcb + fcbPLen));
	WriteMacInt32(pb + ioFCBCrPs, ReadMacInt32(fcb + fcbCrPs));
	WriteMacInt16(pb + ioFCBVRefNum, ReadMacInt16(ReadMacInt32(fcb + fcbVPtr) + vcbVRefNum));
	WriteMacInt32(pb + ioFCBClpSiz, ReadMacInt32(fcb + fcbClmpSize));
	WriteMacInt32(pb + ioFCBParID, ReadMacInt32(fcb + fcbDirID));
	return noErr;
}

// Obtain logical size of an open file
static int16 fs_get_eof(uint32 pb)
{
	D(bug(" fs_get_eof(%08lx), refNum %d\n", pb, ReadMacInt16(pb + ioRefNum)));
	M68kRegisters r;

	// Find FCB and fd for file
	uint32 fcb = find_fcb(ReadMacInt16(pb + ioRefNum));
	if (fcb == 0)
		return rfNumErr;
	if (ReadMacInt32(fcb + fcbFlNm) == 0)
		return fnOpnErr;
	int fd = ReadMacInt32(fcb + fcbCatPos);
	if (fd < 0) {
		if (ReadMacInt8(fcb + fcbFlags) & fcbResourceMask) {	// "pseudo" resource fork
			WriteMacInt32(pb + ioMisc, 0);
			return noErr;
		} else
			return fnOpnErr;
	}

	// Get file size
	off_t size;
	if (!extfs_fsize(fd, size))
		return errno2oserr();

	// Adjust FCBs
	WriteMacInt32(fcb + fcbEOF, mac_size(size));
	WriteMacInt32(fcb + fcbPLen, mac_phys_size(size));
	WriteMacInt32(pb + ioMisc, mac_size(size));
	D(bug("  adjusting FCBs\n"));
	r.d[0] = ReadMacInt16(pb + ioRefNum);
	Execute68k(fs_data + fsAdjustEOF, &r);
	D(bug("  UTAdjustEOF() returned %d\n", r.d[0]));
	return noErr;
}

// Truncate file
static int16 fs_set_eof(uint32 pb)
{
	D(bug(" fs_set_eof(%08lx), refNum %d, size %d\n", pb, ReadMacInt16(pb + ioRefNum), ReadMacInt32(pb + ioMisc)));
	M68kRegisters r;

	// Find FCB and fd for file
	uint32 fcb = find_fcb(ReadMacInt16(pb + ioRefNum));
	if (fcb == 0)
		return rfNumErr;
	if (ReadMacInt32(fcb + fcbFlNm) == 0)
		return fnOpnErr;
	if (!(ReadMacInt8(fcb + fcbFlags) & fcbWriteMask))
		return wrPermErr;
	int fd = ReadMacInt32(fcb + fcbCatPos);
	if (fd < 0)
		return fnOpnErr;

	// Truncate file
	uint32 size = ReadMacInt32(pb + ioMisc);
	if (size > 0x7fffffff)
		return dskFulErr;		// as HFS answers
	if (extfs_ftruncate(fd, size) < 0)
		return errno2oserr();
	if (extfs_lseek(fd, 0, SEEK_CUR) > (off_t)size) {	// the mark stays inside the file (r77)
		extfs_lseek(fd, size, SEEK_SET);
		WriteMacInt32(fcb + fcbCrPs, size);
	}

	// Adjust FCBs
	WriteMacInt32(fcb + fcbEOF, size);
	WriteMacInt32(fcb + fcbPLen, mac_phys_size(size));
	D(bug("  adjusting FCBs\n"));
	r.d[0] = ReadMacInt16(pb + ioRefNum);
	Execute68k(fs_data + fsAdjustEOF, &r);
	D(bug("  UTAdjustEOF() returned %d\n", r.d[0]));
	return noErr;
}

// Query current file position
static int16 fs_get_fpos(uint32 pb)
{
	D(bug(" fs_get_fpos(%08lx), refNum %d\n", pb, ReadMacInt16(pb + ioRefNum)));

	WriteMacInt32(pb + ioReqCount, 0);
	WriteMacInt32(pb + ioActCount, 0);
	WriteMacInt16(pb + ioPosMode, 0);

	// Find FCB and fd for file
	uint32 fcb = find_fcb(ReadMacInt16(pb + ioRefNum));
	if (fcb == 0)
		return rfNumErr;
	if (ReadMacInt32(fcb + fcbFlNm) == 0)
		return fnOpnErr;
	int fd = ReadMacInt32(fcb + fcbCatPos);
	if (fd < 0) {
		if (ReadMacInt8(fcb + fcbFlags) & fcbResourceMask) {	// "pseudo" resource fork
			WriteMacInt32(pb + ioPosOffset, 0);
			return noErr;
		} else
			return fnOpnErr;
	}

	// Get file position
	uint32 pos = (uint32) extfs_lseek(fd, 0, SEEK_CUR);
	WriteMacInt32(fcb + fcbCrPs, pos);
	WriteMacInt32(pb + ioPosOffset, pos);
	return noErr;
}

// Where a read, a write or SetFPos goes: from the start, the end or the mark.
// Before the start: posErr, nothing moves
static int16 fork_target(int fd, uint32 pb, off_t &target, off_t &eof)
{
	const int32 offset = ReadMacInt32(pb + ioPosOffset);
	if (!extfs_fsize(fd, eof))
		return errno2oserr();
	switch (ReadMacInt16(pb + ioPosMode) & 3) {
		case fsFromStart:
			target = offset;
			break;
		case fsFromLEOF:
			target = eof + offset;
			break;
		case fsFromMark:
			target = extfs_lseek(fd, 0, SEEK_CUR) + offset;
			break;
		default:					// fsAtMark
			target = extfs_lseek(fd, 0, SEEK_CUR);
			break;
	}
	return target < 0 ? posErr : noErr;
}

// Set current file position
static int16 fs_set_fpos(uint32 pb)
{
	D(bug(" fs_set_fpos(%08lx), refNum %d, posMode %d, offset %d\n", pb, ReadMacInt16(pb + ioRefNum), ReadMacInt16(pb + ioPosMode), ReadMacInt32(pb + ioPosOffset)));

	// Find FCB and fd for file
	uint32 fcb = find_fcb(ReadMacInt16(pb + ioRefNum));
	if (fcb == 0)
		return rfNumErr;
	if (ReadMacInt32(fcb + fcbFlNm) == 0)
		return fnOpnErr;
	int fd = ReadMacInt32(fcb + fcbCatPos);
	if (fd < 0) {
		if (ReadMacInt8(fcb + fcbFlags) & fcbResourceMask) {	// "pseudo" resource fork
			WriteMacInt32(pb + ioPosOffset, 0);
			return noErr;
		} else
			return fnOpnErr;
	}

	// Set file position: at most the end of the file (r77, as HFS)
	off_t target, eof;
	int16 err = fork_target(fd, pb, target, eof);
	if (err != noErr)
		return err;
	if (target > eof) {
		target = eof;
		err = eofErr;
	}
	if (extfs_lseek(fd, target, SEEK_SET) < 0)
		return errno2oserr();
	WriteMacInt32(fcb + fcbCrPs, target);
	WriteMacInt32(pb + ioPosOffset, target);
	return err;
}

// Read from file
// Bytes moved through the host folder (ShapeShiftShaver's profiler: MB/s)
uint64 extfs_bytes_read = 0, extfs_bytes_written = 0;

static int16 fs_read(uint32 pb)
{
	D(bug(" fs_read(%08lx), refNum %d, buffer %p, count %d, posMode %d, posOffset %d\n", pb, ReadMacInt16(pb + ioRefNum), ReadMacInt32(pb + ioBuffer), ReadMacInt32(pb + ioReqCount), ReadMacInt16(pb + ioPosMode), ReadMacInt32(pb + ioPosOffset)));

	// Check parameters
	if ((int32)ReadMacInt32(pb + ioReqCount) < 0)
		return paramErr;

	// Find FCB and fd for file
	uint32 fcb = find_fcb(ReadMacInt16(pb + ioRefNum));
	if (fcb == 0)
		return rfNumErr;
	if (ReadMacInt32(fcb + fcbFlNm) == 0)
		return fnOpnErr;
	int fd = ReadMacInt32(fcb + fcbCatPos);
	if (fd < 0) {
		if (ReadMacInt8(fcb + fcbFlags) & fcbResourceMask) {	// "pseudo" resource fork
			WriteMacInt32(pb + ioActCount, 0);
			return eofErr;
		} else
			return fnOpnErr;
	}

	// Seek
	WriteMacInt32(pb + ioActCount, 0);
	off_t pos, eof;
	int16 err = fork_target(fd, pb, pos, eof);
	if (err != noErr)
		return err;
	if (pos > eof) {				// the mark stays inside the file (r77, as HFS)
		pos = eof;
		err = eofErr;
	}
	if (extfs_lseek(fd, pos, SEEK_SET) < 0)
		return errno2oserr();

	// Read
	const uint32 want = ReadMacInt32(pb + ioReqCount);
	uint8 *buf = Mac2HostAddr(ReadMacInt32(pb + ioBuffer));
	uint32 actual = 0;
	while (err == noErr && actual < want) {
		const ssize_t n = extfs_read(fd, buf + actual, want - actual);
		if (n > 0)
			actual += n;
		else if (n == 0)
			err = eofErr;
		else if (errno != EINTR)
			err = errno2oserr();
	}
	extfs_bytes_read += actual;

	// Newline mode (r77): up to that character, which is the last one given
	const uint16 mode = ReadMacInt16(pb + ioPosMode);
	if (mode & 0x80)
		if (const void *nl = memchr(buf, mode >> 8, actual)) {
			actual = (const uint8 *)nl - buf + 1;
			err = noErr;
			extfs_lseek(fd, pos + actual, SEEK_SET);
		}
	D(bug("  actual %d\n", actual));
	WriteMacInt32(pb + ioActCount, actual);
	pos += actual;
	WriteMacInt32(fcb + fcbCrPs, pos);
	WriteMacInt32(pb + ioPosOffset, pos);
	return err;
}

// Write to file
static int16 fs_write(uint32 pb)
{
	D(bug(" fs_write(%08lx), refNum %d, buffer %p, count %d, posMode %d, posOffset %d\n", pb, ReadMacInt16(pb + ioRefNum), ReadMacInt32(pb + ioBuffer), ReadMacInt32(pb + ioReqCount), ReadMacInt16(pb + ioPosMode), ReadMacInt32(pb + ioPosOffset)));

	// Check parameters
	if ((int32)ReadMacInt32(pb + ioReqCount) < 0)
		return paramErr;

	// Find FCB and fd for file
	uint32 fcb = find_fcb(ReadMacInt16(pb + ioRefNum));
	if (fcb == 0)
		return rfNumErr;
	if (ReadMacInt32(fcb + fcbFlNm) == 0)
		return fnOpnErr;
	WriteMacInt32(pb + ioActCount, 0);
	if (!(ReadMacInt8(fcb + fcbFlags) & fcbWriteMask))
		return wrPermErr;
	int fd = ReadMacInt32(fcb + fcbCatPos);
	if (fd < 0)
		return fnOpnErr;

	// Seek
	off_t pos, eof;
	int16 err = fork_target(fd, pb, pos, eof);
	if (err != noErr)
		return err;
	if (extfs_lseek(fd, pos, SEEK_SET) < 0)
		return errno2oserr();

	// Write (r77: all of it, or the host's reason: a disk that filled up in
	// the middle gave the error of some earlier call)
	const uint32 want = ReadMacInt32(pb + ioReqCount);
	uint8 *buf = Mac2HostAddr(ReadMacInt32(pb + ioBuffer));
	uint32 actual = 0;
	while (err == noErr && actual < want) {
		const ssize_t n = extfs_write(fd, buf + actual, want - actual);
		if (n > 0)
			actual += n;
		else if (n == 0)
			err = dskFulErr;
		else if (errno != EINTR)
			err = errno2oserr();
	}
	extfs_bytes_written += actual;
	D(bug("  actual %d\n", actual));
	WriteMacInt32(pb + ioActCount, actual);
	pos += actual;
	WriteMacInt32(fcb + fcbCrPs, pos);
	WriteMacInt32(pb + ioPosOffset, pos);
	if (actual)
		WriteMacInt8(fcb + fcbFlags, ReadMacInt8(fcb + fcbFlags) | 0x80);	// changed
	if (pos > eof) {
		WriteMacInt32(fcb + fcbEOF, mac_size(pos));
		WriteMacInt32(fcb + fcbPLen, mac_phys_size(pos));
	}
	return err;
}

// Create file
static int16 fs_create(uint32 pb, uint32 dirID)
{
	D(bug(" fs_create(%08lx), vRefNum %d, name %.31s, dirID %d\n", pb, ReadMacInt16(pb + ioVRefNum), Mac2HostAddr(ReadMacInt32(pb + ioNamePtr) + 1), dirID));

	// Find FSItem for given file
	FSItem *fs_item;
	int16 result = get_item_and_path(pb, dirID, fs_item);
	if (result != noErr)
		return result;

	// Does the file already exist?
	if (access(full_path, F_OK) == 0)
		return dupFNErr;

	// Create file
	int fd = open(full_path, O_WRONLY | O_CREAT | O_EXCL, 0666);	// (r77: never on top of one)
	if (fd < 0)
		return errno == ENOENT ? (int16)dirNFErr : errno2oserr();	// (its folder is missing)
	else {
		close(fd);
		extfs_new_item(full_path);	// no "._" left by a file deleted on the host side
		return noErr;
	}
}

// Create directory
static int16 fs_dir_create(uint32 pb)
{
	D(bug(" fs_dir_create(%08lx), vRefNum %d, name %.31s, dirID %d\n", pb, ReadMacInt16(pb + ioVRefNum), Mac2HostAddr(ReadMacInt32(pb + ioNamePtr) + 1), ReadMacInt32(pb + ioDirID)));

	// Find FSItem for given directory
	FSItem *fs_item;
	int16 result = get_item_and_path(pb, ReadMacInt32(pb + ioDirID), fs_item);
	if (result != noErr)
		return result;

	// Does the directory already exist?
	if (access(full_path, F_OK) == 0)
		return dupFNErr;

	// Create directory
	if (mkdir(full_path, 0777) < 0)
		return errno == ENOENT ? (int16)dirNFErr : errno2oserr();
	else {
		extfs_new_item(full_path);
		WriteMacInt32(pb + ioDirID, fs_item->id);
		return noErr;
	}
}

// Delete file/directory
static int16 fs_delete(uint32 pb, uint32 dirID)
{
	D(bug(" fs_delete(%08lx), vRefNum %d, name %.31s, dirID %d\n", pb, ReadMacInt16(pb + ioVRefNum), Mac2HostAddr(ReadMacInt32(pb + ioNamePtr) + 1), dirID));

	// Find FSItem for given file/dir
	FSItem *fs_item;
	int16 result = get_item_and_path(pb, dirID, fs_item);
	if (result != noErr)
		return looked_for(result);

	// Delete file: not one that is open or locked (r77, as HFS)
	struct stat st;
	if (stat(full_path, &st) < 0)
		return errno == ENOENT || errno == ENOTDIR ? item_not_found(fs_item) : errno2oserr();
	int16 ref;
	if (!S_ISDIR(st.st_mode)) {
		if (open_attrib(fs_item->id, ref))
			return fBsyErr;
		if (is_locked(full_path, st))
			return fLckdErr;
	}
	if (!extfs_remove(full_path))
		return errno2oserr();
	retire_fsitem(fs_item);
	return noErr;
}

// Lock or unlock a file (r77: it did nothing, and said it had)
static int16 fs_lock(uint32 pb, uint32 dirID, bool on)
{
	FSItem *fs_item;
	int16 result = get_item_and_path(pb, dirID, fs_item);
	if (result != noErr)
		return looked_for(result);
	struct stat st;
	if (stat(full_path, &st) < 0)
		return errno == ENOENT || errno == ENOTDIR ? item_not_found(fs_item) : errno2oserr();
	if (S_ISDIR(st.st_mode))
		return fnfErr;
	return extfs_lock(full_path, on) < 0 ? errno2oserr() : (int16)noErr;
}

// Rename file/directory
static int16 fs_rename(uint32 pb, uint32 dirID)
{
	D(bug(" fs_rename(%08lx), vRefNum %d, name %.31s, dirID %d, new name %.31s\n", pb, ReadMacInt16(pb + ioVRefNum), Mac2HostAddr(ReadMacInt32(pb + ioNamePtr) + 1), dirID, Mac2HostAddr(ReadMacInt32(pb + ioMisc) + 1)));

	// Find path of given file/dir
	FSItem *fs_item;
	int16 result = get_item_and_path(pb, dirID, fs_item);
	if (result != noErr)
		return looked_for(result);
	struct stat st;
	if (stat(full_path, &st) < 0)
		return errno == ENOENT || errno == ENOTDIR ? item_not_found(fs_item) : errno2oserr();
	if (fs_item->id == ROOT_ID)
		return permErr;			// the volume: its name is always "Unix"
	if (!S_ISDIR(st.st_mode) && is_locked(full_path, st))
		return fLckdErr;

	// A name each, no path, as HFS (r77: from a path, the item left its folder)
	const uint32 from = ReadMacInt32(pb + ioNamePtr), to = ReadMacInt32(pb + ioMisc);
	const int from_len = from ? ReadMacInt8(from) : 0, to_len = to ? ReadMacInt8(to) : 0;
	char name[32], host[MAX_PATH_LENGTH], old_path[MAX_PATH_LENGTH];
	if (to_len == 0 || to_len > 31 || memchr(Mac2HostAddr(to + 1), ':', to_len)
	 || (from_len > 1 && memchr(Mac2HostAddr(from + 2), ':', from_len - 1)))
		return bdNamErr;
	strn2cstr(name, (char *)Mac2HostAddr(to + 1), to_len);
	if (!strcmp(name, fs_item->guest_name))
		return noErr;

	// Does the new name already exist? Not when only its letters' case changes
	strcpy(old_path, full_path);
	FSItem *const parent = fs_item->parent;
	if (name_cmp(name, fs_item->guest_name) != 0) {
		FSItem *new_item = find_fsitem_guest(name, parent);
		get_path_for_fsitem(new_item);
		if (stat(full_path, &st) == 0)
			return dupFNErr;
	}
	char dir[MAX_PATH_LENGTH];
	get_path_for_fsitem_to(parent, dir);
	snprintf(host, sizeof(host), "%s", macroman_to_host_encoding(name));
	snprintf(full_path, sizeof(full_path), "%s", dir);
	add_path_comp(host);
	if (stat(full_path, &st) == 0 && !same_file(old_path, full_path))
		return dupFNErr;

	// Rename item
	D(bug("  renaming %s -> %s\n", old_path, full_path));
	if (!extfs_rename(old_path, full_path))
		return errno2oserr();
	rename_fsitem(fs_item, host, name, parent);
	return noErr;
}

// Move file/directory (CMovePBRec)
static int16 fs_cat_move(uint32 pb)
{
	D(bug(" fs_cat_move(%08lx), vRefNum %d, name %.31s, dirID %d, new name %.31s, new dirID %d\n", pb, ReadMacInt16(pb + ioVRefNum), Mac2HostAddr(ReadMacInt32(pb + ioNamePtr) + 1), ReadMacInt32(pb + ioDirID), Mac2HostAddr(ReadMacInt32(pb + ioNewName) + 1), ReadMacInt32(pb + ioNewDirID)));

	// Find path of given file/dir
	FSItem *fs_item;
	int16 result = get_item_and_path(pb, ReadMacInt32(pb + ioDirID), fs_item);
	if (result != noErr)
		return looked_for(result);
	struct stat st;
	if (stat(full_path, &st) < 0)
		return errno == ENOENT || errno == ENOTDIR ? item_not_found(fs_item) : errno2oserr();

	// Save path of existing item
	char old_path[MAX_PATH_LENGTH];
	strcpy(old_path, full_path);

	// Find path for new directory
	Mac2Mac_memcpy(fs_data + fsPB, pb, SIZEOF_IOParam);
	WriteMacInt32(fs_data + fsPB + ioNamePtr, ReadMacInt32(pb + ioNewName));
	FSItem *new_dir_item;
	result = get_item_and_path(fs_data + fsPB, ReadMacInt32(pb + ioNewDirID), new_dir_item);
	if (result != noErr)
		return looked_for(result);

	// A folder into itself (hosts do not all name that error)
	for (FSItem *p = new_dir_item; p; p = p->parent)
		if (p == fs_item)
			return badMovErr;

	// Append old file/dir name
	add_path_comp(fs_item->name);
	if (new_dir_item == fs_item->parent)
		return noErr;			// it is there

	// Does the new name already exist?
	if (access(full_path, F_OK) == 0)
		return dupFNErr;

	// Move item
	D(bug("  moving %s -> %s\n", old_path, full_path));
	if (!extfs_rename(old_path, full_path))
		return errno2oserr();
	rename_fsitem(fs_item, fs_item->name, fs_item->guest_name, new_dir_item);
	return noErr;
}

// Open working directory (WDParam)
static int16 fs_open_wd(uint32 pb)
{
	D(bug(" fs_open_wd(%08lx), vRefNum %d, name %.31s, dirID %d\n", pb, ReadMacInt16(pb + ioVRefNum), Mac2HostAddr(ReadMacInt32(pb + ioNamePtr) + 1), ReadMacInt32(pb + ioWDDirID)));
	M68kRegisters r;

	// Allocate WDCB
	D(bug("  allocating WDCB\n"));
	r.a[0] = pb;
	Execute68k(fs_data + fsAllocateWDCB, &r);
	D(bug("  UTAllocateWDCB returned %d, refNum is %d\n", r.d[0], ReadMacInt16(pb + ioVRefNum)));
	return (int16)r.d[0];
}

// Close working directory (WDParam)
static int16 fs_close_wd(uint32 pb)
{
	D(bug(" fs_close_wd(%08lx), vRefNum %d\n", pb, ReadMacInt16(pb + ioVRefNum)));
	M68kRegisters r;

	// Release WDCB
	D(bug("  releasing WDCB\n"));
	r.d[0] = ReadMacInt16(pb + ioVRefNum);
	Execute68k(fs_data + fsReleaseWDCB, &r);
	D(bug("  UTReleaseWDCB returned %d\n", r.d[0]));
	return (int16)r.d[0];
}

// Query information about working directory (WDParam)
static int16 fs_get_wd_info(uint32 pb, uint32 vcb)
{
	D(bug(" fs_get_wd_info(%08lx), vRefNum %d, idx %d, procID %d\n", pb, ReadMacInt16(pb + ioVRefNum), ReadMacInt16(pb + ioWDIndex), ReadMacInt32(pb + ioWDProcID)));
	M68kRegisters r;

	// Querying volume?
	if (ReadMacInt16(pb + ioWDIndex) == 0 && ReadMacInt16(pb + ioVRefNum) == ReadMacInt16(vcb + vcbVRefNum)) {
		WriteMacInt32(pb + ioWDProcID, 0);
		WriteMacInt16(pb + ioWDVRefNum, ReadMacInt16(vcb + vcbVRefNum));
		if (ReadMacInt32(pb + ioNamePtr))
			Mac2Mac_memcpy(ReadMacInt32(pb + ioNamePtr), vcb + vcbVN, 28);
		WriteMacInt32(pb + ioWDDirID, ROOT_ID);
		return noErr;
	}

	// Resolve WDCB
	D(bug("  resolving WDCB\n"));
	r.d[0] = ReadMacInt32(pb + ioWDProcID);
	r.d[1] = ReadMacInt16(pb + ioWDIndex);
	r.d[2] = ReadMacInt16(pb + ioVRefNum);
	r.a[0] = fs_data + fsReturn;
	Execute68k(fs_data + fsResolveWDCB, &r);
	uint32 wdcb = ReadMacInt32(fs_data + fsReturn);
	D(bug("  UTResolveWDCB() returned %d, dirID %d\n", r.d[0], ReadMacInt32(wdcb + wdDirID)));
	if (r.d[0] & 0xffff)
		return (int16)r.d[0];

	// Return information
	WriteMacInt32(pb + ioWDProcID, ReadMacInt32(wdcb + wdProcID));
	WriteMacInt16(pb + ioWDVRefNum, ReadMacInt16(ReadMacInt32(wdcb + wdVCBPtr) + vcbVRefNum));
	if (ReadMacInt32(pb + ioNamePtr))
		Mac2Mac_memcpy(ReadMacInt32(pb + ioNamePtr), ReadMacInt32(wdcb + wdVCBPtr) + vcbVN, 28);
	WriteMacInt32(pb + ioWDDirID, ReadMacInt32(wdcb + wdDirID));
	return noErr;
}

// Main dispatch routine
int16 ExtFSHFS(uint32 vcb, uint16 selectCode, uint32 paramBlock, uint32 globalsPtr, int16 fsid)
{
	uint16 trapWord = selectCode & 0xf0ff;
	bool hfs = (selectCode & kHFSMask) != 0;
	switch (trapWord) {
		case kFSMOpen:
			return fs_open(paramBlock, hfs ? ReadMacInt32(paramBlock + ioDirID) : 0, vcb, false);

		case kFSMOpenDF: {
			// Mac OS 9's FSM strips kHFSMask from selectCode on kFSMOpenDF, so also check ioTrap
			bool open_hfs = ((selectCode | ReadMacInt16(paramBlock + ioTrap)) & kHFSMask) != 0;
			return fs_open(paramBlock, open_hfs ? ReadMacInt32(paramBlock + ioDirID) : 0, vcb, false);
		}

		case kFSMClose:
			return fs_close(paramBlock);

		case kFSMRead:
			return fs_read(paramBlock);

		case kFSMWrite:
			return fs_write(paramBlock);

		case kFSMGetVolInfo:
			return fs_get_vol_info(paramBlock, hfs, vcb);

		case kFSMCreate:
			return fs_create(paramBlock, hfs ? ReadMacInt32(paramBlock + ioDirID) : 0);

		case kFSMDelete:
			return fs_delete(paramBlock, hfs ? ReadMacInt32(paramBlock + ioDirID) : 0);

		case kFSMOpenRF:
			return fs_open(paramBlock, hfs ? ReadMacInt32(paramBlock + ioDirID) : 0, vcb, true);

		case kFSMRename:
			return fs_rename(paramBlock, hfs ? ReadMacInt32(paramBlock + ioDirID) : 0);

		case kFSMGetFileInfo:
			return fs_get_file_info(paramBlock, hfs ? ReadMacInt32(paramBlock + ioDirID) : 0);

		case kFSMSetFileInfo:
			return fs_set_file_info(paramBlock, hfs ? ReadMacInt32(paramBlock + ioDirID) : 0);

		case kFSMUnmountVol:
			return fs_unmount_vol(vcb);

		case kFSMMountVol:
			return fs_mount_vol(paramBlock);

		case kFSMAllocate:
			D(bug(" allocate\n"));
			WriteMacInt32(paramBlock + ioActCount, ReadMacInt32(paramBlock + ioReqCount));
			return noErr;

		case kFSMGetEOF:
			return fs_get_eof(paramBlock);

		case kFSMSetEOF:
			return fs_set_eof(paramBlock);

		case kFSMGetVol:
			return fs_get_vol(paramBlock, hfs);

		case kFSMSetVol:
			return fs_set_vol(paramBlock, hfs, vcb);

		case kFSMEject:
			D(bug(" eject\n"));
			return noErr;

		case kFSMGetFPos:
			return fs_get_fpos(paramBlock);

		case kFSMOffline:
			D(bug(" offline\n"));
			return noErr;

		case kFSMSetFilLock:
			return fs_lock(paramBlock, hfs ? ReadMacInt32(paramBlock + ioDirID) : 0, true);

		case kFSMRstFilLock:
			return fs_lock(paramBlock, hfs ? ReadMacInt32(paramBlock + ioDirID) : 0, false);

		case kFSMSetFPos:
			return fs_set_fpos(paramBlock);

		case kFSMOpenWD:
			return fs_open_wd(paramBlock);

		case kFSMCloseWD:
			return fs_close_wd(paramBlock);

		case kFSMCatMove:
			return fs_cat_move(paramBlock);

		case kFSMDirCreate:
			return fs_dir_create(paramBlock);

		case kFSMGetWDInfo:
			return fs_get_wd_info(paramBlock, vcb);

		case kFSMGetFCBInfo:
			return fs_get_fcb_info(paramBlock, vcb);

		case kFSMGetCatInfo:
			return fs_get_cat_info(paramBlock);

		case kFSMSetCatInfo:
			return fs_set_cat_info(paramBlock);

		case kFSMXGetVolInfo:
			return fs_get_xvol_info(paramBlock, vcb);

		case kFSMSetVolInfo:
			return fs_set_vol_info(paramBlock);

		case kFSMMakeFSSpec:
			// _HFSDispatch 0x001B (PBMakeFSSpecSync) always passes HParmBlkPtr without kHFSMask
			return fs_make_fsspec(paramBlock, ReadMacInt32(paramBlock + ioDirID), vcb);

		case kFSMGetVolParms:
			return fs_get_vol_parms(paramBlock);

		case kFSMVolumeMount:
			return fs_volume_mount(paramBlock);

		case kFSMFlushVol:
		case kFSMFlushFile:
			D(bug(" flush_vol/flush_file\n"));
			return noErr;

		default:
			D(bug("ExtFSHFS(%08lx, %04x, %08lx, %08lx, %d)\n", vcb, selectCode, paramBlock, globalsPtr, fsid));
			return paramErr;
	}
}
