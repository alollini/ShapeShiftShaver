/*
 *  usbdisk_unix.h - a real disk used directly by Mac OS, plugged in and
 *  out during a session (Linux, macOS)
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
 *  0.1.61, asked by Alex (14 Dec): his 2 TB USB disk (HFS+ journaled, also
 *  used by real G4 and G5 Macs) appears in Mac OS as soon as it is plugged
 *  in, even during a session, stays away from the host, and is ejected
 *  with the Trash. Data first.
 *
 *  Setting "usbdisk": the volume's name or UUID (as the Finder, Disk Utility
 *  or blkid show them), or a device path. Only sys_unix.cpp includes this;
 *  the disk driver (disk.cpp) asks every second whether the disk came.
 *  - Linux: found in /dev/disk/by-uuid or by-label (udev), on a USB bus
 *    only (0.1.62: never an internal disk of the same name); opened
 *    O_EXCL, which fails while the host has it mounted and keeps the host
 *    from mounting it while Mac OS has it. A desktop that mounted it by
 *    itself is asked to unmount it (udisksctl, no password). Opening needs
 *    the udev rule that gives the partition to the user (it also keeps the
 *    desktop away): the message holds it, with a button that copies it.
 *  - macOS: Disk Arbitration (loaded at run time: no change to the builds)
 *    finds it by name or UUID among external disks, unmounts it if macOS
 *    mounted it, refuses every mount of it while ShapeShiftShaver runs, and
 *    /usr/libexec/authopen hands over the raw device after an
 *    administrator's password (once per plug): nothing of ours runs as
 *    root.
 *  - Writes reach the disk at most 2 s later (fsync; macOS: the drive's
 *    own cache too), and at eject and quit.
 *  - Eject in Mac OS: flushed and closed; macOS also ejects the drive. It
 *    is not taken again until it is unplugged and plugged back.
 *  - Unplugged without eject: the next access fails, Mac OS sees the disk
 *    gone (offline, like an ejected floppy) and takes it back if it
 *    returns.
 */

#ifndef USBDISK_UNIX_H
#define USBDISK_UNIX_H

#include "disk_lock.h"
#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <thread>
#include <ctype.h>
#include <limits.h>
#include <stdarg.h>

enum {
	USB_ABSENT,		// not plugged in (or not yet seen)
	USB_WAIT,		// seen; being prepared (macOS: unmount, password)
	USB_READY,		// opened; handed to the driver at its next poll
	USB_INUSE,		// Mac OS has it
	USB_EJECTED,	// Mac OS ejected it: not again until unplugged
	USB_REFUSED,	// could not be taken (said once): not again until unplugged
	USB_LOST		// unplugged while Mac OS had it: taken back when it returns
};

struct usb_disk {
	std::string spec;			// the setting: name, UUID or path
	bool only_read = false;		// "*" before the setting: never opened for writing (r89)
	std::mutex lock;			// state, fd, note
	int state = USB_ABSENT;
	int fd = -1;				// READY: waiting for the driver
	bool read_only = false;
	uint64 size = 0;
	std::string device;			// the device in use (for messages)
	std::string note;			// for the user, shown once (SysDiskNotice)
	bool noted_busy = false;	// "mounted by the host" said for this plug
	int busy_polls = 0;			// Linux: seconds it has been mounted by the host (this plug)
	bool denied = false;		// Linux: REFUSED for want of permission: tried again (rule given)
	// Writes flushed 2 s after the first unflushed one
	std::atomic<uint64> dirty_ms{0};
	std::atomic<bool> flusher_stop{false};
	std::thread flusher;
	std::mutex fd_lock;			// the flusher against close
	int open_fd = -1;			// what the driver uses (for the flusher)
#ifdef __APPLE__
	void *disk = nullptr;		// DADiskRef of the present disk (retained)
	std::string bsd;			// "disk4s2"
	bool gone = false;			// INUSE: macOS saw it unplugged
#endif
};

static uint64 usb_now_ms(void)
{
	return (uint64)std::chrono::duration_cast<std::chrono::milliseconds>(
		std::chrono::steady_clock::now().time_since_epoch()).count();
}

static void usb_note(usb_disk *u, const char *fmt, ...)	// under u->lock
{
	char b[1200];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(b, sizeof(b), fmt, ap);
	va_end(ap);
	u->note = b;
}

static inline bool usb_is_uuid(const std::string &s)	// macOS's form (Linux takes any form udev shows)
{
	if (s.size() != 36)
		return false;
	for (size_t i = 0; i < 36; i++)
		if (i == 8 || i == 13 || i == 18 || i == 23) {
			if (s[i] != '-')
				return false;
		} else if (!isxdigit((unsigned char)s[i]))
			return false;
	return true;
}

// The device's cache to the disk itself (Linux: page cache and the drive's)
static void usb_sync(int fd)
{
#ifdef __APPLE__
#ifdef DKIOCSYNCHRONIZECACHE
	if (ioctl(fd, DKIOCSYNCHRONIZECACHE) == 0)
		return;
#endif
	if (fcntl(fd, F_FULLFSYNC) == 0)
		return;
#endif
	fsync(fd);
}

static void usb_flusher(usb_disk *u)
{
	while (!u->flusher_stop.load()) {
		std::this_thread::sleep_for(std::chrono::milliseconds(250));
		const uint64 d = u->dirty_ms.load();
		if (d && usb_now_ms() - d >= 2000) {
			std::lock_guard<std::mutex> g(u->fd_lock);
			if (u->open_fd >= 0) {
				u->dirty_ms = 0;		// writes from now on start a new 2 s
				usb_sync(u->open_fd);
			}
		}
	}
}

// The driver takes the disk: the flusher watches its writes
static void usb_start_flusher(usb_disk *u, int fd)
{
	{
		std::lock_guard<std::mutex> g(u->fd_lock);
		u->open_fd = fd;
	}
	u->dirty_ms = 0;
	u->flusher_stop = false;
	if (!u->flusher.joinable())
		u->flusher = std::thread(usb_flusher, u);
}

// Flushed and closed (eject, unplugged, quit)
static void usb_close_fd(usb_disk *u, int fd, bool flush)
{
	u->flusher_stop = true;
	if (u->flusher.joinable())
		u->flusher.join();
	std::lock_guard<std::mutex> g(u->fd_lock);
	if (fd >= 0) {
		if (flush)
			usb_sync(fd);
		close(fd);
	}
	u->open_fd = -1;
	u->dirty_ms = 0;
}


#ifdef __linux__
#include <dirent.h>
#include <spawn.h>
#include <sys/wait.h>
#include <linux/fs.h>			// BLKGETSIZE64, BLKSSZGET
extern char **environ;

// udev writes "\xHH" for a byte outside [0-9A-Za-z#+-.:=@_] (UTF-8 is kept)
static std::string usb_udev_decode(const char *s)
{
	std::string out;
	while (*s) {
		unsigned v;
		if (s[0] == '\\' && s[1] == 'x' && isxdigit((unsigned char)s[2]) && isxdigit((unsigned char)s[3])
		 && sscanf(s + 2, "%2x", &v) == 1) {
			out += (char)v;
			s += 4;
		} else
			out += *s++;
	}
	return out;
}

// On a USB bus? (sysfs path of the partition; a regular file stands for a
// disk in the lab). Matching by name never takes an internal disk (0.1.62)
static bool usb_on_usb(const std::string &dev)
{
	struct stat st;
	if (stat(dev.c_str(), &st) == 0 && S_ISREG(st.st_mode))
		return true;
	const size_t slash = dev.rfind('/');
	const std::string sys = "/sys/class/block/" + dev.substr(slash == std::string::npos ? 0 : slash + 1);
	char real[PATH_MAX];
	return realpath(sys.c_str(), real) && strstr(real, "/usb");
}

// The device a udev link of that name points to, "" if none
static std::string usb_link(const char *dir, const std::string &spec, bool by_uuid)
{
	DIR *d = opendir(dir);
	if (!d)
		return std::string();
	std::string found;
	while (struct dirent *e = readdir(d)) {
		if (e->d_name[0] == '.')
			continue;
		if (by_uuid ? strcasecmp(e->d_name, spec.c_str()) != 0 : usb_udev_decode(e->d_name) != spec)
			continue;
		char real[PATH_MAX];
		const std::string link = std::string(dir) + "/" + e->d_name;
		if (realpath(link.c_str(), real))
			found = real;
		break;
	}
	closedir(d);
	return found;
}

// The device of that volume, "" while not plugged in. A path is taken as
// given; a UUID (any form udev shows: blkid's 16 hex digits for HFS+) or a
// name must be on USB. skipped: a same-named disk that is not
static std::string usb_find(const std::string &spec, std::string *skipped = NULL)
{
	struct stat st;
	if (spec[0] == '/')
		return stat(spec.c_str(), &st) == 0 ? spec : std::string();
	const char *dirs[2] = {"/dev/disk/by-uuid", "/dev/disk/by-label"};
	for (int i = 0; i < 2; i++) {
		const std::string dev = usb_link(dirs[i], spec, i == 0);
		if (dev.empty())
			continue;
		if (usb_on_usb(dev))
			return dev;
		if (skipped)
			*skipped = dev;
	}
	return std::string();
}

// The UUID udev knows for a device (for the rule to give), "" if none
static std::string usb_uuid_of(const std::string &dev)
{
	DIR *d = opendir("/dev/disk/by-uuid");
	if (!d)
		return std::string();
	std::string found;
	while (struct dirent *e = readdir(d)) {
		char real[PATH_MAX];
		const std::string link = std::string("/dev/disk/by-uuid/") + e->d_name;
		if (e->d_name[0] != '.' && realpath(link.c_str(), real) && dev == real) {
			found = e->d_name;
			break;
		}
	}
	closedir(d);
	return found;
}

// No permission (the usual case: disks belong to root and group "disk"):
// the udev rule that gives this partition to the user, and keeps the
// desktop from mounting it, as a line "$ ..." the alert's button copies.
// Taken at once after (the rule's trigger; denied disks are tried again)
static void usb_note_rule(usb_disk *u, const std::string &dev, bool readable)	// under u->lock
{
	std::string id = usb_uuid_of(dev), user = getenv("USER") ? getenv("USER") : "";
	for (size_t i = 0; i < id.size(); i++)		// pasted in a shell: plain characters only
		if (!isalnum((unsigned char)id[i]) && id[i] != '-')
			id.clear();
	for (size_t i = 0; i < user.size(); i++)
		if (!isalnum((unsigned char)user[i]) && !strchr("_.-", user[i]))
			user.clear();
	const char *what = readable ? "is shown read-only: Linux lets this account read it, not write to it"
	                            : "cannot be opened: Linux keeps disks for the administrator";
	const char *then = readable ? "then drag the disk to the Trash, unplug it and plug it in again: Mac OS gets "
	                              "it writable"
	                            : "Mac OS gets the disk a few seconds later";
	if (id.empty() || user.empty()) {
		usb_note(u, "The USB disk \"%s\" (%s) %s. Linux gives no UUID for it, so no rule can name it.",
		         u->spec.c_str(), dev.c_str(), what);
		return;
	}
	usb_note(u, "The USB disk \"%s\" (%s) %s.\n\nTo give it to your account for good: click \"Copy the "
	         "command\", paste it in a terminal and type your password (sudo); %s. From then on the desktop "
	         "leaves this disk to ShapeShiftShaver.\n\n"
	         "$ echo 'ENV{ID_FS_UUID}==\"%s\", OWNER=\"%s\", ENV{UDISKS_IGNORE}=\"1\"' | sudo tee -a "
	         "/etc/udev/rules.d/99-shapeshiftshaver-usbdisk.rules && sudo udevadm control --reload && "
	         "sudo udevadm trigger --action=change --property-match=ID_FS_UUID=%s",
	         u->spec.c_str(), dev.c_str(), what, then, id.c_str(), user.c_str(), id.c_str());
}

// The desktop mounted it by itself: unmounted the standard way (udisks, as
// the user who mounted it: no password), in the background (it flushes).
// Fails harmlessly if a program here still uses the disk
static void usb_unmount_host(const std::string &dev)
{
	std::thread([dev] {
		posix_spawn_file_actions_t fa;
		posix_spawn_file_actions_init(&fa);
		posix_spawn_file_actions_addopen(&fa, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
		posix_spawn_file_actions_addopen(&fa, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
		const char *argv[] = {"udisksctl", "unmount", "--no-user-interaction", "-b", dev.c_str(), NULL};
		pid_t pid;
		if (posix_spawn(&pid, "/usr/bin/udisksctl", &fa, NULL, (char *const *)argv, environ) == 0)
			while (waitpid(pid, NULL, 0) < 0 && errno == EINTR) {}
		posix_spawn_file_actions_destroy(&fa);
	}).detach();
}

// Opened (READY) or why not; quiet: no note (taking a lost disk back, or
// trying a denied one again)
static void usb_open_linux(usb_disk *u, const std::string &dev, bool quiet = false)	// under u->lock
{
	bool ro = false, denied = false;
	int fd = open(dev.c_str(), (u->only_read ? O_RDONLY : O_RDWR) | O_EXCL | O_CLOEXEC);
	int err = fd < 0 ? errno : 0;
	if (fd >= 0)
		ro = u->only_read;
	if (fd < 0 && !u->only_read && (err == EACCES || err == EPERM || err == EROFS)) {
		denied = err != EROFS;
		fd = open(dev.c_str(), O_RDONLY | O_EXCL | O_CLOEXEC);
		if (fd >= 0)
			ro = true;
		else
			err = errno;
	}
	if (fd < 0) {
		if (err == EBUSY) {				// the host has it mounted: taken when it lets go
			if (u->busy_polls++ == 0)
				usb_unmount_host(dev);
			else if (u->busy_polls == 6 && !u->noted_busy) {	// still mounted 5 s later
				usb_note(u, "The USB disk \"%s\" (%s) is mounted by this computer, or another emulator uses it: Mac OS "
				         "gets it as soon as it is free (it must not be used by both at once).",
				         u->spec.c_str(), dev.c_str());
				u->noted_busy = true;
			}
			u->state = USB_WAIT;
			return;
		}
		if (err == EACCES || err == EPERM) {
			if (!quiet && !u->denied)
				usb_note_rule(u, dev, false);
			u->denied = true;
		} else if (!quiet)
			usb_note(u, "The USB disk \"%s\" (%s) cannot be opened: %s.", u->spec.c_str(), dev.c_str(), strerror(err));
		u->state = USB_REFUSED;
		return;
	}
	if (ro && denied && !u->denied) {
		usb_note_rule(u, dev, true);
		u->denied = true;
	}
	uint64 bytes = 0;
	struct stat st;
	int sector = 512;
	if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode))
		bytes = st.st_size;			// a file standing for a disk (lab)
	else if (ioctl(fd, BLKGETSIZE64, &bytes) < 0 || (ioctl(fd, BLKSSZGET, &sector) == 0 && sector != 512)) {
		usb_note(u, "The USB disk \"%s\" (%s) has %d-byte sectors: Mac OS 9 needs 512.", u->spec.c_str(),
		         dev.c_str(), sector);
		close(fd);
		u->state = USB_REFUSED;
		return;
	}
	u->fd = fd;
	u->read_only = ro;
	u->size = bytes;
	u->device = dev;
	u->state = USB_READY;
	media_event("USB disk %.40s: %s opened%s, %llu MB", u->spec.c_str(), dev.c_str(), ro ? " read-only" : "",
	            (unsigned long long)(bytes >> 20));
}

// Every second (the driver's poll): plugged in? opened?
static void usb_poll_host(usb_disk *u)	// under u->lock
{
	static std::string skipped_said;		// a same-named internal disk, said once
	std::string skipped;
	const std::string dev = usb_find(u->spec, &skipped);
	if (!skipped.empty() && skipped != skipped_said) {
		skipped_said = skipped;
		usb_note(u, "The disk \"%s\" at %s is not on USB: ShapeShiftShaver leaves it alone. If a USB disk "
		         "has the same name, give its UUID instead (lsblk -o NAME,LABEL,UUID shows it).",
		         u->spec.c_str(), skipped.c_str());
		media_event("USB disk %.40s: %s is not on USB, left alone", u->spec.c_str(), skipped.c_str());
	}
	switch (u->state) {
	case USB_ABSENT:
	case USB_WAIT:
		if (dev.empty()) {
			u->state = USB_ABSENT;
			u->noted_busy = false;
			u->busy_polls = 0;
		} else
			usb_open_linux(u, dev);
		break;
	case USB_EJECTED:
	case USB_REFUSED:
		if (dev.empty()) {
			u->state = USB_ABSENT;	// unplugged: the next plug is a new one
			u->noted_busy = u->denied = false;
			u->busy_polls = 0;
			media_event("USB disk %.40s: unplugged", u->spec.c_str());
		} else if (u->state == USB_REFUSED && u->denied) {
			static int k;
			if (++k % 2 == 0)		// the rule may have been given meanwhile
				usb_open_linux(u, dev, true);
		}
		break;
	case USB_LOST:
		if (!dev.empty())
			usb_open_linux(u, dev, true);	// back: Mac OS takes its volume back
		break;
	}
}

// Still there? (an access failed: unplugged, or a bad block?)
static bool usb_present(usb_disk *u)	// under u->lock
{
	return usb_find(u->spec) == u->device;
}

static void usb_start_host(usb_disk *) {}
static void usb_eject_host(usb_disk *) {}
#endif // __linux__


#ifdef __APPLE__
#include <dlfcn.h>
#include <spawn.h>
#include <strings.h>
#include <sys/wait.h>
#include <sys/socket.h>
#include <dispatch/dispatch.h>
extern char **environ;

// CoreFoundation and Disk Arbitration declared here, not included: their
// headers bring MacTypes.h, whose Point, Rect and noErr clash with the
// emulator's own Mac definitions (macos_util.h). CoreFoundation is linked
// already (Cocoa); Disk Arbitration is loaded at run time. C linkage, the
// public ABI of both (Apple's headers, macOS 10.13 to 27).
extern "C" {
typedef const void *CFTypeRef;
typedef const struct __CFAllocator *CFAllocatorRef;
typedef const struct __CFString *CFStringRef;
typedef const struct __CFDictionary *CFDictionaryRef;
typedef const struct __CFBoolean *CFBooleanRef;
typedef const struct __CFUUID *CFUUIDRef;
CFTypeRef CFRetain(CFTypeRef cf);
void CFRelease(CFTypeRef cf);
const void *CFDictionaryGetValue(CFDictionaryRef dict, const void *key);
unsigned char CFBooleanGetValue(CFBooleanRef b);
CFStringRef CFUUIDCreateString(CFAllocatorRef alloc, CFUUIDRef uuid);
unsigned char CFStringGetCString(CFStringRef s, char *buffer, long size, uint32_t encoding);
CFStringRef CFStringCreateWithCString(CFAllocatorRef alloc, const char *s, uint32_t encoding);
long CFStringCompare(CFStringRef a, CFStringRef b, unsigned long options);
}
static const uint32_t kUSB_CFStringEncodingUTF8 = 0x08000100;
static const unsigned long kUSB_CFCompareNonliteral = 16;

typedef struct __DASession *DASessionRef;
typedef struct __DADisk *DADiskRef;
typedef struct __DADissenter *DADissenterRef;
typedef void (*DAAppearedCB)(DADiskRef disk, void *context);
typedef DADissenterRef (*DAApprovalCB)(DADiskRef disk, void *context);
typedef void (*DADoneCB)(DADiskRef disk, DADissenterRef dissenter, void *context);
static const int kUSB_DAReturnExclusiveAccess = (int)0xF8DA0004;	// err_local | DA's 0x368 | 4

// Disk Arbitration, loaded at run time (the builds do not link it)
static struct {
	bool ok;
	DASessionRef (*SessionCreate)(CFAllocatorRef);
	void (*SessionSetDispatchQueue)(DASessionRef, dispatch_queue_t);
	void (*RegisterAppeared)(DASessionRef, CFDictionaryRef, DAAppearedCB, void *);
	void (*RegisterDisappeared)(DASessionRef, CFDictionaryRef, DAAppearedCB, void *);
	void (*RegisterMountApproval)(DASessionRef, CFDictionaryRef, DAApprovalCB, void *);
	CFDictionaryRef (*DiskCopyDescription)(DADiskRef);
	const char *(*DiskGetBSDName)(DADiskRef);
	void (*DiskUnmount)(DADiskRef, uint32_t, DADoneCB, void *);
	void (*DiskEject)(DADiskRef, uint32_t, DADoneCB, void *);
	DADiskRef (*DiskCopyWholeDisk)(DADiskRef);
	DADissenterRef (*DissenterCreate)(CFAllocatorRef, int, CFStringRef);
	CFStringRef kVolumeName, kVolumeUUID, kVolumePath, kDeviceInternal;
	DASessionRef session;
	dispatch_queue_t queue;
} da;

static bool usb_load_da(void)
{
	static bool tried = false;
	if (tried)
		return da.ok;
	tried = true;
	void *h = dlopen("/System/Library/Frameworks/DiskArbitration.framework/DiskArbitration", RTLD_LAZY);
	if (!h)
		return false;
#define DA_FN(field, name) da.field = (decltype(da.field))dlsym(h, #name); if (!da.field) return false;
#define DA_KEY(field, name) { const CFStringRef *p = (const CFStringRef *)dlsym(h, #name); if (!p) return false; da.field = *p; }
	DA_FN(SessionCreate, DASessionCreate)
	DA_FN(SessionSetDispatchQueue, DASessionSetDispatchQueue)
	DA_FN(RegisterAppeared, DARegisterDiskAppearedCallback)
	DA_FN(RegisterDisappeared, DARegisterDiskDisappearedCallback)
	DA_FN(RegisterMountApproval, DARegisterDiskMountApprovalCallback)
	DA_FN(DiskCopyDescription, DADiskCopyDescription)
	DA_FN(DiskGetBSDName, DADiskGetBSDName)
	DA_FN(DiskUnmount, DADiskUnmount)
	DA_FN(DiskEject, DADiskEject)
	DA_FN(DiskCopyWholeDisk, DADiskCopyWholeDisk)
	DA_FN(DissenterCreate, DADissenterCreate)
	DA_KEY(kVolumeName, kDADiskDescriptionVolumeNameKey)
	DA_KEY(kVolumeUUID, kDADiskDescriptionVolumeUUIDKey)
	DA_KEY(kVolumePath, kDADiskDescriptionVolumePathKey)
	DA_KEY(kDeviceInternal, kDADiskDescriptionDeviceInternalKey)
#undef DA_FN
#undef DA_KEY
	da.queue = dispatch_queue_create("com.alollini.shapeshiftshaver.usbdisk", NULL);
	da.session = da.SessionCreate(NULL);	// NULL: the default allocator
	if (!da.queue || !da.session)
		return false;
	da.SessionSetDispatchQueue(da.session, da.queue);
	da.ok = true;
	return true;
}

// Ours? An external volume with this name, UUID or BSD name
static bool usb_matches(usb_disk *u, DADiskRef disk)
{
	CFDictionaryRef d = da.DiskCopyDescription(disk);
	if (!d)
		return false;
	bool ours = false;
	const CFBooleanRef internal = (CFBooleanRef)CFDictionaryGetValue(d, da.kDeviceInternal);
	if (u->spec.compare(0, 5, "/dev/") == 0) {
		const char *b = da.DiskGetBSDName(disk);
		const std::string want = u->spec.substr(u->spec.compare(0, 6, "/dev/r") == 0 ? 6 : 5);
		ours = b && want == b;
	} else if (!(internal && CFBooleanGetValue(internal))) {	// never an internal disk by its name
		if (usb_is_uuid(u->spec)) {
			const CFUUIDRef id = (CFUUIDRef)CFDictionaryGetValue(d, da.kVolumeUUID);
			if (id) {
				CFStringRef s = CFUUIDCreateString(NULL, id);
				char b[64];
				ours = s && CFStringGetCString(s, b, sizeof(b), kUSB_CFStringEncodingUTF8) && strcasecmp(b, u->spec.c_str()) == 0;
				if (s)
					CFRelease(s);
			}
		} else {
			const CFStringRef name = (CFStringRef)CFDictionaryGetValue(d, da.kVolumeName);
			CFStringRef want = CFStringCreateWithCString(NULL, u->spec.c_str(), kUSB_CFStringEncodingUTF8);
			ours = name && want && CFStringCompare(name, want, kUSB_CFCompareNonliteral) == 0;	// equal
			if (want)
				CFRelease(want);
		}
	}
	CFRelease(d);
	return ours;
}

// The raw device from authopen, after an administrator's password: it
// hands the open file back through a socket (SCM_RIGHTS). -1: refused
static int usb_authopen(const std::string &path, bool only_read, std::string &why)
{
	int sv[2];
	if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) < 0) {
		why = strerror(errno);
		return -1;
	}
	posix_spawn_file_actions_t fa;
	posix_spawn_file_actions_init(&fa);
	posix_spawn_file_actions_adddup2(&fa, sv[1], STDOUT_FILENO);
	posix_spawn_file_actions_addclose(&fa, sv[0]);
	posix_spawn_file_actions_addclose(&fa, sv[1]);
	char a0[] = "/usr/libexec/authopen", a1[] = "-stdoutpipe", a2[] = "-o", a3[] = "2";	// O_RDWR
	if (only_read)
		a3[0] = '0';			// O_RDONLY
	std::string p = path;
	char *argv[] = { a0, a1, a2, a3, &p[0], NULL };
	pid_t pid;
	const int r = posix_spawn(&pid, a0, &fa, NULL, argv, environ);
	posix_spawn_file_actions_destroy(&fa);
	close(sv[1]);
	if (r != 0) {
		close(sv[0]);
		why = strerror(r);
		return -1;
	}
	char data[16];
	struct iovec iov = { data, sizeof(data) };
	union { struct cmsghdr h; char b[CMSG_SPACE(sizeof(int))]; } cbuf;
	struct msghdr msg;
	memset(&msg, 0, sizeof(msg));
	msg.msg_iov = &iov;
	msg.msg_iovlen = 1;
	msg.msg_control = cbuf.b;
	msg.msg_controllen = sizeof(cbuf.b);
	ssize_t n;
	do
		n = recvmsg(sv[0], &msg, 0);
	while (n < 0 && errno == EINTR);
	int fd = -1;
	if (n > 0)
		for (struct cmsghdr *c = CMSG_FIRSTHDR(&msg); c; c = CMSG_NXTHDR(&msg, c))
			if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS)
				memcpy(&fd, CMSG_DATA(c), sizeof(int));
	close(sv[0]);
	int status = 0;
	while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
		;
	if (fd < 0)
		why = "no administrator's password given, or access refused";
	return fd;
}

// Taken: the password, then the size (a thread: the password may take time)
static void usb_take(usb_disk *u)
{
	std::string path, why;
	{
		std::lock_guard<std::mutex> g(u->lock);
		path = "/dev/r" + u->bsd;
	}
	media_event("USB disk %.40s: %s, asking macOS for an administrator's password", u->spec.c_str(), path.c_str());
	int fd = usb_authopen(path, u->only_read, why);
	if (fd >= 0 && disk_lock(fd, u->only_read) < 0) {	// r89: macOS has no O_EXCL for this
		why = "another emulator is using it";
		close(fd);
		fd = -1;
	}
	uint32_t bsize = 0;
	uint64_t count = 0;
	if (fd >= 0 && (ioctl(fd, DKIOCGETBLOCKSIZE, &bsize) < 0 || ioctl(fd, DKIOCGETBLOCKCOUNT, &count) < 0)) {
		why = strerror(errno);
		close(fd);
		fd = -1;
	} else if (fd >= 0 && bsize != 512) {
		char b[64];
		snprintf(b, sizeof(b), "%u-byte sectors (Mac OS 9 needs 512)", (unsigned)bsize);
		why = b;
		close(fd);
		fd = -1;
	}
	std::lock_guard<std::mutex> g(u->lock);
	if (u->state != USB_WAIT) {		// unplugged meanwhile
		if (fd >= 0)
			close(fd);
		return;
	}
	if (fd < 0) {
		usb_note(u, "The USB disk \"%s\" (%s) could not be given to Mac OS: %s. Unplug it and plug it in "
		         "again to try again.", u->spec.c_str(), path.c_str(), why.c_str());
		u->state = USB_REFUSED;
		media_event("USB disk %.40s: not taken (%.60s)", u->spec.c_str(), why.c_str());
		return;
	}
	u->fd = fd;
	u->read_only = u->only_read;
	u->size = count * 512;
	u->device = path;
	u->state = USB_READY;
	media_event("USB disk %.40s: %s opened, %llu MB", u->spec.c_str(), path.c_str(), (unsigned long long)(u->size >> 20));
}

static void usb_unmounted(DADiskRef, DADissenterRef dissenter, void *ctx)	// DA queue
{
	usb_disk *u = (usb_disk *)ctx;
	if (dissenter) {
		std::lock_guard<std::mutex> g(u->lock);
		if (u->state == USB_WAIT) {
			usb_note(u, "macOS has the USB disk \"%s\" mounted and could not unmount it (a program uses it, "
			         "or Spotlight indexes it). Unplug it and plug it in again: while ShapeShiftShaver runs, "
			         "macOS no longer mounts it, and Mac OS gets it.", u->spec.c_str());
			u->state = USB_REFUSED;
		}
		return;
	}
	std::thread(usb_take, u).detach();
}

static void usb_appeared(DADiskRef disk, void *ctx)	// DA queue
{
	usb_disk *u = (usb_disk *)ctx;
	if (!usb_matches(u, disk))
		return;
	CFDictionaryRef d = da.DiskCopyDescription(disk);
	const bool mounted = d && CFDictionaryGetValue(d, da.kVolumePath);
	if (d)
		CFRelease(d);
	{
		std::lock_guard<std::mutex> g(u->lock);
		if (u->state != USB_ABSENT && u->state != USB_LOST && !(u->state == USB_INUSE && u->gone))
			return;				// (in use and gone: the driver lets go of it at its next access)
		const char *b = da.DiskGetBSDName(disk);
		if (!b)
			return;
		if (u->disk)
			CFRelease((DADiskRef)u->disk);
		CFRetain(disk);
		u->disk = (void *)disk;
		u->bsd = b;
		u->gone = false;
		u->state = USB_WAIT;
		media_event("USB disk %.40s: plugged in (%s)%s", u->spec.c_str(), b, mounted ? ", mounted by macOS: unmounting" : "");
	}
	if (mounted)
		da.DiskUnmount(disk, 0, usb_unmounted, u);	// kDADiskUnmountOptionDefault
	else
		std::thread(usb_take, u).detach();
}

static void usb_disappeared(DADiskRef disk, void *ctx)	// DA queue
{
	usb_disk *u = (usb_disk *)ctx;
	const char *b = da.DiskGetBSDName(disk);
	std::lock_guard<std::mutex> g(u->lock);
	if (!b || u->bsd != b)
		return;
	media_event("USB disk %.40s: unplugged (%s)", u->spec.c_str(), b);
	if (u->disk)
		CFRelease((DADiskRef)u->disk);
	u->disk = nullptr;
	u->bsd.clear();
	if (u->state == USB_READY && u->fd >= 0) {
		close(u->fd);			// never handed over
		u->fd = -1;
	}
	if (u->state == USB_INUSE)
		u->gone = true;			// the driver finds out at its next access
	else if (u->state != USB_LOST)
		u->state = USB_ABSENT;
}

// While ShapeShiftShaver runs, macOS never mounts it: Mac OS 9 has it
static DADissenterRef usb_mount_approval(DADiskRef disk, void *ctx)	// DA queue
{
	usb_disk *u = (usb_disk *)ctx;
	if (!usb_matches(u, disk))
		return NULL;
	static CFStringRef why = CFStringCreateWithCString(NULL, "ShapeShiftShaver gives this disk to Mac OS 9",
	                                                   kUSB_CFStringEncodingUTF8);
	return da.DissenterCreate(NULL, kUSB_DAReturnExclusiveAccess, why);
}

static void usb_start_host(usb_disk *u)
{
	if (!usb_load_da()) {
		std::lock_guard<std::mutex> g(u->lock);
		usb_note(u, "The USB disk \"%s\" cannot be watched: Disk Arbitration did not load.", u->spec.c_str());
		u->state = USB_REFUSED;
		return;
	}
	da.RegisterMountApproval(da.session, NULL, usb_mount_approval, u);
	da.RegisterDisappeared(da.session, NULL, usb_disappeared, u);
	da.RegisterAppeared(da.session, NULL, usb_appeared, u);	// also called for the disks already there
}

static void usb_poll_host(usb_disk *u)	// under u->lock; all is done by the callbacks
{
	(void)u;
}

static bool usb_present(usb_disk *u)	// under u->lock
{
	return !u->gone;
}

// Mac OS ejected it: macOS ejects the drive too, ready to be unplugged
static void usb_eject_host(usb_disk *u)
{
	DADiskRef disk;
	{
		std::lock_guard<std::mutex> g(u->lock);
		disk = (DADiskRef)u->disk;
		if (disk)
			CFRetain(disk);
	}
	if (!disk)
		return;
	dispatch_async(da.queue, ^{
		DADiskRef whole = da.DiskCopyWholeDisk(disk);
		if (whole) {
			da.DiskEject(whole, 0, NULL, NULL);		// kDADiskEjectOptionDefault
			CFRelease(whole);
		}
		CFRelease(disk);
	});
}
#endif // __APPLE__


#if !defined(__linux__) && !defined(__APPLE__)
// Other systems: not offered
static void usb_start_host(usb_disk *u)
{
	std::lock_guard<std::mutex> g(u->lock);
	usb_note(u, "A USB disk used directly works on Linux and macOS only.");
	u->state = USB_REFUSED;
}
static void usb_poll_host(usb_disk *) {}
static bool usb_present(usb_disk *) { return false; }
static void usb_eject_host(usb_disk *) {}
#endif


/*
 *  The interface for sys_unix.cpp
 */

static usb_disk *usb_disk_new(const char *spec, bool only_read = false)
{
	usb_disk *u = new usb_disk;		// lives as long as the program (callbacks)
	u->spec = spec;
	u->only_read = only_read;
	media_event("USB disk %.40s: watched", spec);
	usb_start_host(u);
	return u;
}

// The driver's poll: the disk's file descriptor when it just came, else -1
static int usb_disk_take(usb_disk *u, bool &read_only, uint64 &size)
{
	std::lock_guard<std::mutex> g(u->lock);
	usb_poll_host(u);
	if (u->state != USB_READY)
		return -1;
	const int fd = u->fd;
	u->fd = -1;
	u->state = USB_INUSE;
	read_only = u->read_only;
	size = u->size;
	usb_start_flusher(u, fd);
	return fd;
}

// Mac OS ejected it (fd: the driver's)
static void usb_disk_eject(usb_disk *u, int fd)
{
	usb_close_fd(u, fd, true);
	{
		std::lock_guard<std::mutex> g(u->lock);
		u->state = USB_EJECTED;
		media_event("USB disk %.40s: ejected by Mac OS, flushed", u->spec.c_str());
	}
	usb_eject_host(u);
}

// An access failed because the disk is gone (unplugged)
static void usb_disk_lost(usb_disk *u, int fd)
{
	usb_close_fd(u, fd, false);
	std::lock_guard<std::mutex> g(u->lock);
	if (u->state == USB_INUSE)
		u->state = USB_LOST;	// (else macOS already saw it come back: taken anew)
	usb_note(u, "The USB disk \"%s\" was unplugged without being ejected: Mac OS may have lost what it had "
	         "not written yet. Plug it in again and Mac OS takes it back; next time, drag its icon to the "
	         "Trash first.", u->spec.c_str());
	media_event("USB disk %.40s: gone while in use", u->spec.c_str());
}

// An access failed: is the disk still plugged in and still the one the
// driver holds? (else lost: a disk plugged back is taken anew)
static bool usb_disk_present(usb_disk *u)
{
	std::lock_guard<std::mutex> g(u->lock);
	return u->state == USB_INUSE && usb_present(u);
}

static void usb_disk_wrote(usb_disk *u)
{
	uint64 expected = 0;
	u->dirty_ms.compare_exchange_strong(expected, usb_now_ms());
}

// At quit
static void usb_disk_close(usb_disk *u, int fd)
{
	if (fd >= 0)
		usb_close_fd(u, fd, true);
}

static bool usb_disk_note(usb_disk *u, std::string &out)
{
	std::lock_guard<std::mutex> g(u->lock);
	if (u->note.empty())
		return false;
	out = u->note;
	u->note.clear();
	return true;
}

#endif // USBDISK_UNIX_H
