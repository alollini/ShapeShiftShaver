/*
 *  xpram_unix.cpp - XPRAM handling, Unix specific stuff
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

#include <string>
using std::string;

#include "xpram.h"

char XPRAMNote[200];		// see xpram.h
bool XPRAMSaveOff;


/*
 *  ShapeShiftShaver 0.1.65: the PRAM file read whole, and written whole to
 *  a new file then renamed over the old one (never half-written). A file
 *  that exists but cannot be read is never saved over.
 */

static void xpram_read(const char *path)
{
	XPRAMSaveOff = false;
	int fd = open(path, O_RDONLY);
	if (fd < 0) {
		if (errno == ENOENT)
			snprintf(XPRAMNote, sizeof(XPRAMNote), "none yet: Mac OS starts with its defaults");
		else {
			XPRAMSaveOff = true;
			snprintf(XPRAMNote, sizeof(XPRAMNote), "could not be read (%s): Mac OS's defaults this time, "
			         "and the file left as it is", strerror(errno));
		}
		return;
	}
	ssize_t got = 0;
	while (got < XPRAM_SIZE) {
		const ssize_t n = read(fd, XPRAM + got, XPRAM_SIZE - got);
		if (n > 0)
			got += n;
		else if (n < 0 && errno == EINTR)
			continue;
		else
			break;
	}
	close(fd);
	if (got != XPRAM_SIZE)
		snprintf(XPRAMNote, sizeof(XPRAMNote), "only %ld of %d bytes: Mac OS's defaults for the rest",
		         (long)got, XPRAM_SIZE);
	else
		snprintf(XPRAMNote, sizeof(XPRAMNote), "read");
}

static void xpram_write(const char *path)
{
	if (XPRAMSaveOff || !*path)
		return;
	const string tmp = string(path) + ".new";
	int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0666);
	if (fd < 0) {
		fprintf(stderr, "WARNING: Unable to save %s (%s)\n", path, strerror(errno));
		return;
	}
	ssize_t done = 0;
	while (done < XPRAM_SIZE) {
		const ssize_t n = write(fd, XPRAM + done, XPRAM_SIZE - done);
		if (n > 0)
			done += n;
		else if (n < 0 && errno == EINTR)
			continue;
		else
			break;
	}
	const bool ok = done == XPRAM_SIZE && fsync(fd) == 0;
	close(fd);
	if (!ok || rename(tmp.c_str(), path) != 0) {
		fprintf(stderr, "WARNING: Unable to save %s (%s)\n", path, strerror(errno));
		unlink(tmp.c_str());		// (the old file stays)
	}
}


#if defined(__linux__) || defined(__HAIKU__)


// XPRAM file name, set by LoadPrefs() in prefs_unix.cpp
string xpram_name;

/*
 *  Load XPRAM from settings file
 */

void LoadXPRAM(const char* vmdir)
{
	assert(!xpram_name.empty());
	xpram_read(xpram_name.c_str());
}

/*
 *  Save XPRAM to settings file
 */

void SaveXPRAM(void)
{
	if (xpram_name.empty())			// (r87) leaving before it was read: nothing to save
		return;
	xpram_write(xpram_name.c_str());
}

/*
 *  Delete PRAM file
 */

void ZapPRAM(void)
{
	// Delete file
	assert(!xpram_name.empty());
	unlink(xpram_name.c_str());
}


#else	// __linux__


// XPRAM file name and path
#if POWERPC_ROM
const char XPRAM_FILE_NAME[] = ".shapeshiftshaver_nvram"; // ShapeShiftShaver: own PRAM file
#else
const char XPRAM_FILE_NAME[] = ".basilisk_ii_xpram";
#endif
static char xpram_path[1024];

static void build_default_xpram_path(void)
{
	const char *home = getenv("HOME");
	if (home != NULL && strlen(home) < sizeof(xpram_path) - sizeof(XPRAM_FILE_NAME) - 1) {
		snprintf(xpram_path, sizeof(xpram_path), "%s/%s", home, XPRAM_FILE_NAME);
	} else {
		snprintf(xpram_path, sizeof(xpram_path), "%s", XPRAM_FILE_NAME);
	}
}


/*
 *  Load XPRAM from settings file
 */

void LoadXPRAM(const char *vmdir)
{
	if (vmdir) {
#if POWERPC_ROM
		snprintf(xpram_path, sizeof(xpram_path), "%s/nvram", vmdir);
#else
		snprintf(xpram_path, sizeof(xpram_path), "%s/xpram", vmdir);
#endif
	} else {
		build_default_xpram_path();
	}

	// Load XPRAM from settings file
	xpram_read(xpram_path);
}


/*
 *  Save XPRAM to settings file
 */

void SaveXPRAM(void)
{
	xpram_write(xpram_path);
}


/*
 *  Delete PRAM file
 */

void ZapPRAM(void)
{
	// Construct default PRAM path only if LoadXPRAM() has not already set one (e.g. from vmdir)
	if (xpram_path[0] == 0) {
		build_default_xpram_path();
	}

	// Delete file
	unlink(xpram_path);
}


#endif	// __linux__

