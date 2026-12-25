/*
 *  roomcheck.cpp - the two sizes the program finds by itself (screen_room.h,
 *  r80), on screens the lab does not have: Retina, 4K, a Dock at the right
 *
 *    g++ -I../../../BasiliskII/src/include $(sdl2-config --cflags) roomcheck.cpp -o roomcheck -lSDL2 && ./roomcheck
 *
 *  With an argument: asks this computer, as the program does.
 */
#include <stdio.h>
#include "screen_room.h"

static const struct {
	const char *what;
	ScreenRoom r;			// screen, usable part, frame, pixels to a unit
	float scale;			// setting mag_rate
	int room_w, room_h, full_w, full_h;	// what is right
} t[] = {
	{ "1920x1080, Windows 11, taskbar at the bottom",	{ 1920, 1080, 1920, 1032, 6, 29, 1 }, 1, 1912, 1003, 1920, 1080 },
	{ "1920x1080, taskbar at the left",					{ 1920, 1080, 1858, 1080, 6, 29, 1 }, 1, 1848, 1051, 1920, 1080 },
	{ "1920x1080, macOS, Dock at the right",			{ 1920, 1080, 1848, 1050, 0, 28, 1 }, 1, 1848, 1022, 1920, 1080 },
	{ "1366x768, Trinity's panel",						{ 1366, 768, 1366, 738, 8, 24, 1 }, 1, 1352, 714, 1360, 768 },
	{ "4K without enlargement (Linux)",					{ 3840, 2160, 3840, 2114, 2, 30, 1 }, 1, 3832, 2084, 1920, 1080 },
	{ "the same, window scale 2",						{ 3840, 2160, 3840, 2114, 2, 30, 1 }, 2, 1912, 1042, 1920, 1080 },
	{ "4K Mac shown as 1920x1080 (Retina)",				{ 1920, 1080, 1920, 980, 0, 28, 2 }, 1, 1920, 952, 1920, 1080 },
	{ "4K Mac shown as 2560x1440",						{ 2560, 1440, 2560, 1340, 0, 28, 2 }, 1, 2560, 1312, 2560, 1440 },
	{ "MacBook Pro 14",									{ 1512, 982, 1512, 875, 0, 32, 2 }, 1, 1512, 843, 1512, 982 },
	{ "4K, Windows at 150 %",							{ 2560, 1440, 2560, 1392, 6, 29, 1.5f }, 1, 2552, 1363, 2560, 1440 },
	{ "1920x1080, Windows at 125 %",					{ 1536, 864, 1536, 816, 6, 29, 1.25f }, 1, 1528, 787, 1536, 864 },
	{ "2560x1600: 1600 lines are not more than 1600",	{ 2560, 1600, 2560, 1570, 8, 24, 1 }, 1, 2552, 1546, 2560, 1600 },
	{ "5120x2160",										{ 5120, 2160, 5120, 2112, 6, 29, 1 }, 1, 5112, 2083, 2560, 1080 },
	{ "1366x768, window scale 4: too much",				{ 1366, 768, 1366, 738, 8, 24, 1 }, 4, 512, 342, 1360, 768 },
};

int main(int argc, char **)
{
	int bad = 0;
	for (size_t i = 0; i < sizeof(t) / sizeof(t[0]); i++) {
		int w, h, fw, fh;
		screen_room_size(t[i].r, t[i].scale, w, h);
		screen_full_size(t[i].r, fw, fh);
		const bool ok = w == t[i].room_w && h == t[i].room_h && fw == t[i].full_w && fh == t[i].full_h;
		bad += !ok;
		printf("%s  %-48s room %dx%d, full screen %dx%d\n", ok ? "ok   " : "WRONG", t[i].what, w, h, fw, fh);
	}
	printf("%d wrong\n", bad);
	if (argc > 1 && SDL_Init(SDL_INIT_VIDEO) == 0) {
		ScreenRoom r;
		int w, h, fw, fh;
		if (screen_room_ask(NULL, r)) {
			screen_room_size(r, 1, w, h);
			screen_full_size(r, fw, fh);
			printf("here: screen %dx%d, usable %dx%d, frame %dx%d, %.2f pixels to a unit: room %dx%d, full screen %dx%d\n",
			       r.sw, r.sh, r.uw, r.uh, r.fw, r.fh, r.k, w, h, fw, fh);
		}
		SDL_Quit();
	}
	return bad != 0;
}
