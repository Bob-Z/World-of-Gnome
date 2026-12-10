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

#include "CharacterMarquee.h"
#include "entry.h"
#include "imageDB.h"
#include "log.h"
#include "SdlItemCore.h"
#include "syntax.h"
#include "ui_items.h"

/*****************************************************************************/
CharacterMarquee::CharacterMarquee() :
		m_id(), m_name(), m_type(), m_anim(), m_item(nullptr), m_width(0), m_height(), m_x(NO_COORD), m_y(NO_COORD)
{
}

/*****************************************************************************/
CharacterMarquee::~CharacterMarquee()
{
}

/*****************************************************************************/
const std::vector<std::shared_ptr<SiAnim>>& CharacterMarquee::getAnim() const
{
	return m_anim;
}

/*****************************************************************************/
void CharacterMarquee::setAnim(const std::vector<std::shared_ptr<SiAnim>>& anim)
{
	m_anim = anim;
}

/*****************************************************************************/
const std::string& CharacterMarquee::getId() const
{
	return m_id;
}

/*****************************************************************************/
void CharacterMarquee::setId(const std::string& id)
{
	m_id = id;
}

/*****************************************************************************/
SdlItem* CharacterMarquee::getItem() const
{
	return m_item;
}

/*****************************************************************************/
void CharacterMarquee::setItem(SdlItem* item)
{
	m_item = item;
}

/*****************************************************************************/
const std::string& CharacterMarquee::getName() const
{
	return m_name;
}

/*****************************************************************************/
void CharacterMarquee::setName(const std::string& name)
{
	m_name = name;
}

/*****************************************************************************/
const std::string& CharacterMarquee::getType() const
{
	return m_type;
}

/*****************************************************************************/
void CharacterMarquee::setType(const std::string& type)
{
	m_type = type;
}

/****************************************************************************/
int CharacterMarquee::getWidth() const
{
	return m_width;
}

/*****************************************************************************/
void CharacterMarquee::setWidth(int width)
{
	m_width = width;
}

/*****************************************************************************/
int CharacterMarquee::getHeight() const
{
	return m_height;
}

/*****************************************************************************/
void CharacterMarquee::setHeight(int height)
{
	m_height = height;
}

/*****************************************************************************/
int CharacterMarquee::getX() const
{
	return m_x;
}

/*****************************************************************************/
void CharacterMarquee::setX(int x)
{
	m_x = x;
}

/*****************************************************************************/
int CharacterMarquee::getY() const
{
	return m_y;
}

/*****************************************************************************/
void CharacterMarquee::setY(int y)
{
	m_y = y;
}

/*****************************************************************************/
namespace
{
void marquee_update_bounds(CharacterMarquee & marquee, int x, int y)
{
	if (x < marquee.getX())
	{
		marquee.setX(x);
	}
	if (y < marquee.getY())
	{
		marquee.setY(y);
	}
}
}

/*****************************************************************************/
void marquee_load_anim(Context * ctx, CharacterMarquee & marquee,
		const std::string & table, TTF_Font * nameFont, TTF_Font * typeFont)
{
	// Bounds are recomputed from scratch on every compose (marquee_add_items()
	// only ever shrinks them via min). Without this reset, coordinates from an
	// earlier compose - e.g. when images were still 1x1 placeholders - linger
	// and center_item() can never reach a marquee whose real position moved.
	marquee.setX(CharacterMarquee::NO_COORD);
	marquee.setY(CharacterMarquee::NO_COORD);

	std::vector<std::string> nameArray;
	std::string marqueeName;
	if (entry_read_string(table, marquee.getId(), marqueeName, { CHARACTER_KEY_MARQUEE }) == true)
	{
		nameArray.push_back(marqueeName);
	}
	else
	{
		std::vector<std::string> marqueeList;
		if (entry_read_list(table, marquee.getId(), marqueeList, { CHARACTER_KEY_MARQUEE }) == false)
		{
			LOG_DESIGN(marquee.getId() + " has no marquee");
			return;
		}

		nameArray = marqueeList;
	}

	marquee.setAnim(imageDB_get_anim_array(ctx, nameArray));
	if (marquee.getAnim().empty() == true)
	{
		LOG_DESIGN(marquee.getId() + " has no marquee");
		return;
	}

	marquee.setWidth(marquee.getAnim()[0]->getWidth());
	marquee.setHeight(marquee.getAnim()[0]->getHeight());

	int w = 0;
	int h = 0;
	if ((nameFont != nullptr) && (marquee.getName().empty() == false))
	{
		const SdlSize _sdlStringSize_1 = sdl_get_string_size(nameFont, marquee.getName());
		w = _sdlStringSize_1.w;
		h = _sdlStringSize_1.h;
		if (w > marquee.getWidth())
		{
			marquee.setWidth(w);
		}
		marquee.setHeight(marquee.getHeight() + h);
	}

	if ((typeFont != nullptr) && (marquee.getType().empty() == false))
	{
		const SdlSize _sdlStringSize_2 = sdl_get_string_size(typeFont, marquee.getType());
		w = _sdlStringSize_2.w;
		h = _sdlStringSize_2.h;
		if (w > marquee.getWidth())
		{
			marquee.setWidth(w);
		}
		marquee.setHeight(marquee.getHeight() + h);
	}
}

/*****************************************************************************/
void marquee_add_items(ItemArray & items, CharacterMarquee & marquee,
		int midX, int maxHeight, TTF_Font * nameFont, TTF_Font * typeFont,
		const std::function<void()> & onClick)
{
	if (marquee.getAnim().empty() == true)
	{
		return;
	}

	// Character picture.
	SdlItem & animItem = add_item(items);
	marquee.setItem(&animItem);

	int x = midX - (marquee.getAnim()[0]->getWidth() / 2);
	int y = maxHeight / 2 - (marquee.getAnim()[0]->getHeight() / 2);

	marquee_update_bounds(marquee, x, y);
	marquee.setHeight(maxHeight);

	animItem.setPos(x, y);
	animItem.setAnim(marquee.getAnim());
	if (onClick != nullptr)
	{
		animItem.setClickLeftCb(onClick);
	}

	// Character name, centered above the picture.
	if ((nameFont != nullptr) && (marquee.getName().empty() == false))
	{
		int w = 0;
		int h = 0;
		const SdlSize _sdlStringSize_3 = sdl_get_string_size(nameFont, marquee.getName());
		w = _sdlStringSize_3.w;
		h = _sdlStringSize_3.h;

		x = midX - (w / 2);
		y = -h;

		marquee_update_bounds(marquee, x, y);
		marquee.setHeight(marquee.getHeight() + h);

		SdlItem & nameItem = add_item(items);
		nameItem.setText(marquee.getName());
		nameItem.setFont(nameFont);
		nameItem.setPos(x, y);
		nameItem.setShape(w, h);
	}

	// Character type, centered below the picture.
	if (typeFont != nullptr)
	{
		int w = 0;
		int h = 0;
		const SdlSize _sdlStringSize_4 = sdl_get_string_size(typeFont, marquee.getType());
		w = _sdlStringSize_4.w;
		h = _sdlStringSize_4.h;

		x = midX - (w / 2);
		y = maxHeight;

		marquee_update_bounds(marquee, x, y);
		marquee.setHeight(marquee.getHeight() + h);

		SdlItem & typeItem = add_item(items);
		typeItem.setText(marquee.getType());
		typeItem.setFont(typeFont);
		typeItem.setPos(x, y);
		typeItem.setShape(w, h);
	}
}
