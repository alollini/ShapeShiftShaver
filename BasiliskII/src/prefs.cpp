/*
 *  prefs.cpp - Preferences handling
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

#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <ctype.h>
#include <string>

#include "sysdeps.h"
#include "sys.h"
#include "prefs.h"


// Prefs items are stored in a linked list of these nodes
struct prefs_node {
	prefs_node *next;
	const char *name;
	prefs_type type;
	void *data;
};

// List of prefs nodes
static prefs_node *the_prefs = NULL;

// Prototypes
static const prefs_desc *find_prefs_desc(const char *name);
static prefs_node *find_node(const char *name, prefs_type type, int index);
static void first_launch(void);


/*
 *  Initialize preferences
 */

void PrefsInit(const char *vmdir, int &argc, char **&argv)
{
	// Set defaults
	AddPrefsDefaults();
	AddPlatformPrefsDefaults();

	// Load preferences from settings file
	LoadPrefs(vmdir);
	first_launch();
#ifdef SHEEPSHAVER
	PrefsNewDefaults();						// before the command line and the settings window
#endif

	// Override prefs with command line options
	for (int i=1; i<argc; i++) {

		// Options are of the form '--keyword'
		const char *option = argv[i];
		if (!option || strlen(option) < 3 || option[0] != '-' || option[1] != '-')
			continue;
		const char *keyword = option + 2;

		// Find descriptor for keyword
		const prefs_desc *d = find_prefs_desc(keyword);
		if (d == NULL)
			continue;
		argv[i] = NULL;

		// Get value
		i++;
		if (i >= argc) {
			fprintf(stderr, "Option '%s' must be followed by a value\n", option);
			continue;
		}
		const char *value = argv[i];
		argv[i] = NULL;

		// Add/replace prefs item
		switch (d->type) {
			case TYPE_STRING:
				if (d->multiple)
					PrefsAddString(keyword, value);
				else
					PrefsReplaceString(keyword, value);
				break;

			case TYPE_BOOLEAN: {
				if (!strcmp(value, "true") || !strcmp(value, "on") || !strcmp(value, "yes"))
					PrefsReplaceBool(keyword, true);
				else if (!strcmp(value, "false") || !strcmp(value, "off") || !strcmp(value, "no"))
					PrefsReplaceBool(keyword, false);
				else
					fprintf(stderr, "Value for option '%s' must be 'true' or 'false'\n", option);
				break;
			}

			case TYPE_INT32:
				PrefsReplaceInt32(keyword, atoi(value));
				break;

			default:
				break;
		}
	}

	// Remove processed arguments
	for (int i=1; i<argc; i++) {
		int k;
		for (k=i; k<argc; k++)
			if (argv[k] != NULL)
				break;
		if (k > i) {
			k -= i;
			for (int j=i+k; j<argc; j++)
				argv[j-k] = argv[j];
			argc -= k;
		}
	}

#ifdef SHEEPSHAVER
	// System specific initialization
	prefs_init();
#endif
}


/*
 *  The first launch (prefs.h, r80): no settings file, or one that no version
 *  since r80 has written (a file from before, the one in the Windows download).
 *  There the window came at each start: it does once more, and says how to
 *  open it from then on. Not for who had turned it off, nor in
 *  ShapeShiftShaver on macOS, where it never came at start
 */

bool PrefsFirstLaunch = false;

static void first_launch(void)
{
	if (find_node("settingsatstart", TYPE_BOOLEAN, 0))
		return;
	PrefsAddBool("settingsatstart", false);
#if !(defined(SHEEPSHAVER) && defined(__APPLE__))
	if (!PrefsFindBool("nogui"))
		PrefsFirstLaunch = true;
#endif
}

void PrefsNewFile(void)
{
	PrefsFirstLaunch = true;
	PrefsReplaceString("screen", "win/0/0");	// the room available on this screen
}

bool PrefsWindowAtStart(void)
{
	return PrefsFirstLaunch || PrefsFindBool("settingsatstart");
}


/*
 *  Deinitialize preferences
 */

void PrefsExit(void)
{
#ifdef SHEEPSHAVER
	// System specific deinitialization
	prefs_exit();
#endif

	// Free prefs list
	prefs_node *p = the_prefs, *next;
	while (p) {
		next = p->next;
		free((void *)p->name);
		free(p->data);
		delete p;
		p = next;
	}
	the_prefs = NULL;
}


/*
 *  Print preferences options help
 */

static void print_options(const prefs_desc *list)
{
	while (list->type != TYPE_END) {
		if (list->help) {
			const char *typestr, *defstr;
			char numstr[32];
			switch (list->type) {
				case TYPE_STRING:
					typestr = "STRING";
					defstr = PrefsFindString(list->name);
					if (defstr == NULL)
						defstr = "none";
					break;
				case TYPE_BOOLEAN:
					typestr = "BOOL";
					if (PrefsFindBool(list->name))
						defstr = "true";
					else
						defstr = "false";
					break;
				case TYPE_INT32:
					typestr = "NUMBER";
					sprintf(numstr, "%d", PrefsFindInt32(list->name));
					defstr = numstr;
					break;
				default:
					typestr = "<unknown>";
					defstr = "none";
					break;
			}
			printf("  --%s %s\n    %s [default=%s]\n", list->name, typestr, list->help, defstr);
		}
		list++;
	}
}

void PrefsPrintUsage(void)
{
	printf("\nGeneral options:\n");
	print_options(common_prefs_items);
	printf("\nPlatform-specific options:\n");
	print_options(platform_prefs_items);
	printf("\nBoolean options are specified as '--OPTION true|on|yes' or\n'--OPTION false|off|no'.\n");
}


/*
 *  Find preferences descriptor by keyword
 */

static const prefs_desc *find_prefs_desc(const char *name, const prefs_desc *list)
{
	while (list->type != TYPE_ANY) {
		if (strcmp(list->name, name) == 0)
			return list;
		list++;
	}
	return NULL;
}

static const prefs_desc *find_prefs_desc(const char *name)
{
	const prefs_desc *d = find_prefs_desc(name, common_prefs_items);
	if (d == NULL)
		d = find_prefs_desc(name, platform_prefs_items);
	return d;
}


/*
 *  Set prefs items
 */

static void add_data(const char *name, prefs_type type, void *data, int size)
{
	void *d = malloc(size);
	if (d == NULL)
		return;
	memcpy(d, data, size);
	prefs_node *p = new prefs_node;
	p->next = 0;
	p->name = strdup(name);
	p->type = type;
	p->data = d;
	if (the_prefs) {
		prefs_node *prev = the_prefs;
		while (prev->next)
			prev = prev->next;
		prev->next = p;
	} else
		the_prefs = p;
}

void PrefsAddString(const char *name, const char *s)
{
	add_data(name, TYPE_STRING, (void *)s, strlen(s) + 1);
}

void PrefsAddBool(const char *name, bool b)
{
	add_data(name, TYPE_BOOLEAN, &b, sizeof(bool));
}

void PrefsAddInt32(const char *name, int32 val)
{
	add_data(name, TYPE_INT32, &val, sizeof(int32));
}


/*
 *  Replace prefs items
 */

static prefs_node *find_node(const char *name, prefs_type type, int index = 0)
{
	prefs_node *p = the_prefs;
	int i = 0;
	while (p) {
		if ((type == TYPE_ANY || p->type == type) && !strcmp(p->name, name)) {
			if (i == index)
				return p;
			else
				i++;
		}
		p = p->next;
	}
	return NULL;
}

void PrefsReplaceString(const char *name, const char *s, int index)
{
	prefs_node *p = find_node(name, TYPE_STRING, index);
	if (p) {
		free(p->data);
		p->data = strdup(s);
	} else
		add_data(name, TYPE_STRING, (void *)s, strlen(s) + 1);
}

void PrefsReplaceBool(const char *name, bool b)
{
	prefs_node *p = find_node(name, TYPE_BOOLEAN);
	if (p)
		*(bool *)(p->data) = b;
	else
		add_data(name, TYPE_BOOLEAN, &b, sizeof(bool));
}

void PrefsReplaceInt32(const char *name, int32 val)
{
	prefs_node *p = find_node(name, TYPE_INT32);
	if (p)
		*(int32 *)(p->data) = val;
	else
		add_data(name, TYPE_INT32, &val, sizeof(int32));
}


/*
 *  Get prefs items
 */

const char *PrefsFindString(const char *name, int index)
{
	prefs_node *p = find_node(name, TYPE_STRING, index);
	if (p)
		return (char *)(p->data);
	else
		return NULL;
}

extern "C" const char *PrefsFindStringC(const char *name, int index)
{
	return PrefsFindString(name, index);
}

bool PrefsFindBool(const char *name)
{
	prefs_node *p = find_node(name, TYPE_BOOLEAN, 0);
	if (p)
		return *(bool *)(p->data);
	else
		return false;
}

int32 PrefsFindInt32(const char *name)
{
	prefs_node *p = find_node(name, TYPE_INT32, 0);
	if (p)
		return *(int32 *)(p->data);
	else
		return 0;
}


/*
 *  Remove prefs items
 */

void PrefsRemoveItem(const char *name, int index)
{
	prefs_node *p = find_node(name, TYPE_ANY, index);
	if (p) {
		free((void *)p->name);
		free(p->data);
		prefs_node *q = the_prefs;
		if (q == p) {
			// The first item: the rest of the list stays (0.1.47). It was
			// "the_prefs = NULL": every setting lost. The first item is
			// "seriala" (SysAddSerialPrefs runs first), so emptying the
			// modem port field in the settings window (0.1.45) emptied the
			// whole settings file at Start
			the_prefs = p->next;
			delete p;
			return;
		}
		while (q) {
			if (q->next == p) {
				q->next = p->next;
				delete p;
				return;
			}
			q = q->next;
		}
	}
}


/*
 *  A copy of every setting, and putting back what changed since (0.1.47:
 *  the settings window during a session; the running Mac OS keeps its
 *  settings, the file gets the new ones). Settings that did not change are
 *  not touched: pointers the program holds to them stay valid
 */

static size_t node_size(const prefs_node *p)
{
	return p->type == TYPE_STRING ? strlen((const char *)p->data) + 1
	     : p->type == TYPE_BOOLEAN ? sizeof(bool) : sizeof(int32);
}

static bool node_same(const prefs_node *a, const prefs_node *b)
{
	if (a->type != b->type)
		return false;
	return a->type == TYPE_STRING ? !strcmp((const char *)a->data, (const char *)b->data)
	                              : !memcmp(a->data, b->data, node_size(a));
}

static const prefs_node *nth_named(const prefs_node *p, const char *name, int i)
{
	for (; p; p = p->next)
		if (!strcmp(p->name, name) && i-- == 0)
			return p;
	return NULL;
}

void *PrefsCopy(void)
{
	prefs_node *head = NULL, **tail = &head;
	for (const prefs_node *p = the_prefs; p; p = p->next) {
		prefs_node *c = new prefs_node;
		const size_t size = node_size(p);
		c->next = NULL;
		c->name = strdup(p->name);
		c->type = p->type;
		c->data = malloc(size);
		memcpy(c->data, p->data, size);
		*tail = c;
		tail = &c->next;
	}
	return head;
}

// Every name of one list (first time it appears) brought back to the copy's values
static void put_back_names(const prefs_node *names, const prefs_node *copy)
{
	for (const prefs_node *n = names; n; n = n->next) {
		if (nth_named(names, n->name, 0) != n)
			continue;							// name seen already
		bool same = true;
		for (int i = 0; same; i++) {
			const prefs_node *a = nth_named(the_prefs, n->name, i), *b = nth_named(copy, n->name, i);
			if (!a || !b) {
				same = !a && !b;
				break;
			}
			same = node_same(a, b);
		}
		if (same)
			continue;
		char name[64];
		strncpy(name, n->name, sizeof(name) - 1);	// n may be the node removed next
		name[sizeof(name) - 1] = 0;
		while (find_node(name, TYPE_ANY, 0))
			PrefsRemoveItem(name, 0);
		for (const prefs_node *b = copy; b; b = b->next)
			if (!strcmp(b->name, name))
				add_data(name, b->type, b->data, (int)node_size(b));
	}
}

void PrefsPutBack(void *copy)
{
	prefs_node *c = (prefs_node *)copy;
	put_back_names(c, c);				// changed or removed since the copy
	for (;;) {							// added since the copy (names it lacks)
		const prefs_node *extra = NULL;
		for (const prefs_node *p = the_prefs; p && !extra; p = p->next)
			if (!nth_named(c, p->name, 0))
				extra = p;
		if (!extra)
			break;
		PrefsRemoveItem(extra->name, 0);
	}
	while (c) {
		prefs_node *next = c->next;
		free((void *)c->name);
		free(c->data);
		delete c;
		c = next;
	}
}


/*
 *  Load prefs from stream (utility function for LoadPrefs() implementation)
 */

void LoadPrefsFromStream(FILE *f)
{
	char line[256];
	while(fgets(line, sizeof(line), f)) {
		// A line longer than the buffer is dropped whole: its tail used to be
		// read as a line of its own (a truncated disk path, a stray keyword)
		int len = strlen(line);
		if (len == (int)sizeof(line) - 1 && line[len-1] != '\n') {
			int c;
			while ((c = getc(f)) != '\n' && c != EOF)
				;
			printf("WARNING: settings line longer than %d characters ignored\n", (int)sizeof(line) - 2);
			continue;
		}

		// Remove newline (and the CR of a Windows file: "true\r" was false)
		while (len > 0 && (line[len-1] == '\n' || line[len-1] == '\r'))
			line[--len] = '\0';
		if (len == 0)
			continue;

		// Comments begin with "#" or ";"
		if (line[0] == '#' || line[0] == ';')
			continue;

		// Terminate string after keyword
		char *p = line;
		while (*p && !isspace(*p)) p++;
		if (*p != '\0')
			*p++ = 0;

		// Skip whitespace until value
		while (*p && isspace(*p)) p++;
		char *keyword = line;
		char *value = p;
		int32 i = atol(value);

		// Look for keyword first in prefs item list
		const prefs_desc *desc = find_prefs_desc(keyword);
		if (desc == NULL) {
			printf("WARNING: Unknown preferences keyword '%s'\n", keyword);
			continue;
		}

		// Add item to prefs
		switch (desc->type) {
			case TYPE_STRING:
				if (desc->multiple)
					PrefsAddString(keyword, value);
				else
					PrefsReplaceString(keyword, value);
				break;
			case TYPE_BOOLEAN:
				PrefsReplaceBool(keyword, !strcmp(value, "true"));
				break;
			case TYPE_INT32:
				PrefsReplaceInt32(keyword, i);
				break;
			default:
				break;
		}
	}
}


/*
 *  Save settings to stream (utility function for SavePrefs() implementation)
 */

static void write_prefs(FILE *f, const prefs_desc *list)
{
	while (list->type != TYPE_ANY) {
		switch (list->type) {
			case TYPE_STRING: {
				int index = 0;
				const char *str;
				while ((str = PrefsFindString(list->name, index++)) != NULL)
					fprintf(f, "%s %s\n", list->name, str);
				break;
			}
			case TYPE_BOOLEAN:
				if (PrefsFirstLaunch && !strcmp(list->name, "settingsatstart"))
					break;				// (the first launch lasts until Start or Save in the settings window)
				fprintf(f, "%s %s\n", list->name, PrefsFindBool(list->name) ? "true" : "false");
				break;
			case TYPE_INT32:
				fprintf(f, "%s %d\n", list->name, PrefsFindInt32(list->name));
				break;
			default:
				break;
		}
		list++;
	}
}

static const std::string *whole_file = NULL;	// save_line()'s: written instead

void SavePrefsToStream(FILE *f)
{
	if (whole_file) {
		fwrite(whole_file->data(), 1, whole_file->size(), f);
		return;
	}
	write_prefs(f, common_prefs_items);
	write_prefs(f, platform_prefs_items);
}


/*
 *  The size of the Mac's screen kept from one session to the next (r80,
 *  setting keepsize). Only the "screen" line of the settings file changes,
 *  and only if it still says what this session started with: the settings
 *  in memory may come from a command line, the file may have been changed
 *  meanwhile in the settings window
 */

extern const char *PrefsFilePath(void);		// prefs_unix.cpp, prefs_windows.cpp, prefs_sdl.cpp

// The line "name was" of the file becomes "name now"; no such line: added
static bool save_line(const char *name, const std::string &was, const std::string &now)
{
	FILE *f = fopen(PrefsFilePath(), "r");
	if (!f)
		return false;
	std::string text;
	char part[4096];
	size_t n;
	while ((n = fread(part, 1, sizeof(part), f)) > 0)
		text.append(part, n);
	const bool whole = !ferror(f);
	fclose(f);
	if (!whole)
		return false;

	const size_t len = strlen(name);
	size_t from = 0, to = 0;		// the value (the last such line counts, as when it is read)
	for (size_t at = 0; at < text.size(); ) {
		size_t end = text.find('\n', at);
		if (end == std::string::npos)
			end = text.size();
		if (end - at > len && !text.compare(at, len, name) && isspace((unsigned char)text[at + len])) {
			from = at + len, to = end;
			while (from < to && isspace((unsigned char)text[from])) from++;
			while (to > from && isspace((unsigned char)text[to - 1])) to--;
		}
		at = end + 1;
	}
	if (from == 0) {
		if (!text.empty() && text[text.size() - 1] != '\n')
			text += '\n';
		text += std::string(name) + " " + now + "\n";
	} else if (!text.compare(from, to - from, was))
		text.replace(from, to - from, now);
	else
		return false;
	whole_file = &text;
	SavePrefs();
	whole_file = NULL;
	return true;
}

static std::string start_screen;		// this session's "screen" line,
static int start_w, start_h;			// and the size it gave

void PrefsScreenStarted(const char *screen, int width, int height)
{
	start_screen = screen ? screen : "";
	while (!start_screen.empty() && isspace((unsigned char)start_screen[start_screen.size() - 1]))
		start_screen.erase(start_screen.size() - 1);
	start_w = width;
	start_h = height;
}

// At a normal Shut Down or Restart: the size the user has chosen in Mac OS
void PrefsScreenChosen(int width, int height)
{
	if (!PrefsFindBool("keepsize") || start_screen.empty() || width <= 0 || height <= 0
	 || (width == start_w && height == start_h))
		return;
	char now[64];
	snprintf(now, sizeof(now), "%s/%d/%d", start_screen.compare(0, 3, "dga") ? "win" : "dga", width, height);
	if (save_line("screen", start_screen, now))
		printf("Screen: the size chosen in Mac OS, %dx%d, is kept for the next start (setting keepsize)\n", width, height);
}
