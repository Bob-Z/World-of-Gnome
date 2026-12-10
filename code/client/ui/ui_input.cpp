/*
 World of Gnome is a 2D multiplayer role playing game.
 Copyright (C) 2020 carabobz@gmail.com

 This program is free software; you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation; either version 3 of the License, or
 (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program; if not, write to the Free Software Foundation,
 Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301  USA
 */

#include "screen.h"
#include "ui_input.h"
#include "sdl.h"

/*****************************************************************************/
void register_wheel_cbs(const std::function<void()> & onUp,
		const std::function<void()> & onDown)
{
	sdl_free_mousecb(screen_sdl_context());
	sdl_add_mousecb(screen_sdl_context(), MOUSE_WHEEL_UP, onUp);
	sdl_add_mousecb(screen_sdl_context(), MOUSE_WHEEL_DOWN, onDown);
}

/*****************************************************************************/
void register_navigation_keys(const std::function<void()> & onQuit,
		const std::function<void()> & onNext,
		const std::function<void()> & onPrev,
		const std::function<void()> & onSelect)
{
	sdl_clean_key_cb(screen_sdl_context());
	sdl_add_down_key_cb(screen_sdl_context(), SDL_SCANCODE_ESCAPE, onQuit);
	sdl_add_down_key_cb(screen_sdl_context(), SDL_SCANCODE_RIGHT, onNext);
	sdl_add_down_key_cb(screen_sdl_context(), SDL_SCANCODE_LEFT, onPrev);
	if (onSelect != nullptr)
	{
		sdl_add_down_key_cb(screen_sdl_context(), SDL_SCANCODE_RETURN, onSelect);
	}
}
