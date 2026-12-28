/*
 *  super_wayland.h - the Super key when a Wayland desktop keeps it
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
 */

/*
 *  The desktop of Alex's Raspberry Pi 5 (labwc) opens its menu with Super, and
 *  the window in front never hears of that key: no Command in Mac OS (r86). But
 *  the desktop does tell it which modifiers are held, and SDL does not pass
 *  that on. It is read here, beside SDL, on a queue of our own. So Super with C
 *  is Command-C, and Super alone still opens the desktop's menu.
 *  libwayland-client is already there with SDL's driver: nothing is linked.
 */

#ifndef SUPER_WAYLAND_H
#define SUPER_WAYLAND_H

#include <dlfcn.h>
#include <unistd.h>
#undef SDL_VIDEO_DRIVER_X11					// (its headers are not wanted here)
#include <SDL_syswm.h>

namespace super_wl {

typedef void *proxy;
static proxy (*constructor)(proxy, uint32_t, const void *, ...);
static proxy (*constructor_v)(proxy, uint32_t, const void *, uint32_t, ...);
static int (*add_listener)(proxy, void (**)(void), void *);
static const void *seat_kind, *keyboard_kind;
static proxy keyboard;
static bool held;

// The events, in the protocol's order (wayland.xml)
static void keymap(void *, proxy, uint32_t, int32_t fd, uint32_t) { close(fd); }
static void enter(void *, proxy, uint32_t, void *, void *) {}
static void leave(void *, proxy, uint32_t, void *) { held = false; }
static void key(void *, proxy, uint32_t, uint32_t, uint32_t, uint32_t) {}
static void modifiers(void *, proxy, uint32_t, uint32_t down, uint32_t, uint32_t, uint32_t)
{
	held = down & 0x40;						// Mod4: Super, in every keymap
}
static void repeat(void *, proxy, int32_t, int32_t) {}
static void capabilities(void *, proxy seat, uint32_t has)
{
	typedef void (*fn)(void);
	static fn on[] = { (fn)keymap, (fn)enter, (fn)leave, (fn)key, (fn)modifiers, (fn)repeat };
	if ((has & 2) && !keyboard && (keyboard = constructor(seat, 1, keyboard_kind, NULL)))	// get_keyboard
		add_listener(keyboard, on, NULL);
}
static void seat_name(void *, proxy, const char *) {}
static void global(void *, proxy registry, uint32_t name, const char *interface, uint32_t)
{
	typedef void (*fn)(void);
	static fn on[] = { (fn)capabilities, (fn)seat_name };
	static bool found;
	if (found || strcmp(interface, "wl_seat"))
		return;
	found = true;
	if (proxy seat = constructor_v(registry, 0, seat_kind, 1, name, interface, 1, NULL))	// bind
		add_listener(seat, on, NULL);
}
static void global_gone(void *, proxy, uint32_t) {}

// Is Super held, for the window in front? False on any other desktop than Wayland's
static bool super_held(SDL_Window *window)
{
	static int (*dispatch)(void *, void *);
	static void *display, *queue;
	static bool tried;
	if (!tried && window) {
		tried = true;
		SDL_SysWMinfo info;
		SDL_VERSION(&info.version);
		void *lib;
		if (!SDL_GetWindowWMInfo(window, &info) || info.subsystem != SDL_SYSWM_WAYLAND ||
			!(lib = dlopen("libwayland-client.so.0", RTLD_LAZY | RTLD_NOLOAD)))
			return false;
		void *(*new_queue)(void *) = (void *(*)(void *))dlsym(lib, "wl_display_create_queue");
		proxy (*wrap)(void *) = (proxy (*)(void *))dlsym(lib, "wl_proxy_create_wrapper");
		void (*unwrap)(proxy) = (void (*)(proxy))dlsym(lib, "wl_proxy_wrapper_destroy");
		void (*put_in)(proxy, void *) = (void (*)(proxy, void *))dlsym(lib, "wl_proxy_set_queue");
		int (*roundtrip)(void *, void *) = (int (*)(void *, void *))dlsym(lib, "wl_display_roundtrip_queue");
		dispatch = (int (*)(void *, void *))dlsym(lib, "wl_display_dispatch_queue_pending");
		constructor = (proxy (*)(proxy, uint32_t, const void *, ...))dlsym(lib, "wl_proxy_marshal_constructor");
		constructor_v = (proxy (*)(proxy, uint32_t, const void *, uint32_t, ...))dlsym(lib, "wl_proxy_marshal_constructor_versioned");
		add_listener = (int (*)(proxy, void (**)(void), void *))dlsym(lib, "wl_proxy_add_listener");
		const void *registry_kind = dlsym(lib, "wl_registry_interface");
		seat_kind = dlsym(lib, "wl_seat_interface");
		keyboard_kind = dlsym(lib, "wl_keyboard_interface");
		if (!new_queue || !wrap || !unwrap || !put_in || !roundtrip || !dispatch || !constructor || !constructor_v || !add_listener ||
			!registry_kind || !seat_kind || !keyboard_kind)
			return false;
		display = info.info.wl.display;
		queue = new_queue(display);
		proxy mine = queue ? wrap(display) : NULL;
		if (!mine)
			return false;
		put_in(mine, queue);
		static void (*on[])(void) = { (void (*)(void))global, (void (*)(void))global_gone };
		proxy registry = constructor(mine, 1, registry_kind, NULL);		// get_registry
		unwrap(mine);
		if (registry && add_listener(registry, on, NULL) == 0) {
			roundtrip(display, queue);		// the seat, then what it has
			roundtrip(display, queue);
		}
	}
	if (!keyboard || dispatch(display, queue) < 0)
		return false;
	return held;
}

} // namespace

using super_wl::super_held;

#endif
