/*
 *  sys_windows.cpp - System dependent routines, Windows implementation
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

#include "sysdeps.h"

#include <winioctl.h>

#include <string>
typedef std::basic_string<TCHAR> tstring;

#include <algorithm>
using std::min;
using std::max;

#include "main.h"
#include "util_windows.h"
#include "macos_util.h"
#include "prefs.h"
#include "user_strings.h"
#include "sys.h"

#include "cd_defs.h"
#include "cdenable/ntcd.h"
#include "cdenable/cache.h"
#include "cdenable/eject_nt.h"

#if defined(BINCUE)
#include "bincue.h"
#endif

#define DEBUG 0
#include "debug.h"


// File handles are pointers to these structures
struct file_handle {
	TCHAR *name;		// Copy of device/file name
	HANDLE fh;
	bool is_file;		// Flag: plain file or physical device?
	bool is_floppy;		// Flag: floppy device
	bool is_cdrom;		// Flag: CD-ROM device
	bool read_only;		// Copy of Sys_open() flag
	loff_t start_byte;	// Size of file header (if any)
	loff_t file_size;	// Size of file data (only valid if is_file is true)
	cachetype cache;
	bool is_media_present;
	bool is_tray_locked;
	HANDLE storage_ejection_handle;  // Handle used for storage ejection prevention

#if defined(BINCUE)
	bool is_bincue;		// Flag: BIN CUE file
	void *bincue_fd;
	void *cdda;			// r79: an audio CD in the drive, played by this computer
	bool cd_volume_set;	// what Mac OS asked for before that
	uint8 cd_left, cd_right;
#endif
	file_handle() {
		// Since our PreventRemovalOfVolume implementation on Windows increments a lock counter,
		// let's have our own safeguard to prevent incrementing it more than once.
		is_tray_locked = false;
		storage_ejection_handle = NULL;
#if defined(BINCUE)
		is_bincue = false;	// default bincue false
		cdda = NULL;
		cd_volume_set = false;
#endif
	}

};

// Open file handles
struct open_file_handle {
	file_handle *fh;
	open_file_handle *next;
};
static open_file_handle *open_file_handles = NULL;

// File handle of first floppy drive (for SysMountFirstFloppy())
static file_handle *first_floppy = NULL;

// Disk images refused because another program holds them (0.1.20). Hard files
// are opened with no sharing (CreateFile share mode 0): Windows refuses a
// second opener, and a sync program cannot replace the file while it is open.
static std::string disks_in_use;

const char *SysDisksInUse(void)
{
	return disks_in_use.empty() ? NULL : disks_in_use.c_str();
}

void SysCheckReplacedDisks(void)	// not needed here: see above
{
}

const char *SysDiskNotice(void)		// no USB disk used directly on Windows (0.1.61)
{
	return NULL;
}

void SysRescueReplacedDisks(void)
{
}

// CD-ROM variables
static const int CD_READ_AHEAD_SECTORS = 16;
static char *sector_buffer = NULL;

// Prototypes
static bool is_cdrom_readable(file_handle *fh);
#if defined(BINCUE)
static void *cd_player(file_handle *fh, bool start = false);
static void cdda_drop(file_handle *fh);
#endif
static DWORD file_offset_read(HANDLE fh, loff_t offset, int count, char *buf);

/*
 *  Initialization
 */

void SysInit(void)
{
	// Initialize CD-ROM driver
	sector_buffer = (char *)VirtualAlloc(NULL, 8192, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
#ifndef _WIN64
	CdenableSysInstallStart();	// cdenable.sys: a 32-bit NT4 kernel driver, never on 64-bit Windows (0.1.51)
#endif
}


/*
 *  Deinitialization
 */

void SysExit(void)
{
	if (sector_buffer) {
		VirtualFree(sector_buffer, 0, MEM_RELEASE );
		sector_buffer = NULL;
	}
}


/*
 *  Manage open file handles
 */

static void sys_add_file_handle(file_handle *fh)
{
	open_file_handle *p = new open_file_handle;
	p->fh = fh;
	p->next = open_file_handles;
	open_file_handles = p;
}

static void sys_remove_file_handle(file_handle *fh)
{
	open_file_handle *p = open_file_handles;
	open_file_handle *q = NULL;

	while (p) {
		if (p->fh == fh) {
			if (q)
				q->next = p->next;
			else
				open_file_handles = p->next;
			delete p;
			break;
		}
		q = p;
		p = p->next;
	}
}


/*
 *  Mount removable media now
 */

void mount_removable_media(int media)
{
	for (open_file_handle *p = open_file_handles; p != NULL; p = p->next) {
		file_handle * const fh = p->fh;

		if (fh->is_cdrom && (media & MEDIA_CD)) {
			cache_clear(&fh->cache);
			fh->start_byte = 0;

			if (fh->fh && fh->fh != INVALID_HANDLE_VALUE)
				CloseHandle(fh->fh);

			// Re-open device
			TCHAR device_name[MAX_PATH];
			_sntprintf(device_name, lengthof(device_name), TEXT("\\\\.\\%c:"), fh->name[0]);
			fh->fh = CreateFile(
				device_name,
				GENERIC_READ,
				FILE_SHARE_READ | FILE_SHARE_WRITE,
				NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);

			if (fh->fh != INVALID_HANDLE_VALUE) {
				fh->is_media_present = is_cdrom_readable(fh);
				if (fh->is_media_present)
					MountVolume(fh);
			} else {
				fh->fh = NULL;			// (r77) none, not "open": it is looked at again
				fh->is_media_present = false;
			}
		}
	}
}


/*
 *  Account for media that has just arrived
 */

void SysMediaArrived(void)
{
	mount_removable_media(MEDIA_REMOVABLE);
}


/*
 *  Account for media that has just been removed
 */

void SysMediaRemoved(void)
{
}


/*
 *  Mount first floppy disk
 */

void SysMountFirstFloppy(void)
{
	if (first_floppy)
		MountVolume(first_floppy);
}


/*
 *  This gets called when no "floppy" prefs items are found
 *  It scans for available floppy drives and adds appropriate prefs items
 */

void SysAddFloppyPrefs(void)
{
}


/*
 *  This gets called when no "disk" prefs items are found
 *  It scans for available HFS volumes and adds appropriate prefs items
 */

void SysAddDiskPrefs(void)
{
}


/*
 *  This gets called when no "cdrom" prefs items are found
 *  It scans for available CD-ROM drives and adds appropriate prefs items
 */

void SysAddCDROMPrefs(void)
{
	// Don't scan for drives if nocdrom option given
	if (PrefsFindBool("nocdrom"))
		return;

	char rootdir[] = "C:\\";
	for (; rootdir[0] <= 'Z'; rootdir[0]++) {
		if (GetDriveTypeA(rootdir) == DRIVE_CDROM)
			PrefsAddString("cdrom", rootdir);
	}
}


/*
 *  Add default serial prefs (must be added, even if no ports present)
 */

void SysAddSerialPrefs(void)
{
	PrefsAddString("seriala", "COM1");
	PrefsAddString("serialb", "COM2");
}


/*
 *  Read CD-ROM
 *  Must give cd some time to settle
 *  Can't give too much however, would be annoying, this is difficult..
 */

static inline int cd_read_with_retry(file_handle *fh, loff_t offset, int count, char *buf )
{
	if (!fh || !fh->fh)
		return 0;

	DWORD bytes_read = 0;
#ifndef _WIN64
	// cdenable passes 32-bit offsets, handles and pointers: 32-bit Windows only
	if (offset < 0x100000000LL)
		bytes_read = CdenableSysReadCdBytes(fh->fh, (DWORD)offset, count, buf);
#endif

	if (bytes_read == 0) {
		// fall back to logical volume handle read in the case where there's no cdenable
		bytes_read = file_offset_read(fh->fh, offset, count, buf);
	}

	return bytes_read;
}

/*
 * Generic offset read function for a file or a device that behaves like one
 */
 
static DWORD file_offset_read(HANDLE fh, loff_t offset, int count, char *buf)
{
	// Seek to position
	LONG lo = (LONG)offset;
	LONG hi = (LONG)(offset >> 32);
	DWORD r = SetFilePointer(fh, lo, &hi, FILE_BEGIN);
	if (r == INVALID_SET_FILE_POINTER && GetLastError() != NO_ERROR) {
		return 0;
	}

	DWORD bytes_read;

	// Read data
	if (ReadFile(fh, buf, count, &bytes_read, NULL) == 0)
		bytes_read = 0;

	return bytes_read;
}

// LBA is a BYTE offset. 64-bit since 0.1.51: ULONG (32-bit on Windows) and
// "block * 2048" in int sent reads past 2 GB of a DVD to the wrong place.
static int cd_read(file_handle *fh, cachetype *cptr, loff_t LBA, int count, char *buf)
{
	loff_t l1, l2, cc;
	int i, c_count, got_bytes = 0, nblocks, s_inx, ss, first_block;
	int ok_bytes = 0;
	char *ptr, *ttptr = 0, *tmpbuf;

	if (count <= 0)
		return 0;

	if (!fh || !fh->fh)
		return 0;

	ss = 2048;
	l1 = (LBA / ss) * ss;
	l2 = ((LBA + count - 1 + ss) / ss) * ss;
	cc = l2 - l1;
	nblocks = (int)(cc / ss);
	first_block = (int)(LBA / ss);

	ptr = buf;
	s_inx = (int)(LBA - l1);
	c_count = ss - s_inx;
	if (c_count > count)
		c_count = count;

	for (i = 0; i < nblocks; i++) {
		if (!cache_get(cptr, first_block + i, sector_buffer))
			break;

		memcpy(ptr, sector_buffer + s_inx, c_count);
		ok_bytes += c_count;
		ptr += c_count;
		s_inx = 0;
		c_count = ss;
		if (c_count > count - ok_bytes)
			c_count = count - ok_bytes;
	}

	if (i != nblocks && count != ok_bytes) {
		// What is missing, and some sectors ahead. Near the end of the disc
		// Windows can refuse the whole of it: then only what is missing (r77:
		// the last 32 KB of a disc could not be read)
		const int needed = (nblocks - i) * ss;
		const int ahead = max(needed, CD_READ_AHEAD_SECTORS * ss);
		const loff_t from = (loff_t)(first_block + i) * ss;

		tmpbuf = (char *)VirtualAlloc(
			NULL, ahead,
			MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
		if (tmpbuf) {
			got_bytes = cd_read_with_retry(fh, from, ahead, tmpbuf);
			if (got_bytes < needed && ahead > needed)
				got_bytes = cd_read_with_retry(fh, from, needed, tmpbuf);
			for (ttptr = tmpbuf; got_bytes >= ss; got_bytes -= ss, ttptr += ss, i++) {
				if (c_count > 0) {
					memcpy(ptr, ttptr + s_inx, c_count);
					ok_bytes += c_count;
					ptr += c_count;
				}
				s_inx = 0;
				c_count = ss;
				if (c_count > count - ok_bytes)
					c_count = count - ok_bytes;
				cache_put(cptr, first_block + i, ttptr, ss);
			}
			VirtualFree(tmpbuf, 0, MEM_RELEASE );
		}
	}

	return ok_bytes;
}


/*
 *  Check if file handle FH represents a readable CD-ROM
 */

static bool is_cdrom_readable(file_handle *fh)
{
	if (!fh || !fh->fh)
		return false;

	cache_clear(&fh->cache);

	DWORD dummy;
	bool result = (0 != DeviceIoControl(
		fh->fh,
		IOCTL_STORAGE_CHECK_VERIFY,
		NULL, 0,
		NULL, 0,
		&dummy,
		NULL));
	if (!result) {
		const size_t n_bytes = 2048;
		char *buffer = (char *)VirtualAlloc(NULL, n_bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
		if (buffer) {
			result = (cd_read_with_retry(fh, 0, n_bytes, buffer) == n_bytes);
			VirtualFree(buffer, 0, MEM_RELEASE);
		}
	}

	return result;
}


/*
 *  0.1.56 (GitHub issue 5): no handle on an empty drive. A program that holds
 *  the drive when a disc comes in keeps Windows from mounting it: Windows then
 *  shows "Insert disc", does not show the disc, and its own eject fails
 *  (Microsoft describes the same with Media Player, KB 939052). The empty drive
 *  is watched with a handle that opens no file system (no data access); the
 *  reading handle is opened once Windows has mounted the disc, and closed again
 *  when Mac OS ejects it or the disc is gone.
 */

static bool cd_disc_ready(const TCHAR *name)
{
	TCHAR dev[MAX_PATH];
	_sntprintf(dev, lengthof(dev), TEXT("\\\\.\\%c:"), name[0]);
	HANDLE h = CreateFile(dev, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
						  NULL, OPEN_EXISTING, 0, NULL);
	if (h == INVALID_HANDLE_VALUE)
		return false;
	DWORD dummy;
	BOOL ok = DeviceIoControl(h, IOCTL_STORAGE_CHECK_VERIFY2, NULL, 0, NULL, 0, &dummy, NULL);
	CloseHandle(h);
	return ok != 0;
}

static bool cd_open_reading(file_handle *fh)
{
	// Windows first: its own file system (ISO 9660, UDF) if it knows the
	// disc; no "insert a disk" box from this program meanwhile
	char root[4] = { (char)fh->name[0], ':', '\\', 0 };
	char fs[32] = "";
	UINT old_mode = SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
	BOOL known = GetVolumeInformationA(root, NULL, 0, NULL, NULL, NULL, fs, sizeof(fs));
	SetErrorMode(old_mode);
	TCHAR dev[MAX_PATH];
	_sntprintf(dev, lengthof(dev), TEXT("\\\\.\\%c:"), fh->name[0]);
	HANDLE h = CreateFile(dev, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
						  NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (h == INVALID_HANDLE_VALUE) {
		media_event("CD drive %c: disc in, but Windows refused to open it (error %lu)", (char)fh->name[0], GetLastError());
		return false;
	}
	fh->fh = h;
	cache_clear(&fh->cache);
	fh->start_byte = 0;
	if (known)
		media_event("CD drive %c: disc in, opened after Windows mounted it (%s)", (char)fh->name[0], fs);
	else
		media_event("CD drive %c: disc in, opened (not a disc Windows reads)", (char)fh->name[0]);
	return true;
}

static void cd_close_reading(file_handle *fh, const char *why)
{
#if defined(BINCUE)
	cdda_drop(fh);
#endif
	if (fh->fh) {
		CloseHandle(fh->fh);
		fh->fh = NULL;
		media_event("CD drive %c: handle closed (%s)", (char)fh->name[0], why);
	}
	if (fh->storage_ejection_handle) {		// its tray lock goes with it
		CloseHandle(fh->storage_ejection_handle);
		fh->storage_ejection_handle = NULL;
	}
	fh->is_tray_locked = false;
	cache_clear(&fh->cache);
	fh->start_byte = 0;
}


/*
 *  Check if NAME represents a read-only file
 */

static bool is_read_only_path(const TCHAR *name)
{
	DWORD attrib = GetFileAttributes(name);
	return (attrib != INVALID_FILE_ATTRIBUTES && ((attrib & FILE_ATTRIBUTE_READONLY) != 0));
}


/*
 *  Open file/device, create new file handle (returns NULL on error)
 */

void *Sys_open(const char *path_name, bool read_only, bool is_cdrom)
{
	file_handle * fh = NULL;

	// Parse path name and options
	TCHAR name[MAX_PATH];
	tcslcpy(name, path_name, lengthof(name));

	// Normalize floppy / cd path
	int name_len = _tcslen(name);
	if (name_len == 1 && _istalpha(name[0]))
		_tcscat(name, TEXT(":\\"));
	if (name_len > 0 && name[name_len - 1] == TEXT(':'))
		_tcscat(name, TEXT("\\"));
	name_len = _tcslen(name);

	D(bug(TEXT("Sys_open(%s, %s)\n"), name, read_only ? TEXT("read-only") : TEXT("read/write")));
	if (name_len > 0 && name[name_len - 1] == TEXT('\\')) {
		int type = GetDriveType(name);

		if (type == DRIVE_CDROM) {
			read_only = true;
			TCHAR device_name[MAX_PATH];
			_sntprintf(device_name, lengthof(device_name), TEXT("\\\\.\\%c:"), name[0]);

			// Open device. Shared since 0.1.51 (as the reopen in
			// mount_removable_media): Windows mounts the disc too (UDF, ISO 9660)
			// and refuses a volume opened with no sharing then (CreateFile:
			// volumes need FILE_SHARE_WRITE), so the drive was lost (issue 5).
			HANDLE h = CreateFile(
				device_name,
				GENERIC_READ,
				FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
			if (h == INVALID_HANDLE_VALUE)
				media_event("CD drive %c: Windows refused to open it (error %lu)", (char)name[0], GetLastError());

			if (h != INVALID_HANDLE_VALUE) {
				fh = new file_handle;
				fh->name = _tcsdup(name);
				fh->fh = h;
				fh->is_file = false;
				fh->read_only = read_only;
				fh->start_byte = 0;
				fh->is_floppy = false;
				fh->is_cdrom = true;
				memset(&fh->cache, 0, sizeof(cachetype));
				cache_init(&fh->cache);
				cache_clear(&fh->cache);
				if (!PrefsFindBool("nocdrom"))
					fh->is_media_present = is_cdrom_readable(fh);
				media_event("CD drive %c: opened, %s", (char)name[0], fh->is_media_present ? "a disc is in" : "no disc");
				if (!fh->is_media_present)		// 0.1.56: none kept on an empty drive
					cd_close_reading(fh, "no disc");
			}
		}
	}

	else { // Hard file

		// Check if write access is allowed, set read-only flag if not
		if (!read_only && is_read_only_path(name))
			read_only = true;

		// Open file

#if defined(BINCUE)
		void *binfd = open_bincue(name); // check if bincue
#endif

		HANDLE h = CreateFile(
			name,
			read_only ? GENERIC_READ : GENERIC_READ | GENERIC_WRITE,
			0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);

		if (h == INVALID_HANDLE_VALUE && !read_only) {
			// Read-write failed, try read-only
			read_only = true;
			h = CreateFile(
				name,
				GENERIC_READ,
				0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
		}

		if (h == INVALID_HANDLE_VALUE && GetLastError() == ERROR_SHARING_VIOLATION) {
			if (!disks_in_use.empty())
				disks_in_use += "\n";
			disks_in_use += path_name;
		}

		if (h != INVALID_HANDLE_VALUE) {
			fh = new file_handle;
			fh->name = _tcsdup(name);
			fh->fh = h;
			fh->is_file = true;
			fh->read_only = read_only;
			fh->start_byte = 0;
			fh->is_floppy = false;
			fh->is_cdrom = false;

#if defined(BINCUE)
			if (binfd) {
				fh->bincue_fd = binfd;
				fh->is_bincue = true;
				fh->is_media_present = true;
				sys_add_file_handle(fh);
				return fh;
			}
#endif

			// Detect disk image file layout (GetFileSizeEx since 0.1.51:
			// GetFileSize's low 32 bits gave images over 4 GB a wrong size)
			LARGE_INTEGER sz;
			loff_t size = GetFileSizeEx(h, &sz) ? sz.QuadPart : 0;
			DWORD bytes_read;
			uint8 data[256] = {0};
			ReadFile(h, data, sizeof(data), &bytes_read, NULL);
			FileDiskLayout(size, data, fh->start_byte, fh->file_size);
		}
	}

	if (fh) {
		if (fh->is_floppy && first_floppy == NULL)
			first_floppy = fh;
		sys_add_file_handle(fh);
	}

	return fh;
}


/*
 *  Close file/device, delete file handle
 */

void Sys_close(void *arg)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return;

	sys_remove_file_handle(fh);

#if defined(BINCUE)
	if (fh->is_bincue)
		close_bincue(fh->bincue_fd);
	cdda_drop(fh);
#endif

	if (fh->is_cdrom) {
		cache_final(&fh->cache);
		SysAllowRemoval((void *)fh);
	}
	if (fh->storage_ejection_handle != NULL) {
		CloseHandle(fh->storage_ejection_handle);
		fh->storage_ejection_handle = NULL;
	}
	if (fh->fh != NULL) {
		CloseHandle(fh->fh);
		fh->fh = NULL;
	}
	if (fh->name)
		free(fh->name);

	delete fh;
}


/*
 *  Read "length" bytes from file/device, starting at "offset", to "buffer",
 *  returns number of bytes read (or 0)
 */

size_t Sys_read(void *arg, void *buffer, loff_t offset, size_t length)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return 0;

#if defined(BINCUE)
	if (fh->is_bincue)
		return read_bincue(fh->bincue_fd, buffer, offset, length);
#endif

	DWORD bytes_read = 0;

	if (fh->is_file) {
		bytes_read = file_offset_read(fh->fh, offset, length, (char *)buffer);
	}
	else if (fh->is_cdrom) {
		int bytes_left, try_bytes, got_bytes;
		char *b = (char *)buffer;
		bytes_left = length;
		while (bytes_left) {
			try_bytes = min(bytes_left, 32768);
			if (fh->is_cdrom) {
				got_bytes = cd_read(fh, &fh->cache, offset, try_bytes, b);
				if (got_bytes != try_bytes && !PrefsFindBool("nocdrom"))
					fh->is_media_present = is_cdrom_readable(fh);
			}
			b += got_bytes;
			offset += got_bytes;
			bytes_read += got_bytes;
			bytes_left -= got_bytes;
			if (got_bytes != try_bytes)
				bytes_left = 0;
		}
	}
	// TODO: other media

	return bytes_read;
}


/*
 *  Write "length" bytes from "buffer" to file/device, starting at "offset",
 *  returns number of bytes written (or 0)
 */

size_t Sys_write(void *arg, void *buffer, loff_t offset, size_t length)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return 0;

	DWORD bytes_written = 0;

	if (fh->is_file) {
		// Seek to position
		LONG lo = (LONG)offset;
		LONG hi = (LONG)(offset >> 32);
		DWORD r = SetFilePointer(fh->fh, lo, &hi, FILE_BEGIN);
		if (r == INVALID_SET_FILE_POINTER && GetLastError() != NO_ERROR)
			return 0;

		// Write data
		if (WriteFile(fh->fh, buffer, length, &bytes_written, NULL) == 0)
			bytes_written = 0;
	}
	// TODO: other media

	return bytes_written;
}


/*
 *  Return size of file/device (minus header)
 */

loff_t SysGetFileSize(void *arg)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return true;

#if defined(BINCUE)
	if (fh->is_bincue)
		return size_bincue(fh->bincue_fd);
#endif 

	if (fh->is_file)
		return fh->file_size;
	else if (fh->is_cdrom) {
		// the disc's own size (0.1.51; a DVD is more than 650 MB)
		GET_LENGTH_INFORMATION len;
		DWORD got;
		if (fh->fh && DeviceIoControl(fh->fh, IOCTL_DISK_GET_LENGTH_INFO, NULL, 0, &len, sizeof(len), &got, NULL)
			&& len.Length.QuadPart > 0)
			return len.Length.QuadPart;
		return 0x28A00000;
	}
	else {
		// TODO: other media
		return 0;
	}
}

static void PreventRemovalCommon(file_handle * fh, bool val) {
	D(bug("PreventRemovalCommon %p %d\n", fh, val));
	if (!fh) return;
	if (!fh->is_cdrom) return;
	if (!fh->name) return;
	D(bug(" seems ok to do\n"));

	if (fh->storage_ejection_handle == NULL) {
		// we need a device handle with just FILE_READ_ATTRIBUTES
		TCHAR device_name[MAX_PATH];
		_sntprintf(device_name, lengthof(device_name), TEXT("\\\\.\\%c:"), fh->name[0]);

		// Open device
		HANDLE h = CreateFile(
			device_name,
			FILE_READ_ATTRIBUTES,
			0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);

		if (h == INVALID_HANDLE_VALUE) {
			D(bug(" failed to get suitable handle\n"));
			media_event("CD drive %c: could not ask Windows to %s the tray (error %lu)", (char)fh->name[0],
						val ? "lock" : "unlock", GetLastError());
			return;
		}

		fh->storage_ejection_handle = h;
	}

	// 0.1.56: the profile says what Windows answered (GitHub issue 5: Windows'
	// own "error while ejecting" and "Insert disc" boxes when a disc mounts)
	if (PreventRemovalOfVolume(fh->storage_ejection_handle, val))
		media_event("CD drive %c: tray %s by ShapeShiftShaver", (char)fh->name[0], val ? "locked" : "unlocked");
	else
		media_event("CD drive %c: Windows refused to %s the tray (error %lu)", (char)fh->name[0],
					val ? "lock" : "unlock", GetLastError());
}


/*
 *  Eject volume (if applicable)
 */

void SysEject(void *arg)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return;

#if defined(BINCUE)
	if (fh->is_bincue) {
		fh->is_media_present = false;
		return;
	}
#endif

	if (fh->is_cdrom && fh->fh) {
		fh->is_media_present = false;
#if defined(BINCUE)
		cdda_drop(fh);
#endif
		// Commented out because there was some problems, but can't remember
		// exactly ... need to find out
		// EjectVolume(toupper(*fh->name),false);

		D(bug("SysEject disabling PreventRemoval\n"));
		PreventRemovalCommon(fh, false);
		fh->is_tray_locked = false;

		if (!PrefsFindBool("nocdrom")) {
			DWORD dummy;
			BOOL ok = DeviceIoControl(
				fh->fh,
				IOCTL_STORAGE_EJECT_MEDIA,
				NULL, 0,
				NULL, 0,
				&dummy,
				NULL
				);
			DWORD err = ok ? 0 : GetLastError(), err2 = 0;
			if (!ok) {
				// 0.1.51: once more on a fresh handle (this one may be stale
				// after a disc change); the profile says what Windows answered
				TCHAR device_name[MAX_PATH];
				_sntprintf(device_name, lengthof(device_name), TEXT("\\\\.\\%c:"), fh->name[0]);	// 0.1.56: was "\\.\%c:" (not a device)
				HANDLE h = CreateFile(device_name, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
									  NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
				if (h != INVALID_HANDLE_VALUE) {
					ok = DeviceIoControl(h, IOCTL_STORAGE_EJECT_MEDIA, NULL, 0, NULL, 0, &dummy, NULL);
					if (!ok)
						err2 = GetLastError();
					CloseHandle(h);
				} else
					err2 = GetLastError();
			}
			if (ok)
				media_event("CD drive %c: disc ejected%s", (char)fh->name[0], err ? " (second try)" : "");
			else
				media_event("CD drive %c: Windows did not eject the disc (errors %lu, %lu)", (char)fh->name[0], err, err2);
		}
		cd_close_reading(fh, "Mac OS ejected the disc");	// 0.1.56: the next disc is Windows' first
	}
	// TODO: handle floppies
}


/*
 *  Format volume (if applicable)
 */

bool SysFormat(void *arg)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return false;

	//!!
	return true;
}


/*
 *  Check if file/device is read-only (this includes the read-only flag on Sys_open())
 */

bool SysIsReadOnly(void *arg)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return true;

	return fh->read_only;
}


/*
 *  Check if the given file handle refers to a fixed or a removable disk
 */

bool SysIsFixedDisk(void *arg)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return true;

	if (fh->is_file)
		return true;
	else if (fh->is_floppy || fh->is_cdrom)
		return false;
	else
		return true;
}


/*
 *  Check if a disk is inserted in the drive (always true for files)
 */

bool SysIsDiskInserted(void *arg)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return false;

	if (fh->is_file)
		return true;
	else if (fh->is_cdrom && !PrefsFindBool("nocdrom")) {
#if defined(BINCUE)
		if (fh->cdda && cdda_reading(fh->cdda))	// the disc is there, and the drive busy: it would
			return true;						// answer when it has read, Mac OS waiting meanwhile
#endif
		if (PrefsFindBool("pollmedia")) {
			if (!fh->fh)					// empty drive: looked at, not held (0.1.56)
				fh->is_media_present = cd_disc_ready(fh->name) && cd_open_reading(fh)
									   && is_cdrom_readable(fh);
			else {
				fh->is_media_present = is_cdrom_readable(fh);
				if (!fh->is_media_present)	// taken out from Windows' side
					cd_close_reading(fh, "the disc is gone");
			}
		}
		return fh->is_media_present;
	}
	else {
		// TODO: other media
	}

	return false;
}


/*
 *  Prevent medium removal (if applicable)
 */

void SysPreventRemoval(void *arg)
{
	D(bug("SysPreventRemoval %p\n", arg));
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return;

	if (fh->is_cdrom && fh->fh && !fh->is_tray_locked) {
		D(bug("  doing prevent removal\n"));
		PreventRemovalCommon(fh, true);
		fh->is_tray_locked = true;
	}
}


/*
 *  Allow medium removal (if applicable)
 */

void SysAllowRemoval(void *arg)
{
	D(bug("SysAllowRemoval %p\n", arg));
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return;

	if (fh->is_cdrom && fh->fh) {
		D(bug("  doing allow removal\n"));
		PreventRemovalCommon(fh, false);
		fh->is_tray_locked = false;
	}
}


/*
 *  Who plays this disc's audio: the .cue image's player, or the one of a real
 *  audio CD (r79, issue 14): this computer reads the sound from the drive and
 *  plays it. Opened at the first Play (start); NULL: nobody yet, or the drive
 *  itself (the old way, through an audio cable that no computer has any more)
 */

#if defined(BINCUE)
static bool cdda_read(void *drive, uint32 lba, uint32 count, uint8 *buf)
{
	RAW_READ_INFO in;
	memset(&in, 0, sizeof(in));
	in.DiskOffset.QuadPart = (LONGLONG)lba * 2048;	// Windows counts 2048 bytes a sector here too
	in.SectorCount = count;
	in.TrackMode = CDDA;
	DWORD got = 0;
	return DeviceIoControl((HANDLE)drive, IOCTL_CDROM_RAW_READ, &in, sizeof(in), buf, count * 2352, &got, NULL)
		&& got == count * 2352;
}

static void cdda_close_drive(void *drive, int bad)
{
	CloseHandle((HANDLE)drive);
	if (bad)
		media_event("CD: %d sector(s) of sound could not be read (silence there)", bad);
}

static void *cd_player(file_handle *fh, bool start)
{
	if (fh->is_bincue)
		return fh->bincue_fd;
	uint8 toc[804] = {0};
	if (start && !fh->cdda && fh->is_cdrom && fh->fh && SysCDReadTOC(fh, toc)) {
		TCHAR dev[MAX_PATH];
		_sntprintf(dev, lengthof(dev), TEXT("\\\\.\\%c:"), fh->name[0]);
		HANDLE h = CreateFile(dev, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,	// its own: fh->fh stays free
							  NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
		if (h != INVALID_HANDLE_VALUE)
			fh->cdda = open_cdda(toc, cdda_read, cdda_close_drive, h);
		media_event("CD drive %c: %s", (char)fh->name[0],
					fh->cdda ? "its sound is played by this computer" : "no sound can be played from this disc");
		if (fh->cdda && fh->cd_volume_set)
			CDSetVol_bincue(fh->cdda, fh->cd_left, fh->cd_right);
	}
	return fh->cdda;
}

static void cdda_drop(file_handle *fh)		// the disc goes, or is another one
{
	if (fh->cdda)
		close_bincue(fh->cdda);
	fh->cdda = NULL;
}
#endif


/*
 *  Read CD-ROM TOC (binary MSF format, 804 bytes max.)
 */

bool SysCDReadTOC(void *arg, uint8 *toc)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return false;

#if defined(BINCUE)
	if (fh->is_bincue)
		return readtoc_bincue(fh->bincue_fd, toc);
#endif

	if (fh->is_cdrom) {

		DWORD dummy;
		return DeviceIoControl(fh->fh,
							   IOCTL_CDROM_READ_TOC,
							   NULL, 0,
							   toc, min((int)sizeof(CDROM_TOC), 804),
							   &dummy,
							   NULL) != FALSE;

	} else
		return false;
}


/*
 *  Read CD-ROM position data (Sub-Q Channel, 16 bytes, see SCSI standard)
 */

bool SysCDGetPosition(void *arg, uint8 *pos)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return false;

#if defined(BINCUE)
	if (void *cd = cd_player(fh))
		return GetPosition_bincue(cd, pos);
#endif

	if (fh->is_cdrom) {
		SUB_Q_CHANNEL_DATA q_data;

		CDROM_SUB_Q_DATA_FORMAT q_format;
		q_format.Format = IOCTL_CDROM_CURRENT_POSITION;
		q_format.Track = 0; // used only by ISRC reads

		DWORD dwBytesReturned = 0;
		bool ok = DeviceIoControl(fh->fh,
								  IOCTL_CDROM_READ_Q_CHANNEL,
								  &q_format, sizeof(CDROM_SUB_Q_DATA_FORMAT),
								  &q_data, sizeof(SUB_Q_CHANNEL_DATA),
								  &dwBytesReturned,
								  NULL) != FALSE;
		if (ok)
			memcpy(pos, &q_data.CurrentPosition, sizeof(SUB_Q_CURRENT_POSITION));

		return ok;
	} else
		return false;
}


/*
 *  Play CD audio
 */

bool SysCDPlay(void *arg, uint8 start_m, uint8 start_s, uint8 start_f, uint8 end_m, uint8 end_s, uint8 end_f)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return false;

#if defined(BINCUE)
	if (void *cd = cd_player(fh, true))
		return CDPlay_bincue(cd, start_m, start_s, start_f, end_m, end_s, end_f);
#endif

	if (fh->is_cdrom) {
		CDROM_PLAY_AUDIO_MSF msf;
		msf.StartingM = start_m;
		msf.StartingS = start_s;
		msf.StartingF = start_f;
		msf.EndingM = end_m;
		msf.EndingS = end_s;
		msf.EndingF = end_f;

		DWORD dwBytesReturned = 0;
		return DeviceIoControl(fh->fh,
							   IOCTL_CDROM_PLAY_AUDIO_MSF,
							   &msf, sizeof(CDROM_PLAY_AUDIO_MSF),
							   NULL, 0,
							   &dwBytesReturned,
							   NULL) != FALSE;
	} else
		return false;
}


/*
 *  Pause CD audio
 */

bool SysCDPause(void *arg)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return false;

#if defined(BINCUE)
	if (void *cd = cd_player(fh))
		return CDPause_bincue(cd);
#endif

	if (fh->is_cdrom) {
		DWORD dwBytesReturned = 0;
		return DeviceIoControl(fh->fh,
							   IOCTL_CDROM_PAUSE_AUDIO,
							   NULL, 0,
							   NULL, 0,
							   &dwBytesReturned,
							   NULL) != FALSE;
	} else
		return false;
}


/*
 *  Resume paused CD audio
 */

bool SysCDResume(void *arg)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return false;

#if defined(BINCUE)
	if (void *cd = cd_player(fh))
		return CDResume_bincue(cd);
#endif

	if (fh->is_cdrom) {
		DWORD dwBytesReturned = 0;
		return DeviceIoControl(fh->fh,
							   IOCTL_CDROM_RESUME_AUDIO,
							   NULL, 0,
							   NULL, 0,
							   &dwBytesReturned, NULL) != FALSE;
	} else
		return false;
}


/*
 *  Stop CD audio
 */

bool SysCDStop(void *arg, uint8 lead_out_m, uint8 lead_out_s, uint8 lead_out_f)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return false;

#if defined(BINCUE)
	if (void *cd = cd_player(fh))
		return CDStop_bincue(cd);
#endif

	if (fh->is_cdrom) {
		DWORD dwBytesReturned = 0;
		return DeviceIoControl(fh->fh,
							   IOCTL_CDROM_STOP_AUDIO,
							   NULL, 0,
							   NULL, 0,
							   &dwBytesReturned,
							   NULL) != FALSE;
	} else
		return false;
}


/*
 *  Perform CD audio fast-forward/fast-reverse operation starting from specified address
 */

bool SysCDScan(void *arg, uint8 start_m, uint8 start_s, uint8 start_f, bool reverse)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return false;

#if defined(BINCUE)
	if (void *cd = cd_player(fh, true))
		return CDScan_bincue(cd, start_m, start_s, start_f, reverse);
#endif

	if (fh->is_cdrom) {

		CDROM_SEEK_AUDIO_MSF msf;
		msf.M = start_m;
		msf.S = start_s;
		msf.F = start_f;

		DWORD dwBytesReturned = 0;
		return DeviceIoControl(fh->fh,
							   IOCTL_CDROM_SEEK_AUDIO_MSF,
							   &msf, sizeof(CDROM_SEEK_AUDIO_MSF),
							   NULL, 0,
							   &dwBytesReturned,
							   NULL) != FALSE;
	} else
		return false;
}


/*
 *  Set CD audio volume (0..255 each channel)
 */

void SysCDSetVolume(void *arg, uint8 left, uint8 right)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return;

#if defined(BINCUE)
	fh->cd_volume_set = true;
	fh->cd_left = left;
	fh->cd_right = right;
	if (void *cd = cd_player(fh)) {
		CDSetVol_bincue(cd, left, right);
		return;
	}
#endif

	if (fh->is_cdrom) {

		VOLUME_CONTROL vc;
		vc.PortVolume[0] = left;
		vc.PortVolume[1] = right;
		vc.PortVolume[2] = left;
		vc.PortVolume[3] = right;

		DWORD dwBytesReturned = 0;
		DeviceIoControl(fh->fh,
						IOCTL_CDROM_SET_VOLUME,
						&vc, sizeof(VOLUME_CONTROL),
						NULL, 0,
						&dwBytesReturned,
						NULL);
	}
}


/*
 *  Get CD audio volume (0..255 each channel)
 */

void SysCDGetVolume(void *arg, uint8 &left, uint8 &right)
{
	file_handle *fh = (file_handle *)arg;
	if (!fh)
		return;

	left = right = 0;

#if defined(BINCUE)
	if (void *cd = cd_player(fh)) {
		CDGetVol_bincue(cd, &left, &right);
		return;
	}
#endif
	
	if (fh->is_cdrom) {

		VOLUME_CONTROL vc;
		memset(&vc, 0, sizeof(vc));

		DWORD dwBytesReturned = 0;
		if (DeviceIoControl(fh->fh,
							IOCTL_CDROM_GET_VOLUME,
							NULL, 0,
							&vc, sizeof(VOLUME_CONTROL),
							&dwBytesReturned,
							NULL))
		{
			left = vc.PortVolume[0];
			right = vc.PortVolume[1];
		}
	}
}
