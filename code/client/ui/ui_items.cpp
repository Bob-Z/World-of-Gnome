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

#include "ui_items.h"
#include <memory>

/*****************************************************************************/
SdlItem & add_item(ItemArray & items)
{
	auto owner = std::make_unique<SdlItem>();
	SdlItem * item = owner.get();
	items.push_back(std::move(owner));
	return *item;
}

/*****************************************************************************/
SdlItem & add_text(ItemArray & items, TTF_Font * font, const std::string & text,
		int x, int y)
{
	SdlItem & item = add_item(items);
	item.setOverlay(true);
	item.setFont(font);
	item.setText(text);
	item.setPos(x, y);
	return item;
}

/*****************************************************************************/
SdlItem & add_button(ItemArray & items, TTF_Font * font, const std::string & text,
		int x, int y, int width, int height, const std::function<void()> & callback)
{
	SdlItem & item = add_item(items);
	item.setOverlay(true);
	item.setFont(font);
	item.setText(text);
	// Keep this distinct from other background colors: sdl_item's color
	// textures render incorrectly when several items share the same value.
	item.setBackGroudColor(0x80404040U);
	item.setPos(x, y);
	item.setShape(width, height);
	item.setClickLeftCb(callback);
	return item;
}
