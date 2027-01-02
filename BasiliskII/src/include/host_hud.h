/*
 *  host_hud.h - the sign on the screen for the light and sound keys (r95)
 *
 *  A sun, a keyboard or a loudspeaker and sixteen marks (Alex, 1 Jan 2027;
 *  ORCHESTRE 012, 2): drawn by the host over the Mac's picture for 1.2 s, nothing
 *  of it in Mac OS. The drawings are ours: no picture file. Two faces (r96, Alex, 2
 *  Jan): Platinum, for Mac OS 7 to 9, point by point, in the greys of his scheme
 *  "Alex grey"; with HUD_AQUA defined, r95's dark square with round corners, for
 *  Mac OS X. Needs SDL 2 only, so that Ptolemy-Ports can take the file as it is.
 *
 *  hud_look()   ten times a second: has a light changed? (Linux, /sys; the keys
 *               are the system's, who moves the lights: Fusion's touches-mac)
 *  hud_show()   a key was pressed
 *  hud_draw()   over the picture, before SDL_RenderPresent
 *  All three from the thread that draws. True: the picture must be drawn again.
 *
 *  (C) 2027 alollini (Espace Lollini), with Claude. GPL version 2 or later.
 */
#ifndef HOST_HUD_H
#define HOST_HUD_H

#include <math.h>
#ifdef __linux__
#include <dirent.h>
#include <string>
#endif

enum { HUD_SCREEN, HUD_KEYS, HUD_SOUND, HUD_KINDS };

static struct {
	int kind, marks;			// marks lit, 0 to 16; -1: sound off
	Uint32 until;				// SDL_GetTicks; 0: nothing shown
} hud;

static bool hud_show(int kind, int marks)
{
	hud.kind = kind;
	hud.marks = marks;
	hud.until = (SDL_GetTicks() + 1200) | 1;
	return true;
}

#ifdef __linux__
#ifndef HUD_SYS					// (the lab's own)
#define HUD_SYS "/sys/class/"
#endif
static struct { std::string dir; int now, most; } hud_light[2];

static int hud_number(const std::string &file)
{
	int v = -1;
	if (FILE *f = fopen(file.c_str(), "r")) {
		if (fscanf(f, "%d", &v) != 1)
			v = -1;
		fclose(f);
	}
	return v;
}

static int hud_marks(int i)		// at least one for a light that is not off
{
	const int n = hud_light[i].now;
	return n <= 0 ? 0 : SDL_max(1, (n * 16 + hud_light[i].most / 2) / hud_light[i].most);
}

static bool hud_light_key(int i)	// its key pressed: shown even at the end of its course
{
	return hud_light[i].most > 0 && hud_show(i, hud_marks(i));
}
#endif

static bool hud_look(bool in_front)
{
	bool again = false;
#ifdef __linux__
	static bool first = true;
	for (int i = HUD_SCREEN; i <= HUD_KEYS; i++) {
		if (first) {				// which lights has this computer?
			const std::string top = std::string(HUD_SYS) + (i ? "leds/" : "backlight/");
			if (DIR *d = opendir(top.c_str())) {
				while (const dirent *e = readdir(d))
					if (e->d_name[0] != '.' && hud_light[i].most <= 0 && (!i || strstr(e->d_name, "kbd_backlight"))) {
						hud_light[i].dir = top + e->d_name + "/";
						hud_light[i].most = hud_number(hud_light[i].dir + "max_brightness");
					}
				closedir(d);
			}
		}
		if (hud_light[i].most <= 0)
			continue;
		const int v = hud_number(hud_light[i].dir + "brightness");
		if (v >= 0 && v != hud_light[i].now) {
			hud_light[i].now = v;
			if (!first && in_front)
				again = hud_show(i, hud_marks(i));
		}
	}
	first = false;
#endif
	if (hud.until && (Sint32)(SDL_GetTicks() - hud.until) >= 0) {
		hud.until = 0;
		again = true;
	}
	return again;
}

#ifdef HUD_AQUA
// How far is (x, y) from a shape's edge, outside more than 0: a smooth edge follows
static float hud_box(float x, float y, float w, float h, float r)	// centred on 0, round corners
{
	const float a = fabsf(x) - w + r, b = fabsf(y) - h + r;
	return hypotf(a > 0 ? a : 0, b > 0 ? b : 0) + (a > b ? (a < 0 ? a : 0) : (b < 0 ? b : 0)) - r;
}
static float hud_line(float x, float y, float x0, float y0, float x1, float y1, float r)
{
	const float dx = x1 - x0, dy = y1 - y0;
	float t = ((x - x0) * dx + (y - y0) * dy) / (dx * dx + dy * dy);
	t = t < 0 ? 0 : t > 1 ? 1 : t;
	return hypotf(x - x0 - t * dx, y - y0 - t * dy) - r;
}

static float hud_icon(float x, float y)		// the square is -1 to 1, the icon centred
{
	float d = 9;
	#define HUD_ADD(e) do { const float n = (e); if (n < d) d = n; } while (0)
	if (hud.kind == HUD_SCREEN) {
		d = hypotf(x, y) - 0.2f;
		for (int i = 0; i < 8; i++) {
			const float c = cosf(i * 0.785398f), s = sinf(i * 0.785398f);
			HUD_ADD(hud_line(x, y, 0.33f * c, 0.33f * s, 0.46f * c, 0.46f * s, 0.045f));
		}
	} else if (hud.kind == HUD_KEYS) {
		d = fabsf(hud_box(x, y - 0.2f, 0.56f, 0.24f, 0.07f)) - 0.025f;		// the keyboard, its keys
		for (int k = -4; k <= 4; k++)
			for (int l = 0; l < 2; l++)
				HUD_ADD(hud_box(x - 0.11f * k, y - 0.09f - 0.11f * l, 0.032f, 0.032f, 0.01f));
		HUD_ADD(hud_box(x, y - 0.32f, 0.26f, 0.03f, 0.01f));
		for (int i = -1; i <= 1; i++)					// its light
			HUD_ADD(hud_line(x, y, 0.2f * i, -0.18f, 0.32f * i, -0.38f + 0.05f * abs(i), 0.035f));
	} else {
		const float half = x < -0.28f ? 0.13f : 0.13f + (x + 0.28f) * 1.0f;	// the loudspeaker
		const float side = hud_box(x + 0.25f, 0, 0.25f, 1, 0);
		d = SDL_max(side, (fabsf(y) - half) * (x < -0.28f ? 1 : 0.7f));
		if (hud.marks < 0) {
			HUD_ADD(hud_line(x, y, 0.16f, -0.14f, 0.44f, 0.14f, 0.04f));
			HUD_ADD(hud_line(x, y, 0.16f, 0.14f, 0.44f, -0.14f, 0.04f));
		} else for (int i = 0; i < 3; i++) {				// its waves
			if (hud.marks > i * 5 && x > 0.02f && fabsf(y) < (x + 0.1f) * 0.9f)
				HUD_ADD(fabsf(hypotf(x + 0.1f, y) - 0.26f - 0.15f * i) - 0.035f);
		}
	}
	#undef HUD_ADD
	return d;
}

static void hud_draw(SDL_Renderer *to, int w, int h)	// w, h: the picture, in the renderer's units
{
	if (!hud.until)
		return;
	float sx = 1, sy = 1;
	SDL_RenderGetScale(to, &sx, &sy);		// sharp at the screen's own points
	int side = (int)(h * sy / 4.5f);
	side = side < 110 ? 110 : side > 260 ? 260 : side;
	SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, side, side, 32, SDL_PIXELFORMAT_ARGB8888);
	if (!s)
		return;
	const float one = 2.0f / side;
	for (int j = 0; j < side; j++) {
		Uint32 *p = (Uint32 *)((Uint8 *)s->pixels + j * s->pitch);
		for (int i = 0; i < side; i++) {
			const float x = (i + 0.5f) * one - 1, y = (j + 0.5f) * one - 1;
			#define HUD_IN(d) SDL_max(0.0f, SDL_min(1.0f, 0.5f - (d) / one))
			float dark = HUD_IN(hud_box(x, y, 1, 1, 0.16f)) * 0.55f;
			float white = y < 0.55f ? HUD_IN(hud_icon(x, y + 0.15f)) * 0.95f : 0;
			if (y > 0.6f && fabsf(x) < 0.84f) {			// the sixteen marks
				const float m = (x + 0.8f) * 10;
				const int n = (int)floorf(m);
				if (n >= 0 && n < 16)
					white = HUD_IN(hud_box((m - n - 0.5f) / 10, y - 0.72f, 0.038f, 0.05f, 0)) * (n < hud.marks ? 0.95f : 0.18f);
			}
			#undef HUD_IN
			const float a = white + dark * (1 - white);
			const Uint32 g = a > 0 ? (Uint32)(255 * white / a + 0.5f) : 0;
			p[i] = (Uint32)(a * 255 + 0.5f) << 24 | g << 16 | g << 8 | g;
		}
	}
	if (SDL_Texture *t = SDL_CreateTextureFromSurface(to, s)) {
		SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
		const SDL_Rect r = { (int)((w - side / sx) / 2), (int)(h * 0.9f - side / sy), (int)(side / sx + 0.5f), (int)(side / sy + 0.5f) };
		SDL_RenderCopy(to, t, NULL, &r);
		SDL_DestroyTexture(t);
	}
	SDL_FreeSurface(s);
}
#else

enum { HUD_W = 236, HUD_H = 58 };
static const Uint32 hud_picture[6][32] = {	// 32 x 32 points, the left one is the highest bit
	{	// a sun
		0x00000000, 0x00000000, 0x00018000, 0x00018000, 0x00018000, 0x00018000, 0x02018040, 0x030000c0,
		0x01800180, 0x00c00300, 0x0047e200, 0x000e7000, 0x00181800, 0x00300c00, 0x00300c00, 0x3e20047c,
		0x3e20047c, 0x00300c00, 0x00300c00, 0x00181800, 0x000e7000, 0x0047e200, 0x00c00300, 0x01800180,
		0x030000c0, 0x02018040, 0x00018000, 0x00018000, 0x00018000, 0x00018000, 0x00000000, 0x00000000,
	},
	{	// a keyboard and its light
		0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00018000, 0x01818180, 0x00c18300,
		0x00618600, 0x00318c00, 0x00199800, 0x00018000, 0x00000000, 0x00000000, 0x00000000, 0x3ffffffc,
		0x40000002, 0x5b6db6da, 0x5b6db6da, 0x40000002, 0x4db6db62, 0x4db6db62, 0x40000002, 0x5b6db6da,
		0x5b6db6da, 0x40000002, 0x407ffe02, 0x40000002, 0x3ffffffc, 0x00000000, 0x00000000, 0x00000000,
	},
	{	// a loudspeaker
		0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00020000, 0x00060000, 0x000e0000,
		0x001a0000, 0x00320000, 0x00620000, 0x00c20000, 0x3f820000, 0x20020000, 0x20020000, 0x20020000,
		0x20020000, 0x20020000, 0x20020000, 0x3f820000, 0x00c20000, 0x00620000, 0x00320000, 0x001a0000,
		0x000e0000, 0x00060000, 0x00020000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
	},
	{	// its two first waves (the first: up to column 20)
		0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
		0x00000400, 0x00000600, 0x00000700, 0x00003300, 0x00003380, 0x00003980, 0x00001980, 0x00001980,
		0x00001980, 0x00001980, 0x00003980, 0x00003380, 0x00003300, 0x00000700, 0x00000600, 0x00000400,
		0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
	},
	{	// the third
		0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x000000c0, 0x000000e0,
		0x00000060, 0x00000070, 0x00000030, 0x00000030, 0x00000038, 0x00000018, 0x00000018, 0x00000018,
		0x00000018, 0x00000018, 0x00000018, 0x00000038, 0x00000030, 0x00000030, 0x00000070, 0x00000060,
		0x000000e0, 0x000000c0, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
	},
	{	// no sound
		0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
		0x00000000, 0x00000000, 0x00000000, 0x00001818, 0x00000c30, 0x00000660, 0x000003c0, 0x00000180,
		0x000003c0, 0x00000660, 0x00000c30, 0x00001818, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
		0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
	},
};

static void hud_draw(SDL_Renderer *to, int w, int h)	// w, h: the picture, in the renderer's units
{
	if (!hud.until)
		return;
	SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, HUD_W, HUD_H, 32, SDL_PIXELFORMAT_ARGB8888);
	if (!s)
		return;
	#define HUD_BOX(x, y, w, h, grey) do { const SDL_Rect r = { x, y, w, h }; SDL_FillRect(s, &r, 0xff000000 | (grey) * 0x10101); } while (0)
	HUD_BOX(1, 1, HUD_W - 1, HUD_H - 1, 0x77);			// the shadow, the frame, the relief
	HUD_BOX(0, 0, HUD_W - 1, HUD_H - 1, 0);
	HUD_BOX(1, 1, HUD_W - 3, HUD_H - 3, 0xaa);
	HUD_BOX(1, 1, HUD_W - 4, HUD_H - 4, 0xff);
	HUD_BOX(2, 2, HUD_W - 5, HUD_H - 5, 0xdd);
	const SDL_Rect corner[2] = { { HUD_W - 1, 0, 1, 1 }, { 0, HUD_H - 1, 1, 1 } };
	SDL_FillRects(s, corner, 2, 0);

	for (int white = 1; white >= 0; white--)			// the icon, engraved: its white edge first
		for (int y = 0; y < 32; y++) {
			Uint32 bits = hud_picture[hud.kind][y];
			if (hud.kind == HUD_SOUND)
				bits |= hud.marks < 0 ? hud_picture[5][y] :
					(hud_picture[3][y] & (hud.marks > 5 ? ~0u : hud.marks > 0 ? 0xfffff800u : 0)) | (hud.marks > 10 ? hud_picture[4][y] : 0);
			for (int x = 0; x < 32; x++)
				if (bits >> (31 - x) & 1)
					HUD_BOX(13 + x + white, 12 + y + white, 1, 1, white ? 0xff : 0);
		}

	// Mac OS's progress bar: sunk, sixteen marks; a lit one is round, light near its top
	const int x0 = 58, y0 = 21, bar = 16 * 10;
	HUD_BOX(x0 - 2, y0 - 2, bar + 3, 15, 0xaa);
	HUD_BOX(x0 - 1, y0 - 1, bar + 3, 15, 0xff);
	HUD_BOX(x0 - 1, y0 - 1, bar + 2, 14, 0);
	static const Uint8 lit[12] = { 0x77, 0x77, 0xaa, 0xcc, 0xee, 0xee, 0xcc, 0xaa, 0x77, 0x55, 0x55, 0x33 };
	for (int i = 0; i < 16; i++)
		for (int y = 0; y < 12; y++)
			HUD_BOX(x0 + i * 10 + (i > 0), y0 + y, i ? 9 : 10, 1, i < hud.marks ? lit[y] : 0xbb);
	#undef HUD_BOX
	if (SDL_Texture *t = SDL_CreateTextureFromSurface(to, s)) {
		SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
		const SDL_Rect r = { (w - HUD_W) / 2, h - h / 10 - HUD_H, HUD_W, HUD_H };	// one point here, one point of the Mac
		SDL_RenderCopy(to, t, NULL, &r);
		SDL_DestroyTexture(t);
	}
	SDL_FreeSurface(s);
}
#endif

#endif
