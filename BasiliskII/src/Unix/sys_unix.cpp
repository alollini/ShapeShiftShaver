/*
 *  sys_unix.cpp - System dependent routines, Unix implementation
 *
 *  Basilisk II (C) Christian Bauer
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

#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <fcntl.h>
#include <errno.h>
#include <ctype.h>
#include <string>
#include <time.h>
#include <sys/wait.h>

#ifdef HAVE_AVAILABILITYMACROS_H
#include <AvailabilityMacros.h>
#endif

#ifdef __linux__
#include <sys/mount.h>
#include <linux/cdrom.h>
#include <linux/fd.h>
#include <linux/major.h>
#include <linux/kdev_t.h>
#include <dirent.h>
#include <limits.h>
#endif

#if defined(__FreeBSD__) || defined(__NetBSD__)
#include <sys/cdio.h>
#endif

#if defined __APPLE__ && defined __MACH__
#include <sys/disk.h>
#if (defined AQUA || defined HAVE_FRAMEWORK_COREFOUNDATION)
#ifndef __MACOSX__
#define __MACOSX__ MAC_OS_X_VERSION_MIN_REQUIRED
#endif
#endif
#endif

#include "main.h"
#include "macos_util.h"
#include "prefs.h"
#include "user_strings.h"
#include "sys.h"
#include "disk_unix.h"
#include "usbdisk_unix.h"			// a real disk plugged in during a session (0.1.61)

#if defined(BINCUE)
#include "bincue.h"
#endif



#define DEBUG 0
#include "debug.h"

static disk_factory *disk_factories[] = {
#ifndef STANDALONE_GUI
	disk_sparsebundle_factory,
#if defined(HAVE_LIBVHD)
	disk_vhd_factory,
#endif
#endif
	NULL
};

// File handles are pointers to these structures
struct mac_file_handle {
	char *name;	        // Copy of device/file name
	int fd;

	bool is_file;		// Flag: plain file or /dev/something?
	bool is_floppy;		// Flag: floppy device
	bool is_cdrom;		// Flag: CD-ROM device
	bool read_only;		// Copy of Sys_open() flag

	loff_t start_byte;	// Size of file header (if any)
	loff_t file_size;	// Size of file data (only valid if is_file is true)

	bool is_media_present;		// Flag: media is inserted and available
	disk_generic *generic_disk;

	// ShapeShiftShaver 0.1.61: setting "usbdisk", a real disk that comes
	// and goes (usbdisk_unix.h); fd is -1 while it is not plugged in
	usb_disk *usb;
	bool usb_force_ro;	// "*" before the setting: read-only anyway

	// ShapeShiftShaver 0.1.20: the image file this handle opened (writable
	// plain files), to notice another program replacing, moving or deleting
	// it while Mac OS uses it (see SysCheckReplacedDisks)
	bool img_watch;		// dev/ino valid
	bool img_replaced;	// noticed (warned once); a copy is saved at quit
	char *img_rescue;	// where that copy goes (malloc'd)
	dev_t img_dev;
	ino_t img_ino;

#if defined(__linux__)
	int cdrom_cap;		// CD-ROM capability flags (only valid if is_cdrom is true)
#elif defined(__FreeBSD__)
	struct ioc_capability cdrom_cap;
#elif defined(__APPLE__) && defined(__MACH__)
	char *ioctl_name;	// For CDs on OS X - a device for special ioctls
	int ioctl_fd;
#endif

#if defined(BINCUE)
	bool is_bincue;		// Flag: BIN CUE file
	void *bincue_fd;
	void *cdda;			// r79: an audio CD in the drive, played by this computer
	bool cd_volume_set;	// what Mac OS asked for before that
	uint8 cd_left, cd_right;
#endif
};

// Open file handles
struct open_mac_file_handle {
	mac_file_handle *fh;
	open_mac_file_handle *next;
};
static open_mac_file_handle *open_mac_file_handles = NULL;

// File handle of first floppy drive (for SysMountFirstFloppy())
static mac_file_handle *first_floppy = NULL;

// Disk images refused because another program holds them (0.1.20)
static std::string disks_in_use;

// Prototypes
#if defined(BINCUE)
static void cdda_drop(mac_file_handle *fh);
#endif
static void cdrom_close(mac_file_handle *fh);
static bool cdrom_open(mac_file_handle *fh, const char *path = NULL);


/*
 *  Initialization
 */

void SysInit(void)
{
#if defined __MACOSX__
	extern void DarwinSysInit(void);
	DarwinSysInit();
#endif
}


/*
 *  Deinitialization
 */

void SysExit(void)
{
#if defined __MACOSX__
	extern void DarwinSysExit(void);
	DarwinSysExit();
#endif
}


/*
 *  Manage open file handles
 */

static void sys_add_mac_file_handle(mac_file_handle *fh)
{
	open_mac_file_handle *p = new open_mac_file_handle;
	p->fh = fh;
	p->next = open_mac_file_handles;
	open_mac_file_handles = p;
}

static void sys_remove_mac_file_handle(mac_file_handle *fh)
{
	open_mac_file_handle *p = open_mac_file_handles;
	open_mac_file_handle *q = NULL;

	while (p) {
		if (p->fh == fh) {
			if (q)
				q->next = p->next;
			else
				open_mac_file_handles = p->next;
			delete p;
			break;
		}
		q = p;
		p = p->next;
	}
}


/*
 *  Account for media that has just arrived
 */

void SysMediaArrived(const char *path, int type)
{
	// Replace the "cdrom" entry (we are polling, it's unique)
	if (type == MEDIA_CD && !PrefsFindBool("nocdrom"))
		PrefsReplaceString("cdrom", path);

	// Wait for media to be available for reading
	if (open_mac_file_handles) {
		const int MAX_WAIT = 5;
		for (int i = 0; i < MAX_WAIT; i++) {
			if (access(path, R_OK) == 0)
				break;
			switch (errno) {
			case ENOENT: // Unlikely
			case EACCES: // MacOS X is mounting the media
				sleep(1);
				continue;
			}
			printf("WARNING: Cannot access %s (%s)\n", path, strerror(errno));
			return;
		}
	}

	for (open_mac_file_handle *p = open_mac_file_handles; p != NULL; p = p->next) {
		mac_file_handle * const fh = p->fh;

		// Re-open CD-ROM device
		if (fh->is_cdrom && type == MEDIA_CD) {
			cdrom_close(fh);
			if (cdrom_open(fh, path)) {
				fh->is_media_present = true;
				MountVolume(fh);
			}
		}
	}
}


/*
 *  Account for media that has just been removed
 */

void SysMediaRemoved(const char *path, int type)
{
	if ((type & MEDIA_REMOVABLE) != MEDIA_CD)
		return;

	for (open_mac_file_handle *p = open_mac_file_handles; p != NULL; p = p->next) {
		mac_file_handle * const fh = p->fh;

		// Mark media as not available
		if (!fh->is_cdrom || !fh->is_media_present)
			continue;
		if (fh->name && strcmp(fh->name, path) == 0) {
			fh->is_media_present = false;
			break;
		}
#if defined __MACOSX__
		if (fh->ioctl_name && strcmp(fh->ioctl_name, path) == 0) {
			fh->is_media_present = false;
			break;
		}
#endif
	}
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
#if defined(__linux__)
	DIR *fd_dir = opendir("/dev/floppy");
	if (fd_dir) {
		struct dirent *floppy_dev;
		while ((floppy_dev = readdir(fd_dir)) != NULL) {
			if (strstr(floppy_dev->d_name, "u1440") != NULL) {
				char fd_dev[20];
				snprintf(fd_dev, sizeof(fd_dev), "/dev/floppy/%s", floppy_dev->d_name);	// was sprintf into 20 bytes (0.1.50)
				PrefsAddString("floppy", fd_dev);
			}
		}
		closedir(fd_dir);
	} else {
		PrefsAddString("floppy", "/dev/fd0");
		PrefsAddString("floppy", "/dev/fd1");
	}
#elif defined(__NetBSD__)
	PrefsAddString("floppy", "/dev/fd0a");
	PrefsAddString("floppy", "/dev/fd1a");
#elif defined(__APPLE__) && defined(__MACH__)
  #if defined(AQUA) || defined(HAVE_FRAMEWORK_COREFOUNDATION)
	extern	void DarwinAddFloppyPrefs(void);

	DarwinAddFloppyPrefs();
  #else
	// Until I can convince the other guys that my Darwin code is useful,
	// we just add something safe (a non-existent device):
	PrefsAddString("floppy", "/dev/null");
  #endif
#else
	PrefsAddString("floppy", "/dev/fd0");
	PrefsAddString("floppy", "/dev/fd1");
#endif
}


/*
 *  This gets called when no "disk" prefs items are found
 *  It scans for available HFS volumes and adds appropriate prefs items
 *	On OS X, we could do the same, but on an OS X machine I think it is
 *	very unlikely that any mounted volumes would contain a system which
 *	is old enough to boot a 68k Mac, so we just do nothing here for now.
 */

void SysAddDiskPrefs(void)
{
#ifdef __linux__
	FILE *f = fopen("/etc/fstab", "r");
	if (f) {
		char line[256];
		while(fgets(line, 255, f)) {
			// Read line
			int len = strlen(line);
			if (len == 0 || line[0] == '#')
				continue;
			line[len-1] = 0;

			// Parse line
			char *dev = NULL, *mnt_point = NULL, *fstype = NULL;
			if (sscanf(line, "%ms %ms %ms", &dev, &mnt_point, &fstype) == 3) {
				if (strcmp(fstype, "hfs") == 0)
					PrefsAddString("disk", dev);
			}
			free(dev); free(mnt_point); free(fstype);
		}
		fclose(f);
	}
#endif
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

#if defined(__linux__)
	if (access("/dev/.devfsd", F_OK) < 0)
		PrefsAddString("cdrom", "/dev/cdrom");
	else {
		DIR *cd_dir = opendir("/dev/cdroms");
		if (cd_dir) {
			struct dirent *cdrom_dev;
			while ((cdrom_dev = readdir(cd_dir)) != NULL) {
				if (strcmp(cdrom_dev->d_name, ".") != 0 && strcmp(cdrom_dev->d_name, "..") != 0) {
					char cd_dev[20];
					snprintf(cd_dev, sizeof(cd_dev), "/dev/cdroms/%s", cdrom_dev->d_name);	// was sprintf into 20 bytes (0.1.50)
					PrefsAddString("cdrom", cd_dev);
				}
			}
			closedir(cd_dir);
		}
	}
#elif defined __FreeBSD__
	if (access("/cdrom", F_OK) == 0)
		PrefsAddString("cdrom", "/cdrom");
#elif defined __MACOSX__
	// There is no predefined path for CD-ROMs on MacOS X. Rather, we
	// define a single fake CD-ROM entry for the emulated MacOS.
	// XXX this means we handle only CD-ROM drive at a time, wherever
	// the disk is, the latest one is used.
	PrefsAddString("cdrom", "/dev/poll/cdrom");
#elif defined(__FreeBSD__) || defined(__NetBSD__)
	PrefsAddString("cdrom", "/dev/cd0c");
#endif
}


/*
 *  Add default serial prefs (must be added, even if no ports present)
 */

void SysAddSerialPrefs(void)
{
#if defined(__linux__)
	if (access("/dev/.devfsd", F_OK) < 0) {
		PrefsAddString("seriala", "/dev/ttyS0");
		PrefsAddString("serialb", "/dev/ttyS1");
	} else {
		PrefsAddString("seriala", "/dev/tts/0");
		PrefsAddString("serialb", "/dev/tts/1");
	}
#elif defined(__FreeBSD__)
	PrefsAddString("seriala", "/dev/cuau0");
	PrefsAddString("serialb", "/dev/cuau1");
#elif defined(__NetBSD__)
	PrefsAddString("seriala", "/dev/tty00");
	PrefsAddString("serialb", "/dev/tty01");
#elif defined(__APPLE__) && defined(__MACH__)
  #if defined(AQUA) || defined(HAVE_FRAMEWORK_COREFOUNDATION)
	extern	void DarwinAddSerialPrefs(void);

	DarwinAddSerialPrefs();
  #else
	// Until I can convince the other guys that my Darwin code is useful,
	// we just add something safe (non-existent devices):
	PrefsAddString("seriala", "/dev/null");
	PrefsAddString("serialb", "/dev/null");
  #endif
#endif
}


/*
 *  Open CD-ROM device and initialize internal data
 */

static bool cdrom_open_1(mac_file_handle *fh)
{
#if defined __MACOSX__
	// In OS X, the device name is OK for sending ioctls to,
	// but not for reading raw CDROM data from.
	// (it seems to have extra data padded in)
	//
	// So, we keep the already opened file handle,
	// and open a slightly different file for CDROM data 
	//
	fh->ioctl_fd = fh->fd;
	fh->ioctl_name = fh->name;
	fh->fd = -1;
	fh->name = (char *)malloc(strlen(fh->ioctl_name) + 3);
	if (fh->name) {
		strcpy(fh->name, fh->ioctl_name);
		strcat(fh->name, "s1");
		fh->fd = open(fh->name, O_RDONLY, O_NONBLOCK);
	}
	if (fh->ioctl_fd < 0)
		return false;
#endif
	return true;
}

bool cdrom_open(mac_file_handle *fh, const char *path)
{
	if (path)
		fh->name = strdup(path);
	fh->fd = open(fh->name, O_RDONLY, O_NONBLOCK);
	fh->start_byte = 0;
	if (!cdrom_open_1(fh))
		return false;
	return fh->fd >= 0;
}


/*
 *  Close a CD-ROM device
 */

void cdrom_close(mac_file_handle *fh)
{

	if (fh->fd >= 0) {
		close(fh->fd);
		fh->fd = -1;
	}
	if (fh->name) {
		free(fh->name);
		fh->name = NULL;
	}
#if defined __MACOSX__
	if (fh->ioctl_fd >= 0) {
		close(fh->ioctl_fd);
		fh->ioctl_fd = -1;
	}
	if (fh->ioctl_name) {
		free(fh->ioctl_name);
		fh->ioctl_name = NULL;
	}
#endif
}


/*
 *  Check if device is a mounted volume, or a whole disk with a mounted
 *  partition; get the mount name (256 bytes)
 */

static bool is_drive_mounted(const char *dev_name, char *mount_name)
{
#ifdef __linux__
	// r77: the device itself, not a link to it: "/dev/disk/by-label/..." was
	// not found here, and its volume then written by two systems at once
	char *dev = realpath(dev_name, NULL);
	FILE *f = dev ? fopen("/proc/mounts", "r") : NULL;
	bool found = false;
	if (f) {
		const size_t n = strlen(dev);
		const bool digit = n > 0 && isdigit((uint8)dev[n - 1]);
		char line[1024];
		while (!found && fgets(line, sizeof(line), f)) {
			if (strncmp(line, dev, n) != 0)
				continue;
			// r77: "/dev/sda" is in use when "/dev/sda1" is, "/dev/sda1" is not
			// when "/dev/sda10" is; "/dev/nvme0n1p2" belongs to "/dev/nvme0n1"
			const char *q = line + n;
			if (*q != ' ' && !(digit ? *q == 'p' && isdigit((uint8)q[1]) : isdigit((uint8)*q)))
				continue;
			q = strchr(q, ' ');
			if (!q)
				continue;
			// The name of the folder; a space in it is written \040
			int k = 0;
			for (q++; *q && *q != ' ' && k < 255; k++) {
				if (q[0] == '\\' && q[1] >= '0' && q[1] <= '3' && q[2] && q[3]) {
					mount_name[k] = ((q[1] - '0') << 6) | ((q[2] - '0') << 3) | (q[3] - '0');
					q += 4;
				} else
					mount_name[k] = *q++;
			}
			mount_name[k] = 0;
			found = true;
		}
		fclose(f);
	}
	free(dev);
	return found;
#else
	return false;
#endif
}

// "umount" started directly (r77): through a shell, as before, the name of a
// volume could hold a command
static bool unmount_volume(const char *mount_name)
{
	const pid_t pid = fork();
	if (pid == 0) {
		execlp("umount", "umount", "--", mount_name, (char *)NULL);
		_exit(127);
	}
	int status = -1;
	while (pid > 0 && waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
	return pid > 0 && status == 0;
}


/*
 *  Open file/device, create new file handle (returns NULL on error)
 */
 
static mac_file_handle *open_filehandle(const char *name)
{
		mac_file_handle *fh = new mac_file_handle;
		memset(fh, 0, sizeof(mac_file_handle));
		fh->name = strdup(name);
		fh->fd = -1;
		fh->generic_disk = NULL;
#if defined __MACOSX__
		fh->ioctl_fd = -1;
		fh->ioctl_name = NULL;
#endif
		return fh;
}

/*
 *  One emulator per disk image (ShapeShiftShaver 0.1.20). Two emulators
 *  writing the same image would damage it (each keeps its own idea of the
 *  volume). A writer locks the file exclusively, a reader shared, so several
 *  may share a read-only image. flock() locks live in the kernel and end with
 *  the process (quit, crash, power loss): never left behind on the disk.
 *  Upstream SheepShaver on macOS takes the same lock (O_EXLOCK), so the two
 *  exclude each other there. Other programs (Dropbox) do not ask for locks:
 *  see SysCheckReplacedDisks.
 */

static bool lock_image(int fd, bool read_only, const char *name)
{
	if (flock(fd, (read_only ? LOCK_SH : LOCK_EX) | LOCK_NB) == 0)
		return true;
	if (errno != EWOULDBLOCK)	// no locks on this file system (some network shares)
		return true;
	if (!disks_in_use.empty())
		disks_in_use += "\n";
	disks_in_use += name;
	printf("WARNING: %s is in use by another emulator, not opened\n", name);
	return false;
}

// Names of the disks refused above, one per line (NULL: none)
const char *SysDisksInUse(void)
{
	return disks_in_use.empty() ? NULL : disks_in_use.c_str();
}

void *Sys_open(const char *name, bool read_only, bool is_cdrom)
{
	bool is_file = strncmp(name, "/dev/", 5) != 0;
#if defined(__FreeBSD__)
	                // SCSI                             IDE
	is_cdrom |= strncmp(name, "/dev/cd", 7) == 0 || strncmp(name, "/dev/acd", 8) == 0;
#else
	is_cdrom |= strncmp(name, "/dev/cd", 7) == 0;
#endif
	bool is_floppy = strncmp(name, "/dev/fd", 7) == 0;

	bool is_polled_media = strncmp(name, "/dev/poll/", 10) == 0;
	if (is_floppy) // Floppy open fails if there's no disk inserted
		is_polled_media = true;

#if defined __MACOSX__
	// There is no set filename in /dev which is the cdrom,
	// so we have to see if it is any of the devices that we found earlier
	{
		int index = 0;
		const char *str;
		while ((str = PrefsFindString("cdrom", index++)) != NULL) {
			if (is_polled_media || strcmp(str, name) == 0) {
				is_cdrom = true;
				read_only = true;
				break;
			}
		}
	}
#endif

	D(bug("Sys_open(%s, %s)\n", name, read_only ? "read-only" : "read/write"));

	// A real disk that may come and go (0.1.61): watched, opened when it comes
	if (strncmp(name, "usb:", 4) == 0) {
		if (!name[4])
			return NULL;
		mac_file_handle *fh = open_filehandle(name);
		fh->usb = usb_disk_new(name + 4);
		fh->usb_force_ro = read_only;
		fh->read_only = read_only;
		sys_add_mac_file_handle(fh);
		return fh;
	}

	// Check if write access is allowed, set read-only flag if not
	if (!read_only && access(name, W_OK))
		read_only = true;

	// Print warning message and eventually unmount drive when this is an HFS volume mounted under Linux (double mounting will corrupt the volume)
	// (r77: every mounted partition of a whole disk, not only the first)
	char mount_name[256];
	for (int tries = 0; !is_file && !read_only && is_drive_mounted(name, mount_name); tries++) {
		char str[512];
		if (tries == 0) {
			snprintf(str, sizeof(str), GetString(STR_VOLUME_IS_MOUNTED_WARN), mount_name);
			WarningAlert(str);
		}
		if (tries == 32 || !unmount_volume(mount_name)) {
			snprintf(str, sizeof(str), GetString(STR_CANNOT_UNMOUNT_WARN), mount_name);
			WarningAlert(str);
			return NULL;
		}
	}

	// Open file/device

#if defined(BINCUE)
	void *binfd = open_bincue(name);
	if (binfd) {
		mac_file_handle *fh = open_filehandle(name);
		D(bug("opening %s as bincue\n", name));
		fh->bincue_fd = binfd;
		fh->is_bincue = true;
		fh->read_only = true;
		fh->is_media_present = true;
		sys_add_mac_file_handle(fh);
		return fh;
	}
#endif


	for (int i = 0; disk_factories[i]; ++i) {
		disk_factory *f = disk_factories[i];
		disk_generic *generic;
		disk_generic::status st = f(name, read_only, &generic);
		if (st == disk_generic::DISK_INVALID)
			return NULL;
		if (st == disk_generic::DISK_VALID) {
			mac_file_handle *fh = open_filehandle(name);
			fh->generic_disk = generic;
			fh->file_size = generic->size();
			fh->read_only = generic->is_read_only();
			fh->is_media_present = true;
			sys_add_mac_file_handle(fh);
			return fh;
		}
	}

	int open_flags = (read_only ? O_RDONLY : O_RDWR);
#if defined(__linux__) || defined(__FreeBSD__) || defined(__NetBSD__) || defined(__MACOSX__)
	open_flags |= (is_cdrom ? O_NONBLOCK : 0);
#endif
#ifdef O_CLOEXEC
	open_flags |= O_CLOEXEC;		// not inherited by a program started from here
#endif
	int fd = open(name, open_flags);
	if (fd < 0 && !read_only) {
		// Read-write failed, try read-only
		read_only = true;
		fd = open(name, (open_flags & ~O_ACCMODE) | O_RDONLY);
	}
	// One emulator per disk image (0.1.20; upstream locked on macOS only,
	// always exclusively, and skipped a locked disk without a word)
	if (fd >= 0 && is_file && !lock_image(fd, read_only, name)) {
		close(fd);
		return NULL;
	}
	if (fd >= 0 || is_polled_media) {
		mac_file_handle *fh = open_filehandle(name);
		fh->fd = fd;
		fh->is_file = is_file;
		fh->read_only = read_only;
		fh->is_floppy = is_floppy;
		fh->is_cdrom = is_cdrom;
		if (fh->is_file) {
			fh->is_media_present = true;
			struct stat st;
			if (!read_only && fstat(fd, &st) == 0) {
				fh->img_dev = st.st_dev;
				fh->img_ino = st.st_ino;
				fh->img_watch = true;
			}
			// Detect disk image file layout
			loff_t size = 0;
			size = lseek(fd, 0, SEEK_END);
			uint8 data[256] = {0};
			lseek(fd, 0, SEEK_SET);
			if (read(fd, data, 256) < 0) {}		// then the size alone decides
			FileDiskLayout(size, data, fh->start_byte, fh->file_size);
		} else {
			struct stat st;
			if (fstat(fd, &st) == 0) {
				fh->is_media_present = true;
				if (S_ISBLK(st.st_mode)) {
					fh->is_cdrom = is_cdrom;
#if defined(__linux__)
					fh->is_floppy = (MAJOR(st.st_rdev) == FLOPPY_MAJOR);
#ifdef CDROM_GET_CAPABILITY
					if (is_cdrom) {
						fh->cdrom_cap = ioctl(fh->fd, CDROM_GET_CAPABILITY);
						if (fh->cdrom_cap < 0)
							fh->cdrom_cap = 0;
					}
#endif
#elif defined(__FreeBSD__)
					fh->is_floppy = ((st.st_rdev >> 16) == 2);
#ifdef CDIOCCAPABILITY
					if (is_cdrom) {
						if (ioctl(fh->fd, CDIOCCAPABILITY, &fh->cdrom_cap) < 0)
							memset(&fh->cdrom_cap, 0, sizeof(fh->cdrom_cap));
					}
#endif
#elif defined(__NetBSD__)
					fh->is_floppy = ((st.st_rdev >> 16) == 2);
#endif
				}
#if defined __MACOSX__
				if (is_cdrom) {
					fh->is_cdrom = true;
					fh->is_floppy = false;
					if (cdrom_open_1(fh))
						fh->is_media_present = true;
				}
#endif
			}
		}
		if (fh->is_floppy && first_floppy == NULL)
			first_floppy = fh;
		sys_add_mac_file_handle(fh);
		return fh;
	} else {
		printf("WARNING: Cannot open %s (%s)\n", name, strerror(errno));
		return NULL;
	}
}


/*
 *  Close file/device, delete file handle
 */

void Sys_close(void *arg)
{
	mac_file_handle *fh = (mac_file_handle *)arg;
	if (!fh)
		return;

	sys_remove_mac_file_handle(fh);

#if defined(BINCUE)
	if (fh->is_bincue)
		close_bincue(fh->bincue_fd);
	cdda_drop(fh);
#endif
	if (fh->generic_disk)
		delete fh->generic_disk;

	if (fh->usb) {				// flushed and closed (the watcher lives on)
		usb_disk_close(fh->usb, fh->fd);
		fh->fd = -1;
	}
	if (fh->is_cdrom)
		cdrom_close(fh);
	if (fh->fd >= 0) {
		// Mac OS has written everything: have the host put it on the drive
		// before we quit (0.1.20; a power cut right after quitting kept
		// whatever the host had not written yet)
		if (fh->is_file && !fh->read_only) {
#ifdef F_FULLFSYNC
			if (fcntl(fh->fd, F_FULLFSYNC) < 0)		// macOS: fsync() leaves it in the drive's cache
#endif
				fsync(fh->fd);
		}
		close(fh->fd);
	}
	if (fh->name)
		free(fh->name);
	free(fh->img_rescue);
	delete fh;
}


/*
 *  A USB disk's message for the user, once (shown by the screen code, which
 *  may open windows; 0.1.61), or NULL
 */

const char *SysDiskNotice(void)
{
	static std::string shown;
	for (open_mac_file_handle *p = open_mac_file_handles; p; p = p->next)
		if (p->fh->usb && usb_disk_note(p->fh->usb, shown))
			return shown.c_str();
	return NULL;
}


/*
 *  A disk image replaced, moved or deleted by another program while Mac OS
 *  uses it (ShapeShiftShaver 0.1.20). A sync service such as Dropbox puts a
 *  newer version in place by renaming a new file over the old one: the
 *  emulator keeps writing to the old file, which disappears when it is
 *  closed, and with it the work done since. Checked every few seconds
 *  (SheepShaver emul_op.cpp): warn once, at once; at quit
 *  (SysRescueReplacedDisks) the old file's content is saved next to the
 *  original name. The file now at the original name is never touched.
 */

static bool image_replaced(mac_file_handle *fh)
{
	struct stat st;
	if (stat(fh->name, &st) < 0)
		return errno == ENOENT || errno == ENOTDIR;	// not on a read error
	return st.st_dev != fh->img_dev || st.st_ino != fh->img_ino;
}

// "<folder>/Work (rescued 2026-12-06 10.33.07).dsk" for "<folder>/Work.dsk"
static char *rescue_name(const char *name)
{
	std::string n = name, ext;
	size_t slash = n.rfind('/'), dot = n.rfind('.');
	if (dot != std::string::npos && (slash == std::string::npos || dot > slash + 1)) {
		ext = n.substr(dot);
		n.erase(dot);
	}
	char stamp[64];
	time_t t = time(NULL);
	strftime(stamp, sizeof(stamp), " (rescued %Y-%m-%d %H.%M.%S)", localtime(&t));
	return strdup((n + stamp + ext).c_str());
}

void SysCheckReplacedDisks(void)
{
	for (open_mac_file_handle *p = open_mac_file_handles; p != NULL; p = p->next) {
		mac_file_handle *fh = p->fh;
		if (!fh->img_watch || fh->img_replaced || !image_replaced(fh))
			continue;
		fh->img_replaced = true;
		fh->img_rescue = rescue_name(fh->name);
		std::string msg = std::string("Another program replaced, moved or deleted this disk image "
			"while Mac OS is using it (a sync service such as Dropbox?):\n\n") + fh->name +
			"\n\nYour work is not lost: ShapeShiftShaver keeps using the file it opened. "
			"When you quit, it saves that file next to the original as:\n\n" + fh->img_rescue +
			"\n\nFinish what you are doing and shut down Mac OS soon. The file now at the "
			"original name is left as the other program put it.";
		printf("WARNING: %s replaced while in use\n", fh->name);
		WarningAlert(msg.c_str());
	}
}

static bool copy_image(int fd, const char *dst, std::string &err)
{
	int out = open(dst, O_WRONLY | O_CREAT | O_EXCL, 0644);
	if (out < 0) {
		err = strerror(errno);
		return false;
	}
	const size_t chunk = 1 << 20;
	char *buf = (char *)malloc(chunk);
	off_t pos = 0;
	bool ok = buf != NULL;
	while (ok) {
		ssize_t n = pread(fd, buf, chunk, pos);
		if (n == 0)
			break;
		if (n < 0) {
			if (errno == EINTR)
				continue;
			err = strerror(errno);
			ok = false;
			break;
		}
		for (ssize_t done = 0; done < n; ) {
			ssize_t w = write(out, buf + done, n - done);
			if (w < 0 && errno == EINTR)
				continue;
			if (w <= 0) {
				err = strerror(errno);
				ok = false;
				break;
			}
			done += w;
		}
		pos += n;
	}
	free(buf);
	if (ok && fsync(out) < 0) {
		err = strerror(errno);
		ok = false;
	}
	close(out);
	return ok;
}

// At quit, before the window goes (SheepShaver main.cpp ExitAll)
void SysRescueReplacedDisks(void)
{
	for (open_mac_file_handle *p = open_mac_file_handles; p != NULL; p = p->next) {
		mac_file_handle *fh = p->fh;
		if (!fh->img_watch || fh->fd < 0)
			continue;
		if (!fh->img_replaced && !image_replaced(fh))
			continue;
		if (!fh->img_rescue)
			fh->img_rescue = rescue_name(fh->name);
		std::string err, msg;
		bool ok = copy_image(fh->fd, fh->img_rescue, err);
		const char *home = getenv("HOME");
		if (!ok && home && *home) {		// that folder is gone or read-only: the home folder
			const char *base = strrchr(fh->img_rescue, '/');
			std::string alt = std::string(home) + "/" + (base ? base + 1 : fh->img_rescue);
			std::string err2;
			if (copy_image(fh->fd, alt.c_str(), err2)) {
				free(fh->img_rescue);
				fh->img_rescue = strdup(alt.c_str());
				ok = true;
			}
		}
		if (ok)
			msg = std::string("The disk image Mac OS was using had been replaced by another program. "
				"Its content, with your work, is saved as:\n\n") + fh->img_rescue +
				"\n\nThe file at the original name is the other program's version:\n\n" + fh->name +
				"\n\nCompare them before you delete either.";
		else
			msg = std::string("The disk image Mac OS was using had been replaced by another program, "
				"and ShapeShiftShaver could not save its content as:\n\n") + fh->img_rescue +
				"\n\n(" + err + ")";
		printf("%s\n", msg.c_str());
		WarningAlert(msg.c_str());
		fh->img_watch = false;		// once
	}
}


/*
 *  A USB disk's read or write (0.1.61): whole, or the disk's fault. A
 *  failure with the disk gone closes it: the driver then sees no disk in
 *  the drive and Mac OS takes the volume offline, back when it returns.
 */

extern uint64 usb_io_n[2], usb_io_bytes[2], usb_io_us[2], usb_io_max_us[2];	// disk.cpp (profiles)

static size_t usb_io(mac_file_handle *fh, void *buffer, loff_t offset, size_t length, bool write_it)
{
	if (fh->fd < 0)
		return 0;
	struct timespec t0, t1;
	clock_gettime(CLOCK_MONOTONIC, &t0);
	size_t done = 0;
	while (done < length) {
		const ssize_t n = write_it ? pwrite(fh->fd, (char *)buffer + done, length - done, offset + done)
		                           : pread(fh->fd, (char *)buffer + done, length - done, offset + done);
		if (n > 0) {
			done += n;
			continue;
		}
		if (n < 0 && errno == EINTR)
			continue;
		const int e = n < 0 ? errno : EIO;
		media_event("USB disk: %s at %llu failed (%s)", write_it ? "write" : "read", (unsigned long long)offset,
		            strerror(e));
		if (!usb_disk_present(fh->usb)) {
			usb_disk_lost(fh->usb, fh->fd);
			fh->fd = -1;
			fh->is_media_present = false;
		}
		break;
	}
	if (write_it && done)
		usb_disk_wrote(fh->usb);
	clock_gettime(CLOCK_MONOTONIC, &t1);
	const uint64 us = (uint64)(t1.tv_sec - t0.tv_sec) * 1000000 + (t1.tv_nsec - t0.tv_nsec) / 1000;
	usb_io_n[write_it]++;
	usb_io_bytes[write_it] += done;
	usb_io_us[write_it] += us;
	if (us > usb_io_max_us[write_it])
		usb_io_max_us[write_it] = us;
	return done;
}


/*
 *  Read "length" bytes from file/device, starting at "offset", to "buffer",
 *  returns number of bytes read (or 0)
 */

size_t Sys_read(void *arg, void *buffer, loff_t offset, size_t length)
{
	mac_file_handle *fh = (mac_file_handle *)arg;
	if (!fh)
		return 0;

#if defined(BINCUE)
	if (fh->is_bincue)
		return read_bincue(fh->bincue_fd, buffer, offset, length);
#endif

	if (fh->generic_disk)
		return fh->generic_disk->read(buffer, offset, length);

	if (fh->usb)
		return usb_io(fh, buffer, offset, length, false);
	
	// Seek to position
	if (lseek(fh->fd, offset + fh->start_byte, SEEK_SET) < 0)
		return 0;

	// Read data
	return read(fh->fd, buffer, length);
}


/*
 *  Write "length" bytes from "buffer" to file/device, starting at "offset",
 *  returns number of bytes written (or 0)
 */

size_t Sys_write(void *arg, void *buffer, loff_t offset, size_t length)
{
	mac_file_handle *fh = (mac_file_handle *)arg;
	if (!fh)
		return 0;

	if (fh->generic_disk)
		return fh->generic_disk->write(buffer, offset, length);

	if (fh->usb)
		return usb_io(fh, buffer, offset, length, true);

	// Seek to position
	if (lseek(fh->fd, offset + fh->start_byte, SEEK_SET) < 0)
		return 0;

	// Write data
	return write(fh->fd, buffer, length);
}


/*
 *  Return size of file/device (minus header)
 */

loff_t SysGetFileSize(void *arg)
{
	mac_file_handle *fh = (mac_file_handle *)arg;
	if (!fh)
		return true;

#if defined(BINCUE)
	if (fh->is_bincue)
		return size_bincue(fh->bincue_fd);
#endif 

	if (fh->generic_disk || fh->usb)
		return fh->file_size;

	if (fh->is_file)
		return fh->file_size;
	else {
#if defined(__linux__)
		long blocks;
		if (ioctl(fh->fd, BLKGETSIZE, &blocks) < 0)
			return 0;
		D(bug(" BLKGETSIZE returns %d blocks\n", blocks));
		return (loff_t)blocks * 512;
#elif defined __MACOSX__
		uint32 block_size;
		if (ioctl(fh->ioctl_fd, DKIOCGETBLOCKSIZE, &block_size) < 0)
			return 0;
		D(bug(" DKIOCGETBLOCKSIZE returns %lu bytes\n", (unsigned long)block_size));
		uint64 block_count;
		if (ioctl(fh->ioctl_fd, DKIOCGETBLOCKCOUNT, &block_count) < 0)
			return 0;
		D(bug(" DKIOCGETBLOCKCOUNT returns %llu blocks\n", (unsigned long long)block_count));
		return block_count * block_size;
#else
		return lseek(fh->fd, 0, SEEK_END) - fh->start_byte;
#endif
	}
}


/*
 *  Eject volume (if applicable)
 */

void SysEject(void *arg)
{
	mac_file_handle *fh = (mac_file_handle *)arg;
	if (!fh)
		return;

	if (fh->usb) {				// Mac OS ejected the USB disk: flushed, closed, ready to unplug
		usb_disk_eject(fh->usb, fh->fd);
		fh->fd = -1;
		fh->is_media_present = false;
		return;
	}

#if defined(BINCUE)
	cdda_drop(fh);
#endif
#if defined(__linux__)
	if (fh->is_floppy) {
		if (fh->fd >= 0) {
			fsync(fh->fd);
			ioctl(fh->fd, FDFLUSH);
			ioctl(fh->fd, FDEJECT);
			close(fh->fd);	// Close and reopen so the driver will see the media change
		}
		fh->fd = open(fh->name, fh->read_only ? O_RDONLY : O_RDWR);
	} else if (fh->is_cdrom) {
		ioctl(fh->fd, CDROMEJECT);
		close(fh->fd);	// Close and reopen so the driver will see the media change
		fh->fd = open(fh->name, O_RDONLY | O_NONBLOCK);
	}
#elif defined(__FreeBSD__) || defined(__NetBSD__)
	if (fh->is_floppy) {
		fsync(fh->fd);
	} else if (fh->is_cdrom) {
		ioctl(fh->fd, CDIOCEJECT);
		close(fh->fd);	// Close and reopen so the driver will see the media change
		fh->fd = open(fh->name, O_RDONLY | O_NONBLOCK);
	}
#elif defined(__APPLE__) && defined(__MACH__)
	if (fh->is_cdrom && fh->is_media_present) {
		close(fh->fd);
		fh->fd = -1;
		if (ioctl(fh->ioctl_fd, DKIOCEJECT) < 0) {
			D(bug(" DKIOCEJECT failed on file %s: %s\n",
				   fh->ioctl_name, strerror(errno)));

			// If we are running MacOS X, the device may be in busy
			// state because the Finder has mounted the disk
			close(fh->ioctl_fd);
			fh->ioctl_fd = -1;

			// Try to use "diskutil eject" but it can take up to 5
			// seconds to complete
			if (fh->ioctl_name) {
				static const char eject_cmd[] = "/usr/sbin/diskutil eject %s 2>&1 >/dev/null";
				size_t cmd_len = strlen(eject_cmd) + strlen(fh->ioctl_name) + 1;
				char *cmd = (char *)alloca(cmd_len);
				snprintf(cmd, cmd_len, eject_cmd, fh->ioctl_name);
				system(cmd);
			}
		}
		fh->is_media_present = false;
	}
#endif
}


/*
 *  Format volume (if applicable)
 */

bool SysFormat(void *arg)
{
	mac_file_handle *fh = (mac_file_handle *)arg;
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
	mac_file_handle *fh = (mac_file_handle *)arg;
	if (!fh)
		return true;

#if defined(__linux__)
	if (fh->is_floppy) {
		if (fh->fd >= 0) {
			struct floppy_drive_struct stat;
			ioctl(fh->fd, FDGETDRVSTAT, &stat);
			return !(stat.flags & FD_DISK_WRITABLE);
		} else
			return true;
	} else
#endif
		return fh->read_only;
}


/*
 *  Check if the given file handle refers to a fixed or a removable disk
 */

bool SysIsFixedDisk(void *arg)
{
	mac_file_handle *fh = (mac_file_handle *)arg;
	if (!fh)
		return true;

	if (fh->generic_disk)
		return true;

	if (fh->usb)
		return false;			// it comes and goes, and is ejected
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
	mac_file_handle *fh = (mac_file_handle *)arg;
	if (!fh)
		return false;

	if (fh->generic_disk)
		return true;

	if (fh->usb) {				// the driver asks every second: just plugged in?
		if (fh->fd >= 0)
			return true;
		bool ro = false;
		uint64 size = 0;
		const int fd = usb_disk_take(fh->usb, ro, size);
		if (fd < 0)
			return false;
		fh->fd = fd;
		fh->read_only = ro || fh->usb_force_ro;
		fh->file_size = size;
		fh->is_media_present = true;
		return true;
	}
	
	if (fh->is_file) {
		return true;

#if defined(__linux__)
	} else if (fh->is_floppy) {
		char block[512];
		lseek(fh->fd, 0, SEEK_SET);
		ssize_t actual = read(fh->fd, block, 512);
		if (actual < 0) {
			close(fh->fd);	// Close and reopen so the driver will see the media change
			fh->fd = open(fh->name, fh->read_only ? O_RDONLY : O_RDWR);
			actual = read(fh->fd, block, 512);
		}
		return actual == 512;
	} else if (fh->is_cdrom) {
#if defined(BINCUE)
		if (fh->cdda && cdda_reading(fh->cdda))	// the disc is there, and the drive busy: it would
			return true;						// answer when it has read, Mac OS waiting meanwhile
#endif
#ifdef CDROM_MEDIA_CHANGED
		if (fh->cdrom_cap & CDC_MEDIA_CHANGED) {
			// If we don't do this, all attempts to read from a disc fail
			// once the tray has been opened (although the TOC reads fine).
			// Can somebody explain this to me?
			if (ioctl(fh->fd, CDROM_MEDIA_CHANGED) == 1) {
#if defined(BINCUE)
				cdda_drop(fh);
#endif
				close(fh->fd);
				fh->fd = open(fh->name, O_RDONLY | O_NONBLOCK);
			}
		}
#endif
#ifdef CDROM_DRIVE_STATUS
		if (fh->cdrom_cap & CDC_DRIVE_STATUS) {
			return ioctl(fh->fd, CDROM_DRIVE_STATUS, CDSL_CURRENT) == CDS_DISC_OK;
		}
#endif
		cdrom_tochdr header;
		return ioctl(fh->fd, CDROMREADTOCHDR, &header) == 0;
#elif defined(__FreeBSD__) || defined(__NetBSD__)
	} else if (fh->is_floppy) {
		return false;	//!!
	} else if (fh->is_cdrom) {
		struct ioc_toc_header header;
		return ioctl(fh->fd, CDIOREADTOCHEADER, &header) == 0;
#elif defined __MACOSX__
	} else if (fh->is_cdrom || fh->is_floppy) {
		return fh->is_media_present;
#endif

	} else
		return true;
}


/*
 *  Prevent medium removal (if applicable)
 */

void SysPreventRemoval(void *arg)
{
	mac_file_handle *fh = (mac_file_handle *)arg;
	if (!fh)
		return;

#if defined(__linux__) && defined(CDROM_LOCKDOOR)
	if (fh->is_cdrom)
		ioctl(fh->fd, CDROM_LOCKDOOR, 1);	
#endif
}


/*
 *  Allow medium removal (if applicable)
 */

void SysAllowRemoval(void *arg)
{
	mac_file_handle *fh = (mac_file_handle *)arg;
	if (!fh)
		return;

#if defined(__linux__) && defined(CDROM_LOCKDOOR)
	if (fh->is_cdrom)
		ioctl(fh->fd, CDROM_LOCKDOOR, 0);	
#endif
}


/*
 *  Who plays this disc's audio: the .cue image's player, or the one of a real
 *  audio CD (r79): this computer reads the sound from the drive and plays it.
 *  Opened at the first Play (start); NULL: nobody yet, or the drive itself
 *  (the old way, through an audio cable that no computer has any more)
 */

#if defined(BINCUE)
#if defined(__linux__) && defined(CDROMREADAUDIO)
static bool cdda_read(void *drive, uint32 lba, uint32 count, uint8 *buf)
{
	struct cdrom_read_audio ra;
	memset(&ra, 0, sizeof(ra));
	ra.addr.lba = lba;
	ra.addr_format = CDROM_LBA;
	ra.nframes = count;
	ra.buf = buf;
	return ioctl((int)(intptr)drive, CDROMREADAUDIO, &ra) == 0;
}

static void cdda_close_drive(void *drive, int bad)
{
	close((int)(intptr)drive);
	if (bad)
		media_event("CD: %d sector(s) of sound could not be read (silence there)", bad);
}
#endif

static void *cd_player(mac_file_handle *fh, bool start = false)
{
	if (fh->is_bincue)
		return fh->bincue_fd;
#if defined(__linux__) && defined(CDROMREADAUDIO)
	uint8 toc[804] = {0};
	if (start && !fh->cdda && fh->is_cdrom && SysCDReadTOC(fh, toc)) {
		int fd = open(fh->name, O_RDONLY | O_NONBLOCK | O_CLOEXEC);		// its own: fh->fd stays free
		if (fd >= 0)
			fh->cdda = open_cdda(toc, cdda_read, cdda_close_drive, (void *)(intptr)fd);
		media_event("CD %s: %s", fh->name, fh->cdda ? "its sound is played by this computer" : "no sound can be played from it");
		if (fh->cdda && fh->cd_volume_set)
			CDSetVol_bincue(fh->cdda, fh->cd_left, fh->cd_right);
	}
#endif
	return fh->cdda;
}

static void cdda_drop(mac_file_handle *fh)		// the disc goes, or is another one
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
	mac_file_handle *fh = (mac_file_handle *)arg;
	if (!fh)
		return false;

#if defined(BINCUE)
	if (fh->is_bincue)
		return readtoc_bincue(fh->bincue_fd, toc);
#endif

	if (fh->is_cdrom) {

#if defined(__linux__)
		uint8 *p = toc + 2;

		// Header
		cdrom_tochdr header;
		if (ioctl(fh->fd, CDROMREADTOCHDR, &header) < 0)
			return false;
		if (header.cdth_trk1 > 99)			// (r77) a sick disc: "toc" has room for 99 tracks
			return false;
		*p++ = header.cdth_trk0;
		*p++ = header.cdth_trk1;

		// Tracks
		cdrom_tocentry entry;
		for (int i=header.cdth_trk0; i<=header.cdth_trk1; i++) {
			entry.cdte_track = i;
			entry.cdte_format = CDROM_MSF;
			if (ioctl(fh->fd, CDROMREADTOCENTRY, &entry) < 0)
				return false;
			*p++ = 0;
			*p++ = (entry.cdte_adr << 4) | entry.cdte_ctrl;
			*p++ = entry.cdte_track;
			*p++ = 0;
			*p++ = 0;
			*p++ = entry.cdte_addr.msf.minute;
			*p++ = entry.cdte_addr.msf.second;
			*p++ = entry.cdte_addr.msf.frame;
		}

		// Leadout track
		entry.cdte_track = CDROM_LEADOUT;
		entry.cdte_format = CDROM_MSF;
		if (ioctl(fh->fd, CDROMREADTOCENTRY, &entry) < 0)
			return false;
		*p++ = 0;
		*p++ = (entry.cdte_adr << 4) | entry.cdte_ctrl;
		*p++ = entry.cdte_track;
		*p++ = 0;
		*p++ = 0;
		*p++ = entry.cdte_addr.msf.minute;
		*p++ = entry.cdte_addr.msf.second;
		*p++ = entry.cdte_addr.msf.frame;

		// TOC size
		int toc_size = p - toc;
		*toc++ = toc_size >> 8;
		*toc++ = toc_size & 0xff;
		return true;
#elif defined __MACOSX__ && defined MAC_OS_X_VERSION_10_2
		if (fh->is_media_present) {
			extern bool DarwinCDReadTOC(char *name, uint8 *toc);
			return DarwinCDReadTOC(fh->name, toc);
		}
		return false;
#elif defined(__FreeBSD__)
		uint8 *p = toc + 2;

		// Header
		struct ioc_toc_header header;
		if (ioctl(fh->fd, CDIOREADTOCHEADER, &header) < 0)
			return false;
		*p++ = header.starting_track;
		*p++ = header.ending_track;

		// Tracks
		struct ioc_read_toc_single_entry entry;
		for (int i=header.starting_track; i<=header.ending_track; i++) {
			entry.track = i;
			entry.address_format = CD_MSF_FORMAT;
			if (ioctl(fh->fd, CDIOREADTOCENTRY, &entry) < 0)
				return false;
			*p++ = 0;
			*p++ = (entry.entry.addr_type << 4) | entry.entry.control;
			*p++ = entry.entry.track;
			*p++ = 0;
			*p++ = 0;
			*p++ = entry.entry.addr.msf.minute;
			*p++ = entry.entry.addr.msf.second;
			*p++ = entry.entry.addr.msf.frame;
		}

		// Leadout track
		entry.track = CD_TRACK_INFO;
		entry.address_format = CD_MSF_FORMAT;
		if (ioctl(fh->fd, CDIOREADTOCENTRY, &entry) < 0)
			return false;
		*p++ = 0;
		*p++ = (entry.entry.addr_type << 4) | entry.entry.control;
		*p++ = entry.entry.track;
		*p++ = 0;
		*p++ = 0;
		*p++ = entry.entry.addr.msf.minute;
		*p++ = entry.entry.addr.msf.second;
		*p++ = entry.entry.addr.msf.frame;

		// TOC size
		int toc_size = p - toc;
		*toc++ = toc_size >> 8;
		*toc++ = toc_size & 0xff;
		return true;
#elif defined(__NetBSD__)
		uint8 *p = toc + 2;

		// Header
		struct ioc_toc_header header;
		if (ioctl(fh->fd, CDIOREADTOCHEADER, &header) < 0)
			return false;
		*p++ = header.starting_track;
		*p++ = header.ending_track;

		// Tracks (this is nice... :-)
		struct ioc_read_toc_entry entries;
		entries.address_format = CD_MSF_FORMAT;
		entries.starting_track = 1;
		entries.data_len = 800;
		entries.data = (cd_toc_entry *)p;
		if (ioctl(fh->fd, CDIOREADTOCENTRIES, &entries) < 0)
			return false;

		// TOC size
		int toc_size = p - toc;
		*toc++ = toc_size >> 8;
		*toc++ = toc_size & 0xff;
		return true;
#else
		return false;
#endif
	} else
		return false;
}


/*
 *  Read CD-ROM position data (Sub-Q Channel, 16 bytes, see SCSI standard)
 */

bool SysCDGetPosition(void *arg, uint8 *pos)
{
	mac_file_handle *fh = (mac_file_handle *)arg;
	if (!fh)
		return false;

#if defined(BINCUE)
	if (void *cd = cd_player(fh))
		return GetPosition_bincue(cd, pos);
#endif

	if (fh->is_cdrom) {
#if defined(__linux__)
		cdrom_subchnl chan;
		chan.cdsc_format = CDROM_MSF;
		if (ioctl(fh->fd, CDROMSUBCHNL, &chan) < 0)
			return false;
		*pos++ = 0;
		*pos++ = chan.cdsc_audiostatus;
		*pos++ = 0;
		*pos++ = 12;	// Sub-Q data length
		*pos++ = 0;
		*pos++ = (chan.cdsc_adr << 4) | chan.cdsc_ctrl;
		*pos++ = chan.cdsc_trk;
		*pos++ = chan.cdsc_ind;
		*pos++ = 0;
		*pos++ = chan.cdsc_absaddr.msf.minute;
		*pos++ = chan.cdsc_absaddr.msf.second;
		*pos++ = chan.cdsc_absaddr.msf.frame;
		*pos++ = 0;
		*pos++ = chan.cdsc_reladdr.msf.minute;
		*pos++ = chan.cdsc_reladdr.msf.second;
		*pos++ = chan.cdsc_reladdr.msf.frame;
		return true;
#elif defined(__FreeBSD__) || defined(__NetBSD__)
		struct ioc_read_subchannel chan;
		chan.data_format = CD_MSF_FORMAT;
		chan.address_format = CD_MSF_FORMAT;
		chan.track = CD_CURRENT_POSITION;
		if (ioctl(fh->fd, CDIOCREADSUBCHANNEL, &chan) < 0)
			return false;
		*pos++ = 0;
		*pos++ = chan.data->header.audio_status;
		*pos++ = 0;
		*pos++ = 12;	// Sub-Q data length
		*pos++ = 0;
		*pos++ = (chan.data->what.position.addr_type << 4) | chan.data->what.position.control;
		*pos++ = chan.data->what.position.track_number;
		*pos++ = chan.data->what.position.index_number;
		*pos++ = 0;
		*pos++ = chan.data->what.position.absaddr.msf.minute;
		*pos++ = chan.data->what.position.absaddr.msf.second;
		*pos++ = chan.data->what.position.absaddr.msf.frame;
		*pos++ = 0;
		*pos++ = chan.data->what.position.reladdr.msf.minute;
		*pos++ = chan.data->what.position.reladdr.msf.second;
		*pos++ = chan.data->what.position.reladdr.msf.frame;
		return true;
#else
		return false;
#endif
	} else
		return false;
}


/*
 *  Play CD audio
 */

bool SysCDPlay(void *arg, uint8 start_m, uint8 start_s, uint8 start_f, uint8 end_m, uint8 end_s, uint8 end_f)
{
	mac_file_handle *fh = (mac_file_handle *)arg;
	if (!fh)
		return false;

#if defined(BINCUE)
	if (void *cd = cd_player(fh, true))
		return CDPlay_bincue(cd, start_m, start_s, start_f, end_m, end_s, end_f);
#endif

	if (fh->is_cdrom) {
#if defined(__linux__)
		cdrom_msf play;
		play.cdmsf_min0 = start_m;
		play.cdmsf_sec0 = start_s;
		play.cdmsf_frame0 = start_f;
		play.cdmsf_min1 = end_m;
		play.cdmsf_sec1 = end_s;
		play.cdmsf_frame1 = end_f;
		return ioctl(fh->fd, CDROMPLAYMSF, &play) == 0;
#elif defined(__FreeBSD__) || defined(__NetBSD__)
		struct ioc_play_msf play;
		play.start_m = start_m;
		play.start_s = start_s;
		play.start_f = start_f;
		play.end_m = end_m;
		play.end_s = end_s;
		play.end_f = end_f;
		return ioctl(fh->fd, CDIOCPLAYMSF, &play) == 0;
#else
		return false;
#endif
	} else
		return false;
}


/*
 *  Pause CD audio
 */

bool SysCDPause(void *arg)
{
	mac_file_handle *fh = (mac_file_handle *)arg;
	if (!fh)
		return false;

#if defined(BINCUE)
	if (void *cd = cd_player(fh))
		return CDPause_bincue(cd);
#endif

	if (fh->is_cdrom) {
#if defined(__linux__)
		return ioctl(fh->fd, CDROMPAUSE) == 0;
#elif defined(__FreeBSD__) || defined(__NetBSD__)
		return ioctl(fh->fd, CDIOCPAUSE) == 0;
#else
		return false;
#endif
	} else
		return false;
}


/*
 *  Resume paused CD audio
 */

bool SysCDResume(void *arg)
{
	mac_file_handle *fh = (mac_file_handle *)arg;
	if (!fh)
		return false;

#if defined(BINCUE)
	if (void *cd = cd_player(fh))
		return CDResume_bincue(cd);
#endif


	if (fh->is_cdrom) {
#if defined(__linux__)
		return ioctl(fh->fd, CDROMRESUME) == 0;
#elif defined(__FreeBSD__) || defined(__NetBSD__)
		return ioctl(fh->fd, CDIOCRESUME) == 0;
#else
		return false;
#endif
	} else
		return false;
}


/*
 *  Stop CD audio
 */

bool SysCDStop(void *arg, uint8 lead_out_m, uint8 lead_out_s, uint8 lead_out_f)
{
	mac_file_handle *fh = (mac_file_handle *)arg;
	if (!fh)
		return false;

#if defined(BINCUE)
	if (void *cd = cd_player(fh))
		return CDStop_bincue(cd);
#endif


	if (fh->is_cdrom) {
#if defined(__linux__)
		return ioctl(fh->fd, CDROMSTOP) == 0;
#elif defined(__FreeBSD__) || defined(__NetBSD__)
		return ioctl(fh->fd, CDIOCSTOP) == 0;
#else
		return false;
#endif
	} else
		return false;
}


/*
 *  Perform CD audio fast-forward/fast-reverse operation starting from specified address
 */

bool SysCDScan(void *arg, uint8 start_m, uint8 start_s, uint8 start_f, bool reverse)
{
	mac_file_handle *fh = (mac_file_handle *)arg;
	if (!fh)
		return false;
	
#if defined(BINCUE)
	if (void *cd = cd_player(fh, true))
		return CDScan_bincue(cd, start_m, start_s, start_f, reverse);
#endif
	
	// Not supported outside bincue
	return false;
}


/*
 *  Set CD audio volume (0..255 each channel)
 */

void SysCDSetVolume(void *arg, uint8 left, uint8 right)
{
	mac_file_handle *fh = (mac_file_handle *)arg;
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
#if defined(__linux__)
		cdrom_volctrl vol;
		vol.channel0 = vol.channel2 = left;
		vol.channel1 = vol.channel3 = right;
		ioctl(fh->fd, CDROMVOLCTRL, &vol);
#elif defined(__FreeBSD__) || defined(__NetBSD__)
		struct ioc_vol vol;
		vol.vol[0] = vol.vol[2] = left;
		vol.vol[1] = vol.vol[3] = right;
		ioctl(fh->fd, CDIOCSETVOL, &vol);
#endif
	}
}


/*
 *  Get CD audio volume (0..255 each channel)
 */

void SysCDGetVolume(void *arg, uint8 &left, uint8 &right)
{
	mac_file_handle *fh = (mac_file_handle *)arg;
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
#if defined(__linux__)
		cdrom_volctrl vol;
		ioctl(fh->fd, CDROMVOLREAD, &vol);
		left = vol.channel0;
		right = vol.channel1;
#elif defined(__FreeBSD__) || defined(__NetBSD__)
		struct ioc_vol vol;
		ioctl(fh->fd, CDIOCGETVOL, &vol);
		left = vol.vol[0];
		right = vol.vol[1];
#endif
	}
}
