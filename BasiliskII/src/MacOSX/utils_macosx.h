/*
 *	utils_macosx.h - Mac OS X utility functions.
 *
 *  Copyright (C) 2011 Alexei Svitkine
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

#ifndef UTILS_MACOSX_H
#define UTILS_MACOSX_H

#ifdef USE_SDL
#if SDL_VERSION_ATLEAST(2,0,0)
void disable_SDL2_macosx_menu_bar_keyboard_shortcuts();
bool is_fullscreen_osx(SDL_Window * window);
#if !SDL_VERSION_ATLEAST(3,0,0)
int host_cursor_keep_hidden(SDL_Window *window);	// 0.1.50: no host arrow over the Mac's pointer
bool host_window_unseen(SDL_Window *window);		// r71: no point of the window is in view
int host_fullscreen_top(SDL_Window *window, char *note, size_t size);	// r78, r79: the mouse at the edges is ours
void host_fullscreen_leave(SDL_Window *window);		// r79: before it is left, as macOS wants it
bool host_press_unheard(SDL_Window *window, double *x, double *y);	// r79: a press macOS kept for itself
#ifndef SHEEPSHAVER
void host_settings_menu(void (*asked)(void));		// r78: Basilisk II's Settings... menu item
#endif
#endif
#endif
#endif

void set_menu_bar_visible_osx(bool visible);

void set_current_directory();
bool app_is_translocated();
const char *app_borrowed_folder();
void app_set_borrowed_folder(const char *dir);
bool host_modifiers_up();
int host_modifier_bits();

bool MetalIsAvailable();
void macos_no_app_nap();			// 0.1.58: keep running with the window hidden

#endif
