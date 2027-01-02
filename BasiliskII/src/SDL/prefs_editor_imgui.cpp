/*
 *  prefs_editor_imgui.cpp - settings window, the same on Linux, macOS and
 *  Windows: Dear ImGui (imgui/, MIT licence, Omar Cornut) drawn with SDL 2
 *
 *  ShapeShiftShaver (C) 2026 Alexandre Lollini (alollini) and contributors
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
 *  It changes the same settings as the older windows (GTK on Linux, Cocoa
 *  on macOS) through the same calls (PrefsFind*, PrefsReplace*, SavePrefs),
 *  so the settings file stays exactly as they write it. Each change goes
 *  into the settings at once; Start and Save write the file.
 */

#ifndef PTOLEMY_PORTS		// Ptolemy-Ports includes this file in its settings.cpp
#include "sysdeps.h"
#endif

#include <SDL.h>

#if SDL_VERSION_ATLEAST(2, 0, 18) && !SDL_VERSION_ATLEAST(3, 0, 0)

#include <string>
#include <vector>
#include <map>
#include <algorithm>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <dirent.h>
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#else
#include <unistd.h>
#include <limits.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <ifaddrs.h>
#include <net/if.h>
#endif

#include "imgui/imgui.h"
#include "imgui/imgui_internal.h"		// RenderCheckMark (menus)
#include "imgui/imgui_impl_sdl2.h"
#include "imgui/imgui_impl_sdlrenderer2.h"

#ifndef PTOLEMY_PORTS
#include "prefs.h"
#include "prefs_editor.h"
#include "prefs_check.h"
#include "what_file.h"
#include "user_strings.h"
#include "xpram.h"
#include "screen_room.h"
#include "host_keyboard.h"		// an Apple keyboard? (r92)
#ifdef SHEEPSHAVER
#include "main.h"			// Address0State
#endif
#endif

extern const char *PrefsFilePath(void);		// prefs_unix.cpp, prefs_windows.cpp

// r75: the same window for Basilisk II (Alex, 22 Dec), with only the
// settings that apply to it (IS_SSS false)
#ifdef SHEEPSHAVER
static const bool IS_SSS = true;
static const int NEW_DISK_MB = 256;
#define APP_NAME "ShapeShiftShaver"
#elif defined(PTOLEMY_PORTS)
static const bool IS_SSS = false;
static const int NEW_DISK_MB = 4096;
#define APP_NAME "Ptolemy-Ports"
#else
static const bool IS_SSS = false;
static const int NEW_DISK_MB = 64;
#define APP_NAME "Basilisk II"
#endif

namespace {

// Defined further down, used by the Disks pane (0.1.61)
void suggest_field(const char *id, const char *pref, const std::vector<std::string> &names, const char *help);
#ifndef _WIN32
std::vector<std::string> usb_volume_names(void);
#endif

/*
 *  Files and folders
 */

#ifdef _WIN32
const char SEP = '\\';
const char *SEPS = "\\/";
#else
const char SEP = '/';
const char *SEPS = "/";
#endif

bool is_sep(char c) { return strchr(SEPS, c) != NULL && c; }

std::string join(const std::string &dir, const std::string &name)
{
	if (dir.empty())
		return name;
	return is_sep(dir[dir.size() - 1]) ? dir + name : dir + SEP + name;
}

bool stat_path(const std::string &p, bool *is_dir, long long *size)
{
#ifdef _WIN32
	struct _stat64 st;
	if (p.empty() || _stat64(p.c_str(), &st) != 0)
		return false;
#else
	struct stat st;
	if (p.empty() || stat(p.c_str(), &st) != 0)
		return false;
#endif
	if (is_dir)
		*is_dir = S_ISDIR(st.st_mode);
#ifdef PTOLEMY_PORTS		// a disk, though a folder here
	if (p.size() > 13 && !p.compare(p.size() - 13, 13, ".sparsebundle")) {
		if (is_dir)
			*is_dir = false;
		if (size)
			*size = ptolemy_ports_size(p.c_str());
		return true;
	}
#endif
	if (size)
		*size = st.st_size;
	return true;
}

bool is_folder(const std::string &p)
{
	bool d = false;
	return stat_path(p, &d, NULL) && d;
}

// Folder above; "" above a Windows drive (the list of drives)
std::string parent_of(std::string s)
{
#ifdef _WIN32
	if (s.size() <= 3 && s.size() >= 2 && s[1] == ':')
		return "";
#endif
	while (s.size() > 1 && is_sep(s[s.size() - 1]))
		s.erase(s.size() - 1);
	size_t i = s.find_last_of(SEPS);
	if (i == std::string::npos)
		return "";
#ifdef _WIN32
	if (i == 2 && s[1] == ':')
		return s.substr(0, 3);
#endif
	return i == 0 ? s.substr(0, 1) : s.substr(0, i);
}

std::string base_name(const std::string &p)
{
	size_t i = p.find_last_of(SEPS);
	return i == std::string::npos ? p : p.substr(i + 1);
}

// A path from the program's folder (Windows' default settings: "UNIX",
// "Mac OS ROM") made full, so that Up works from it
std::string absolute(const std::string &p)
{
	if (p.empty())
		return p;
#ifdef _WIN32
	char buf[MAX_PATH * 4];
	return _fullpath(buf, p.c_str(), sizeof(buf)) ? std::string(buf) : p;
#else
	char buf[4096];
	return p[0] == '/' || !getcwd(buf, sizeof(buf)) ? p : join(buf, p);
#endif
}

std::string home_folder(void)
{
#ifdef _WIN32
	const char *h = getenv("USERPROFILE");
#else
	const char *h = getenv("HOME");
#endif
	return h && *h ? h : std::string(1, SEP);
}

std::string lower(std::string s)
{
	for (size_t i = 0; i < s.size(); i++)
		if (s[i] >= 'A' && s[i] <= 'Z')
			s[i] += 'a' - 'A';
	return s;
}

bool ends_with(const std::string &s, const char *end)
{
	size_t n = strlen(end);
	return s.size() >= n && lower(s.substr(s.size() - n)) == end;
}

bool is_cd_image(const std::string &path)
{
	return ends_with(path, ".iso") || ends_with(path, ".cdr") || ends_with(path, ".toast") || ends_with(path, ".cue");
}

std::string size_text(long long b)
{
	char t[32];
	if (b >= (1LL << 30))
		snprintf(t, sizeof(t), "%.1f GB", b / 1073741824.0);
	else if (b >= (1LL << 20))
		snprintf(t, sizeof(t), "%lld MB", (b + (1 << 19)) >> 20);
	else
		snprintf(t, sizeof(t), "%lld KB", (b + 1023) >> 10);
	return t;
}

// The settings file in the computer's text editor (for whoever prefers it)
void open_in_text_editor(const char *path)
{
	if (!path || !*path)
		return;
#ifdef _WIN32
	std::string cmd = std::string("notepad.exe \"") + path + "\"";
	STARTUPINFOA si;
	PROCESS_INFORMATION pi;
	ZeroMemory(&si, sizeof(si));
	si.cb = sizeof(si);
	ZeroMemory(&pi, sizeof(pi));
	if (CreateProcessA(NULL, &cmd[0], NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
		CloseHandle(pi.hThread);
		CloseHandle(pi.hProcess);
	}
#else
	// Twice forked: the editor is nobody's child here, no zombie
	pid_t pid = fork();
	if (pid == 0) {
		if (fork() == 0) {
#ifdef __APPLE__
			execlp("open", "open", "-t", path, (char *)NULL);
#elif defined(__HAIKU__)
			execlp("open", "open", path, (char *)NULL);
#else
			execlp("xdg-open", "xdg-open", path, (char *)NULL);
#endif
			_exit(127);
		}
		_exit(0);
	}
	if (pid > 0)
		waitpid(pid, NULL, 0);
#endif
}


/*
 *  Settings: read, written at each change
 */

std::map<std::string, std::vector<char> > text_bufs;	// fields being edited

char *field_buf(const char *pref)
{
	std::vector<char> &b = text_bufs[pref];
	if (b.empty()) {
		b.assign(1024, 0);
		const char *v = PrefsFindString(pref);
		if (v)
			strncpy(&b[0], v, b.size() - 1);
	}
	return &b[0];
}

// An emptied field: the item goes, and the program's default comes back at
// the next start. For these three the default is something (the whole
// computer "/", /dev/ttyS0, /dev/ttyS1: an emptied field came back filled,
// 0.1.45-0.1.52), so an empty value is kept instead: "none" where they are used
bool empty_means_none(const char *pref)
{
	return !strcmp(pref, "extfs") || !strcmp(pref, "seriala") || !strcmp(pref, "serialb");
}

void store_text(const char *pref, const char *v)
{
	if (v && *v)
		PrefsReplaceString(pref, v);
	else if (empty_means_none(pref))
		PrefsReplaceString(pref, "");
	else
		PrefsRemoveItem(pref);
}

void field_set(const char *pref, const std::string &v)
{
	char *b = field_buf(pref);
	strncpy(b, v.c_str(), 1023);
	b[1023] = 0;
	store_text(pref, b);
}

struct Volume {
	std::string path;
	int kind;			// 0 disk, 1 disk read-only ("*" in the file), 2 CD-ROM
	bool odd;			// a file that is no disk (is_disk)
};
std::vector<Volume> vols;
int vol_sel = -1;
std::string status;			// one line at the bottom: what was just done

void load_volumes(void)
{
	vols.clear();
	const char *s;
	std::string out;
	for (int i = 0; (s = PrefsFindString("disk", i)) != NULL; i++) {
		Volume v;
		v.kind = s[0] == '*' ? 1 : 0;
		v.path = s + v.kind;
#ifdef PTOLEMY_PORTS
		v.odd = !ptolemy_ports_disk(v.path.c_str());
#else
		v.odd = stat_path(v.path, NULL, NULL) && !what_file::is_disk(v.path);
#endif
		if (prefs_check::never_a_disk(v.path.c_str()))		// (r84)
			out += (out.empty() ? "" : ", ") + base_name(v.path);
		else
			vols.push_back(v);
	}
#ifndef PTOLEMY_PORTS		// (its CD has a field of its own)
	for (int i = 0; (s = PrefsFindString("cdrom", i)) != NULL; i++) {
		Volume v;
		v.kind = 2;
		v.path = s;
		v.odd = false;
		vols.push_back(v);
	}
#endif
	if (!out.empty())
		status = "Taken out of the list, no disk: " + out;
}

void store_volumes(void)
{
	while (PrefsFindString("disk"))
		PrefsRemoveItem("disk");
#ifndef PTOLEMY_PORTS
	while (PrefsFindString("cdrom"))
		PrefsRemoveItem("cdrom");
#endif
	for (size_t i = 0; i < vols.size(); i++)
		if (vols[i].kind == 2)
			PrefsAddString("cdrom", vols[i].path.c_str());
		else
			PrefsAddString("disk", ((vols[i].kind == 1 ? "*" : "") + vols[i].path).c_str());
}

std::string notice;			// framed text at the top: what to fix first
bool notice_fatal = false;
std::string warned;			// problems already shown once (Start goes on then)
const char *jump_tab = NULL;	// the pane to show (where the first problem is)

// The settings the start-up check reads: the notice follows them live
std::string check_key(void)
{
	std::string k;
	const char *v;
	for (int i = 0; (v = PrefsFindString("disk", i)) != NULL; i++)
		k += std::string(v) + "\n";
#ifdef PTOLEMY_PORTS
	const char *names[3] = { "disk", "extfs", "cdrom" };
#else
	const char *names[3] = { "rom", "extfs", "keycodefile" };
#endif
	for (int i = 0; i < 3; i++)
		k += std::string("|") + ((v = PrefsFindString(names[i])) ? v : "");
	return k + (PrefsFindBool("keycodes") ? "1" : "0");
}
std::string checked_key;

// The pane where a start-up problem is fixed (prefs_check.h's wording)
const char *pane_for(const std::string &problems)
{
	const size_t rom = problems.find("ROM file"), keys = problems.find("Keyboard map");
	const size_t first = std::min(problems.find("isk"), problems.find("hared folder"));
	if (rom != std::string::npos && rom < first && rom < keys)
		return "System";
	if (keys != std::string::npos && keys < first)
		return "Keyboard and Mouse";
	return "Disks";
}


/*
 *  Small widgets
 */

float em(float n) { return ImGui::GetFontSize() * n; }

ImVec4 rgb(int r, int g, int b, float a = 1.0f) { return ImVec4(r / 255.0f, g / 255.0f, b / 255.0f, a); }

// Alex's Mac OS 9 look (Kaleidoscope schemes "Alex grey" / "Alex Xgrey",
// Sapphire accent; his disk's highlight colour, read from HiliteRGB)
const ImVec4 HILITE = rgb(255, 204, 102);		// selection: lists, text
const ImVec4 SAPPHIRE_MENU = rgb(0, 51, 204);	// menu item under the mouse
const ImVec4 SAPPHIRE_THUMB = rgb(153, 153, 255), SAPPHIRE_PRESSED = rgb(102, 102, 204);

// A popup menu as on Mac OS: the item under the mouse in Sapphire with white
// text, the current one with a check mark (no other mark)
void menu_begin(void)
{
	ImGui::PushStyleColor(ImGuiCol_Header, rgb(0, 0, 0, 0));
	ImGui::PushStyleColor(ImGuiCol_HeaderHovered, SAPPHIRE_MENU);
	ImGui::PushStyleColor(ImGuiCol_HeaderActive, SAPPHIRE_MENU);
}

void menu_end(void) { ImGui::PopStyleColor(3); }

bool menu_item(const char *text, bool current)
{
	const float fs = ImGui::GetFontSize(), ind = fs * 1.25f;
	ImGui::PushID(text);
	const bool r = ImGui::Selectable("##item", false, ImGuiSelectableFlags_SpanAvailWidth,	// the whole menu width lights up
	                                 ImVec2(ImGui::CalcTextSize(text).x + ind + fs * 0.6f, 0));
	ImGui::PopID();
	const ImU32 col = ImGui::IsItemHovered() || ImGui::IsItemActive() ? IM_COL32(255, 255, 255, 255) : IM_COL32(0, 0, 0, 255);
	const ImVec2 a = ImGui::GetItemRectMin();
	ImDrawList *dl = ImGui::GetWindowDrawList();
	if (current) {
		ImGui::RenderCheckMark(dl, ImVec2(a.x + fs * 0.2f, a.y + fs * 0.2f), col, fs * 0.62f);
		if (ImGui::IsWindowAppearing())
			ImGui::SetScrollHereY();
	}
	dl->AddText(ImVec2(a.x + ind, a.y), col, text);
	return r;
}

// A text field with its contextual menu (r80; Alex's UX guidelines, section 6):
// right button or Control-click; Copy when text is selected, Paste where one can
// type. A field not in use yet is taken whole first, as the keyboard does it.
bool text_field(const char *id, char *b, size_t size, ImGuiInputTextFlags flags = 0, const char *hint = "")
{
	static int from, to;				// what was selected when the menu opened...
	static ImVec2 at;					// ...and where that was asked
	bool changed = ImGui::InputTextWithHint(id, hint, b, size, flags);
	const ImGuiID item = ImGui::GetItemID();
	const bool active = ImGui::IsItemActive(), typed = !(flags & ImGuiInputTextFlags_ReadOnly);
	if (ImGui::IsItemClicked(ImGuiMouseButton_Right) && !active)
		ImGui::ActivateItemByID(item);
	ImGui::PushID(id);
	if (ImGui::IsItemHovered() && ImGui::IsMouseReleased(ImGuiMouseButton_Right) && active) {
		const ImGuiInputTextState *st = ImGui::GetInputTextState(item);
		from = st ? std::min(st->GetSelectionStart(), st->GetSelectionEnd()) : 0;
		to = st ? std::max(st->GetSelectionStart(), st->GetSelectionEnd()) : 0;
		if (from == to && st)
			from = to = st->GetCursorPos();
		at = ImGui::GetMousePos();
		if (from < to || (typed && SDL_HasClipboardText()))
			ImGui::OpenPopup("##textmenu");
		ImGui::SetNavCursorVisible(false);	// no keyboard frame: the mouse opened it
	}
	if (ImGui::IsPopupOpen("##textmenu"))
		ImGui::SetNextWindowPos(at);
	if (ImGui::BeginPopup("##textmenu")) {
		std::string text = b;
		from = std::min(from, (int)text.size());
		to = std::min(to, (int)text.size());
		menu_begin();
		if (from < to && menu_item("Copy", false))
			ImGui::SetClipboardText(text.substr(from, to - from).c_str());
		if (typed && SDL_HasClipboardText() && menu_item("Paste", false)) {
			std::string in;
			for (const char *t = ImGui::GetClipboardText(); t && (unsigned char)*t >= 32; t++)	// one line
				if (!(flags & ImGuiInputTextFlags_CharsDecimal) || strchr("0123456789.-", *t))
					in += *t;
			text.replace(from, to - from, in);
			if (text.size() < size) {
				strcpy(b, text.c_str());
				changed = !(flags & ImGuiInputTextFlags_EnterReturnsTrue);
			}
		}
		menu_end();
		ImGui::EndPopup();
	}
	ImGui::PopID();
	return changed;
}

void tip(const char *text)
{
	if (text && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_AllowWhenDisabled)) {
		ImGui::BeginTooltip();
		ImGui::PushTextWrapPos(em(28));
		ImGui::TextUnformatted(text);
		ImGui::PopTextWrapPos();
		ImGui::EndTooltip();
	}
}

// Label in the left column, the control after it
void label(const char *text)
{
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted(text);
	ImGui::SameLine(em(11));
}

void check(const char *text, const char *pref, bool inverted, const char *help)
{
	bool v = PrefsFindBool(pref) != inverted;
	if (ImGui::Checkbox(text, &v))
		PrefsReplaceBool(pref, v != inverted);
	tip(help);
}

struct Choice { const char *value; const char *text; };
struct IChoice { int value; const char *text; };

void combo_text(const char *id, const char *pref, const Choice *c, int n, float width, const char *help)
{
	const char *cur = PrefsFindString(pref);
	int sel = 0;			// unknown value: the first (default) one
	for (int i = 0; i < n; i++)
		if (cur && !strcmp(cur, c[i].value))
			sel = i;
	ImGui::SetNextItemWidth(width);
	if (ImGui::BeginCombo(id, c[sel].text)) {
		menu_begin();
		for (int i = 0; i < n; i++)
			if (menu_item(c[i].text, i == sel))
				PrefsReplaceString(pref, c[i].value);
		menu_end();
		ImGui::EndCombo();
	}
	tip(help);
}

void combo_int(const char *id, const char *pref, const IChoice *c, int n, float width, const char *help,
               const char *other_fmt = NULL)
{
	int cur = PrefsFindInt32(pref), sel = -1;
	for (int i = 0; i < n; i++)
		if (cur == c[i].value)
			sel = i;
	char other[64] = "";
	if (sel < 0)
		snprintf(other, sizeof(other), other_fmt ? other_fmt : "%d", cur);
	ImGui::SetNextItemWidth(width);
	if (ImGui::BeginCombo(id, sel >= 0 ? c[sel].text : other)) {
		menu_begin();
		for (int i = 0; i < n; i++)
			if (menu_item(c[i].text, i == sel))
				PrefsReplaceInt32(pref, c[i].value);
		menu_end();
		ImGui::EndCombo();
	}
	tip(help);
}

// The default button's thick outline, as on Mac OS (Return presses it)
void default_ring(void)
{
	ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
	const float r = ImGui::GetStyle().FrameRounding, t = ImGui::GetFontSize() * 0.16f;
	ImGui::GetWindowDrawList()->AddRect(ImVec2(a.x - t - 1, a.y - t - 1), ImVec2(b.x + t + 1, b.y + t + 1),
	                                    ImGui::GetColorU32(ImGuiCol_Text), r + t, t);
}

// Text field + Choose... button; true when changed
bool path_field(const char *id, const char *pref, float width, const char *help);
void picker_open(const std::string &target, const char *title, const std::string &start, int mode);


/*
 *  File picker (ImGui has none): folders first, double-click opens or
 *  chooses; modes: a file, a folder, a new file (name + size)
 */

enum { PICK_FILE, PICK_FOLDER, PICK_NEW_DISK };

struct Entry { std::string name; bool dir; long long size; };

struct Picker {
	bool want_open;
	std::string target;			// a setting's name, or "+disk", "+newdisk"
	std::string title;
	int mode;
	std::string dir;			// "" = the list of drives (Windows)
	std::vector<Entry> list;
	int sel;
	bool hidden;
	char name[256];
	int size_mb;
	char typed[1024];			// the folder's path, editable
	std::string error;
} pick;

void picker_load(const std::string &dir)
{
	pick.dir = dir;
	pick.list.clear();
	pick.sel = -1;
	pick.error.clear();
	strncpy(pick.typed, dir.c_str(), sizeof(pick.typed) - 1);
	pick.typed[sizeof(pick.typed) - 1] = 0;
#ifdef _WIN32
	if (dir.empty()) {
		DWORD m = GetLogicalDrives();
		for (int i = 0; i < 26; i++)
			if (m & (1u << i)) {
				Entry e;
				e.name = std::string(1, (char)('A' + i)) + ":\\";
				e.dir = true;
				e.size = 0;
				pick.list.push_back(e);
			}
		return;
	}
#endif
	DIR *d = opendir(dir.c_str());
	if (!d) {
		pick.error = "This folder cannot be read.";
		return;
	}
	struct dirent *de;
	while ((de = readdir(d)) != NULL) {
		std::string n = de->d_name;
		if (n == "." || n == "..")
			continue;
		if (!pick.hidden && n[0] == '.')		// hidden files, "._" companions
			continue;
		Entry e;
		e.name = n;
		e.dir = false;
		e.size = 0;
		if (!stat_path(join(dir, n), &e.dir, &e.size))
			continue;
		if (pick.mode == PICK_FOLDER && !e.dir)
			continue;
		pick.list.push_back(e);
	}
	closedir(d);
	struct by_name {
		bool operator()(const Entry &a, const Entry &b) const {
			if (a.dir != b.dir)
				return a.dir;
			return lower(a.name) < lower(b.name);
		}
	};
	std::sort(pick.list.begin(), pick.list.end(), by_name());
}

// Starts where the current file or folder is, else above it, else home
void picker_open(const std::string &target, const char *title, const std::string &start, int mode)
{
	pick.want_open = true;
	pick.target = target;
	pick.title = title;
	pick.mode = mode;
	pick.size_mb = NEW_DISK_MB;
	strcpy(pick.name, mode == PICK_NEW_DISK ? "New Disk.dsk" : "");
	const std::string full = absolute(start);
	std::string d = full;
	if (!d.empty() && !is_folder(d))
		d = parent_of(d);
	while (!d.empty() && !is_folder(d) && parent_of(d) != d)
		d = parent_of(d);
	if (d.empty() || !is_folder(d))
		d = home_folder();
	// A start folder inside a hidden one (~/.local/bin): hidden items shown, or the
	// list would look empty (Alex, 18 Dec)
	pick.hidden = false;
	for (size_t i = 0; i + 1 < d.size(); i++)
		if (d[i] == SEP && d[i + 1] == '.' && d.compare(i + 1, 2, "..") != 0)
			pick.hidden = true;
	picker_load(d);
	for (size_t i = 0; i < pick.list.size(); i++)		// the current file, selected
		if (!pick.list[i].dir && join(d, pick.list[i].name) == full)
			pick.sel = (int)i;
}

std::string refused;		// what was given and went nowhere, and why: an alert

void add_volume(const std::string &path, int kind)
{
#ifndef PTOLEMY_PORTS
	if (!what_file::is_disk(path)) {
		refused = "\"" + base_name(path) + "\" holds nothing of a disk's. It is not added.";
		return;
	}
#endif
	for (size_t i = 0; i < vols.size(); i++)
		if (vols[i].path == path) {
			vol_sel = (int)i;
			status = "Already in the list: " + base_name(path);
			return;
		}
	Volume v;
	v.path = path;
	v.kind = kind;
	v.odd = false;
	vols.push_back(v);
	vol_sel = (int)vols.size() - 1;
	store_volumes();
	status = "Added: " + base_name(path);
}

bool create_disk(const std::string &path, int mb)
{
	if (stat_path(path, NULL, NULL)) {
		pick.error = "A file of that name is already there: choose another name.";
		return false;
	}
#ifdef _WIN32
	// Sparse, and its length set: there at once, and no larger on this computer than
	// what is written in it. (_chsize_s wrote gigabytes of zeros: minutes, and "Not
	// Responding"; ccmac6100, issue 1 of Ptolemy-Ports, whose lines these are; r80)
	int fd = _open(path.c_str(), _O_CREAT | _O_EXCL | _O_RDWR | _O_BINARY, _S_IREAD | _S_IWRITE);
	HANDLE file = fd >= 0 ? (HANDLE)_get_osfhandle(fd) : INVALID_HANDLE_VALUE;
	DWORD none;
	LARGE_INTEGER length;
	length.QuadPart = (LONGLONG)mb << 20;
	if (fd >= 0)			// (refused on a disk without sparse files, FAT: nothing lost)
		DeviceIoControl(file, 0x900c4 /* FSCTL_SET_SPARSE */, NULL, 0, NULL, 0, &none, NULL);
	bool ok = fd >= 0 && SetFilePointerEx(file, length, NULL, FILE_BEGIN) && SetEndOfFile(file);
	if (fd >= 0)
		_close(fd);
#else
	int fd = open(path.c_str(), O_CREAT | O_EXCL | O_WRONLY, 0644);
	bool ok = fd >= 0 && ftruncate(fd, (off_t)mb << 20) == 0;
	if (fd >= 0)
		close(fd);
#endif
	if (!ok) {
		pick.error = "The disk could not be created there.";
		if (fd >= 0)
			remove(path.c_str());
		return false;
	}
	return true;
}

void picker_chosen(const std::string &path)
{
#ifdef PTOLEMY_PORTS		// as if it were let go on the window
	if (pick.target == "+disk" || pick.target == "+newdisk")
		return ptolemy_ports_dropped(path.c_str());
#endif
	if (pick.target == "+disk")
		add_volume(path, is_cd_image(path) ? 2 : 0);
	else if (pick.target == "+newdisk") {
		add_volume(path, 0);
		status = "New disk: " + base_name(path) + " (Mac OS offers to initialize it)";
	} else
		field_set(pick.target.c_str(), path);
}

void picker_draw(void)
{
	if (pick.want_open) {
		ImGui::OpenPopup("###picker");
		pick.want_open = false;
	}
	ImGuiIO &io = ImGui::GetIO();
	ImGui::SetNextWindowSize(ImVec2(io.DisplaySize.x * 0.86f, io.DisplaySize.y * 0.84f), ImGuiCond_Always);
	ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
	// A movable-modal dialog as in Alex grey: plain title bar, title centred
	const std::string title = pick.title + "###picker";
	if (!ImGui::BeginPopupModal(title.c_str(), NULL, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse))
		return;

	// Folder line: up, home, the path (type one and Return)
	if (ImGui::Button("Up") && !(pick.dir.empty()))
		picker_load(parent_of(pick.dir) == pick.dir ? pick.dir : parent_of(pick.dir));
	ImGui::SameLine();
	if (ImGui::Button("Home"))
		picker_load(home_folder());
	ImGui::SameLine();
	ImGui::SetNextItemWidth(-em(9));
	const bool typed = text_field("##typed", pick.typed, sizeof(pick.typed), ImGuiInputTextFlags_EnterReturnsTrue);
	if (typed) {
		std::string t = pick.typed;
		if (is_folder(t))
			picker_load(t);
		else if (pick.mode == PICK_FILE && stat_path(t, NULL, NULL)) {
			picker_chosen(t);
			ImGui::CloseCurrentPopup();
		} else
			pick.error = "No folder there.";
	}
	ImGui::SameLine();
	if (ImGui::Checkbox("Hidden", &pick.hidden))
		picker_load(pick.dir);
	tip("Show hidden files and folders (names that begin with a period)");

	// The list
	const float bottom = ImGui::GetFrameHeightWithSpacing() * (pick.mode == PICK_NEW_DISK ? 3.2f : 2.2f);
	std::string go;					// a folder to open after the list
	bool choose = false;
	ImGui::PushStyleColor(ImGuiCol_ChildBg, rgb(255, 255, 255));
	if (ImGui::BeginTable("##files", 2, ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter,
	                      ImVec2(0, -bottom))) {
		ImGui::TableSetupScrollFreeze(0, 1);
		ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch);
		ImGui::TableSetupColumn("Size", ImGuiTableColumnFlags_WidthFixed, em(6));
		ImGui::TableHeadersRow();
		for (int i = 0; i < (int)pick.list.size(); i++) {
			const Entry &e = pick.list[i];
			ImGui::TableNextRow();
			ImGui::TableSetColumnIndex(0);
			ImGui::PushID(i);
			std::string shown = e.dir ? e.name + (pick.dir.empty() ? "" : std::string(1, SEP)) : e.name;
			if (ImGui::Selectable(shown.c_str(), pick.sel == i,
			                      ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowDoubleClick)) {
				pick.sel = i;
				if (pick.mode == PICK_NEW_DISK && !e.dir)
					strncpy(pick.name, e.name.c_str(), sizeof(pick.name) - 1);
				if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
					if (e.dir)
						go = join(pick.dir, e.name);
					else if (pick.mode == PICK_FILE)
						choose = true;
				}
			}
			ImGui::PopID();
			ImGui::TableSetColumnIndex(1);
			if (!e.dir)
				ImGui::TextDisabled("%s", size_text(e.size).c_str());
		}
		ImGui::EndTable();
	}
	ImGui::PopStyleColor();
	if (!go.empty())
		picker_load(go);

	if (pick.mode == PICK_NEW_DISK) {
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted("Name:");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(em(16));
		text_field("##name", pick.name, sizeof(pick.name));
		ImGui::SameLine();
		ImGui::TextUnformatted("Size:");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(em(7));
		ImGui::InputInt("MB##size", &pick.size_mb, 64, 256);
		pick.size_mb = std::max(1, std::min(pick.size_mb, 2047 * 1024));
		tip("An empty disk image: Mac OS offers to initialize it at the next start");
	}
	if (!pick.error.empty())
		ImGui::TextColored(ImVec4(0.7f, 0.0f, 0.0f, 1.0f), "%s", pick.error.c_str());
	else
		ImGui::TextDisabled("%s", pick.dir.empty() ? "Drives" : pick.dir.c_str());

	// Buttons, the default one last (Return)
	const char *ok = pick.mode == PICK_NEW_DISK ? "Create" : "Choose";
	const float bw = em(6.5f);
	ImGui::SetCursorPosX(ImGui::GetWindowWidth() - 2 * bw - ImGui::GetStyle().ItemSpacing.x - ImGui::GetStyle().WindowPadding.x);
	if (ImGui::Button("Cancel", ImVec2(bw, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape))
		ImGui::CloseCurrentPopup();
	ImGui::SameLine();
	bool enter = !typed && !ImGui::IsAnyItemActive() && (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter));
	bool pressed = ImGui::Button(ok, ImVec2(bw, 0));
	default_ring();
	if (pressed || choose || enter) {
		const Entry *e = pick.sel >= 0 && pick.sel < (int)pick.list.size() ? &pick.list[pick.sel] : NULL;
		if (pick.mode == PICK_FILE) {
			if (e && e->dir)
				picker_load(join(pick.dir, e->name));
			else if (e) {
				picker_chosen(join(pick.dir, e->name));
				ImGui::CloseCurrentPopup();
			}
		} else if (pick.mode == PICK_FOLDER) {
			if (!pick.dir.empty()) {
				picker_chosen(e && e->dir ? join(pick.dir, e->name) : pick.dir);
				ImGui::CloseCurrentPopup();
			}
		} else if (!pick.dir.empty() && pick.name[0]) {
			std::string p = join(pick.dir, pick.name);
			if (create_disk(p, pick.size_mb)) {
				picker_chosen(p);
				ImGui::CloseCurrentPopup();
			}
		}
	}
	ImGui::EndPopup();
}

std::string lit;			// the field a drop has just filled, and until when it shows
Uint32 lit_until = 0;
bool lit_seen = true;		// (scrolled to)

void ring_if_lit(const char *pref)		// round the last item (r87, from Ptolemy-Ports)
{
	if (lit != pref || SDL_GetTicks() >= lit_until)
		return;
	const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
	ImGui::GetWindowDrawList()->AddRect(ImVec2(a.x - 3, a.y - 3), ImVec2(b.x + 3, b.y + 3), ImGui::GetColorU32(HILITE), 3, 3);
	if (!lit_seen)
		ImGui::SetScrollHereY();
	lit_seen = true;
}

bool path_field(const char *id, const char *pref, float width, const char *help)
{
	char *b = field_buf(pref);
	ImGui::SetNextItemWidth(width > 0 ? width : -em(6.5f));
	bool changed = text_field(id, b, 1024);
	tip(help);
	if (changed)
		store_text(pref, b);
	ring_if_lit(pref);
	ImGui::SameLine();
	ImGui::PushID(id);
	if (ImGui::Button("Choose...", ImVec2(-FLT_MIN, 0))) {
		bool folder = !strcmp(pref, "extfs");
		std::string start = b;
		if (start.empty() && !strcmp(pref, "chimefile") && PrefsFindString("rom"))
			start = PrefsFindString("rom");		// startup.wav usually sits by the ROM
		picker_open(pref, folder ? "Choose a folder" : "Choose a file", start, folder ? PICK_FOLDER : PICK_FILE);
	}
	ImGui::PopID();
	return changed;
}


/*
 *  Panes
 */

// The list and its buttons; below: how many lines of the pane stay for the rest; kinds: 3, or 2 without CD-ROM
void list_of_volumes(const char *intro, float below, int most)
{
	ImGui::TextUnformatted(intro);
	const float list_h = std::max(em(7), ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * below);
	static const char *kinds[3] = { "Disk", "Disk, locked", "CD-ROM" };
	ImGui::PushStyleColor(ImGuiCol_ChildBg, rgb(255, 255, 255));	// white, as Mac OS's lists
	if (ImGui::BeginTable("##vols", 3, ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter |
	                      ImGuiTableFlags_BordersInnerV, ImVec2(0, list_h))) {
		ImGui::TableSetupScrollFreeze(0, 1);
		ImGui::TableSetupColumn("File", ImGuiTableColumnFlags_WidthStretch);
		ImGui::TableSetupColumn("Kind", ImGuiTableColumnFlags_WidthFixed, em(7.5f));
		ImGui::TableSetupColumn("Size", ImGuiTableColumnFlags_WidthFixed, em(5));
		ImGui::TableHeadersRow();
		for (int i = 0; i < (int)vols.size(); i++) {
			ImGui::TableNextRow();
			ImGui::PushID(i);
			ImGui::TableSetColumnIndex(0);
			long long sz = 0;
			bool drive = false;
			bool there = stat_path(vols[i].path, &drive, &sz);
			// A drive of the computer ("D:\" on Windows) has no file name after
			// its last separator: the row looked empty, with "0 KB" (issue 15)
			std::string shown = base_name(vols[i].path);
			if (shown.empty())
				shown = vols[i].path;
			if (ImGui::Selectable(shown.c_str(), vol_sel == i, ImGuiSelectableFlags_AllowOverlap))
				vol_sel = i;
			tip(vols[i].path.c_str());
			ImGui::TableSetColumnIndex(1);
			ImGui::SetNextItemWidth(-FLT_MIN);
			if (ImGui::BeginCombo("##kind", kinds[vols[i].kind])) {
				menu_begin();
				for (int k = 0; k < most; k++)
					if (menu_item(kinds[k], k == vols[i].kind)) {
						vols[i].kind = k;
						store_volumes();
					}
				menu_end();
				ImGui::EndCombo();
			}
			tip(most < 3 ? "Disk: Mac OS reads and writes it. Locked: read only"
			             : "Disk: Mac OS reads and writes it. Locked: read only. CD-ROM: a CD image (.iso, .cdr, .toast; .cue with its .bin, songs too)");
			ImGui::TableSetColumnIndex(2);
			if (there && drive)
				ImGui::TextDisabled("drive");
			else if (there && !vols[i].odd)
				ImGui::TextDisabled("%s", size_text(sz).c_str());
			else
				ImGui::TextColored(ImVec4(0.7f, 0.0f, 0.0f, 1.0f), there ? "not a disk" : "missing");
			ImGui::PopID();
		}
		ImGui::EndTable();
	}
	ImGui::PopStyleColor();
	std::string first_disk = vols.empty() ? "" : vols[0].path;
	if (ImGui::Button("Add..."))
		picker_open("+disk", "Choose a disk image to add", first_disk, PICK_FILE);
	tip("A Mac OS disk image (.dsk, .img, .hfv...) or a CD image. Or drop it on this window.");
	ImGui::SameLine();
	if (ImGui::Button("New Disk..."))
		picker_open("+newdisk", "Create an empty disk image", first_disk, PICK_NEW_DISK);
	ImGui::SameLine();
	bool has = vol_sel >= 0 && vol_sel < (int)vols.size();
	ImGui::BeginDisabled(!has);
	if (ImGui::Button("Remove")) {
		status = "Removed from the list (the file stays): " + base_name(vols[vol_sel].path);
		vols.erase(vols.begin() + vol_sel);
		vol_sel = std::min(vol_sel, (int)vols.size() - 1);
		store_volumes();
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::BeginDisabled(!has || vol_sel == 0);
	if (ImGui::Button("Move Up")) {
		std::swap(vols[vol_sel], vols[vol_sel - 1]);
		vol_sel--;
		store_volumes();
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::BeginDisabled(!has || vol_sel + 1 >= (int)vols.size());
	if (ImGui::Button("Move Down")) {
		std::swap(vols[vol_sel], vols[vol_sel + 1]);
		vol_sel++;
		store_volumes();
	}
	ImGui::EndDisabled();
}

void pane_volumes(void)
{
	list_of_volumes("Disks Mac OS sees, in this order (it starts from the first one that can):", 6.2f, 3);
	ImGui::Spacing();
	static const IChoice boot[] = { {0, "Any disk"}, {-62, "CD-ROM"} };
	label("Start from:");
	combo_int("##bootdriver", "bootdriver", boot, 2, em(9), "CD-ROM: Mac OS starts from a CD image or drive first");
	ImGui::SameLine();
	check("CD-ROM driver", "nocdrom", true, "CD and DVD drives, and disk images dropped on the Mac window (mounted as CD-ROMs, read-only)");

	label("Shared folder:");
	path_field("##extfs", "extfs", 0,
	           "This computer's folder that Mac OS shows as a disk named after it (UNIX on Linux and macOS). "
	           "Empty: none. Mac files keep their resource fork and Finder info there in \"._\" companion files. "
	           "Files and folders dropped on the Mac window are copied into it.");
#if !defined(_WIN32) && !defined(__HAIKU__)
	// A real disk used directly (0.1.61, Unix/usbdisk_unix.h)
	static std::vector<std::string> usb_names;
	static bool usb_listed = false;
	if (!usb_listed) {
		usb_names = usb_volume_names();
		usb_listed = true;
	}
	label("USB disk:");
	suggest_field("##usbdisk", "usbdisk", usb_names,
	              "A real disk (HFS or HFS+, Apple partition map or GPT) by its volume's name or UUID: Mac OS "
	              "mounts it as soon as it is plugged in, even during the session; drag its icon to the Trash "
	              "before unplugging it. This computer leaves it alone meanwhile. macOS asks for an "
	              "administrator's password at each plug; Linux needs a rule once (the message says which). "
	              "The list: volumes plugged in now. Taken into account at the next start.");
#endif
}

#ifndef _WIN32
// The volumes plugged in now, for the USB disk field: macOS, those in
// /Volumes (not the start-up disk); Linux, the labels udev knows on USB
std::vector<std::string> usb_volume_names(void)
{
	std::vector<std::string> v;
#ifdef __APPLE__
	const char *dir = "/Volumes";
#else
	const char *dir = "/dev/disk/by-label";
#endif
	DIR *d = opendir(dir);
	if (!d)
		return v;
	while (struct dirent *e = readdir(d)) {
		if (e->d_name[0] == '.')
			continue;
		std::string n = e->d_name;
#ifdef __APPLE__
		struct stat st;
		if (lstat((std::string(dir) + "/" + n).c_str(), &st) != 0 || S_ISLNK(st.st_mode))
			continue;			// the start-up disk is a link to /
#else
		{						// on USB only, as the engine takes them (0.1.62)
			char dev[PATH_MAX], sys[PATH_MAX];
			const std::string link = std::string(dir) + "/" + n;
			if (!realpath(link.c_str(), dev) || !strrchr(dev, '/')
			 || !realpath((std::string("/sys/class/block") + strrchr(dev, '/')).c_str(), sys) || !strstr(sys, "/usb"))
				continue;
		}
		std::string out;		// udev: "\xHH" for other bytes
		for (size_t i = 0; i < n.size(); i++) {
			unsigned x;
			if (n[i] == '\\' && i + 3 < n.size() && n[i + 1] == 'x' && sscanf(n.c_str() + i + 2, "%2x", &x) == 1) {
				out += (char)x;
				i += 3;
			} else
				out += n[i];
		}
		n = out;
#endif
		v.push_back(n);
	}
	closedir(d);
	std::sort(v.begin(), v.end());
	return v;
}
#endif

// Window sizes (as the GTK window offers them, 0.1.20): Apple's, this
// screen's shape at 624/720/768/870 lines, half the screen
std::vector<std::pair<int, int> > screen_sizes(int sw, int sh)
{
	static const int apple[][2] = { {640, 480}, {800, 600}, {832, 624}, {1024, 768}, {1152, 870}, {1280, 1024}, {1600, 1200} };
	std::vector<std::pair<int, int> > v;		// height, width: sorted by height
	for (size_t i = 0; i < sizeof(apple) / sizeof(apple[0]); i++)
		if (apple[i][0] <= sw && apple[i][1] <= sh)
			v.push_back(std::make_pair(apple[i][1], apple[i][0]));
	if (sh > 0 && sw * 10 > sh * 14) {
		static const int wide_h[4] = { 624, 720, 768, 870 };
		for (int i = 0; i < 4; i++) {
			const int h = wide_h[i];
			const int w = (int)(((long long)h * sw + 4 * sh) / (8 * sh)) * 8;
			if (w <= sw && h <= sh)
				v.push_back(std::make_pair(h, w));
		}
	}
	if (sw / 2 >= 640)
		v.push_back(std::make_pair(sh / 2, (sw / 2) & ~7));
	std::sort(v.begin(), v.end());
	v.erase(std::unique(v.begin(), v.end()), v.end());
	return v;
}

int screen_w = 1920, screen_h = 1080;	// this computer's screen (points)

// "1024 x 768  (4:3)" (issue 19, r89): in full screen a size of another shape
// than the screen's has black bands. Shapes within 1 %: 1152 x 870 is a 4:3;
// here: say too that it is this screen's shape (widths go by 8 points)
void size_text(char *t, size_t n, int w, int h, bool here)
{
	static const struct { int w, h; } shapes[] = { {5, 4}, {4, 3}, {3, 2}, {16, 10}, {16, 9}, {21, 9} };
	char shape[16] = "";
	for (size_t i = 0; i < sizeof(shapes) / sizeof(shapes[0]) && h > 0; i++)
		if (abs(w * shapes[i].h - h * shapes[i].w) * 100 <= h * shapes[i].w)
			snprintf(shape, sizeof(shape), "%d:%d", shapes[i].w, shapes[i].h);
	here = here && abs(w - (int)((long long)h * screen_w / screen_h)) <= 8;
	const char *mine = here ? "this screen's shape" : "";
	if (*shape || here)
		snprintf(t, n, "%d x %d  (%s%s%s)", w, h, shape, *shape && here ? ", " : "", mine);
	else
		snprintf(t, n, "%d x %d", w, h);
}

SDL_Window *own_window;					// the settings window: its frame is the Mac window's

void pane_screen_sound(void)
{
	// "screen" = win/W/H or dga/W/H (full screen); 0/0 = found at each start
	// (r80, screen_room.h): in a window the room available, else the whole
	// screen. The figures are asked again each second (a Dock that moves)
	static ScreenRoom room;
	static Uint32 asked;
	if (!asked || SDL_GetTicks() - asked > 1000) {
		screen_room_ask(own_window, room);
		asked = SDL_GetTicks() | 1;
	}
	int room_w, room_h, full_w, full_h;
	screen_room_size(room, (float)atof(PrefsFindString("mag_rate") ? PrefsFindString("mag_rate") : "1"), room_w, room_h);
	screen_full_size(room, full_w, full_h);
	const char *s = PrefsFindString("screen");
	int w = 1024, h = 768;
	bool full = false;
	if (s) {
		if (sscanf(s, "win/%d/%d", &w, &h) == 2)
			full = false;
		else if (sscanf(s, "dga/%d/%d", &w, &h) == 2 || sscanf(s, "fbdev/%d/%d", &w, &h) == 2)
			full = true;
	}
	bool changed = false;
	ImGui::SeparatorText("Screen");
	label("Show Mac OS in:");
	static int win_w, win_h;		// the window's size, for a way back from full screen
	if (!full)
		win_w = w, win_h = h;
	if (ImGui::RadioButton("A window", !full) && full)
		full = false, w = win_w, h = win_h, changed = true;
	ImGui::SameLine();
	if (ImGui::RadioButton("Full screen", full) && !full)
		full = true, w = h = 0, changed = true;

	label("Size:");
	const bool found = w <= 0 || h <= 0;
	char cur[64], room_text[64], full_text[64];
	snprintf(room_text, sizeof(room_text), "Room available (%d x %d)", room_w, room_h);
	snprintf(full_text, sizeof(full_text), "The whole screen (%d x %d%s)", full_w, full_h,
	         full_h < room.sh ? ", doubled" : "");
	size_text(cur, sizeof(cur), w, h, false);
	ImGui::SetNextItemWidth(em(17));
	if (ImGui::BeginCombo("##size", !found ? cur : full ? full_text : room_text, ImGuiComboFlags_HeightLargest)) {
		menu_begin();
		if (menu_item(room_text, found && !full))
			full = false, w = h = 0, changed = true;
		std::vector<std::pair<int, int> > v = screen_sizes(screen_w, screen_h);
		for (size_t i = 0; i < v.size(); i++) {
			char t[64];
			size_text(t, sizeof(t), v[i].second, v[i].first, true);
			if (menu_item(t, w == v[i].second && h == v[i].first))
				w = v[i].second, h = v[i].first, changed = true;
		}
		if (menu_item(full_text, found && full))
			full = true, w = h = 0, changed = true;
		menu_end();
		ImGui::EndCombo();
	}
	tip("Room available: the largest window this screen has room for (without taskbar, Dock or menu bar), found again at each start. "
	    "Then sizes that fit this screen: Apple's, this screen's own shape, half of it. Any other size: type it in the boxes. "
	    "In full screen, a size of another shape than this screen's (4:3 on a 16:9 screen) has black bands.");
	// The boxes show the size found too; typed in, it is a size of its own,
	// never larger than this computer's screen (seen when the box is left)
	int bw = found && !changed ? (full ? full_w : room_w) : w, bh = found && !changed ? (full ? full_h : room_h) : h;
	bool typed = false, left = false;
	ImGui::SameLine();
	ImGui::SetNextItemWidth(em(4.5f));
	typed |= ImGui::InputInt("##w", &bw, 0, 0);
	left |= ImGui::IsItemDeactivatedAfterEdit();
	ImGui::SameLine();
	ImGui::TextUnformatted("x");
	ImGui::SameLine();
	ImGui::SetNextItemWidth(em(4.5f));
	typed |= ImGui::InputInt("##h", &bh, 0, 0);
	left |= ImGui::IsItemDeactivatedAfterEdit();
	if (typed || left) {
		w = bw, h = bh, changed = true;
		if (left && (w <= 0 || h <= 0))
			w = h = 0;
		else if (left && room.sw > 0)
			w = std::max(512, std::min(w, room.sw)), h = std::max(342, std::min(h, room.sh));
	}
	if (!full && w > 0 && h > 0 && (w > room_w || h > room_h)) {
		ImGui::SameLine();
		ImGui::TextColored(ImVec4(0.7f, 0, 0, 1), "partly out of view");
		tip("Larger than the room available: part of the window will be behind the taskbar or the Dock, or past the screen's edge.");
	}
	if (changed) {
		char t[64];
		snprintf(t, sizeof(t), "%s/%d/%d", full ? "dga" : "win", std::max(0, w), std::max(0, h));
		PrefsReplaceString("screen", t);
		PrefsRemoveItem("windowmodes");		// older settings, now in "screen"
		PrefsRemoveItem("screenmodes");
	}
	label("");
	check("Keep the size chosen in Mac OS", "keepsize", false,
	      "A size chosen in Mac OS (Monitors) becomes the one above when Mac OS is shut down or restarted. "
	      "Not after a crash, and not the size a game asks for.");

	static const IChoice rates[] = { {0, "Dynamic"}, {1, "60 Hz"}, {2, "30 Hz"}, {4, "15 Hz"}, {6, "10 Hz"}, {8, "7.5 Hz"}, {12, "5 Hz"} };
	label("Refresh:");
	combo_int("##frameskip", "frameskip", rates, 7, em(10), "Dynamic: the screen is shown as Mac OS draws it, up to 60 times a second");

	static const Choice scaling[] = { {"sharp", "Sharp"}, {"smooth", "Smooth"} };
	label("Enlarged screen:");
	combo_text("##scaling", "scaling", scaling, 2, em(10),
	           "When the Mac screen is enlarged by other than a whole multiple (full screen, a bigger window): "
	           "Sharp keeps pixels crisp, Smooth blends them. Exact multiples (x2, x3) always use whole pixels.");
	ImGui::SameLine();
	ImGui::TextDisabled("(x2, x3: always whole pixels)");

	label("Window scale:");
	char *mag = field_buf("mag_rate");
	if (!mag[0])
		strcpy(mag, "1.0");
	ImGui::SetNextItemWidth(em(4.5f));
	if (text_field("##mag", mag, 16, ImGuiInputTextFlags_CharsDecimal))
		store_text("mag_rate", mag);
	tip("The window's size compared to the Mac screen: 1.0 = one pixel each, 2.0 = twice as big");

	label("Window title:");
	char *title = field_buf("title");
	ImGui::SetNextItemWidth(em(14));
	if (text_field("##title", title, 64))
		store_text("title", title);
	tip("Your own name for this Mac, shown first in the window's title (handy with several setups). Empty: none. "
	    "Taken into account at the next start of Mac OS.");

	if (IS_SSS) {
		check("QuickDraw acceleration", "gfxaccel", false, "Copies and fills of the Mac screen done by this computer (faster)");
		check("3D by this computer's graphics card (RAVE)", "raveaccel", false,
		      "Mac OS's 3D programs and games find one more engine, \"ShapeShiftShaver OpenGL\", drawn by this "
		      "computer's graphics card. A first version: if a game misbehaves, try without. "
		      "Taken into account at the next start of Mac OS.");
		// r75: brightness of that engine's pictures (Unreal on it draws darker)
		ImGui::BeginDisabled(!PrefsFindBool("raveaccel"));
		check("OpenGL too (first trial)", "glaccel", false,
		      "Mac OS's OpenGL programs are drawn by this computer's graphics card, not by Apple's software. "
		      "A first trial: if a program draws wrong, switch it off. "
		      "Taken into account at the next start of Mac OS.");
		label("3D brightness:");
		static const int lv[] = { 100, 130, 145, 160 };
		static const char *const ln[] = { "As drawn", "130 %", "145 %, as a Mac's monitor", "160 %" };
		const int cur = (int)PrefsFindInt32("ravebright");
		int k = 0;
		for (int i = 0; i < 4; i++)
			if (lv[i] <= cur)
				k = i;
		ImGui::SetNextItemWidth(em(15));
		if (ImGui::BeginCombo("##ravebright", ln[k])) {
			menu_begin();
			for (int i = 0; i < 4; i++)
				if (menu_item(ln[i], i == k))
					PrefsReplaceInt32("ravebright", lv[i]);
			menu_end();
			ImGui::EndCombo();
		}
		ImGui::EndDisabled();
		tip("How bright this computer's 3D engine shows its pictures on the screen. 145 % is what Mac OS "
		    "asked of a Mac's own monitor; with \"As drawn\" many games are dark. The rest of the screen, and "
		    "pictures that a program draws in memory, are not changed. "
		    "Taken into account at the next start of Mac OS.");
	}

	ImGui::SeparatorText("Sound");
	check("Sound output", "nosound", true, "Off: Mac OS has no sound");
	{
		ImGui::SameLine(em(11));
		check("Startup chime", "chime", false, "A sound when Mac OS starts, if there is a sound file for it (below)");
		const bool on = !PrefsFindBool("nosound") && PrefsFindBool("chime");
		ImGui::BeginDisabled(!on);
		label("Chime sound:");
		path_field("##chimefile", "chimefile", 0,
		           "A WAV file. Empty: startup.wav, next to the ROM file or the program.");
		ImGui::EndDisabled();
	}
}

#if defined(__APPLE__)
const char *HK_CTRL = "Control", *HK_ALT = "Option", *HK_GUI = "Command";
#elif defined(_WIN32)
const char *HK_CTRL = "Ctrl", *HK_ALT = "Alt", *HK_GUI = "Windows";
#else
const char *HK_CTRL = "Ctrl", *HK_ALT = "Alt", *HK_GUI = "Super";
#endif

// What opens this window while Mac OS runs, the same on every system (r80;
// not Command-comma on a Mac: that one is Mac OS 9's programs')
std::string settings_keys(void)
{
	const int hk = PrefsFindInt32("hotkey") ? PrefsFindInt32("hotkey") : 1;
	std::string keys;
	if (hk & 1) keys += std::string(HK_CTRL) + " + ";
	if (hk & 2) keys += std::string(HK_ALT) + " + ";
	if (hk & 4) keys += std::string(HK_GUI) + " + ";
	return keys + "comma";
}

void pane_keyboard_mouse(void)
{
	ImGui::SeparatorText("Keyboard");
	// r75 (issue 16): the kind of keyboard, 2 = ANSI, 5 = ISO ("keyboardtype",
	// file only before); the key left of 1 follows it (video_sdl2.cpp)
	static const IChoice kt[] = { {2, "ANSI (United States)"}, {5, "ISO (Europe and others)"} };
	label("Keyboard type:");
	combo_int("##keyboardtype", "keyboardtype", kt, 2, em(13),
	          "This computer's keyboard. ISO: one more key between the left Shift and the first letter, "
	          "and a tall Return key. ANSI: neither. Mac OS is told the same kind (Key Caps shows it) and "
	          "the key left of 1 gives the right character. Taken into account at the next start of Mac OS.");
	check("Translate keys with a keyboard map", "keycodes", false,
	      "The keys this computer sends, translated to Mac keys by a file (keycodes, shipped with the program): "
	      "right for any keyboard layout");
	ImGui::BeginDisabled(!PrefsFindBool("keycodes"));
	label("Keyboard map:");
	path_field("##keycodefile", "keycodefile", 0, "Empty: the keycodes file shipped with the program");
	ImGui::EndDisabled();

	// What Ctrl, Alt and the Windows key give Mac OS (0.1.60, "modkeys",
	// video_sdl2.cpp): one choice in place of map-and-swap guesswork
#if defined(_WIN32)
#define MK_GUI "Windows key"
#elif defined(__APPLE__)
#define MK_GUI "Command key"
#else
#define MK_GUI "Super key"
#endif
#if (defined(_WIN32) || defined(__linux__)) && !defined(PTOLEMY_PORTS)
	const bool printed = apple_modifier(0) >= 0;		// what no choice means here (r92)
#else
	const bool printed = false;
#endif
	const Choice mk[] = {
		{ "", printed ? "Automatic: a Mac's keyboard, as printed on its keys" : "Automatic: as the keyboard map gives them" },
		{ "com", "Mac keyboard: Ctrl, Alt (Option), " MK_GUI " as Control, Option, Command" },
		{ "cmo", "PC keyboard: Ctrl, " MK_GUI ", Alt as Control, Option, Command" },
		{ "moc", "Mac keyboard, Ctrl and " MK_GUI " swapped in this computer's settings" },
	};
	label("Modifier keys:");
	combo_text("##modkeys", "modkeys", mk, 4, -FLT_MIN,
	           "Which of this keyboard's keys are Mac OS's Control, Option and Command, by their place "
	           "next to the space bar as on a Mac. The last choice is for a computer whose own settings swap "
	           "Ctrl and the " MK_GUI " (to have Mac shortcuts there). Works at once.");
	const char *mkv = PrefsFindString("modkeys");
	ImGui::BeginDisabled(printed || (mkv && strlen(mkv) == 3));
	check("Swap Option and Command", "swap_opt_cmd", false,
#ifdef __linux__
	      "Of no use with a Mac's keyboard, which is recognized. For another, with the first choice above: Super is "
	      "Command, Alt is Option (not ticked: the other way round, as they lie on a Mac).");
#else
	      "With the first choice above only. A Mac keyboard needs no swap (Command is Command). "
	      "A PC keyboard has Alt where a Mac has Command: tick it for one.");
#endif
	ImGui::EndDisabled();
#ifdef _WIN32
	check("All shortcuts go to Mac OS while its window is in front", "reservewindowskey", false,
	      "The Windows key (Mac OS's Command), Alt+Tab, Alt+Esc, Ctrl+Esc, Print Screen (F13) and the sound keys then "
	      "do nothing in Windows. Click another window and they are Windows' again. Works at once.");
	ImGui::BeginDisabled(!PrefsFindBool("reservewindowskey"));
	check("Except Ctrl+Esc and Alt+Esc", "winescape", false,
	      "They stay Windows': the Start menu and another window, also from full screen. Works at once.");
	ImGui::EndDisabled();
#elif (defined(__linux__) || defined(__APPLE__)) && !defined(PTOLEMY_PORTS)
	check("All shortcuts go to Mac OS while its window is in front", "mackeys", false,
#ifdef __APPLE__
	      "Command-Tab, Command-Space and macOS's other shortcuts are then Mac OS 9's. Click another window and they "
	      "are macOS's again; in full screen, leave it first (the hot key + Return). Works at once.");
#else
	      "The desktop's own rest: Super, Alt+Tab, screenshots. Click another window and they are the desktop's "
	      "again; in full screen, leave it first (the hot key + Return). Some desktops ask you first; the Raspberry "
	      "Pi's does not know this request. Works at once.");
#endif
#endif

	label("Hot key:");
	int hk = PrefsFindInt32("hotkey");
	if (hk == 0)
		hk = 1;
	bool c = hk & 1, a = (hk & 2) != 0, g = (hk & 4) != 0;
	bool hk_changed = ImGui::Checkbox(HK_CTRL, &c);
	ImGui::SameLine();
	hk_changed |= ImGui::Checkbox(HK_ALT, &a);
	ImGui::SameLine();
	hk_changed |= ImGui::Checkbox(HK_GUI, &g);
	if (hk_changed && (c || a || g))
		PrefsReplaceInt32("hotkey", (c ? 1 : 0) | (a ? 2 : 0) | (g ? 4 : 0));
	ImGui::SameLine();
	ImGui::TextDisabled("+ Return: full screen, + comma: this window");

	ImGui::SeparatorText("Mouse");
	static const Choice right[] = { {"ctrlclick", "Control-click"}, {"button2", "Button 2"} };
	label("Right button:");
	combo_text("##rightbutton", "rightbutton", right, 2, em(10),
	           "Control-click: Mac OS's contextual menus, Mac OS 8 and later (right-click the Trash to empty it). "
	           "Button 2: the mouse's second button itself, as SheepShaver and Basilisk II always did.");
	static const Choice middle[] = { {"f13", "F13 key"}, {"button3", "Button 3"} };
	label("Middle button:");
	combo_text("##middlebutton", "middlebutton", middle, 2, em(10),
	           "F13: a hot key for DragThing, QuicKeys... Button 3: the mouse's third button itself.");
	label("Wheel:");
	int mode = PrefsFindInt32("mousewheelmode");
	if (ImGui::RadioButton("Scrolls a page", mode == 0))
		PrefsReplaceInt32("mousewheelmode", 0);
	ImGui::SameLine();
	if (ImGui::RadioButton("Arrow keys:", mode == 1))
		PrefsReplaceInt32("mousewheelmode", 1);
	ImGui::SameLine();
	ImGui::BeginDisabled(mode != 1);
	int lines = PrefsFindInt32("mousewheellines");
	ImGui::SetNextItemWidth(em(5.5f));
	if (ImGui::InputInt("lines##wheel", &lines, 1, 1))
		PrefsReplaceInt32("mousewheellines", std::max(1, std::min(lines, 50)));
	ImGui::EndDisabled();
#ifndef __HAIKU__	// (no capture there yet: video_sdl2.cpp, grab_mouse)
	if (IS_SSS)		// r80 (Alex, Unreal: the view did not follow the mouse)
		check("Capture the mouse for games that read it themselves", "autograb", false,
		      "Games that turn the view with the mouse (Unreal, through Apple's InputSprocket) need its moves "
		      "without end: the pointer stays in the window until the game gives the mouse back. Works at once.");
	ImGui::TextDisabled("Capture it or let it go by hand: %s + %s + G", HK_CTRL, HK_ALT);
	check("In full screen, keep the mouse in the Mac's screen", "mousekept", false,
	      "The corners and edges of the screen are then Mac OS 9's, not this computer's (hot corners, menu bar, "
	      "Dock, panels). With a second screen, the pointer does not go there until full screen is left or "
	      "another program comes in front. Works at once.");
#endif
}

std::vector<std::string> ether_names(void)
{
	std::vector<std::string> v;
	v.push_back("slirp");
#ifndef _WIN32
	struct ifaddrs *ifa = NULL;
	if (getifaddrs(&ifa) == 0) {
		for (struct ifaddrs *p = ifa; p; p = p->ifa_next)
			if (p->ifa_name && !(p->ifa_flags & IFF_LOOPBACK) &&
			    std::find(v.begin(), v.end(), p->ifa_name) == v.end())
				v.push_back(p->ifa_name);
		freeifaddrs(ifa);
	}
#endif
	return v;
}

std::vector<std::string> port_names(void)
{
	std::vector<std::string> v;
#ifdef _WIN32
	const char *n[] = { "COM1", "COM2", "COM3", "COM4", "LPT1" };
	v.assign(n, n + 5);
#else
#ifdef __HAIKU__
	const std::string dev = "/dev/ports/";	// pc_serial0, usb0
#else
	const std::string dev = "/dev/";
#endif
	DIR *d = opendir(dev.c_str());
	if (d) {
		struct dirent *de;
		while ((de = readdir(d)) != NULL) {
			std::string s = de->d_name;
#ifdef __APPLE__
			if (s.compare(0, 3, "cu.") == 0)
#elif defined(__HAIKU__)
			if (s[0] != '.')
#else
			if (s.compare(0, 4, "ttyS") == 0 || s.compare(0, 6, "ttyUSB") == 0 || s.compare(0, 6, "ttyACM") == 0 ||
			    s.compare(0, 2, "lp") == 0)
#endif
				v.push_back(dev + s);
		}
		closedir(d);
	}
	std::sort(v.begin(), v.end());
#endif
	return v;
}

// A text setting with suggestions (typed values kept)
void suggest_field(const char *id, const char *pref, const std::vector<std::string> &names, const char *help)
{
	char *b = field_buf(pref);
	ImGui::SetNextItemWidth(em(14));
	if (text_field(id, b, 1024))
		store_text(pref, b);
	tip(help);
	ImGui::SameLine();
	ImGui::PushID(id);
	ImGui::SetNextItemWidth(ImGui::GetFrameHeight());
	if (ImGui::BeginCombo("##list", "", ImGuiComboFlags_NoPreview | ImGuiComboFlags_PopupAlignLeft)) {
		menu_begin();
		if (menu_item("(none)", !b[0]))
			field_set(pref, "");
		for (size_t i = 0; i < names.size(); i++)
			if (menu_item(names[i].c_str(), names[i] == b))
				field_set(pref, names[i]);
		menu_end();
		ImGui::EndCombo();
	}
	ImGui::PopID();
}

// This computer's address on its network: the one a packet toward the
// outside would leave from (a UDP "connect" sends nothing). "" if none
std::string host_address(void)
{
	char out[32] = "";
#ifdef _WIN32
	WSADATA wsa;
	if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
		return out;
	SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	if (s != INVALID_SOCKET) {
		int n;
#else
	int s = socket(AF_INET, SOCK_DGRAM, 0);
	if (s >= 0) {
		socklen_t n;
#endif
		struct sockaddr_in to, me;
		memset(&to, 0, sizeof(to));
		memset(&me, 0, sizeof(me));
		to.sin_family = AF_INET;
		to.sin_port = htons(9);
		to.sin_addr.s_addr = htonl(0xc0000201);		// 192.0.2.1 (an address for examples)
		n = sizeof(me);
		if (connect(s, (struct sockaddr *)&to, sizeof(to)) == 0 &&
		    getsockname(s, (struct sockaddr *)&me, &n) == 0) {
			const uint32 a = ntohl(me.sin_addr.s_addr);
			if (a && (a >> 24) != 127)
				snprintf(out, sizeof(out), "%u.%u.%u.%u", a >> 24, (a >> 16) & 255, (a >> 8) & 255, a & 255);
		}
#ifdef _WIN32
		closesocket(s);
	}
	WSACleanup();
#else
		close(s);
	}
#endif
	return out;
}

// r74 (Cat_7, 21 Dec: the address shown was not the right one on his PC):
// a computer with a VPN or virtual machines has several networks. All its
// private IPv4 addresses (the ones redirections accept), the default
// route's first; "" if none
static bool private_v4(uint32 a)
{
	return (a >> 24) == 10 || (a >> 20) == 0xac1 || (a >> 16) == 0xc0a8 || (a >> 16) == 0xa9fe;
}
std::string host_addresses(void)
{
	std::string list = host_address();
	std::vector<uint32> all;
#ifdef _WIN32
	// winsock 1 (windows.h): gethostbyname lists every adapter's IPv4 address
	WSADATA wsa;
	if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
		return list;
	char name[256];
	struct hostent *h = gethostname(name, sizeof(name)) == 0 ? gethostbyname(name) : NULL;
	for (int i = 0; h && h->h_addrtype == AF_INET && h->h_addr_list[i]; i++)
		all.push_back(ntohl(((struct in_addr *)h->h_addr_list[i])->s_addr));
	WSACleanup();
#else
	struct ifaddrs *ifs = NULL;
	if (getifaddrs(&ifs) == 0) {
		for (struct ifaddrs *i = ifs; i; i = i->ifa_next)
			if (i->ifa_addr && i->ifa_addr->sa_family == AF_INET && (i->ifa_flags & IFF_UP))
				all.push_back(ntohl(((struct sockaddr_in *)i->ifa_addr)->sin_addr.s_addr));
		freeifaddrs(ifs);
	}
#endif
	for (size_t k = 0; k < all.size() && list.size() < 80; k++) {
		const uint32 a = all[k];
		char t[20];
		snprintf(t, sizeof(t), "%u.%u.%u.%u", a >> 24, (a >> 16) & 255, (a >> 8) & 255, a & 255);
		if (private_v4(a) && (", " + list + ",").find(std::string(", ") + t + ",") == std::string::npos)
			list += list.empty() ? t : std::string(", ") + t;
	}
	return list;
}

// Mac OS's servers reachable from other computers: slirp sends what comes to
// a port of this computer to a port of Mac OS. Setting "redir", one line
// each (tcp:5480::548). File Sharing: 0.1.53 (port 548 itself would need the
// administrator on Linux). Web and FTP servers, with the ports of the
// SheepShaver setup guide, and any other pair of ports: 0.1.67 (issue 12).
struct Redir { const char *line, *text, *url; };
const Redir REDIRS[] = {
#ifdef SHEEPSHAVER		// File Sharing over TCP/IP came with Mac OS 9: not on a 68k Mac (r75)
	{ "tcp:5480::548", "File Sharing (port 5480 of this computer)", "Another Mac: Go > Connect to Server, afp://%s:5480" },
#endif
	{ "tcp:8080::80",  "Web server, Web Sharing (port 8080)", "From a web browser: http://%s:8080" },
	{ "tcp:2121::21",  "FTP server program (port 2121)", "From an FTP program: ftp://%s:2121" },
};
int redir_index(const char *line)
{
	const char *r;
	for (int i = 0; (r = PrefsFindString("redir", i)) != NULL; i++)
		if (!strcmp(r, line))
			return i;
	return -1;
}
// "tcp:8000::8000" in words ("udp:5000:10.0.2.15:5000" too); as it is if unreadable
std::string redir_words(const char *r)
{
	char proto[8], addr[64];
	int host = 0, mac = 0;
	if (sscanf(r, "%7[a-z]:%d:%63[0-9.]:%d", proto, &host, addr, &mac) != 4 &&
	    sscanf(r, "%7[a-z]:%d::%d", proto, &host, &mac) != 3)
		return r;
	char t[96];
	snprintf(t, sizeof(t), "%s port %d of this computer to Mac OS's port %d", !strcmp(proto, "udp") ? "UDP" : "TCP", host, mac);
	return t;
}

void pane_network(void)
{
	static std::vector<std::string> eth, ports;
	static std::string address;
	static bool listed = false;
	if (!listed) {
		eth = ether_names();
		ports = port_names();
		address = host_addresses();
		listed = true;
	}
	ImGui::SeparatorText("Network");
	check("Network", "nonet", true, "Off: Mac OS has no network");
	ImGui::BeginDisabled(PrefsFindBool("nonet"));
	label("Connection:");
	suggest_field("##ether", "ether", eth,
	              "slirp: through this computer's own connection, nothing to set up (TCP/IP: Internet, AppleShare by "
	              "IP address, printers; no AppleTalk). An interface name: a direct link (needs a helper).");
	ImGui::EndDisabled();
	const char *ether = PrefsFindString("ether");
	const bool slirp = !PrefsFindBool("nonet") && ether && !strcmp(ether, "slirp");
	ImGui::BeginDisabled(!slirp);
	check("Test the network before Mac OS starts", "netcheck", false,
	      "Connection: slirp. Before Mac OS starts: macOS's Local Network permission (macOS 15 and later: "
	      "macOS asks it then), the printers and file servers Mac OS reached in the last 30 days, and the "
	      "Internet; a few milliseconds when all is well. If something fails, a window says what and why, "
	      "with Retry and Continue (the network stays on: what works later works at once).");
	ImGui::EndDisabled();
	ImGui::SeparatorText("Mac OS's servers for other computers");
	static const char *const redir_help =
		"Other computers reach a server running in Mac OS through a port of this computer (Connection: slirp). "
#ifdef SHEEPSHAVER
		"File Sharing: in Mac OS, Control Panels, File Sharing, Start (Owner Name and Password: the ones the other "
		"Mac types). "
#endif
		"Web server: Control Panels, Web Sharing. Only computers of the local network may connect "
		"(192.168.x.x, 10.x.x.x, 172.16-31.x.x) and this computer itself (127.0.0.1), and only while "
		APP_NAME " runs. The address shown is this computer's; with several (a VPN, virtual machines) "
		"use the one on the other computer's network. In Mac OS, TCP/IP must be set to DHCP (Mac OS then "
		"gets 10.0.2.15, where these ports lead). Use it on a network you trust: Mac OS's servers date "
		"from the 1990s. Taken into account at the next start of Mac OS.";
	const std::string first = address.substr(0, address.find(','));
	const std::string a = first.empty() ? std::string("this computer's address") : first;
	bool any = false;
	for (size_t k = 0; k < sizeof(REDIRS) / sizeof(REDIRS[0]); k++) {
		bool on = redir_index(REDIRS[k].line) >= 0;
		any |= on;
		ImGui::BeginDisabled(!slirp && !on);
		if (ImGui::Checkbox(REDIRS[k].text, &on)) {
			if (on)
				PrefsAddString("redir", REDIRS[k].line);
			else
				PrefsRemoveItem("redir", redir_index(REDIRS[k].line));
		}
		ImGui::EndDisabled();
		tip(redir_help);
		if (on) {
			ImGui::SameLine();
			ImGui::TextDisabled(REDIRS[k].url, a.c_str());
			tip(redir_help);
		}
	}
	if (any && address.find(',') != std::string::npos)
		ImGui::TextDisabled("This computer's addresses: %s", address.c_str());
	// Any other pair of ports (issue 12): those already set, each with its Remove, then a line to add one
	const char *r;
	for (int i = 0; (r = PrefsFindString("redir", i)) != NULL; i++) {
		bool preset = false;
		for (size_t k = 0; k < sizeof(REDIRS) / sizeof(REDIRS[0]); k++)
			preset |= !strcmp(r, REDIRS[k].line);
		if (preset)
			continue;
		any = true;
		ImGui::PushID(i);
		ImGui::Bullet();
		ImGui::TextUnformatted(redir_words(r).c_str());
		ImGui::SameLine();
		const bool gone = ImGui::SmallButton("Remove");
		ImGui::PopID();
		if (gone) {
			PrefsRemoveItem("redir", i);
			break;				// the list changed: the rest at the next picture
		}
	}
	static int add_host = 0, add_mac = 0, add_udp = 0;
	ImGui::BeginDisabled(!slirp);
	label("Another port:");
	ImGui::SetNextItemWidth(em(4.5f));
	ImGui::InputInt("##redirhost", &add_host, 0, 0);
	tip("A free port of this computer, 1024 to 65535 (lower ones need the administrator on Linux and macOS)");
	ImGui::SameLine();
	ImGui::TextUnformatted("to Mac OS's port");
	ImGui::SameLine();
	ImGui::SetNextItemWidth(em(4.5f));
	ImGui::InputInt("##redirmac", &add_mac, 0, 0);
	tip("The port the server program listens to in Mac OS, 1 to 65535");
	ImGui::SameLine();
	ImGui::SetNextItemWidth(em(4.5f));
	ImGui::Combo("##redirproto", &add_udp, "TCP\0UDP\0");
	tip("TCP for nearly every server; UDP for the few programs that say so");
	ImGui::SameLine();
	const bool addable = add_host >= 1024 && add_host <= 65535 && add_mac >= 1 && add_mac <= 65535;
	ImGui::BeginDisabled(!addable);
	if (ImGui::Button("Add")) {
		char line[48];
		snprintf(line, sizeof(line), "%s:%d::%d", add_udp ? "udp" : "tcp", add_host, add_mac);
		if (redir_index(line) < 0)
			PrefsAddString("redir", line);
		add_host = add_mac = 0;
	}
	ImGui::EndDisabled();
	ImGui::EndDisabled();
	tip(redir_help);
	if (any && !slirp)
		ImGui::TextDisabled("(works only with Connection: slirp)");
	ImGui::SeparatorText("Serial ports");
	label("Modem port:");
	suggest_field("##seriala", "seriala", ports, "This computer's port the Mac's modem port uses");
	label("Printer port:");
	suggest_field("##serialb", "serialb", ports, "This computer's port the Mac's printer port uses");
}

bool confirm_zap = false;
bool in_session = false;	// opened while Mac OS runs (0.1.47): Cancel / Save, no PRAM reset

void pane_system(void)
{
	ImGui::SeparatorText("Mac");
	label("ROM file:");
	path_field("##rom", "rom", 0, IS_SSS
	           ? "The Mac OS ROM file (\"Mac OS ROM\", 4 MB, from a Mac OS 9 CD or a New World Mac)"
	           : "A 68k Macintosh's ROM file: 1 MB (Quadra, Centris, Performa, LC...) or 512 KB (Mac II family). "
	             "Mac OS 8 needs a 1 MB one.");
	label("Mac OS memory:");
	static const IChoice ram_ppc[] = { {32 << 20, "32 MB"}, {64 << 20, "64 MB"}, {128 << 20, "128 MB"}, {256 << 20, "256 MB"},
	                                   {512 << 20, "512 MB"}, {768 << 20, "768 MB"}, {1024 << 20, "1024 MB"} };
	static const IChoice ram_68k[] = { {8 << 20, "8 MB"}, {16 << 20, "16 MB"}, {32 << 20, "32 MB"}, {64 << 20, "64 MB"},
	                                   {128 << 20, "128 MB"}, {256 << 20, "256 MB"}, {512 << 20, "512 MB"} };
	const IChoice *const ram = IS_SSS ? ram_ppc : ram_68k;
	{
		int r = PrefsFindInt32("ramsize");
		if (r > 0 && r <= 1000)			// old files: megabytes
			PrefsReplaceInt32("ramsize", r << 20);
	}
	combo_int("##ramsize", "ramsize", ram, 7, em(8), "Memory Mac OS sees (the Memory control panel shows it)");
	if (!IS_SSS) {
		// Basilisk II (r75): the 68k Mac it is ("modelid" = Gestalt ID - 6, "cpu", "fpu": file only before)
		static const IChoice models[] = { {5, "Mac IIci"}, {14, "Quadra 900"} };
		label("Mac model:");
		combo_int("##modelid", "modelid", models, 2, em(10),
		          "The Mac that Mac OS is told it runs on. Quadra 900: System 7.1 to Mac OS 8.1 (Mac OS 8 needs it). "
		          "Mac IIci: System 7 and older programs. Taken into account at the next start.");
		static const IChoice cpus[] = { {2, "68020"}, {3, "68030"}, {4, "68040"} };
		label("Processor:");
		combo_int("##cpu", "cpu", cpus, 3, em(8),
		          "Mac OS 8 needs the 68040. (With a Mac Plus, SE or Classic ROM it is always a 68000.) "
		          "Taken into account at the next start.");
		ImGui::SameLine();
		const bool fpu_always = PrefsFindInt32("cpu") >= 4;
		ImGui::BeginDisabled(fpu_always);
		bool fpu = fpu_always || PrefsFindBool("fpu");
		if (ImGui::Checkbox("Floating-point unit (FPU)", &fpu))
			PrefsReplaceBool("fpu", fpu);
		ImGui::EndDisabled();
		tip("The maths coprocessor (68881/68882). A 68040 always has its own.");
	}

	ImGui::SeparatorText("Running");
	check("Let the processor rest when Mac OS waits", "idlewait", false,
	      "Mac OS does nothing most of the time: this computer's processor then rests (cooler, quieter). "
	      "Off: always busy, rarely useful.");
	if (IS_SSS)
		check("Short naps as soon as Mac OS settles", "idlenaps", false,
		      "After each little piece of work Mac OS asks again and again whether there is more to do. "
		      "On: after 2 ms this computer naps between those questions (much less power at rest). "
		      "Off: fully awake for 50 ms after each piece of work (0.1.56).");
	check("Skip illegal memory accesses", "ignoresegv", false, "As on a real Mac, where a program reading a wrong address goes on");
	if (IS_SSS)
		check("Skip illegal instructions", "ignoreillegal", false, "A program running an unknown instruction goes on");
	// r80 (Alex): the same for both programs on every system (prefs.h)
	check("Show this window when the program starts", "settingsatstart", false,
	      "Off: Mac OS starts at once. This window comes at the first launch, and when a setting must be fixed. "
	      "While Mac OS runs, the hotkey (Control unless changed in Keyboard and Mouse) with the comma key opens it"
#if defined(__APPLE__)
	      ". Or the program's menu, Settings...");
#elif defined(_WIN32)
	      ". Or hold Shift while the program starts.");
#else
	      ". Or start the program with --settings.");
#endif
	// r75 (issue 17): the way back said in plain sight, not only in the tip
	if (!PrefsFindBool("settingsatstart")) {
		ImGui::SameLine();
		ImGui::TextDisabled("(then: %s, while Mac OS runs)", settings_keys().c_str());
	}
	if (IS_SSS) {
		label("Profile:");
		int m = PrefsFindBool("profile") ? 2 : PrefsFindBool("profilenext") ? 1 : 0;
		static const char *pm[3] = { "None", "The next session", "Every session" };
		ImGui::SetNextItemWidth(em(10));
		if (ImGui::BeginCombo("##profile", pm[m])) {
			menu_begin();
			for (int i = 0; i < 3; i++)
				if (menu_item(pm[i], i == m)) {
					PrefsReplaceBool("profilenext", i == 1);
					PrefsReplaceBool("profile", i == 2);
				}
			menu_end();
			ImGui::EndCombo();
		}
		tip("A text file of where the time goes (for the developers), written next to the shared folder at quit");
	}

	// Settings that were in the file only (0.1.60, issue 8)
	ImGui::SeparatorText("What Mac OS is told");
	if (IS_SSS) {
		label("Processor speed:");
		// An empty field = not set = Mac OS is told 100 MHz (shown as the grey hint).
		// It was an InputInt showing 100 for 0: emptying it put 100 back at once
		static char mhz_text[8];
		static int mhz_shown = -1;
		const int mhz_pref = std::max(0, PrefsFindInt32("cpuclock"));
		if (mhz_pref != mhz_shown) {		// first time, or changed elsewhere
			snprintf(mhz_text, sizeof(mhz_text), mhz_pref ? "%d" : "", mhz_pref);
			mhz_shown = mhz_pref;
		}
		ImGui::SetNextItemWidth(em(5.5f));
		if (text_field("MHz##cpuclock", mhz_text, sizeof(mhz_text), ImGuiInputTextFlags_CharsDecimal, "100")) {
			mhz_shown = std::max(0, std::min(atoi(mhz_text), 10000));
			PrefsReplaceInt32("cpuclock", mhz_shown);
		}
		tip("The speed Mac OS shows (Apple System Profiler, programs that ask); empty = 100 MHz. "
		    "It changes nothing to the real speed. Taken into account at the next start.");
	}
	label("Date shifted by:");
	int years = PrefsFindInt32("yearofs"), days = PrefsFindInt32("dayofs");
	ImGui::SetNextItemWidth(em(5.5f));
	if (ImGui::InputInt("years##yearofs", &years, 0, 0))
		PrefsReplaceInt32("yearofs", std::max(-200, std::min(years, 200)));
	ImGui::SameLine();
	ImGui::SetNextItemWidth(em(5.5f));
	if (ImGui::InputInt("days##dayofs", &days, 0, 0))
		PrefsReplaceInt32("dayofs", std::max(-36500, std::min(days, 36500)));
	tip("Mac OS's clock moved back (negative) or forward from this computer's: for a program that "
	    "expired or wants an old date. 0 and 0: the real date. Taken into account at the next start.");

#ifdef SHEEPSHAVER
	char state[200] = "", cmd[200] = "";
	Address0State(state, sizeof(state), cmd, sizeof(cmd));
	if (state[0]) {
		ImGui::SeparatorText("This computer");
		ImGui::TextWrapped("%s", state);
		if (cmd[0]) {
			ImGui::SetNextItemWidth(-FLT_MIN);
			text_field("##cmd", cmd, sizeof(cmd), ImGuiInputTextFlags_ReadOnly);
			tip("Lets programs use the lowest memory addresses, which makes some Linux kernel bugs easier to exploit: "
			    "keep it off on a server. This command lasts until the next restart.");
		}
	}
#endif

	ImGui::SeparatorText("Settings");
	if (ImGui::Button("Open the Settings File"))
		open_in_text_editor(PrefsFilePath());
	tip("The same settings as a text file, in this computer's text editor (one setting per line)");
	if (in_session)
		return;					// Mac OS uses its PRAM right now: before it starts only
	ImGui::SameLine();
	if (ImGui::Button("Reset PRAM..."))
		confirm_zap = true;
	tip("Mac OS's parameter memory (time zone, startup disk, control panels' choices) back to empty");
	if (confirm_zap) {
		ImGui::SameLine();
		if (ImGui::Button("Reset it")) {
			ZapPRAM();
			status = "PRAM reset: Mac OS starts with its parameter memory empty";
			confirm_zap = false;
		}
		ImGui::SameLine();
		if (ImGui::Button("Keep it"))
			confirm_zap = false;
	}
}

void pane_emulation(void)
{
#ifndef SHEEPSHAVER
	// Basilisk II (r75): its 68k compiler ("jit", "jitfpu": file only before)
	ImGui::SeparatorText("68k processor");
#if USE_JIT
	check("Compile 68k code (JIT)", "jit", false,
	      "Faster, on Intel and AMD processors. If Mac OS or a program misbehaves, try without. "
	      "Taken into account at the next start.");
	ImGui::BeginDisabled(!PrefsFindBool("jit"));
	check("Compile floating-point code too", "jitfpu", false, "FPU instructions compiled as well");
	ImGui::EndDisabled();
#else
	ImGui::BeginDisabled();
	bool off68k = false;
	ImGui::Checkbox("Compile 68k code (JIT)", &off68k);
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::TextDisabled("(not in this build: interpreter only)");
#endif
	return;
#else
	ImGui::SeparatorText("PowerPC");
#if USE_JIT
	check("Compile PowerPC code (JIT)", "jit", false, "Much faster. The results stay exactly those of a real G4.");
#if defined(__x86_64__) && !defined(__HAIKU__)	// (Linux: in ShapeShiftShaver-nozero, which takes over)
	if (IS_SSS) {
		ImGui::BeginDisabled(!PrefsFindBool("jit"));
		check("With the translator shared with Ptolemy (on trial)", "commonengine", false,
		      "Another way to compile it, made with Ptolemy-Ports: floating point, AltiVec and text faster, "
		      "the same exact results. If Mac OS or a program misbehaves, try without. Takes effect at the next start.");
		ImGui::EndDisabled();
	}
#endif
#else
	ImGui::BeginDisabled();
	bool off = false;
	ImGui::Checkbox("Compile PowerPC code (JIT)", &off);
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::TextDisabled("(not in this build: interpreter only)");
#endif
	if (IS_SSS) {
		ImGui::SeparatorText("68k");
#if defined(__x86_64__) || defined(__i386__)
		check("68k DR emulator", "jit68k", false,
		      "Apple's translating 68k emulator from the ROM: much faster 68k code. After a crash in it, it turns "
		      "itself off; if Mac OS misbehaves, try without. The window title says when it is on.");
#else
		check("68k DR emulator", "jit68k", false,
		      "Apple's translating 68k emulator from the ROM: much faster 68k code. The window title says when it is on.");
#endif
		ImGui::SeparatorText("More");
		check("Quick start (no wait for USB devices)", "quickstart", false,
		      "Mac OS waits 1 second at every start for USB devices; there is no USB in ShapeShiftShaver, "
		      "so the wait is skipped. Takes effect at the next start.");
		check("Disk cache searches by this computer", "fastcachescan", false,
		      "Mac OS's File Manager looks through its whole disk cache (16,000 blocks with the default "
		      "8 MB) each time a program flushes or shortens a file: this computer does that search. "
		      "Takes effect at the next start.");
		check("Copy memory blocks by this computer (BlockMove)", "nativeblockmove", false,
		      "Mac OS's BlockMove and BlockMoveData, called by PowerPC programs, copied by this computer: "
		      "large copies about 14 times faster. Anything unusual goes on to Mac OS's own routine.");
		check("Screen updates in step with Mac OS", "framesync", false, "Smooth moving windows: each update whole, at even intervals");
		check("Clock cursor when Mac OS is busy", "busycursor", false,
		      "A clock over the window when Mac OS has not taken a click or key for 2 seconds");
		check("Restart starts a fresh program", "restartrelaunch", false,
		      "Special > Restart in Mac OS quits and starts ShapeShiftShaver again (off: Mac OS restarts inside, as SheepShaver)");
	}
#endif
}


/*
 *  Look: Mac OS 8/9 "Platinum" with Alex's schemes' colours (Sapphire menus
 *  and thumbs, his highlight colour for selections)
 */

void platinum_style(float scale)
{
	ImGuiStyle &st = ImGui::GetStyle();
	st = ImGuiStyle();
	ImGui::StyleColorsLight(&st);		// then Platinum's own colors
	ImVec4 *c = st.Colors;
	c[ImGuiCol_CheckboxSelectedBg] = rgb(255, 255, 255);
	c[ImGuiCol_InputTextCursor] = rgb(0, 0, 0);
	c[ImGuiCol_Text] = rgb(0, 0, 0);
	c[ImGuiCol_TextDisabled] = rgb(110, 110, 110);
	c[ImGuiCol_WindowBg] = rgb(221, 221, 221);
	c[ImGuiCol_ChildBg] = rgb(221, 221, 221);
	c[ImGuiCol_PopupBg] = rgb(221, 221, 221);		// menus and dialogs: Platinum grey
	c[ImGuiCol_Border] = rgb(74, 74, 74);
	c[ImGuiCol_BorderShadow] = rgb(0, 0, 0, 0);
	c[ImGuiCol_FrameBg] = rgb(255, 255, 255);
	c[ImGuiCol_FrameBgHovered] = rgb(255, 255, 255);
	c[ImGuiCol_FrameBgActive] = rgb(255, 255, 255);
	c[ImGuiCol_TitleBg] = rgb(204, 204, 204);
	c[ImGuiCol_TitleBgActive] = rgb(204, 204, 204);
	c[ImGuiCol_TitleBgCollapsed] = rgb(204, 204, 204);
	c[ImGuiCol_MenuBarBg] = rgb(221, 221, 221);
	c[ImGuiCol_ScrollbarBg] = rgb(238, 238, 238);	// plain Sapphire thumbs (Alex grey)
	c[ImGuiCol_ScrollbarGrab] = SAPPHIRE_THUMB;
	c[ImGuiCol_ScrollbarGrabHovered] = SAPPHIRE_THUMB;
	c[ImGuiCol_ScrollbarGrabActive] = SAPPHIRE_PRESSED;
	c[ImGuiCol_CheckMark] = rgb(0, 0, 0);
	c[ImGuiCol_SliderGrab] = rgb(120, 120, 180);
	c[ImGuiCol_SliderGrabActive] = rgb(90, 90, 160);
	c[ImGuiCol_Button] = rgb(238, 238, 238);
	c[ImGuiCol_ButtonHovered] = rgb(246, 246, 246);
	c[ImGuiCol_ButtonActive] = rgb(136, 136, 136);
	c[ImGuiCol_Header] = HILITE;				// lists: the selection only, no hover tint
	c[ImGuiCol_HeaderHovered] = rgb(0, 0, 0, 0);
	c[ImGuiCol_HeaderActive] = HILITE;
	c[ImGuiCol_Separator] = rgb(153, 153, 153);
	c[ImGuiCol_SeparatorHovered] = rgb(120, 120, 180);
	c[ImGuiCol_SeparatorActive] = rgb(90, 90, 160);
	c[ImGuiCol_ResizeGrip] = rgb(0, 0, 0, 0);
	c[ImGuiCol_ResizeGripHovered] = rgb(0, 0, 0, 0);
	c[ImGuiCol_ResizeGripActive] = rgb(0, 0, 0, 0);
	c[ImGuiCol_Tab] = rgb(204, 204, 204);
	c[ImGuiCol_TabHovered] = rgb(214, 214, 214);
	c[ImGuiCol_TabSelected] = rgb(221, 221, 221);
	c[ImGuiCol_TabSelectedOverline] = rgb(0, 0, 0, 0);
	c[ImGuiCol_TabDimmed] = rgb(204, 204, 204);
	c[ImGuiCol_TabDimmedSelected] = rgb(221, 221, 221);
	c[ImGuiCol_TabDimmedSelectedOverline] = rgb(0, 0, 0, 0);
	c[ImGuiCol_TableHeaderBg] = rgb(221, 221, 221);
	c[ImGuiCol_TableBorderStrong] = rgb(119, 119, 119);
	c[ImGuiCol_TableBorderLight] = rgb(204, 204, 204);
	c[ImGuiCol_TableRowBg] = rgb(255, 255, 255);
	c[ImGuiCol_TableRowBgAlt] = rgb(255, 255, 255);
	c[ImGuiCol_TextLink] = rgb(51, 51, 204);
	c[ImGuiCol_TextSelectedBg] = HILITE;
	c[ImGuiCol_NavCursor] = rgb(51, 102, 255);
	c[ImGuiCol_ModalWindowDimBg] = rgb(0, 0, 0, 0.25f);
	st.WindowPadding = ImVec2(14, 12);
	st.FramePadding = ImVec2(7, 4);
	st.ItemSpacing = ImVec2(8, 7);
	st.ItemInnerSpacing = ImVec2(6, 4);
	st.WindowRounding = 0;
	st.ChildRounding = 0;
	st.PopupRounding = 2;
	st.FrameRounding = 4;
	st.GrabRounding = 3;
	st.TabRounding = 4;
	st.ScrollbarRounding = 0;				// square thumbs, 16 px bars as on Mac OS
	st.ScrollbarSize = 16;
	st.GrabMinSize = 16;					// a long list still gets a whole square thumb
	st.ScrollbarPadding = 0;				// the thumb fills the bar's width
	st.WindowTitleAlign = ImVec2(0.5f, 0.5f);
	st.FrameBorderSize = 1;
	st.WindowBorderSize = 0;
	st.PopupBorderSize = 1;
	st.ChildBorderSize = 1;
	st.TabBorderSize = 1;
	st.SeparatorTextBorderSize = 1;
	st.SeparatorTextPadding = ImVec2(0, 3);
	st.ScaleAllSizes(scale);
}

// A proportional font of this computer's (Geneva on macOS: a Mac OS 9 font);
// else ImGui's own
void load_font(float size)
{
	static const char *fonts[] = {
#if defined(__APPLE__)
		"/System/Library/Fonts/Geneva.ttf", "/System/Library/Fonts/Supplemental/Geneva.ttf",
		"/System/Library/Fonts/Supplemental/Verdana.ttf", "/System/Library/Fonts/Supplemental/Arial.ttf",
#elif defined(_WIN32)
		"C:\\Windows\\Fonts\\tahoma.ttf", "C:\\Windows\\Fonts\\segoeui.ttf", "C:\\Windows\\Fonts\\arial.ttf",
#elif defined(__HAIKU__)
		"/boot/system/data/fonts/ttfonts/NotoSans-Regular.ttf",
#else
		"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/TTF/DejaVuSans.ttf",
		"/usr/share/fonts/dejavu/DejaVuSans.ttf", "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
		"/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf", "/usr/share/fonts/noto/NotoSans-Regular.ttf",
#endif
		NULL };
	ImGuiIO &io = ImGui::GetIO();
	for (int i = 0; fonts[i]; i++)
		if (stat_path(fonts[i], NULL, NULL) && io.Fonts->AddFontFromFileTTF(fonts[i], size))
			return;
	ImFontConfig cfg;
	cfg.SizePixels = size;
	io.Fonts->AddFontDefaultVector(&cfg);
}

/*
 *  What is dropped on the window, in any tab (r86). Alex: what was meant for
 *  the ROM, the keyboard map or the chime became one more disk, in a tab that
 *  was not shown. Now the file itself, read, says what it is; it goes to its
 *  only possible place, whose tab comes in front, the field ringed a moment.
 *  Not by where it was let go: Wayland does not tell. What nothing recognizes
 *  goes nowhere, and an alert says so.
 */

void refuse(const std::string &path, const std::string &why)		// an alert says it (refused_draw); no reason: nothing
{
	if (!why.empty())
		refused += (refused.empty() ? "" : "\n\n") + ("\"" + base_name(path) + "\"") + why + "\nNothing is changed.";
}

void landed(const char *tab, const char *pref, const std::string &path, const char *what)
{
	if (*pref)
		field_set(pref, path);
	jump_tab = tab;
	lit = pref;
	lit_until = SDL_GetTicks() + 4000;
	lit_seen = false;
	if (what)
		status = what + (": " + base_name(path));
}

#ifdef PTOLEMY_PORTS		// its places and its judge: ports/settings.cpp
void dropped(const char *path) { ptolemy_ports_dropped(path); }
#else
// A field that has its file already gives it up on a yes only (r87, UX
// guidelines draft 6): what waits for that answer
struct Offer { const char *tab, *pref, *what, *box; std::string path; };	// box: the check box that goes with it, or NULL
std::vector<Offer> offers;

void put(const Offer &o)
{
	if (o.box)
		PrefsReplaceBool(o.box, true);
	char *own = SDL_GetBasePath();			// (the keyboard map beside the program is the one used when none is named)
	landed(o.tab, o.pref, own && !strcmp(o.pref, "keycodefile") && o.path == std::string(own) + "keycodes" ? "" : o.path, NULL);
	SDL_free(own);
	status = o.what + (": " + base_name(o.path));
}

void offer(const char *tab, const char *pref, const std::string &path, const char *what, const char *box)
{
	const Offer o = { tab, pref, what, box, path };
	const char *const now = PrefsFindString(pref);
	const std::string there = now ? now : "";
	if (there.empty() || there == "/" || there == path || !stat_path(there, NULL, NULL))
		put(o);
	else {
		jump_tab = tab;
		offers.push_back(o);
	}
}

void dropped(const char *path)
{
	const std::string p = path;
	std::string why;
	switch (const what_file::Kind kind = what_file::of(p, IS_SSS, why)) {
	case what_file::DISK:
	case what_file::CD:
		landed("Disks", "", p, NULL);
		add_volume(p, kind == what_file::CD ? 2 : 0);
		break;
	case what_file::FOLDER:
		offer("Disks", "extfs", p, "Shared folder", NULL);
		break;
	case what_file::ROM:
		offer("System", "rom", p, "ROM file", NULL);
		break;
	case what_file::KEYMAP:
		offer("Keyboard and Mouse", "keycodefile", p, "Keyboard map", "keycodes");
		break;
	case what_file::WAV:
		offer("Screen and Sound", "chimefile", p, "Startup chime", "chime");
		break;
	default:
		break;
	}
	refuse(p, why);
}
#endif

// The alert: Return, Enter or Escape closes it
void refused_draw(void)
{
	if (refused.empty())
		return;
	const ImVec2 room = ImGui::GetIO().DisplaySize;
	if (!ImGui::IsPopupOpen("###refused"))
		ImGui::OpenPopup("###refused");
	ImGui::SetNextWindowPos(ImVec2(room.x * 0.5f, room.y * 0.4f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
	if (!ImGui::BeginPopupModal("Not used here###refused", NULL, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
	                            ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize))
		return;
	const float w = std::min(em(30), room.x * 0.8f);
	ImGui::PushTextWrapPos(w);
	ImGui::TextUnformatted(refused.c_str());
	ImGui::PopTextWrapPos();
	ImGui::Spacing();
	ImGui::SetCursorPosX(w - em(6.5f));
	const bool ok = ImGui::Button("OK", ImVec2(em(6.5f), 0));
	default_ring();
	if (ok || ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
		refused.clear();
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
}

#ifndef PTOLEMY_PORTS
// The question, one at a time, after the alerts. Return, Enter and Escape: Cancel
void offers_draw(void)
{
	if (offers.empty() || !refused.empty())
		return;
	const Offer o = offers[0];
	const ImVec2 room = ImGui::GetIO().DisplaySize;
	if (!ImGui::IsPopupOpen("###offer"))
		ImGui::OpenPopup("###offer");
	ImGui::SetNextWindowPos(ImVec2(room.x * 0.5f, room.y * 0.4f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
	std::string title = "Another " + lower(o.what) + "###offer";
	if (!strcmp(o.pref, "rom"))
		title = "Another ROM file###offer";
	if (!ImGui::BeginPopupModal(title.c_str(), NULL, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
	                            ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize))
		return;
	const float w = std::min(em(30), room.x * 0.8f), bw = em(6.5f);
	const char *const now = PrefsFindString(o.pref);
	ImGui::PushTextWrapPos(w);
	ImGui::TextUnformatted((std::string(o.what) + ": this one?\n" + o.path + "\n\nIt takes the place of this one, which stays as it is:\n"
	                        + (now ? now : "")).c_str());
	ImGui::PopTextWrapPos();
	ImGui::Spacing();
	ImGui::SetCursorPosX(w - 2 * bw - ImGui::GetStyle().ItemSpacing.x);
	const bool no = ImGui::Button("Cancel", ImVec2(bw, 0));		// what replaces is never the default button (UX guidelines, 9)
	default_ring();
	ImGui::SameLine();
	const bool yes = ImGui::Button("Replace", ImVec2(bw, 0));
	if (yes)
		put(o);
	if (yes || no || ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
		offers.erase(offers.begin());
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
}
#endif

} // namespace


/*
 *  The window. Returns PREFS_EDITOR_START, _QUIT, _CLASSIC (show the
 *  older window instead), or -1 when it cannot open (no screen)
 */

bool PrefsEditorNewWanted(void)
{
#if defined(_WIN32)
	return true;					// the only settings window there
#elif defined(SHEEPSHAVER)
	// The only one since 0.1.53 (Alex: "le nouveau est tres bien"): the older
	// GTK and Cocoa windows are no longer offered; "settingswindow" is ignored
	return true;
#else
	return true;					// Basilisk II too since r75
#endif
}

namespace {

enum { PREFS_EDITOR_SAVED = 3 };		// during a session: Save

// SDL hints ImGui's backend sets for the whole program (mouse capture off,
// click-through on, IME window on): put back when the window closes
// (0.1.47). Left on, the capture hint made a mouse button released outside
// the Mac window get lost on Windows (button stuck down in Mac OS), after
// the settings window had opened at start
struct saved_hints {
	static const int N = 3;
	const char *name[N];
	std::string value[N];
	bool had[N];
	saved_hints() {
		name[0] = SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH;
		name[1] = SDL_HINT_IME_SHOW_UI;
		name[2] = SDL_HINT_MOUSE_AUTO_CAPTURE;
		for (int i = 0; i < N; i++) {
			const char *v = SDL_GetHint(name[i]);
			had[i] = v != NULL;
			value[i] = v ? v : "";
		}
	}
	~saved_hints() {
		for (int i = 0; i < N; i++)
			SDL_SetHint(name[i], had[i] ? value[i].c_str() : NULL);
	}
};

// The window, before Mac OS starts (session false: Quit, Save, Start; the
// result is PREFS_EDITOR_START, _QUIT or _CLASSIC) or during a session
// (true: Cancel, Save; PREFS_EDITOR_SAVED or _QUIT = cancelled). -1 when it
// cannot open (no screen)
int run_window(const char *first_notice, bool session)
{
	const bool own_init = !SDL_WasInit(SDL_INIT_VIDEO);
	if (own_init && SDL_InitSubSystem(SDL_INIT_VIDEO) < 0)
		return -1;
	saved_hints hints;					// given back on every way out
	SDL_Rect screen;		// (in the units of windows, as every size here)
	if (SDL_GetDisplayBounds(0, &screen) == 0 && screen.w > 0 && screen.h > 0)
		screen_w = screen.w, screen_h = screen.h;
	// One size everywhere: macOS's Retina screens draw it sharp by
	// themselves; Windows enlarges it with its own scale; X11's reported
	// DPI is too often wrong to follow. SSS_UI_SCALE (1 to 3) for big screens
	float scale = 1.0f;
	if (const char *e = getenv("SSS_UI_SCALE"))
		scale = std::max(1.0f, std::min(3.0f, (float)atof(e)));
	const int win_w = std::min((int)(780 * scale), screen_w), win_h = std::min((int)(600 * scale), screen_h - 40);
	// The Mac window's pointer (Mac OS's own cursor image, or none) and its
	// state, put back after: ImGui's backend sets its own cursors
	SDL_Cursor *const mac_cursor = session ? SDL_GetCursor() : NULL;
	const int mac_cursor_shown = session ? SDL_ShowCursor(SDL_QUERY) : 0;
	SDL_Window *win = SDL_CreateWindow(GetString(STR_PREFS_TITLE), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
	                                   win_w, win_h, SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
	if (!win) {
		if (own_init)
			SDL_QuitSubSystem(SDL_INIT_VIDEO);
		return -1;
	}
	own_window = win;
	SDL_SetWindowMinimumSize(win, (int)(620 * scale), (int)(460 * scale));
	SDL_Renderer *ren = NULL;
#ifdef __HAIKU__						// no graphics card behind its OpenGL: slower than none (r80)
	SDL_SetHint(SDL_HINT_FRAMEBUFFER_ACCELERATION, "0");
#else
	ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
#endif
	if (!ren)
		ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
	if (!ren) {
		SDL_DestroyWindow(win);
		own_window = NULL;
		if (own_init)
			SDL_QuitSubSystem(SDL_INIT_VIDEO);
		return -1;
	}
	if (session)
		SDL_RaiseWindow(win);

	IMGUI_CHECKVERSION();
	ImGuiContext *ctx = ImGui::CreateContext();
	ImGuiIO &io = ImGui::GetIO();
	io.IniFilename = NULL;				// no imgui.ini anywhere
	io.LogFilename = NULL;
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;	// Tab between controls
	io.ConfigInputTextCursorBlink = false;	// nothing to redraw while idle
	platinum_style(scale);
	load_font(15.0f);
	ImGui::GetStyle().FontScaleDpi = scale;
	ImGui_ImplSDL2_InitForSDLRenderer(win, ren);
	ImGui_ImplSDLRenderer2_Init(ren);

	// Fresh state for this opening
	in_session = session;
	text_bufs.clear();
	status.clear();
	refused.clear();
#ifndef PTOLEMY_PORTS
	offers.clear();
#endif
	lit.clear();
	load_volumes();
	vol_sel = vols.empty() ? -1 : 0;
	if (PrefsFirstLaunch && !session)		// it does not come by itself any more (r80)
		status = "From now on Mac OS starts at once. This window again: " + settings_keys() + ", while Mac OS runs.";
	notice = first_notice ? first_notice : "";
	notice_fatal = false;
	warned.clear();
	jump_tab = NULL;
	checked_key = check_key();
	if (!notice.empty()) {			// the problems the caller showed: Start goes on if only warnings
		std::string p = prefs_check::Problems(IS_SSS, &notice_fatal, session);
		if (!notice_fatal)
			warned = p;
		jump_tab = pane_for(p);
	}
	confirm_zap = false;
	memset(&pick.name, 0, sizeof(pick.name));
	pick.want_open = false;
	pick.hidden = false;

	int result = -2, busy_frames = 6;
	bool quit_seen = false;				// session: a quit request is passed on after
	const char *go_label = session ? "Save" : "Start";
	while (result == -2) {
		// Asleep until something happens (a little while for tooltips)
		SDL_Event ev;
		bool got = busy_frames > 0 ? SDL_PollEvent(&ev) != 0
		                           : SDL_WaitEventTimeout(&ev, ImGui::IsAnyItemHovered() ? 100 : 500) != 0;
		while (got) {
#ifndef __APPLE__		// Control-click is the right button (there ImGui does it itself)
			static bool as_right = false;
			if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT)
				as_right = SDL_GetModState() & KMOD_CTRL;
			if ((ev.type == SDL_MOUSEBUTTONDOWN || ev.type == SDL_MOUSEBUTTONUP) && ev.button.button == SDL_BUTTON_LEFT && as_right)
				ev.button.button = SDL_BUTTON_RIGHT;
#endif
			ImGui_ImplSDL2_ProcessEvent(&ev);	// only this window's events count there
			if (ev.type == SDL_QUIT) {
				result = PREFS_EDITOR_QUIT;		// session: cancelled, and the quit passed on
				quit_seen = true;
			} else if (ev.type == SDL_WINDOWEVENT && ev.window.event == SDL_WINDOWEVENT_CLOSE &&
			         ev.window.windowID == SDL_GetWindowID(win))
				result = PREFS_EDITOR_QUIT;
			else if (ev.type == SDL_DROPFILE) {
				if (!session || ev.drop.windowID == SDL_GetWindowID(win))
					dropped(ev.drop.file);
				SDL_free(ev.drop.file);
			}
			busy_frames = 6;		// ImGui spreads a fast click over frames
			got = SDL_PollEvent(&ev) != 0;
		}
		if (busy_frames > 0)
			busy_frames--;
		if (SDL_GetWindowFlags(win) & SDL_WINDOW_MINIMIZED)
			continue;

		// A problem shown and its setting changed: checked again
		if (!notice.empty() && check_key() != checked_key) {
			checked_key = check_key();
			bool fatal = false;
			std::string p = prefs_check::Problems(IS_SSS, &fatal, session);
			if (p.empty()) {
				notice.clear();
				status = "Everything Mac OS needs is found.";
			} else
				notice = prefs_check::Notice(p, fatal, fatal ? (session ? "Fix it here, then Save." : "Fix it here, then Start.")
				                                             : (session ? "Save again to keep them anyway." : "Start again to go on anyway."));
			notice_fatal = fatal;
			warned = fatal ? "" : p;
		}

		// The Return or Escape that closes a dialog of this window is not the
		// window's (r84: a path typed in the file dialog, Return: Mac OS started)
		const bool dialog = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
		ImGui_ImplSDLRenderer2_NewFrame();
		ImGui_ImplSDL2_NewFrame();
		ImGui::NewFrame();

		ImGui::SetNextWindowPos(ImVec2(0, 0));
		ImGui::SetNextWindowSize(io.DisplaySize);
		ImGui::Begin("##prefs", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
		             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);

		// What to fix first, framed in pale yellow
		if (!notice.empty()) {
			ImGui::PushStyleColor(ImGuiCol_ChildBg, notice_fatal ? rgb(255, 236, 236) : rgb(255, 250, 215));
			ImGui::PushStyleColor(ImGuiCol_Border, notice_fatal ? rgb(255, 153, 153) : rgb(230, 200, 100));	// the schemes' alert frame
			const float h = std::min(em(9), ImGui::CalcTextSize(notice.c_str(), NULL, false, io.DisplaySize.x - em(4)).y + em(1.6f));
			ImGui::BeginChild("##notice", ImVec2(0, h), ImGuiChildFlags_Borders);
			ImGui::PushTextWrapPos(0);
			ImGui::TextUnformatted(notice.c_str());
			ImGui::PopTextWrapPos();
			ImGui::EndChild();
			ImGui::PopStyleColor(2);
		}

		const float bar_h = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y + em(1.4f);
		if (ImGui::BeginTabBar("##panes")) {
			struct { const char *name; void (*draw)(void); } panes[] = {
#ifdef PTOLEMY_PORTS
				PTOLEMY_PORTS_PANES };
#else
				{ "Disks", pane_volumes }, { "Screen and Sound", pane_screen_sound },
				{ "Keyboard and Mouse", pane_keyboard_mouse }, { "Network", pane_network },
				{ "System", pane_system }, { "Emulation", pane_emulation } };
#endif
			for (size_t i = 0; i < sizeof(panes) / sizeof(panes[0]); i++)
				if (ImGui::BeginTabItem(panes[i].name, NULL, jump_tab && !strcmp(jump_tab, panes[i].name) ?
				                        ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None)) {
					ImGui::BeginChild("##pane", ImVec2(0, -bar_h), ImGuiChildFlags_None);
					ImGui::Spacing();
					panes[i].draw();
					ImGui::EndChild();
					ImGui::EndTabItem();
				}
			ImGui::EndTabBar();
			jump_tab = NULL;
		}
		picker_draw();
		refused_draw();
#ifndef PTOLEMY_PORTS
		offers_draw();
#endif

		// Bottom: what was done; the program's name; Quit, Save, Start (or,
		// during a session, Cancel and Save)
		ImGui::Separator();
		if (!status.empty())
			ImGui::TextDisabled("%s", status.c_str());
		else if (session)
#ifdef PTOLEMY_PORTS
			ImGui::TextDisabled("The folders, the CD, the keys and a disk that is added: at once. The rest: when Mac OS X starts again.");
#else
			ImGui::TextDisabled("Taken at the next Special > Restart, unless a setting's help says \"Works at once\".");
#endif
		else
#ifdef PTOLEMY_PORTS
			ImGui::TextDisabled("Drop a disk, a CD image or a folder to share on this window.");
#else
			ImGui::TextDisabled("Drop here, in any tab: disks, a ROM, a folder to share, a keyboard map, a chime.");
#endif
		const float bw = em(6.5f);
		const ImGuiStyle &st = ImGui::GetStyle();
		ImGui::AlignTextToFramePadding();
		ImGui::TextDisabled("%s", GetString(STR_PREFS_TITLE));
#ifdef SHEEPSHAVER
		tip("Mac OS 9.0.4 with the accuracy of a real PowerPC G4. A SheepShaver fork "
		    "(Christian Bauer, Marc Hellwig, Gwenol\xc3\xa9 Beauchesne, kanjitalk755, PocketShaver). "
		    "Free software, GNU GPL v2.\n\nSorry Steve, no coffin!");
#endif
#ifdef PTOLEMY_PORTS
		tip(PTOLEMY_PORTS_ABOUT);
#elif !defined(SHEEPSHAVER)
		tip("Basilisk II, a 68k Macintosh emulator (Christian Bauer and the Basilisk II team, kanjitalk755). "
		    "This build shares ShapeShiftShaver's code and settings window (Alexandre Lollini and contributors). "
		    "Free software, GNU GPL v2.");
#endif
		const int nb = session ? 2 : 3;
		ImGui::SameLine(io.DisplaySize.x - nb * bw - (nb - 1) * st.ItemSpacing.x - st.WindowPadding.x);
		if (ImGui::Button(session ? "Cancel" : "Quit", ImVec2(bw, 0)) ||
		    (session && ImGui::IsKeyPressed(ImGuiKey_Escape) && !dialog && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)))
			result = PREFS_EDITOR_QUIT;
		if (session)
			tip("Close without changing anything");
		if (!session) {
			ImGui::SameLine();
			if (ImGui::Button("Save", ImVec2(bw, 0))) {
				PrefsFirstLaunch = false;
				SavePrefs();
				status = std::string("Saved: ") + PrefsFilePath();
			}
			tip("Write the settings file now (Start writes it too)");
		}
		ImGui::SameLine();
		// The default button: Return, and a thick outline as on Mac OS
		const bool can_return = !dialog && !ImGui::IsAnyItemActive() && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
		std::string label = warned.empty() || notice_fatal ? go_label : std::string(go_label) + " Anyway";
		bool go = ImGui::Button(label.c_str(), ImVec2(bw, 0));
		default_ring();
		if (session)
			tip("Write them to the settings file; Mac OS uses them from its next start");
		if (can_return && (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter)))
			go = true;
		if (go) {
			// Same check as before Mac OS starts: a missing ROM or startup
			// disk stops here; other problems are shown once, then it goes
			bool fatal = false;
			std::string p = prefs_check::Problems(IS_SSS, &fatal, session);
			if (p.empty() || (!fatal && p == warned))
				result = session ? PREFS_EDITOR_SAVED : PREFS_EDITOR_START;
			else {
				notice = prefs_check::Notice(p, fatal, fatal ? (session ? "Fix it here, then Save." : "Fix it here, then Start.")
				                                             : (session ? "Save again to keep them anyway." : "Start again to go on anyway."));
				notice_fatal = fatal;
				warned = fatal ? "" : p;
				jump_tab = pane_for(p);
			}
		}
		ImGui::End();

		ImGui::Render();
		SDL_RenderSetScale(ren, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
		SDL_SetRenderDrawColor(ren, 221, 221, 221, 255);
		SDL_RenderClear(ren);
		ImGui_ImplSDLRenderer2_RenderDrawData(ImGui::GetDrawData(), ren);
		SDL_RenderPresent(ren);
	}

	if (result == PREFS_EDITOR_START || result == PREFS_EDITOR_CLASSIC || result == PREFS_EDITOR_SAVED) {
		store_volumes();
		if (result == PREFS_EDITOR_CLASSIC)
			PrefsReplaceString("settingswindow", "classic");
		PrefsFirstLaunch = false;		// (seen: prefs.h, r80)
		SavePrefs();
	}
	ImGui_ImplSDLRenderer2_Shutdown();
	ImGui_ImplSDL2_Shutdown();
	ImGui::DestroyContext(ctx);
	SDL_DestroyRenderer(ren);
	SDL_DestroyWindow(win);
	own_window = NULL;
	in_session = false;
	if (result == PREFS_EDITOR_START)
		SDL_FlushEvents(SDL_FIRSTEVENT, SDL_LASTEVENT);		// nothing of ours for Mac OS's window
	if (session) {
		SDL_SetCursor(mac_cursor);			// the Mac window's own again
		SDL_ShowCursor(mac_cursor_shown);
		if (quit_seen) {					// Command-Q or the like meanwhile: Mac OS asks about it
			SDL_Event q;
			memset(&q, 0, sizeof(q));
			q.type = SDL_QUIT;
			SDL_PushEvent(&q);
		}
	}
	if (own_init)
		SDL_QuitSubSystem(SDL_INIT_VIDEO);
	return result;
}

} // namespace

int PrefsEditorNew(const char *first_notice)
{
	return run_window(first_notice, false);
}

// During a session (0.1.47): what is changed here is saved for the next
// start; the running Mac OS keeps the settings it started with (they go
// back in memory, so nothing changes under it). 1 saved, 0 cancelled, -1
// no window
int PrefsEditorNewSession(void)
{
	// But those read each time they are used: taken at once, as their texts
	// have always said (r86: they waited for the next start too)
	static const char *const now[] = {
#ifdef _WIN32
		"reservewindowskey", "winescape",
#endif
		"mackeys",
		"swap_opt_cmd", "opttabswitch", "autograb", "mousekept" };
	const int N = sizeof(now) / sizeof(now[0]);
	void *before = PrefsCopy();
	const int r = run_window(NULL, true);
	bool v[N];
	for (int i = 0; i < N; i++)
		v[i] = PrefsFindBool(now[i]);
	const char *m = PrefsFindString("modkeys");
	const std::string mod = m ? m : "";
	PrefsPutBack(before);
	if (r == PREFS_EDITOR_SAVED) {
		for (int i = 0; i < N; i++)
			if (PrefsFindBool(now[i]) != v[i])
				PrefsReplaceBool(now[i], v[i]);
		m = PrefsFindString("modkeys");
		if (mod != (m ? m : ""))
			store_text("modkeys", mod.c_str());
	}
	return r == PREFS_EDITOR_SAVED ? 1 : r < 0 ? -1 : 0;
}

#ifdef _WIN32
// Windows has no other settings window: this one at start (main_windows.cpp)
bool PrefsEditor(void)
{
	int r = PrefsEditorNew(NULL);
	return r == PREFS_EDITOR_START || r == -1;		// no screen: as before, Mac OS starts
}
#endif

#else

// SDL 1 or 3 builds: no new window
bool PrefsEditorNewWanted(void) { return false; }
int PrefsEditorNew(const char *) { return -1; }
int PrefsEditorNewSession(void) { return -1; }
#ifdef _WIN32
bool PrefsEditor(void) { return true; }
#endif

#endif
