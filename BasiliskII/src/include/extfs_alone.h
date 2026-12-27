/*
 *  extfs_alone.h - "._" files left alone in a shared folder, looked for at
 *                  every start (r83)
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
 *  "._x" holds the resource fork and the type of "x". When x is deleted,
 *  renamed or moved on the computer's side, "._x" stays behind, alone.
 *  At every start, over the whole folder (Alex, 27 Dec 2026):
 *
 *   - alone for more than 24 hours here: put aside, its path kept, in
 *       .macos/Lost companions/<day>/<path>/x.appledouble
 *     The day is in the folder's name: Dropbox changes the dates of files,
 *     not their names, and two computers read the same day.
 *   - x is back, without a "._" of its own: "._x" goes back next to it.
 *     Nothing is ever written over.
 *   - aside for more than 30 days: deleted. What r78 to r82 put aside (no day,
 *     no path) goes to "<day> unplaced" first, and counts from there.
 *
 *  Kept from harm:
 *   - only true AppleDouble files; only when the system says "no such file"
 *     (not "cannot be read") and no name of the folder is x's name written
 *     another way (accents, stand-ins, capitals: one name for the Mac);
 *   - "alone since" is not in the file's dates, which are older than the
 *     accident: a program that saves x by deleting it first would lose its
 *     fork. The first time a "._" file is seen alone is noted in memo, a small
 *     text file of this computer, outside the shared folder;
 *   - the file must also have arrived 24 hours ago: Dropbox may bring "._x"
 *     before x, and is often stopped while Mac OS runs;
 *   - x back with a "._" that has no resource fork, the one aside has one:
 *     never deleted (kept), a person has to choose;
 *   - each step is one system call: stopped anywhere, by a crash too, nothing
 *     is lost; another program at work in the same folder only makes one of
 *     the two find nothing to do.
 *
 *  One home: ShapeShiftShaver. Ptolemy-Ports takes this file as it is
 *  (ORCHESTRE 005). To use it: C++11, extfs_ad_core.h first (names and the
 *  AppleDouble header), then, for each shared folder:
 *      static ad_alone a;                 // lives as long as the program
 *      ad_alone_start(a, folder, memo);   // at the mount; a thread of its own
 *      ad_alone_stop(a);                  // before the program ends
 *      ad_alone_line(a, text, size);      // the profile's line, at any time
 *  Paths are UTF-8, on Windows too. On Windows: before any header that gives
 *  other meanings to stat, open, remove...
 */

#ifndef EXTFS_ALONE_H
#define EXTFS_ALONE_H

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <map>
#include <string>
#include <thread>
#include <vector>
#ifdef _WIN32
# include <windows.h>
# include <fcntl.h>
# include <io.h>
#else
# include <dirent.h>
# include <fcntl.h>
# include <signal.h>
# include <sys/stat.h>
# include <unistd.h>
#endif

struct ad_alone {
	std::atomic<bool> stop{false}, running{false};
	std::atomic<int> folders{0}, found{0}, waiting{0}, aside{0}, back{0}, erased{0}, kept{0}, failed{0}, ms{0};
};

/*
 *  The few things asked of the system
 */

enum al_kind { AL_NOTHING, AL_FILE, AL_FOLDER, AL_OTHER, AL_UNKNOWN };	// OTHER: a link...; UNKNOWN: the system does not say

struct al_item {
	std::string name;
	al_kind kind;
	bool hidden;
};

#ifdef _WIN32

static inline std::wstring al_wide(const std::string &path)
{
	std::string p;
	for (char c : path) {		// "/" is "\"; two of them, but at the start: one ("\\?\" wants it so)
		if (c == '/') c = '\\';
		if (c != '\\' || p.size() < 2 || p[p.size() - 1] != '\\')
			p += c;
	}
	if (p.size() > 2 && p[1] == ':' && p[2] == '\\')		// long paths, names as they are
		p = "\\\\?\\" + p;
	else if (p.compare(0, 2, "\\\\") == 0 && p.compare(0, 4, "\\\\?\\") != 0)
		p = "\\\\?\\UNC" + p.substr(1);
	std::wstring w(p.size() + 1, 0);
	w.resize(MultiByteToWideChar(CP_UTF8, 0, p.c_str(), (int)p.size(), &w[0], (int)w.size()));
	return w;
}

static inline bool al_narrow(const wchar_t *w, std::string &s)	// false: a name UTF-8 cannot write
{
	char b[1024];
	const int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, w, -1, b, sizeof(b), NULL, NULL);
	s = n > 0 ? b : "";
	return n > 0;
}

static inline al_kind al_kind_of(const WIN32_FIND_DATAW &d)
{
	// (a link or a mounted disk; not the marks of Dropbox and OneDrive)
	if ((d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && (d.dwReserved0 & 0x20000000))
		return AL_OTHER;
	return d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ? AL_FOLDER : AL_FILE;
}

static inline al_kind al_what(const std::string &path, time_t *came = NULL)
{
	WIN32_FIND_DATAW d;
	HANDLE h = FindFirstFileW(al_wide(path).c_str(), &d);
	if (h == INVALID_HANDLE_VALUE)
		return GetLastError() == ERROR_FILE_NOT_FOUND ? AL_NOTHING : AL_UNKNOWN;
	FindClose(h);
	if (came)		// made here on that day, whatever its other dates say
		*came = (time_t)((((unsigned long long)d.ftCreationTime.dwHighDateTime << 32 | d.ftCreationTime.dwLowDateTime)
						  - 116444736000000000ULL) / 10000000);
	return al_kind_of(d);
}

static inline bool al_list(const std::string &dir, std::vector<al_item> &out)
{
	WIN32_FIND_DATAW d;
	HANDLE h = FindFirstFileW(al_wide(dir + "/*").c_str(), &d);
	if (h == INVALID_HANDLE_VALUE)
		return false;
	do {
		al_item i;
		if (al_narrow(d.cFileName, i.name) && i.name != "." && i.name != "..") {
			i.kind = al_kind_of(d);
			i.hidden = i.name[0] == '.' || (d.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM));
			out.push_back(i);
		}
	} while (FindNextFileW(h, &d));
	const bool whole = GetLastError() == ERROR_NO_MORE_FILES;
	FindClose(h);
	return whole;
}

static inline bool al_move(const std::string &from, const std::string &to)	// never over another one
{
	return MoveFileExW(al_wide(from).c_str(), al_wide(to).c_str(), 0);
}
static inline bool al_replace(const std::string &from, const std::string &to)
{
	return MoveFileExW(al_wide(from).c_str(), al_wide(to).c_str(), MOVEFILE_REPLACE_EXISTING);
}
static inline bool al_delete(const std::string &path) { return DeleteFileW(al_wide(path).c_str()); }
static inline void al_rmdir(const std::string &path) { RemoveDirectoryW(al_wide(path).c_str()); }	// (empty ones only)
static inline void al_mkdir(const std::string &path)
{
	if (CreateDirectoryW(al_wide(path).c_str(), NULL) && path[path.rfind('/') + 1] == '.')
		SetFileAttributesW(al_wide(path).c_str(), FILE_ATTRIBUTE_HIDDEN);
}
static inline FILE *al_fopen(const std::string &path, const char *mode)
{
	if (*mode != 'r')
		return _wfopen(al_wide(path).c_str(), L"wb");
	// read without holding it: another program may move it meanwhile
	HANDLE h = CreateFileW(al_wide(path).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
	const int fd = h == INVALID_HANDLE_VALUE ? -1 : _open_osfhandle((intptr_t)h, _O_RDONLY | _O_BINARY);
	return fd < 0 ? NULL : _fdopen(fd, "rb");
}
static inline bool al_other_disk(const std::string &, const std::string &) { return false; }	// (a link there: AL_OTHER)

#else

static inline al_kind al_what(const std::string &path, time_t *came = NULL)
{
	struct stat st;
	if (lstat(path.c_str(), &st) != 0)
		return errno == ENOENT ? AL_NOTHING : AL_UNKNOWN;
	if (came)		// the day it came here: Dropbox, cp -p... set the other date
		*came = st.st_ctime;
	return S_ISREG(st.st_mode) ? AL_FILE : S_ISDIR(st.st_mode) ? AL_FOLDER : AL_OTHER;
}

static inline bool al_list(const std::string &dir, std::vector<al_item> &out)
{
	DIR *d = opendir(dir.c_str());
	if (!d)
		return false;
	struct dirent *de;
	for (errno = 0; (de = readdir(d)) != NULL; errno = 0) {
		al_item i;
		i.name = de->d_name;
		if (i.name == "." || i.name == "..")
			continue;
		i.hidden = i.name[0] == '.';
#ifdef DT_DIR
		i.kind = de->d_type == DT_DIR ? AL_FOLDER : de->d_type == DT_REG ? AL_FILE : de->d_type == DT_UNKNOWN ? AL_UNKNOWN : AL_OTHER;
		if (i.kind == AL_UNKNOWN)
#endif
			i.kind = al_what(dir + "/" + i.name);
		out.push_back(i);
	}
	const bool whole = errno == 0;
	closedir(d);
	return whole;
}

static inline bool al_move(const std::string &from, const std::string &to)	// never over another one
{
	// A second name, then the first one goes: link() refuses by itself a name
	// already taken. Two programs may be at it together, or one was stopped half
	// way: both names are then one file, and whoever comes finishes the move
	struct stat a, b;
	if (link(from.c_str(), to.c_str()) == 0
	 || (errno == EEXIST && lstat(from.c_str(), &a) == 0 && lstat(to.c_str(), &b) == 0 && a.st_dev == b.st_dev && a.st_ino == b.st_ino)) {
		if (unlink(from.c_str()) == 0 || errno == ENOENT)
			return true;
		unlink(to.c_str());
		return false;
	}
	// a disk without second names (exFAT, some network disks, Haiku's)
	return errno != EEXIST && al_what(to) == AL_NOTHING && rename(from.c_str(), to.c_str()) == 0;
}
static inline bool al_replace(const std::string &from, const std::string &to) { return rename(from.c_str(), to.c_str()) == 0; }
static inline bool al_delete(const std::string &path) { return unlink(path.c_str()) == 0; }
static inline void al_rmdir(const std::string &path) { rmdir(path.c_str()); }	// (empty ones only)
static inline void al_mkdir(const std::string &path) { mkdir(path.c_str(), 0777); }
static inline FILE *al_fopen(const std::string &path, const char *mode) { return fopen(path.c_str(), mode); }
static inline bool al_other_disk(const std::string &root, const std::string &dir)
{
	struct stat a, b;
	return stat(root.c_str(), &a) != 0 || lstat(dir.c_str(), &b) != 0 || a.st_dev != b.st_dev;
}

#endif

/*
 *  The work itself
 */

class al_tidy {
	const std::string root, memo;
	std::string shelf, today;				// where they are put aside; its folder of the day
	const time_t now;
	ad_alone &r;
	std::map<std::string, time_t> was, seen;	// "._" files seen alone, since when: last time, this time
	enum { DAY = 86400, KEEP_DAYS = 30 };

	// Days since 1970 of a folder named "2026-12-27" or "2026-12-27 unplaced"; -1: another name
	static long day_of(const std::string &n)
	{
		int y, m, d, len = 0;
		if (n.size() < 10 || (n.size() > 10 && n.substr(10) != " unplaced")
		 || sscanf(n.c_str(), "%4d-%2d-%2d%n", &y, &m, &d, &len) != 3 || len != 10 || m < 1 || m > 12 || d < 1 || d > 31)
			return -1;
		y -= m < 3;
		return 365L * y + y / 4 - y / 100 + y / 400 + (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1 - 719468;
	}

	static std::string day_name(time_t t)
	{
		struct tm tm;
		char b[32];
#ifdef _WIN32
		localtime_s(&tm, &t);
#else
		localtime_r(&t, &tm);
#endif
		strftime(b, sizeof(b), "%Y-%m-%d", &tm);
		return b;
	}

	// (dir "": the shared folder itself)
	static std::string in(const std::string &dir, const std::string &name) { return dir.empty() ? name : dir + "/" + name; }

	// The name as the Mac sees it, small letters: two spellings of one name are equal
	static std::string mac_key(const std::string &host)
	{
		char b[1024];
		ad_name_to_mac(host.c_str(), b, sizeof(b));
		for (char *p = b; *p; p++)
			if (*p >= 'A' && *p <= 'Z') *p += 'a' - 'A';
		return b;
	}

	// x among a folder's names: itself, else the same name written another way
	static const al_item *find(const std::vector<al_item> &items, const std::string &x)
	{
		const al_item *other = NULL;
		const std::string key = mac_key(x);
		for (const al_item &i : items)
			if (i.name == x)
				return &i;
			else if (!i.hidden && mac_key(i.name) == key)
				other = &i;
		return other;
	}

	// A true AppleDouble file, whole; fork: its resource fork's length
	static bool true_one(const std::string &path, uint32 &fork)
	{
		uint8 h[26 + 15 * 12];
		char tag[sizeof(ad_empty_tag)];
		ad_info ai;
		int fi, rf, n = 0;
		FILE *f = al_fopen(path, "rb");
		if (!f)
			return false;
		bool ok = fseek(f, 0, SEEK_END) == 0;
		const long size = ftell(f);
		rewind(f);
		ok = ok && size >= 26 && fread(h, 1, 26, f) == 26 && (n = ad_header_count(h)) > 0
			&& fread(h + 26, 12, n, f) == (size_t)n && ad_parse_entries(h, n, (uint32)size, ai, fi, rf);
		if (ok) {
			fork = ai.rf_len;
			if (fork == AD_EMPTY_RSRC && fseek(f, ai.rf_off + 16, SEEK_SET) == 0
			 && fread(tag, 1, sizeof(tag), f) == sizeof(tag) && memcmp(tag, ad_empty_tag, sizeof(tag)) == 0)
				fork = 0;		// Apple's "intentionally left blank"
		}
		fclose(f);
		return ok;
	}

	void read_memo()
	{
		char line[4096];
		FILE *f = al_fopen(memo, "r");
		if (!f)
			return;
		if (fgets(line, sizeof(line), f) && std::string(line) == memo_head())	// (another shared folder: nothing known)
			while (fgets(line, sizeof(line), f)) {
				char *name = strchr(line, '\t'), *end = strchr(line, '\n');
				if (name && end && end > name) {
					*end = 0;
					was[name + 1] = std::min((time_t)strtoll(line, NULL, 10), now);	// (a clock put back)
				}
			}
		fclose(f);
	}

	std::string memo_head() const { return "\"._\" files seen without their file, since when, in " + root + "\n"; }

	void write_memo() const
	{
		if (seen == was)
			return;
		const std::string tmp = memo + ".new";
		FILE *f = al_fopen(tmp, "w");
		if (!f)
			return;
		bool ok = fputs(memo_head().c_str(), f) >= 0;
		for (const auto &s : seen)
			ok = fprintf(f, "%lld\t%s\n", (long long)s.second, s.first.c_str()) > 0 && ok;
		ok = fclose(f) == 0 && ok;
		if (!ok || !al_replace(tmp, memo))
			al_delete(tmp);
	}

	// A folder of what was put aside. place: the same folder of the shared
	// folder is there, a true folder, all along the path. old: its 30 days are over
	void shelf_folder(const std::string &dir, const std::string &rel, bool place, bool old)
	{
		static const std::string tail = ".appledouble";
		std::vector<al_item> items, here;
		if (r.stop || !al_list(dir, items))
			return;
		bool listed = false;
		for (const al_item &i : items) {
			const std::string path = dir + "/" + i.name;
			if (i.kind == AL_FOLDER)
				shelf_folder(path, in(rel, i.name), place && al_what(root + "/" + in(rel, i.name)) == AL_FOLDER, old);
			uint32 fork = 0, its = 0;
			if (i.kind != AL_FILE || i.name.size() <= tail.size() || i.name.compare(i.name.size() - tail.size(), tail.size(), tail) != 0
			 || !true_one(path, fork))
				continue;
			const std::string at = root + "/" + (rel.empty() ? "" : rel + "/");
			if (place && !listed) {
				if (!al_list(at, here))
					return;				// what is there cannot be read: nothing is certain
				listed = true;
			}
			const al_item *x = place ? find(here, i.name.substr(0, i.name.size() - tail.size())) : NULL;
			if (x && (x->kind == AL_FILE || (x->kind == AL_FOLDER && !fork)) && al_move(path, at + "._" + x->name)) {
				r.back++;
				continue;
			}
			if (!old)
				continue;
			if (x && fork && true_one(at + "._" + x->name, its) && !its)
				r.kept++;
			else if (al_delete(path))
				r.erased++;
			else if (al_what(path) != AL_NOTHING)
				r.failed++;
		}
		al_rmdir(dir);
	}

	void look_at_shelf()
	{
		std::vector<al_item> items;
		if (!al_list(shelf, items))
			return;
		// the newest day first: the one that goes back if x was alone twice
		std::sort(items.begin(), items.end(), [](const al_item &a, const al_item &b) { return a.name > b.name; });
		for (const al_item &i : items) {
			const long day = day_of(i.name);
			const std::string path = shelf + "/" + i.name;
			uint32 fork;
			if (i.kind == AL_FOLDER && day >= 0)
				shelf_folder(path, "", i.name.size() == 10, day_of(today) - day > KEEP_DAYS);
			else if (i.kind == AL_FILE && i.name.size() > 12 && i.name.substr(i.name.size() - 12) == ".appledouble" && true_one(path, fork)) {
				al_mkdir(shelf + "/" + today + " unplaced");
				if (!al_move(path, shelf + "/" + today + " unplaced/" + i.name) && al_what(path) != AL_NOTHING)
					r.failed++;
			}
		}
	}

	// "._x" of the folder rel, x not among the names
	void one(const std::string &rel, const std::string &n, const std::vector<al_item> &items)
	{
		const std::string x = n.substr(2), dir = root + "/" + (rel.empty() ? "" : rel + "/"), key = in(rel, n);
		time_t came = now;
		uint32 fork;
		if (al_what(dir + x) != AL_NOTHING || find(items, x) || al_what(dir + n, &came) != AL_FILE || !true_one(dir + n, fork)
		 || key.find_first_of("\n\t") != std::string::npos)
			return;
		r.found++;
		const auto w = was.find(key);
		const time_t since = w == was.end() ? now : w->second;
		if (now - since <= DAY || now - came <= DAY) {
			seen[key] = since;
			r.waiting++;
			return;
		}
		if (al_what(dir + x) != AL_NOTHING)			// x came while we looked
			return;
		std::string to;
		bool moved = false;
		for (int tries = 0; tries < 3 && !moved; tries++) {		// (another program may take an empty folder away)
			to = shelf + "/" + today;
			al_mkdir(root + "/.macos");
			al_mkdir(shelf);
			al_mkdir(to);
			for (size_t at = 0; at < rel.size(); ) {
				const size_t end = std::min(rel.find('/', at), rel.size());
				to += "/" + rel.substr(at, end - at);
				al_mkdir(to);
				at = end + 1;
			}
			to += "/" + x + ".appledouble";
			moved = al_move(dir + n, to);
			if (!moved && al_what(dir + n) == AL_NOTHING)		// another program has just done it
				return;
		}
		if (!moved) {
			seen[key] = since;
			r.failed++;
		} else if (al_what(dir + x) != AL_NOTHING && al_move(to, dir + n))	// at the very same moment
			return;
		else
			r.aside++;
	}

	void walk()
	{
		static const char *const bins[] = { "$RECYCLE.BIN", "RECYCLER", "System Volume Information", "Trash", "Network Trash Folder" };
		std::vector<std::string> todo(1, "");
		while (!todo.empty() && !r.stop) {
			const std::string rel = todo.back();
			todo.pop_back();
			std::vector<al_item> items;
			if (!al_list(in(root, rel), items))		// (part of the names: nothing is certain)
				continue;
			r.folders++;
			for (const al_item &i : items) {
				if (i.name.compare(0, 2, "._") == 0) {
					// (not the shared folder's own "._.": its "x" is the folder)
					if (i.name.size() > 2 && i.name != "._." && i.name != "._\xef\x80\xa9" && !r.stop)
						one(rel, i.name, items);
				} else if (i.kind == AL_FOLDER && !i.hidden
						   && std::none_of(bins, bins + 5, [&](const char *b) { return i.name == b; })
						   && !al_other_disk(root, root + "/" + in(rel, i.name)))
					todo.push_back(in(rel, i.name));
			}
		}
		if (r.stop)			// not everything was looked at: what was known stays known
			seen.insert(was.begin(), was.end());
	}

	static std::string no_slash(std::string p)
	{
		while (p.size() > 1 && (p[p.size() - 1] == '/' || p[p.size() - 1] == '\\'))
			p.erase(p.size() - 1);
		return p;
	}

public:
	al_tidy(ad_alone &result, const std::string &folder, const std::string &note, time_t t)
		: root(no_slash(folder)), memo(note), shelf(root + "/.macos/Lost companions"), today(day_name(t)), now(t), r(result) {}

	void run()
	{
		const auto t0 = std::chrono::steady_clock::now();
		if (now > 1798000000 && al_what(root) != AL_NOTHING) {		// (a clock in the past, battery dead: days would mean nothing)
			look_at_shelf();
			read_memo();
			walk();
			write_memo();
		}
		r.ms = (int)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
	}
};

// On a thread of its own: a folder of many thousands of files, on a slow
// disk, must not hold the Mac's start
static inline void ad_alone_start(ad_alone &a, const std::string &folder, const std::string &memo)
{
	if (a.running.exchange(true))
		return;
	a.stop = false;
#ifndef _WIN32
	sigset_t all, before;			// the emulator's signals are not for this thread
	sigfillset(&all);
	pthread_sigmask(SIG_SETMASK, &all, &before);
#endif
	try {
		std::thread([&a, folder, memo] {
			try {
				al_tidy(a, folder, memo, time(NULL)).run();
			} catch (...) {			// no memory left: the next start does it
				a.failed++;
			}
			a.running = false;
		}).detach();
	} catch (...) {
		a.running = false;
	}
#ifndef _WIN32
	pthread_sigmask(SIG_SETMASK, &before, NULL);
#endif
}

// Half a second at most: a disk that does not answer must not hold the end
static inline void ad_alone_stop(ad_alone &a)
{
	a.stop = true;
	for (int i = 0; i < 50 && a.running; i++)
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
}

static inline void ad_alone_line(const ad_alone &a, char *out, size_t size)
{
	int n = snprintf(out, size, "\"._\" files without their file: %d found in %d folders (%s%d ms), %d put aside, %d put back, %d erased (30 days)",
					 (int)a.found, (int)a.folders, a.running ? "not finished, " : "", (int)a.ms, (int)a.aside, (int)a.back, (int)a.erased);
	if (a.waiting && n > 0 && (size_t)n < size)
		n += snprintf(out + n, size - n, "; %d wait for their 24 hours", (int)a.waiting);
	if (a.kept && n > 0 && (size_t)n < size)
		n += snprintf(out + n, size - n, "; %d kept: their file has another \"._\", without a resource fork", (int)a.kept);
	if (a.failed && n > 0 && (size_t)n < size)
		snprintf(out + n, size - n, "; %d could not be moved or erased", (int)a.failed);
}

#endif
