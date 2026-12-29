/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 *  disk_lock.h - one emulator at a time on a disk image (r89)
 *
 *  Shared by ShapeShiftShaver, Basilisk II and Ptolemy-Ports (C and C++).
 *  Its home is ShapeShiftShaver: copy it as it is, ask there for a change.
 *
 *  Two emulators that write one image damage it: each keeps in memory its own
 *  idea of the volume. So, before the first byte is read:
 *    - who may write takes the image alone (LOCK_EX);
 *    - who only reads shares it with other readers (LOCK_SH), never with a
 *      writer: the volume would change under him;
 *    - refused: the disk is not opened, and the user is told which one.
 *  The lock is the kernel's (flock). It lives as long as the open file: kept
 *  for the whole session, gone with the program (quit, crash, power cut),
 *  never a file left behind. SheepShaver on macOS takes the same one
 *  (O_EXLOCK). Open with O_CLOEXEC: a program started from the emulator would
 *  keep the lock after it.
 *  A .sparsebundle is a folder: the lock is on its file "token", where
 *  Apple's own tools put it.
 *  Windows: no lock, CreateFile with share mode 0 (sys_windows.cpp) does it.
 *  A real disk: O_EXCL on Linux (usbdisk_unix.h).
 */

#ifndef DISK_LOCK_H
#define DISK_LOCK_H

#ifndef _WIN32
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

/* fd: the image, open. 0: ours, or a file system without locks (some network
 * shares). -1: another program has it: close fd, do not use the disk */
static inline int disk_lock(int fd, int only_read)
{
	int r;
	do
		r = flock(fd, (only_read ? LOCK_SH : LOCK_EX) | LOCK_NB);
	while (r < 0 && errno == EINTR);
	return r < 0 && errno == EWOULDBLOCK ? -1 : 0;
}

/* For a program that opens the image elsewhere: a descriptor to keep open as
 * long as the disk is used (close: let go). -1: no such file, or not
 * readable; -2: another program has it */
static inline int disk_lock_path(const char *path, int only_read)
{
	char token[4096];
	struct stat st;
	int fd = -1;
	if (stat(path, &st) < 0)
		return -1;
	if (S_ISDIR(st.st_mode)) {
		if (snprintf(token, sizeof(token), "%s/token", path) >= (int)sizeof(token))
			return -1;
		path = token;
	}
	if (!only_read && (fd = open(path, O_RDWR | O_CLOEXEC)) < 0)
		only_read = 1;			/* cannot be written: a reader like another */
	if (fd < 0 && (fd = open(path, O_RDONLY | O_CLOEXEC)) < 0)
		return -1;
	if (disk_lock(fd, only_read) < 0) {
		close(fd);
		return -2;
	}
	return fd;
}
#endif

#endif
