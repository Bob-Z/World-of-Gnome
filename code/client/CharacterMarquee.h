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

#ifndef CLIENT_CHARACTERMARQUEE_H_
#define CLIENT_CHARACTERMARQUEE_H_

#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include <SDL2/SDL_ttf.h>

class Context;
class SiAnim;
class SdlItem;

class CharacterMarquee
{
public:
	static constexpr int NO_COORD = std::numeric_limits<int>::max();

	CharacterMarquee();
	virtual ~CharacterMarquee();

	const std::vector<std::shared_ptr<SiAnim>>& getAnim() const;
	void setAnim(const std::vector<std::shared_ptr<SiAnim>>& anim);

	const std::string& getId() const;
	void setId(const std::string& id);

	SdlItem* getItem() const;
	void setItem(SdlItem* item);

	const std::string& getName() const;
	void setName(const std::string& name);

	const std::string& getType() const;
	void setType(const std::string& type);

	int getWidth() const;
	void setWidth(int width);

	int getHeight() const;
	void setHeight(int height);

	int getX() const;
	void setX(int x);

	int getY() const;
	void setY(int y);

private:
	std::string m_id;
	std::string m_name;
	std::string m_type;
	std::vector<std::shared_ptr<SiAnim>> m_anim;
	SdlItem * m_item;
	int m_width;
	int m_height;
	int m_x;
	int m_y;
};

// Shared character-marquee pipeline used by the select and create screens.
// marquee_load_anim() reads CHARACTER_KEY_MARQUEE (string or list) from the
// given table, loads the animation(s), and derives the marquee size from the
// first animation plus the name/type text sizes.
void marquee_load_anim(Context * ctx, CharacterMarquee & marquee,
		const std::string & table, TTF_Font * nameFont, TTF_Font * typeFont);

// Creates the animation item and the name/type text items for one marquee.
// midX is the horizontal center of this marquee; maxHeight is shared by all
// marquees on the screen. onClick is installed as the animation's left-click
// callback (screens may add further callbacks through marquee.getItem()).
void marquee_add_items(std::vector<std::unique_ptr<SdlItem>> & items,
		CharacterMarquee & marquee, int midX, int maxHeight,
		TTF_Font * nameFont, TTF_Font * typeFont,
		const std::function<void()> & onClick);

#endif /* CLIENT_CHARACTERMARQUEE_H_ */
