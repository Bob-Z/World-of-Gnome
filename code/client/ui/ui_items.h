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

#ifndef WOG_UI_ITEMS_H_
#define WOG_UI_ITEMS_H_

#include "sdl.h"
#include <functional>
#include <string>

// Helpers for the common "create an SdlItem, append it to the display list,
// then configure it" boilerplate. The returned reference stays valid only
// until the next recompose (the list owns the item).
SdlItem & add_item(ItemArray & items);

SdlItem & add_text(ItemArray & items, TTF_Font * font, const std::string & text,
		int x, int y);

SdlItem & add_button(ItemArray & items, TTF_Font * font, const std::string & text,
		int x, int y, int width, int height, const std::function<void()> & callback);

#endif /* WOG_UI_ITEMS_H_ */
