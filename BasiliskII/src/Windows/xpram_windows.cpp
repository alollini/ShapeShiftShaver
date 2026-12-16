/*
 *  xpram_windows.cpp - XPRAM handling, Windows specific stuff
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
typedef std::basic_string<TCHAR> tstring;

#include "xpram.h"

#include "prefs.h"

char XPRAMNote[200];		// see xpram.h
bool XPRAMSaveOff;

// XPRAM file name and path
#if POWERPC_ROM
const TCHAR XPRAM_FILE_NAME[] = TEXT("ShapeShiftShaver_nvram.dat");	// own PRAM file
#else
const TCHAR XPRAM_FILE_NAME[] = TEXT("BasiliskII_xpram.dat");
#endif
static tstring xpram_path;


/*
 *  Construct XPRAM path
 */

static void build_xpram_path(void)
{
	xpram_path.clear();
	const char *path = PrefsFindString("xpram");
	if (path && *path) xpram_path = path;
	else {
	int pwd_len = GetCurrentDirectory(0, NULL);
	TCHAR *pwd = new TCHAR[pwd_len];
	if (GetCurrentDirectory(pwd_len, pwd) == pwd_len - 1)
		xpram_path = tstring(pwd) + TEXT('\\');
	delete[] pwd;
	xpram_path += XPRAM_FILE_NAME;
	}
}


/*
 *  Load XPRAM from settings file
 */

void LoadXPRAM(const char *vmdir)
{
	// Construct XPRAM path
	build_xpram_path();
	XPRAMSaveOff = false;

	// Where it is, for profiles (not the path: it holds the user's name). The
	// settings file is looked for in the same folder.
	const char *where = ", the \"xpram\" setting's file";
	const char *x = PrefsFindString("xpram");
	if (!(x && *x)) {
		char exe[MAX_PATH], cwd[MAX_PATH];
		const DWORD n = GetModuleFileNameA(NULL, exe, sizeof(exe));
		char *slash = n > 0 && n < sizeof(exe) ? strrchr(exe, '\\') : NULL;
		if (slash)
			*slash = 0;
		const DWORD m = GetCurrentDirectoryA(sizeof(cwd), cwd);
		where = slash && m > 0 && m < sizeof(cwd) && !_stricmp(exe, cwd) ? ", in the program's folder"
		        : ", in the folder it was started from, not the program's";
	}

	// Read shared, a few times: another program (an antivirus, a backup or
	// sync tool) may hold the file a moment. Refused: Mac OS starts with its
	// default PRAM and the file is not saved over (0.1.65, issue 10: menu
	// blinking back on now and then)
	HANDLE fh = INVALID_HANDLE_VALUE;
	DWORD err = 0;
	for (int i = 0; i < 30; i++) {
		fh = CreateFile(xpram_path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
		                NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
		if (fh != INVALID_HANDLE_VALUE)
			break;
		err = GetLastError();
		if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND)
			break;
		Sleep(100);
	}
	if (fh == INVALID_HANDLE_VALUE) {
		if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND)
			snprintf(XPRAMNote, sizeof(XPRAMNote), "none yet%s: Mac OS starts with its defaults", where);
		else {
			XPRAMSaveOff = true;
			snprintf(XPRAMNote, sizeof(XPRAMNote), "could not be read (Windows error %lu)%s: Mac OS's "
			         "defaults this time, and the file left as it is", (unsigned long)err, where);
		}
		return;
	}
	DWORD got = 0;
	const BOOL ok = ReadFile(fh, XPRAM, XPRAM_SIZE, &got, NULL);
	const DWORD rerr = ok ? 0 : GetLastError();
	CloseHandle(fh);
	if (!ok) {
		XPRAMSaveOff = true;
		snprintf(XPRAMNote, sizeof(XPRAMNote), "could not be read (Windows error %lu)%s: Mac OS's defaults "
		         "this time, and the file left as it is", (unsigned long)rerr, where);
	} else if (got != (DWORD)XPRAM_SIZE)	// cut short (a crash while an older version wrote it)
		snprintf(XPRAMNote, sizeof(XPRAMNote), "only %lu of %d bytes%s: Mac OS's defaults for the rest",
		         (unsigned long)got, XPRAM_SIZE, where);
	else
		snprintf(XPRAMNote, sizeof(XPRAMNote), "read%s", where);
}



// Written whole to a new file, then swapped in: never a half-written PRAM
// file (0.1.65; it used to be cut, then written)
void SaveXPRAM(void)
{
	if (XPRAMSaveOff || xpram_path.empty())
		return;
	const tstring tmp = xpram_path + TEXT(".new");
	HANDLE fh = CreateFile(tmp.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
	                       FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, 0);
	if (fh == INVALID_HANDLE_VALUE)
		return;
	DWORD written = 0;
	const bool ok = WriteFile(fh, XPRAM, XPRAM_SIZE, &written, NULL) && written == (DWORD)XPRAM_SIZE
	                && FlushFileBuffers(fh);
	CloseHandle(fh);
	for (int i = 0; ok && i < 30; i++) {
		if (MoveFileEx(tmp.c_str(), xpram_path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
			return;
		Sleep(100);					// the old file held a moment by another program
	}
	DeleteFile(tmp.c_str());		// (the old file stays)
}



void ZapPRAM(void)
{
	// Construct PRAM path
	build_xpram_path();

	// Delete file
	DeleteFile(xpram_path.c_str());
}
