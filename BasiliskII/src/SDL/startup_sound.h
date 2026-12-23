/*
 *  startup_sound.h - where the startup chime is (audio_sdl.cpp, audio_sdl3.cpp)
 *
 *  ShapeShiftShaver (C) 2026 alollini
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

#ifndef STARTUP_SOUND_H
#define STARTUP_SOUND_H

#include <stdio.h>
#include <stdlib.h>
#include <string>
#include "prefs.h"

// The WAV file played when the Mac starts, or "" for none. Settings (Basilisk
// II too since r75): "chime" (default on; off with "nosound" too) and
// "chimefile" (default startup.wav). A name that is not a full path is looked for in the current
// folder (macOS: the app's folder), then next to the ROM file, next to the
// program (Linux: ~/.local/share/ShapeShiftShaver, macOS: inside the app),
// and in the settings folder (Linux: ~/.config/ShapeShiftShaver).
// r76 (Alex): every download carries startup_default.wav (our own sound) next
// to the program. It is played only when the name is the standard one and no
// startup.wav of the user's is found: his file always wins, ours never
// overwrites it.
static std::string startup_sound_path(void)
{
	std::string name = "startup.wav";
	if (!PrefsFindBool("chime") || PrefsFindBool("nosound"))
		return "";
	const char *f = PrefsFindString("chimefile");
	if (f && *f)
		name = f;
	const bool full = name[0] == '/' || name[0] == '\\' || (name.size() > 1 && name[1] == ':');
	std::string dirs[4];
	int n = 0;
	dirs[n++] = "";
	if (!full) {
		const char *rom = PrefsFindString("rom");
		if (rom && *rom) {
			std::string r = rom;
			const size_t s = r.find_last_of("/\\");
			if (s != std::string::npos)
				dirs[n++] = r.substr(0, s + 1);
		}
#if SDL_VERSION_ATLEAST(3, 0, 0)
		const char *base = SDL_GetBasePath();	// SDL's own string
		if (base)
			dirs[n++] = base;
#else
		char *base = SDL_GetBasePath();
		if (base) {
			dirs[n++] = base;
			SDL_free(base);
		}
#endif
#if !defined(_WIN32) && !defined(__APPLE__)
		const char *x = getenv("XDG_CONFIG_HOME"), *h = getenv("HOME");
#ifdef SHEEPSHAVER
		const char *const app = "/ShapeShiftShaver/";
#else
		const char *const app = "/BasiliskII/";
#endif
		if (x && *x)
			dirs[n++] = std::string(x) + app;
		else if (h && *h)
#ifdef __HAIKU__
			dirs[n++] = std::string(h) + "/config/settings" + app;
#else
			dirs[n++] = std::string(h) + "/.config" + app;
#endif
#endif
	}
	std::string tried;
	for (int pass = 0; pass < 2; pass++) {
		if (pass) {
			if (name != "startup.wav")
				break;						// a file the user named: no other in its place
			name = "startup_default.wav";
		}
		for (int i = 0; i < n; i++) {
			const std::string p = dirs[i] + name;
			FILE *t = fopen(p.c_str(), "rb");
			if (t) {
				fclose(t);
				printf("Startup sound: %s\n", p.c_str());
				return p;
			}
			tried += "\n  " + p;
		}
	}
	printf("Startup sound not found, looked for:%s\n", tried.c_str());
	return "";
}

#endif
