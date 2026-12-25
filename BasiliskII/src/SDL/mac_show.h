/*
 *  mac_show.h - Gestalt 'SSSw', version 2 (r80): the windows of the Mac shown
 *  small, for UX fixer's Expose (its request of 25 Dec; manual 6). Part of
 *  video_sdl2.cpp, which includes it; emulator's thread only, as it.
 *
 *  Mac OS 9 forgets what is covered. So the tool has what can be seen of a
 *  window photographed (PHOTO: the rectangles given are read, the rest keeps
 *  the picture from before; IMAGE: a picture the tool has made), then says at
 *  each tick where each picture goes (MONTRE): the graphics card draws them
 *  over the Mac's screen, the first ones under a black veil, the others over
 *  it, the pointer on top. Nothing is written in the Mac's memory. FIN, the
 *  2 s watchdog or a change of screen ends the show; the pictures stay until
 *  OUBLIE or a change of screen, the oldest going first beyond SHOW_BYTES.
 */
static const int SHOW_KEPT = 160;						// pictures (UX fixer: 80 windows, their names, the desktop)
static const int SHOW_SHEETS = 64;						// shown at once
static const size_t SHOW_BYTES = (size_t)128 << 20;		// the pictures' pixels
static const int SHOW_LEVELS = 4;						// full size, half, quarter, eighth: small and still smooth
static const uint8 SHOW_GREY = 0x99;					// what was never seen

static struct show_photo {
	uint32 id;											// 0: free
	uint32 age;											// the higher, the younger
	SDL_Surface *lev[SHOW_LEVELS];						// the Mac's pixels; the smaller ones during a show only
	SDL_Texture *tex[SHOW_LEVELS];						// during a show only
} show_photos[SHOW_KEPT];
static struct { uint32 id; SDL_FRect to; } show_sheets[SHOW_SHEETS];
static bool show_on = false;
static int show_n = 0, show_under = 0, show_dark = 0;	// sheets; those under the veil; how black it is, 0 to 100
static uint32 show_age = 0;
static SDL_Texture *show_cursor = NULL;
uint32 prof_show_photos, prof_show_shows, prof_show_dropped, prof_show_most;	// profile
uint64 prof_show_draw_us, prof_show_draws;

// The picture has changed, or the show is over: only its full size stays
static void show_full_only(show_photo &p)
{
	for (int k = 0; k < SHOW_LEVELS; k++) {
		if (p.tex[k]) SDL_DestroyTexture(p.tex[k]);
		p.tex[k] = NULL;
		if (k && p.lev[k]) {
			SDL_FreeSurface(p.lev[k]);
			p.lev[k] = NULL;
		}
	}
}

static void show_forget(show_photo &p)
{
	show_full_only(p);
	if (p.lev[0]) SDL_FreeSurface(p.lev[0]);
	p.lev[0] = NULL;
	p.id = 0;
}

// The show is over: the Mac's screen alone again
static void show_end(bool redraw)
{
	if (!show_on)
		return;
	show_on = false;
	for (int i = 0; i < SHOW_KEPT; i++)
		show_full_only(show_photos[i]);
	if (show_cursor) SDL_DestroyTexture(show_cursor);
	show_cursor = NULL;
	const SDL_Rect one = { 0, 0, 1, 1 };				// (any update draws the whole window)
	if (redraw) ovl_dirty(one);
}

// The Mac's screen goes (another size or depth): so do its pictures
static void show_screen_gone(void)
{
	show_end(false);
	for (int i = 0; i < SHOW_KEPT; i++)
		show_forget(show_photos[i]);
}

static show_photo *show_find(uint32 id)
{
	for (int i = 0; i < SHOW_KEPT; i++)
		if (id && show_photos[i].id == id)
			return &show_photos[i];
	return NULL;
}

static SDL_Surface *show_surface(int w, int h)
{
	const SDL_PixelFormat *f = host_surface->format;
	return SDL_CreateRGBSurface(0, w, h, 32, f->Rmask, f->Gmask, f->Bmask, f->Amask);
}

// The picture halved k times (each point the mean of four), made when asked for
static SDL_Surface *show_level(show_photo &p, int k)
{
	if (k == 0 || p.lev[k])
		return p.lev[k];
	const SDL_Surface *from = show_level(p, k - 1);
	SDL_Surface *to = from && from->w > 1 && from->h > 1 ? show_surface(from->w / 2, from->h / 2) : NULL;
	if (!to)
		return NULL;
	const uint32 M = 0x00ff00ff, two = 0x00020002;
	for (int y = 0; y < to->h; y++) {
		const uint32 *a = (const uint32 *)((const uint8 *)from->pixels + 2 * y * from->pitch);
		const uint32 *b = (const uint32 *)((const uint8 *)a + from->pitch);
		uint32 *d = (uint32 *)((uint8 *)to->pixels + y * to->pitch);
		for (int x = 0; x < to->w; x++) {
			const uint32 a0 = a[2 * x], a1 = a[2 * x + 1], b0 = b[2 * x], b1 = b[2 * x + 1];
			const uint32 e = (a0 & M) + (a1 & M) + (b0 & M) + (b1 & M) + two;
			const uint32 o = ((a0 >> 8) & M) + ((a1 >> 8) & M) + ((b0 >> 8) & M) + ((b1 >> 8) & M) + two;
			d[x] = ((e >> 2) & M) | (((o >> 2) & M) << 8);
		}
	}
	return p.lev[k] = to;
}

// Picture id, w x h: the one there is if it has this size, else a new one,
// grey; the oldest ones make room for it
static show_photo *show_open(uint32 id, int w, int h)
{
	show_photo *p = show_find(id);
	if (p && p->lev[0]->w == w && p->lev[0]->h == h)
		show_full_only(*p);
	else {
		if (p) show_forget(*p);
		for (;;) {
			size_t all = (size_t)w * h * 4;
			show_photo *old = NULL;
			p = NULL;
			for (int i = 0; i < SHOW_KEPT; i++) {
				show_photo &q = show_photos[i];
				if (!q.id) {
					p = &q;
					continue;
				}
				all += (size_t)q.lev[0]->pitch * q.lev[0]->h;
				if (!old || q.age < old->age) old = &q;
			}
			if (!old || (p && all <= SHOW_BYTES))
				break;
			show_forget(*old);
			prof_show_dropped++;
		}
		p->lev[0] = show_surface(w, h);
		if (!p->lev[0])
			return NULL;
		memset(p->lev[0]->pixels, SHOW_GREY, (size_t)p->lev[0]->pitch * h);
	}
	p->id = id;
	p->age = ++show_age;
	prof_show_photos++;
	return p;
}

// The Mac's screen can be photographed: Millions of colours, as DEBUT
static bool show_possible(void)
{
	return guest_surface && host_surface && sdl_update_video_mutex && sdl_renderer
		&& host_surface == guest_surface && guest_surface->pixels == the_buffer
		&& guest_surface->format->BytesPerPixel == 4;
}

// A frame at a Mac address: the size of a picture
static bool show_frame(uint32 addr, SDL_Rect *f)
{
	return ovl_read_rects(1, addr, f) && f->w > 0 && f->h > 0 && f->w <= 8192 && f->h <= 8192;
}

// The part of the screen in this frame; n > 0: only these rectangles of it.
// What is outside of the screen is not read
static int32 show_photograph(uint32 id, uint32 frame, uint32 n, uint32 rects)
{
	if (!show_possible())
		return -2;
	SDL_Rect f, r[32], s;
	if (!id || !show_frame(frame, &f) || (n && !ovl_read_rects(n, rects, r)))
		return -3;
	if (n == 0)
		r[n++] = f;
	const SDL_Rect screen = { 0, 0, guest_surface->w, guest_surface->h };
	int mx, my;
	ovl_pointer(mx, my);
	const SDL_Rect c = { mx, my, 16, 16 };
	bool pointer = false;								// it is no part of the window
	for (uint32 i = 0; i < n; i++) {
		if (!SDL_IntersectRect(&r[i], &f, &s) || !SDL_IntersectRect(&s, &screen, &r[i]))
			r[i].w = r[i].h = 0;
		else if (ReadMacInt8(0x8cc) && SDL_HasIntersection(&c, &r[i]))
			pointer = true;
	}
	show_photo *p = show_open(id, f.w, f.h);
	if (!p)
		return -4;
	if (pointer) ovl_mac_pointer(false);
	for (uint32 i = 0; i < n; i++)
		for (int y = r[i].y; y < r[i].y + r[i].h; y++)
			memcpy((uint8 *)p->lev[0]->pixels + (y - f.y) * p->lev[0]->pitch + (r[i].x - f.x) * 4,
				   the_buffer + y * guest_surface->pitch + r[i].x * 4, r[i].w * 4);
	if (pointer) ovl_mac_pointer(true);
	return 0;
}

// A picture made by the tool in the Mac's memory, 32 bits a point (a GWorld:
// a window's name); its size is the frame's
static int32 show_image(uint32 id, uint32 addr, uint32 row, uint32 frame)
{
	if (!show_possible())
		return -2;
	SDL_Rect f;
	if (!id || !show_frame(frame, &f) || row < (uint32)f.w * 4 || row > 0x10000 || (addr & 3)
		|| addr < RAMBase || addr - RAMBase >= RAMSize
		|| (uint64)row * (f.h - 1) + f.w * 4 > RAMSize - (addr - RAMBase))
		return -3;
	show_photo *p = show_open(id, f.w, f.h);
	if (!p)
		return -4;
	for (int y = 0; y < f.h; y++)
		Mac2Host_memcpy((uint8 *)p->lev[0]->pixels + y * p->lev[0]->pitch, addr + y * row, f.w * 4);
	return 0;
}

// n sheets of 12 bytes: picture, then top, left, bottom, right (16 bits each);
// the first "under" ones go under the veil
static int32 show_show(uint32 n, uint32 addr, uint32 dark, uint32 under)
{
	if (!show_possible())
		return -2;
	if (n > (uint32)SHOW_SHEETS || under > n || (n && (addr < RAMBase || addr - RAMBase > RAMSize - 12 * SHOW_SHEETS)))
		return -3;
	for (uint32 i = 0; i < n; i++, addr += 12) {
		const int t = (int16)ReadMacInt16(addr + 4), l = (int16)ReadMacInt16(addr + 6);
		const int b = (int16)ReadMacInt16(addr + 8), r = (int16)ReadMacInt16(addr + 10);
		const SDL_FRect to = { (float)l, (float)t, (float)(r - l), (float)(b - t) };
		show_sheets[i].id = ReadMacInt32(addr);
		show_sheets[i].to = to;
	}
	show_n = (int)n;
	show_under = (int)under;
	show_dark = dark > 100 ? 100 : (int)dark;
	if ((uint32)show_n > prof_show_most) prof_show_most = show_n;
	if (!show_on) {
		ovl_remove(true);
		int mx, my;										// the pointer in its colours, as DEBUT takes it
		ovl_pointer(mx, my);
		const bool away = ReadMacInt8(0x8cc) == 0;
		if (away) ovl_mac_pointer(true);
		ovl_take_pointer();
		ovl_mac_pointer(false);
		ovl_check_pointer(mx, my);
		if (!away) ovl_mac_pointer(true);
		for (int i = show_under; i < show_n; i++)		// half sizes now, not in the middle of the movement
			if (show_photo *p = show_find(show_sheets[i].id))
				show_level(*p, 1);
		show_on = true;
		prof_show_shows++;
	}
	ovl.ending = false;
	ovl.seen_us = GetTicks_usec();
	const SDL_Rect one = { 0, 0, 1, 1 };
	ovl_dirty(one);
	return 0;
}

// The Mac's pixels as the screen's texture reads them (the surfaces' own
// masks say something else, and nothing here asks them)
static Uint32 show_format(Uint32 *alpha)
{
	Uint32 f = SDL_PIXELFORMAT_BGRA8888, r, g, b;
	int bpp;
	SDL_QueryTexture(sdl_texture, &f, NULL, NULL, NULL);
	if (alpha) SDL_PixelFormatEnumToMasks(f, &bpp, &r, &g, &b, alpha);
	return f;
}

// The picture for a place of w x h points of the window: never enlarged when
// there is better, and at most twice too large (what a card reduces smoothly)
static SDL_Texture *show_texture(show_photo &p, float w, float h)
{
	int k = 0;
	while (k + 1 < SHOW_LEVELS && (p.lev[0]->w >> (k + 1)) >= (w < 8 ? 8 : w) && (p.lev[0]->h >> (k + 1)) >= (h < 8 ? 8 : h))
		k++;
	while (k && !show_level(p, k))						// (no memory: the size before)
		k--;
	if (!p.tex[k]) {
		p.tex[k] = SDL_CreateTexture(sdl_renderer, show_format(NULL), SDL_TEXTUREACCESS_STATIC, p.lev[k]->w, p.lev[k]->h);
		if (p.tex[k]) {
			SDL_UpdateTexture(p.tex[k], NULL, p.lev[k]->pixels, p.lev[k]->pitch);
			SDL_SetTextureBlendMode(p.tex[k], SDL_BLENDMODE_NONE);
			SDL_SetTextureScaleMode(p.tex[k], SDL_ScaleModeLinear);
		}
	}
	return p.tex[k];
}

// Mac OS's pointer again over it all (it is in the Mac's screen, under them)
static void show_draw_pointer(void)
{
	if (ReadMacInt8(0x8cc) == 0)
		return;
	Uint32 A = 0;
	const Uint32 format = show_format(&A);
	if (!show_cursor) {
		show_cursor = SDL_CreateTexture(sdl_renderer, format, SDL_TEXTUREACCESS_STATIC, 16, 16);
		if (!show_cursor)
			return;
		SDL_SetTextureBlendMode(show_cursor, SDL_BLENDMODE_BLEND);
		SDL_SetTextureScaleMode(show_cursor, SDL_ScaleModeNearest);
	}
	const bool same = !memcmp(Mac2HostAddr(0x844), ovl.cursor, sizeof(ovl.cursor));
	Uint32 px[256];
	for (int j = 0; j < 16; j++) {
		const uint32 data = ReadMacInt16(0x844 + 2 * j), mask = ReadMacInt16(0x844 + 32 + 2 * j);
		for (int i = 0; i < 16; i++) {
			const bool d = (data >> (15 - i)) & 1, m = (mask >> (15 - i)) & 1;
			px[j * 16 + i] = !m && !d ? 0 : m && same && (ovl.cgot[j] & (0x8000 >> i)) ? ovl.cpix[j * 16 + i] | A
						   : d ? A : 0xffffffff;
		}
	}
	SDL_UpdateTexture(show_cursor, NULL, px, 16 * 4);
	int mx, my;
	ovl_pointer(mx, my);
	const SDL_FRect to = { (float)mx, (float)my, 16, 16 };
	SDL_RenderCopyF(sdl_renderer, show_cursor, NULL, &to);
}

// After the Mac's screen, before the window is shown (its coordinates: the
// renderer's logical size)
static void show_draw(void)
{
	const uint64 t0 = GetTicks_usec();
	float sx = 1, sy = 1;
	SDL_RenderGetScale(sdl_renderer, &sx, &sy);
	for (int i = 0; i <= show_n; i++) {
		if (i == show_under && show_dark) {
			SDL_SetRenderDrawBlendMode(sdl_renderer, SDL_BLENDMODE_BLEND);
			SDL_SetRenderDrawColor(sdl_renderer, 0, 0, 0, show_dark * 255 / 100);
			SDL_RenderFillRect(sdl_renderer, NULL);
			SDL_SetRenderDrawBlendMode(sdl_renderer, SDL_BLENDMODE_NONE);
		}
		if (i == show_n)
			break;
		const SDL_FRect &to = show_sheets[i].to;
		if (to.w <= 0 || to.h <= 0)
			continue;
		show_photo *p = show_find(show_sheets[i].id);
		SDL_Texture *t = p ? show_texture(*p, to.w * sx, to.h * sy) : NULL;
		if (!t || SDL_RenderCopyF(sdl_renderer, t, NULL, &to) != 0) {
			SDL_SetRenderDrawColor(sdl_renderer, SHOW_GREY, SHOW_GREY, SHOW_GREY, 255);
			SDL_RenderFillRectF(sdl_renderer, &to);
		}
	}
	show_draw_pointer();
	prof_show_draw_us += GetTicks_usec() - t0;
	prof_show_draws++;
}
