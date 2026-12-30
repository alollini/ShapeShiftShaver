/*
 *  disk.cpp - Generic disk driver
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
 *    Inside Macintosh: Devices, chapter 1 "Device Manager"
 *    Technote DV 05: "Drive Queue Elements"
 *    Technote DV 23: "Driver Education"
 *    Technote FL 24: "Don't Look at ioPosOffset for Devices"
 */

#include "sysdeps.h"

#include <string.h>
#include <vector>
#include <string>
#include <mutex>

#ifndef NO_STD_NAMESPACE
using std::vector;
using std::string;
#endif

#include "cpu_emulation.h"
#include "main.h"
#include "macos_util.h"
#include "sys.h"
#include "prefs.h"
#include "disk.h"
#include "prefs_check.h"		// never_a_disk (r84)

#define DEBUG 0
#include "debug.h"


// .Disk Disk/drive icon
const uint8 DiskIcon[258] = {
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x7f, 0xff, 0xff, 0xfe,
	0x80, 0x00, 0x00, 0x01, 0x80, 0x00, 0x00, 0x01, 0x80, 0x00, 0x00, 0x01, 0x80, 0x00, 0x00, 0x01,
	0x80, 0x00, 0x00, 0x01, 0x8c, 0x00, 0x00, 0x01, 0x80, 0x00, 0x00, 0x01, 0x80, 0x00, 0x00, 0x01,
	0x7f, 0xff, 0xff, 0xfe, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,

	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x7f, 0xff, 0xff, 0xfe,
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
	0x7f, 0xff, 0xff, 0xfe, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,

	0, 0
};


// Struct for each drive
struct disk_drive_info {
	disk_drive_info() : num(0), fh(NULL), start_byte(0), read_only(false), status(0), device(false) {}
	disk_drive_info(void *fh_, bool ro, const char *name_ = "") : num(0), fh(fh_), start_byte(0), num_blocks(0),
		read_only(ro), status(0), device(strncmp(name_, "/dev/", 5) == 0), name(name_) {}

	void close_fh(void) { Sys_close(fh); }

	int num;			// Drive number
	void *fh;			// File handle
	loff_t start_byte;	// Start of HFS partition on disk
	uint32 num_blocks;	// Size in 512-byte blocks
	bool to_be_mounted;	// Flag: drive must be mounted in accRun
	bool read_only;		// Flag: force write protection
	uint32 status;		// Mac address of drive status record
	bool device;		// Real drive (/dev/...): written only if its volume is safe
	string name;		// Path from the prefs, for messages
};

// List of drives handled by this driver
typedef vector<disk_drive_info> drive_vec;
static drive_vec drives;

// Bytes moved through this driver (ShapeShiftShaver's profiler: MB/s)
uint64 disk_bytes_read = 0, disk_bytes_written = 0;
// A USB disk's requests and the host's time for them, [0] reads, [1] writes
// (0.1.65; sys_unix.cpp counts them): is a slow USB disk slow in the host?
uint64 usb_io_n[2], usb_io_bytes[2], usb_io_us[2], usb_io_max_us[2];

// Icon address (Mac address space, set by PatchROM())
uint32 DiskIconAddr;

// Flag: Control(accRun) has been called, interrupt routine is now active
static bool acc_run_called = false;


/*
 *  Get pointer to drive info or drives.end() if not found
 */

static drive_vec::iterator get_drive_info(int num)
{
	drive_vec::iterator info, end = drives.end();
	for (info = drives.begin(); info != end; ++info) {
		if (info->num == num)
			return info;
	}
	return info;
}


// BEGIN partition and volume checks (tools/disktest builds this part alone)

static uint32 be32(const uint8 *p) { return (uint32(p[0]) << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }
static uint64 be64(const uint8 *p) { return (uint64(be32(p)) << 32) | be32(p + 4); }
static uint32 le32(const uint8 *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (uint32(p[3]) << 24); }
static uint64 le64(const uint8 *p) { return le32(p) | (uint64(le32(p + 4)) << 32); }

/*
 *  GPT disk (formatted by an Intel/Apple silicon Mac): Mac OS 9 cannot read
 *  a GPT, so its first HFS+ partition is shown alone, as a volume.
 *  512- or 4096-byte sectors (some USB enclosures use 4096).
 */

static bool find_gpt_hfs_partition(disk_drive_info &info)
{
	static const uint8 hfsplus_type[16] = {	// 48465300-0000-11AA-AA11-00306543ECAC
		0x00, 0x53, 0x46, 0x48, 0x00, 0x00, 0xaa, 0x11,
		0xaa, 0x11, 0x00, 0x30, 0x65, 0x43, 0xec, 0xac };
	uint8 b[512];
	for (uint32 lba = 512; lba <= 4096; lba *= 8) {
		if (Sys_read(info.fh, b, lba, 512) != 512 || memcmp(b, "EFI PART", 8) != 0)
			continue;
		const uint64 table = le64(b + 72);
		const uint32 count = le32(b + 80), esize = le32(b + 84);
		if (esize < 128 || esize > 4096 || count > 1024)
			return false;
		for (uint32 i = 0; i < count; i++) {
			if (Sys_read(info.fh, b, table * lba + (loff_t)i * esize, 128) != 128)
				return false;
			if (memcmp(b, hfsplus_type, 16) != 0)
				continue;
			const uint64 first = le64(b + 32), last = le64(b + 40);
			const uint64 blocks = (last - first + 1) * (lba / 512);
			if (last < first || blocks > 0xffffffff)	// Mac OS 9: 2 TB at most
				return false;
			info.start_byte = (loff_t)(first * lba);
			info.num_blocks = (uint32)blocks;
			D(bug(" GPT HFS+ partition at %lld, %u blocks\n", (long long)info.start_byte, info.num_blocks));
			return true;
		}
	}
	return false;
}

/*
 *  Find HFS partition, set info->start_byte and info->num_blocks
 *  (Apple partition map first, then GPT)
 */

static void find_hfs_partition(disk_drive_info &info)
{
	info.start_byte = 0;
	info.num_blocks = 0;
	uint8 *map = new uint8[512];

	// Search first 64 blocks for HFS partition
	for (int i=0; i<64; i++) {
		if (Sys_read(info.fh, map, i * 512, 512) != 512)
			break;

		// Not a partition map block? Then look at next block
		uint16 sig = (map[0] << 8) | map[1];
		if (sig != 0x504d)
			continue;

		// Partition map block found, Apple HFS partition?
		if (strcmp((char *)(map + 48), "Apple_HFS") == 0) {
			info.start_byte = (loff_t)be32(map + 8) << 9;	// (r77: negative past 1 TB before)
			info.num_blocks = be32(map + 12);
			D(bug(" HFS partition found at %d, %d blocks\n", info.start_byte, info.num_blocks));
			break;
		}
	}
	delete[] map;
	if (info.start_byte == 0)
		find_gpt_hfs_partition(info);
}

/*
 *  A real drive holds precious data: it is written only if its volume is
 *  HFS or HFS+, was cleanly unmounted, and has no journal left to replay
 *  (Mac OS 9 does not know journals; macOS restarts the journal after it).
 *  Anything else (HFSX, APFS, FAT, damaged, unknown) is shown read-only:
 *  Mac OS 9 would offer to initialize a volume it cannot read.
 *  Returns NULL if writing is safe, else the reason.
 */

static const char *volume_write_risk(void *fh, loff_t vol)
{
	uint8 h[512];
	if (Sys_read(fh, h, vol + 1024, 512) != 512)
		return "its volume header cannot be read";
	uint16 sig = (h[0] << 8) | h[1];
	if (sig == 0x4244) {						// 'BD': HFS, maybe wrapping HFS+
		if (((h[0x7c] << 8) | h[0x7d]) != 0x482b)	// plain HFS
			return (((h[10] << 8) | h[11]) & 0x0100) ? NULL : "it was not cleanly unmounted (repair it first)";
		const uint32 alblk = be32(h + 20);		// embedded HFS+ volume
		vol += (loff_t)((h[28] << 8) | h[29]) * 512 + (loff_t)((h[0x7e] << 8) | h[0x7f]) * alblk;
		if (Sys_read(fh, h, vol + 1024, 512) != 512)
			return "its volume header cannot be read";
		sig = (h[0] << 8) | h[1];
	}
	if (sig != 0x482b)							// 'H+' (not 'HX' = HFSX)
		return "it is not an HFS or HFS+ volume that Mac OS 9 can use";
	const uint32 attr = be32(h + 4);
	if (!(attr & 0x0100))						// kHFSVolumeUnmountedBit
		return "it was not cleanly unmounted (repair it first)";
	if (!(attr & 0x2000))						// kHFSVolumeJournaledBit
		return NULL;
	// Journaled: the journal must be empty (start == end)
	const uint32 bsize = be32(h + 40);
	uint8 j[512];
	if (Sys_read(fh, j, vol + (loff_t)be32(h + 12) * bsize, 512) != 512)
		return "its journal cannot be read";
	const uint32 flags = be32(j);
	if (flags & 4)								// kJIJournalNeedInitMask: nothing to replay
		return NULL;
	if (!(flags & 1))							// journal on another device
		return "its journal is on another device";
	if (Sys_read(fh, j, vol + (loff_t)be64(j + 36), 512) != 512)
		return "its journal cannot be read";
	const bool big = be32(j + 4) == 0x12345678;	// written by a PowerPC or an Intel Mac
	if ((big ? be32(j) : le32(j)) != 0x4a4e4c78)	// 'JNLx'
		return "its journal is damaged";
	if ((big ? be64(j + 8) : le64(j + 8)) != (big ? be64(j + 16) : le64(j + 16)))
		return "its journal is not empty (eject it properly from macOS first)";
	return NULL;
}

// A file that holds something, but nothing of a disk's (r84): it is left alone.
// Mac OS would offer to initialize it, and one click would erase a file put
// among the disks by mistake. A blank one is a new disk
static bool holds_no_disk(void *fh)
{
	static uint8 b[34 * 1024];
	if (Sys_read(fh, b, 0, sizeof(b)) != sizeof(b))
		return false;
	size_t n = 0;
	while (n < sizeof(b) && b[n] == b[0])
		n++;
	const uint8 *v = b + 1024;
	const int boot = (b[0] << 8) | b[1], sig = (v[0] << 8) | v[1];
	bool known = n == sizeof(b)
		|| boot == 0x4552 || boot == 0x4c4b							// 'ER' a partitioned disk, 'LK' start-up blocks
		|| sig == 0x4244 || sig == 0x482b || sig == 0x4858 || sig == 0xd2d7	// HFS, HFS+, HFSX, MFS
		|| (b[510] == 0x55 && b[511] == 0xaa)						// a PC's
		|| ((b[0] == 0xeb || b[0] == 0xe9) && b[11] == 0 && b[12] == 2)
		|| (b[512] >= 0xf0 && b[513] == 0xff && b[514] == 0xff)
		|| (sig == 0 && (v[4] & 0xf0) == 0xf0)						// ProDOS
		|| memcmp(b + 32769, "CD001", 5) == 0 || memcmp(b + 32777, "CDROM", 5) == 0	// ISO 9660, High Sierra
		|| memcmp(b + 32769, "BEA01", 5) == 0;						// UDF alone (DVD)
	for (int i = 1; i < 64 && !known; i++)
		known = b[i * 512] == 'P' && b[i * 512 + 1] == 'M';			// a partition map
	if (!known) {													// the copy of HFS's header, near the end
		const loff_t size = SysGetFileSize(fh);
		if (Sys_read(fh, b, (size & ~(loff_t)511) - 1024, 512) == 512)
			known = (b[0] == 'B' && b[1] == 'D') || (b[0] == 'H' && (b[1] == '+' || b[1] == 'X'));
	}
	return !known;
}

// END partition and volume checks

// Messages for the user, shown by the screen code (0.1.61: a disk plugged
// in during the session is checked in Mac OS's interrupt time, where macOS
// cannot open a window)
static std::mutex notice_lock;
static string notice_text;

const char *DiskNotice(void)
{
	static string shown;
	std::lock_guard<std::mutex> g(notice_lock);
	if (notice_text.empty())
		return NULL;
	shown = notice_text;
	notice_text.clear();
	return shown.c_str();
}

static void check_drive(disk_drive_info &info)
{
	find_hfs_partition(info);
	if (info.device && !info.read_only) {
		const char *risk = volume_write_risk(info.fh, info.start_byte);
		if (risk) {
			info.read_only = true;
			string msg = "To protect it, " + info.name + " is shown read-only: " + risk + ".";
			media_event("%.120s", msg.c_str());
			std::lock_guard<std::mutex> g(notice_lock);
			notice_text = msg;
		}
	}
}


/*
 *  Initialization
 */

void DiskInit(void)
{
	// No drives specified in prefs? Then add defaults
	if (PrefsFindString("disk", 0) == NULL)
		SysAddDiskPrefs();

	// Add drives specified in preferences
	int index = 0;
	const char *str;
	while ((str = PrefsFindString("disk", index++)) != NULL) {
		bool read_only = false;
		if (str[0] == '*') {
			read_only = true;
			str++;
		}
		if (prefs_check::never_a_disk(str)) {
			media_event("not a disk (a folder, or too small for one): %.90s", str);
			continue;
		}
		void *fh = Sys_open(str, read_only);
		if (!fh)
			continue;
		disk_drive_info info(fh, SysIsReadOnly(fh) || read_only, str);
		if (!prefs_check::is_device(str)) {
			find_hfs_partition(info);
			if (info.start_byte == 0 && holds_no_disk(fh)) {
				Sys_close(fh);
				media_event("not a disk that Mac OS 9 can use, left alone: %.70s", str);
				std::lock_guard<std::mutex> g(notice_lock);
				notice_text = info.name + " is not a disk that Mac OS 9 can use. It is left alone, so that it cannot be "
							  "erased by mistake (Settings, Disks: take it out of the list).";
				continue;
			}
		}
		drives.push_back(info);
	}

	// A real disk used directly, mounted when it is plugged in, even during
	// the session, ejected with the Trash (0.1.61, Unix/usbdisk_unix.h):
	// setting "usbdisk", its volume name or UUID ("*" first: read-only).
	// Written only when clean, like any real drive (volume_write_risk)
	index = 0;
	while ((str = PrefsFindString("usbdisk", index++)) != NULL) {
		bool read_only = false;
		if (str[0] == '*') {
			read_only = true;
			str++;
		}
		if (!*str)
			continue;
#ifdef _WIN32
		media_event("USB disk %.40s: not offered on Windows", str);
		continue;
#endif
		const std::string name = std::string("usb:") + str;
		void *fh = Sys_open(name.c_str(), read_only);
		if (fh) {
			drives.push_back(disk_drive_info(fh, read_only, str));
			drives.back().device = true;
		}
	}
}


/*
 *  Disks refused because another program has them: the user is told, and the
 *  emulator does not start (both programs, every system; r89)
 */

bool DiskInUseAlert(void)
{
	const char *in_use = SysDisksInUse();
	if (in_use == NULL)
		return false;
#ifdef SHEEPSHAVER
	const std::string me = "ShapeShiftShaver";
#else
	const std::string me = "Basilisk II";
#endif
	const std::string msg = me + " will not start: this disk is already in use by another program, most likely "
		"another emulator that is running now (ShapeShiftShaver, Basilisk II, Ptolemy, SheepShaver):\n\n"
		+ in_use + "\n\nTwo emulators using one disk at the same time would damage it. "
		"Quit the other one first, or use its window.";
	ErrorAlert(msg.c_str());
	return true;
}


/*
 *  Deinitialization
 */

void DiskExit(void)
{
	drive_vec::iterator info, end = drives.end();
	for (info = drives.begin(); info != end; ++info)
		info->close_fh();
	drives.clear();
}


/*
 *  Disk was inserted, flag for mounting
 */

bool DiskMountVolume(void *fh)
{
	drive_vec::iterator info = drives.begin(), end = drives.end();
	while (info != end && info->fh != fh)
		++info;
	if (info != end) {
		if (SysIsDiskInserted(info->fh)) {
			info->read_only = SysIsReadOnly(info->fh);
			check_drive(*info);
			WriteMacInt8(info->status + dsDiskInPlace, 1);	// Inserted removable disk
			WriteMacInt8(info->status + dsWriteProt, info->read_only ? 0xff : 0);
			if (info->start_byte == 0)
				info->num_blocks = uint32(SysGetFileSize(info->fh) / 512);
			WriteMacInt16(info->status + dsDriveSize, info->num_blocks & 0xffff);
			WriteMacInt16(info->status + dsDriveS1, info->num_blocks >> 16);
			info->to_be_mounted = true;
		}
		return true;
	} else
		return false;
}


/*
 *  Mount volumes for which the to_be_mounted flag is set
 *  (called during interrupt time)
 */

static void mount_mountable_volumes(void)
{
	drive_vec::iterator info, end = drives.end();
	for (info = drives.begin(); info != end; ++info) {

		// Disk in drive?
		if (!ReadMacInt8(info->status + dsDiskInPlace)) {

			// No, check if disk was inserted
			if (SysIsDiskInserted(info->fh))
				DiskMountVolume(info->fh);
		}

		// Mount disk if flagged
		if (info->to_be_mounted) {
			D(bug(" mounting drive %d\n", info->num));
			M68kRegisters r;
			r.d[0] = info->num;
			r.a[0] = 7;	// diskEvent
			Execute68kTrap(0xa02f, &r);		// PostEvent()
			info->to_be_mounted = false;
		}
	}
}


/*
 *  Driver Open() routine
 */

int16 DiskOpen(uint32 pb, uint32 dce)
{
	D(bug("DiskOpen\n"));

	// Set up DCE
	WriteMacInt32(dce + dCtlPosition, 0);
	acc_run_called = false;

	// Install drives
	drive_vec::iterator info, end = drives.end();
	for (info = drives.begin(); info != end; ++info) {

		info->num = FindFreeDriveNumber(1);
		info->to_be_mounted = false;

		if (info->fh) {

			// Allocate drive status record
			M68kRegisters r;
			r.d[0] = SIZEOF_DrvSts;
			Execute68kTrap(0xa71e, &r);		// NewPtrSysClear()
			if (r.a[0] == 0)
				continue;
			info->status = r.a[0];
			D(bug(" DrvSts at %08lx\n", info->status));

			// Set up drive status
			WriteMacInt16(info->status + dsQType, hard20);
			WriteMacInt8(info->status + dsInstalled, 1);
			bool disk_in_place = false;
			if (SysIsFixedDisk(info->fh)) {
				WriteMacInt8(info->status + dsDiskInPlace, 8);	// Fixed disk
				disk_in_place = true;
			} else if (SysIsDiskInserted(info->fh)) {
				WriteMacInt8(info->status + dsDiskInPlace, 1);	// Inserted removable disk
				disk_in_place = true;
			}
			if (disk_in_place) {
				D(bug(" disk inserted\n"));
				check_drive(*info);
				WriteMacInt8(info->status + dsWriteProt, info->read_only ? 0x80 : 0);
				if (info->start_byte == 0)
					info->num_blocks = uint32(SysGetFileSize(info->fh) / 512);
				info->to_be_mounted = true;
			}
			D(bug(" %d blocks\n", info->num_blocks));
			WriteMacInt16(info->status + dsDriveSize, info->num_blocks & 0xffff);
			WriteMacInt16(info->status + dsDriveS1, info->num_blocks >> 16);

			// Add drive to drive queue
			D(bug(" adding drive %d\n", info->num));
			r.d[0] = (info->num << 16) | (DiskRefNum & 0xffff);
			r.a[0] = info->status + dsQLink;
			Execute68kTrap(0xa04e, &r);	// AddDrive()
		}
	}
	return noErr;
}


/*
 *  A removable disk that failed because it is gone (a USB disk unplugged
 *  without eject, 0.1.61): the drive is empty now, Mac OS takes the volume
 *  offline, as an ejected floppy, and back when the disk returns (the 1 s
 *  poll mounts it again)
 */

static bool disk_gone(drive_vec::iterator info)
{
	if (SysIsFixedDisk(info->fh) || SysIsDiskInserted(info->fh))
		return false;
	WriteMacInt8(info->status + dsDiskInPlace, 0);
	return true;
}


/*
 *  Driver Prime() routine
 */

int16 DiskPrime(uint32 pb, uint32 dce)
{
	WriteMacInt32(pb + ioActCount, 0);

	// Drive valid and disk inserted?
	drive_vec::iterator info = get_drive_info(ReadMacInt16(pb + ioVRefNum));
	if (info == drives.end())
		return nsDrvErr;
	if (!ReadMacInt8(info->status + dsDiskInPlace))
		return offLinErr;

	// Get parameters
	void *buffer = Mac2HostAddr(ReadMacInt32(pb + ioBuffer));
	size_t length = ReadMacInt32(pb + ioReqCount);
	loff_t position = ReadMacInt32(dce + dCtlPosition);
	if (ReadMacInt16(pb + ioPosMode) & 0x100)	// 64 bit positioning
		position = ((loff_t)ReadMacInt32(pb + ioWPosOffset) << 32) | ReadMacInt32(pb + ioWPosOffset + 4);
	if ((length & 0x1ff) || (position & 0x1ff))
		return paramErr;

	size_t actual = 0;
	if ((ReadMacInt16(pb + ioTrap) & 0xff) == aRdCmd) {

		// Read
		actual = Sys_read(info->fh, buffer, position + info->start_byte, length);
		if (actual != length)
			return disk_gone(info) ? offLinErr : readErr;
		disk_bytes_read += actual;

	} else {

		// Write
		if (info->read_only)
			return wPrErr;
		// r77: on a real drive, never past the end of its partition: a damaged
		// volume that claims more would write over its neighbour
		if (info->device && info->start_byte && position + (loff_t)length > (loff_t)info->num_blocks << 9)
			return paramErr;
		actual = Sys_write(info->fh, buffer, position + info->start_byte, length);
		if (actual != length)
			return disk_gone(info) ? offLinErr : writErr;
		disk_bytes_written += actual;
	}

	// Update ParamBlock and DCE
	WriteMacInt32(pb + ioActCount, actual);
	WriteMacInt32(dce + dCtlPosition, ReadMacInt32(dce + dCtlPosition) + actual);
	return noErr;
}


/*
 *  Driver Control() routine
 */

int16 DiskControl(uint32 pb, uint32 dce)
{
	uint16 code = ReadMacInt16(pb + csCode);
	D(bug("DiskControl %d\n", code));

	// General codes
	switch (code) {
		case 1:		// KillIO
			return noErr;

		case 65: {	// Periodic action (accRun, "insert" disks on startup)
			mount_mountable_volumes();
			WriteMacInt16(dce + dCtlFlags, ReadMacInt16(dce + dCtlFlags) & ~0x2000);	// Disable periodic action
			acc_run_called = true;
			return noErr;
		}
	}

	// Drive valid?
	drive_vec::iterator info = get_drive_info(ReadMacInt16(pb + ioVRefNum));
	if (info == drives.end())
		return nsDrvErr;

	// Drive-specific codes
	switch (code) {
		case 5:		// Verify disk
			if (ReadMacInt8(info->status + dsDiskInPlace) > 0)
				return noErr;
			else
				return offLinErr;

		case 6:		// Format disk
			if (info->read_only)
				return wPrErr;
			else if (ReadMacInt8(info->status + dsDiskInPlace) > 0)
				return noErr;
			else
				return offLinErr;

		case 7:		// Eject disk
			if (ReadMacInt8(info->status + dsDiskInPlace) == 8) {
				// Fixed disk, re-insert
				M68kRegisters r;
				r.d[0] = info->num;
				r.a[0] = 7;	// diskEvent
				Execute68kTrap(0xa02f, &r);		// PostEvent()
			} else if (ReadMacInt8(info->status + dsDiskInPlace) > 0) {
				SysEject(info->fh);
				WriteMacInt8(info->status + dsDiskInPlace, 0);
			}
			return noErr;

		case 21:	// Get drive icon
		case 22:	// Get disk icon
			WriteMacInt32(pb + csParam, DiskIconAddr);
			return noErr;

		case 23:	// Get drive info
			if (ReadMacInt8(info->status + dsDiskInPlace) == 8)
				WriteMacInt32(pb + csParam, 0x0601);	// Unspecified fixed SCSI disk
			else
				WriteMacInt32(pb + csParam, 0x0201);	// Unspecified SCSI disk
			return noErr;

		case 24:	// Get partition size
			if (ReadMacInt8(info->status + dsDiskInPlace) > 0) {
				WriteMacInt32(pb + csParam, info->num_blocks);
				return noErr;
			} else
				return offLinErr;

		default:
			printf("WARNING: Unknown DiskControl(%d)\n", code);
			return controlErr;
	}
}


/*
 *  Driver Status() routine
 */

int16 DiskStatus(uint32 pb, uint32 dce)
{
	drive_vec::iterator info = get_drive_info(ReadMacInt16(pb + ioVRefNum));
	uint16 code = ReadMacInt16(pb + csCode);
	D(bug("DiskStatus %d\n", code));

	// General codes (we can get these even if the drive was invalid)
	switch (code) {
		case 43: {	// Driver gestalt
			uint32 sel = ReadMacInt32(pb + csParam);
			D(bug(" driver gestalt %c%c%c%c\n", sel >> 24, sel >> 16,  sel >> 8, sel));
			switch (sel) {
				case FOURCC('v','e','r','s'):	// Version
					WriteMacInt32(pb + csParam + 4, 0x01008000);
					break;
				case FOURCC('d','e','v','t'):	// Device type
					if (info != drives.end()) {
						if (ReadMacInt8(info->status + dsDiskInPlace) == 8)
							WriteMacInt32(pb + csParam + 4, FOURCC('d','i','s','k'));
						else
							WriteMacInt32(pb + csParam + 4, FOURCC('r','d','s','k'));
					} else
						WriteMacInt32(pb + csParam + 4, FOURCC('d','i','s','k'));
					break;
				case FOURCC('i','n','t','f'):	// Interface type
					WriteMacInt32(pb + csParam + 4, EMULATOR_ID_4);
					break;
				case FOURCC('s','y','n','c'):	// Only synchronous operation?
					WriteMacInt32(pb + csParam + 4, 0x01000000);
					break;
				case FOURCC('b','o','o','t'):	// Boot ID
					if (info != drives.end())
						WriteMacInt16(pb + csParam + 4, info->num);
					else
						WriteMacInt16(pb + csParam + 4, 0);
					WriteMacInt16(pb + csParam + 6, (uint16)DiskRefNum);
					break;
				case FOURCC('w','i','d','e'):	// 64-bit access supported?
					WriteMacInt16(pb + csParam + 4, 0x0100);
					break;
				case FOURCC('p','u','r','g'):	// Purge flags
					WriteMacInt32(pb + csParam + 4, 0);
					break;
				case FOURCC('e','j','e','c'):	// Eject flags
					WriteMacInt32(pb + csParam + 4, 0x00030003);	// Don't eject on shutdown/restart
					break;
				case FOURCC('f','l','u','s'):	// Flush flags
					WriteMacInt16(pb + csParam + 4, 0);
					break;
				case FOURCC('v','m','o','p'):	// Virtual memory attributes
					WriteMacInt32(pb + csParam + 4, 0);	// Drive not available for VM
					break;
				default:
					return statusErr;
			}
			return noErr;
		}
	}

	// Drive valid?
	if (info == drives.end())
		return nsDrvErr;

	// Drive-specific codes
	switch (code) {
		case 8:		// Get drive status
			Mac2Mac_memcpy(pb + csParam, info->status, 22);
			return noErr;

		case 44: // get startup partition status: http://developer.apple.com/documentation/Hardware/DeviceManagers/ata/ata_ref/ATA.21.html
			printf("WARNING: DiskStatus(44:'get startup partition status') Not Implemented\n");
			return statusErr;

		case 45: // get partition write protect status: http://developer.apple.com/documentation/Hardware/DeviceManagers/ata/ata_ref/ATA.23.html
			printf("WARNING: DiskStatus(45:'get partition write protect status') Not Implemented\n");
			return statusErr;

		case 46: // get partition mount status: http://developer.apple.com/documentation/Hardware/DeviceManagers/ata/ata_ref/ATA.22.html
			printf("WARNING: DiskStatus(46:'get partition mount status') Not Implemented\n");
			return statusErr;

		case 70: // get power mode status: http://developer.apple.com/documentation/Hardware/DeviceManagers/ata/ata_ref/ATA.24.html
			printf("WARNING: DiskStatus(70:'get power mode status') Not Implemented\n");
			return statusErr;

		case 6:		// list of the formats a floppy drive could give this disk: none (issue 20 asked what the warning meant)
			return statusErr;

		default:
			printf("WARNING: Unknown DiskStatus(%d)\n", code);
			return statusErr;
	}
}


/*
 *  Driver interrupt routine (1Hz) - check for volumes to be mounted
 */

void DiskInterrupt(void)
{
	if (!acc_run_called)
		return;

	mount_mountable_volumes();
}
