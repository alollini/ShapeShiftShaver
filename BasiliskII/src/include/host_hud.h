/*
 *  host_hud.h - the sign on the screen for the light and sound keys (r95)
 *
 *  A dark square with a sun, a keyboard or a loudspeaker and sixteen marks, as a
 *  Mac shows them (Alex, 1 Jan 2027; ORCHESTRE 012, 2): drawn by the host over the
 *  Mac's picture for 1.2 s, nothing of it in Mac OS. The drawing is ours, made of
 *  circles and lines by formula: no picture file. Needs SDL 2 only, so that
 *  Ptolemy-Ports can take the file as it is.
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

#endif
