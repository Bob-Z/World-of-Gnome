/*
 World of Gnome is a 2D multiplayer role playing game.
 Copyright (C) 2017-2020 carabobz@gmail.com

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

#include "Camera.h"
#include <algorithm>
#include <memory>
#include "CharacterMarquee.h"
#include "entry.h"
#include "file.h"
#include "font.h"
#include "global.h"
#include "item.h"
#include "LockGuard.h"
#include "log.h"
#include "mutex.h"
#include "network_client.h"
#include "screen.h"
#include "SdlItemCore.h"
#include "sfx.h"
#include "syntax.h"
#include "ui_input.h"
#include "ui_items.h"
#include "util.h"

static const constexpr int BORDER = 20;
static constexpr unsigned long BACKGROUND_COLOR = 0xFFFFFF40U;
static bool isMusicPlaying = false;
static std::vector<CharacterMarquee> characterMarqueeArray;
static int currentCharacter = -1;
static int selectedCharacter = -1;
static std::string sfxFileName;
static std::string textBuffer;
Lock characterMarqueeArrayLock;

/*****************************************************************************/
static void cb_quit()
{
	textBuffer.clear();

	sfx_stop(MUSIC_CHANNEL);
	isMusicPlaying = false;

	screen_set_screen(Screen::SELECT);
}

/*****************************************************************************/
static void cb_show_item(SdlItem & item)
{
	Camera * camera = screen_get_camera();
	camera->setX(item.getRect().x + item.getRect().w / 2);
	camera->setY(item.getRect().y + item.getRect().h / 2);

	selectedCharacter = currentCharacter;
}

/*****************************************************************************/
static void cb_over(int characterIndex)
{
	currentCharacter = characterIndex;
}

/*****************************************************************************/
static void cb_next_character()
{
	if (currentCharacter != -1)
	{
		LockGuard guard(characterMarqueeArrayLock);

		currentCharacter++;
		if (currentCharacter >= static_cast<int>(characterMarqueeArray.size()))
		{
			currentCharacter = characterMarqueeArray.size() - 1;
		}

		cb_show_item(*(characterMarqueeArray[currentCharacter].getItem()));
	}
}

/*****************************************************************************/
static void cb_previous_character()
{
	if (currentCharacter != -1)
	{
		currentCharacter--;
		if (currentCharacter < 0)
		{
			currentCharacter = 0;
		}

		LockGuard guard(characterMarqueeArrayLock);
		cb_show_item(*(characterMarqueeArray[currentCharacter].getItem()));
	}
}

/*****************************************************************************/
static void cb_wheel_up()
{
	cb_previous_character();
}

/*****************************************************************************/
static void cb_wheel_down()
{
	cb_next_character();
}

/*****************************************************************************/
static void cb_keyboard_text(const std::string & text)
{
	if (text.size() == 0)
	{
		ERR_USER("Cannot create character with no name");
		return;
	}

	if (selectedCharacter == -1)
	{
		ERR_USER("Character not selected");
		return;
	}

	LockGuard guard(characterMarqueeArrayLock);
	network_request_character_creation(*(context_get_player()->getConnection()), characterMarqueeArray[selectedCharacter].getId(), text);

	if (sfxFileName.size() != 0)
	{
		sfx_stop(MUSIC_CHANNEL);
		isMusicPlaying = false;
	}

	screen_set_screen(Screen::SELECT);

	textBuffer.clear();
}

/*****************************************************************************/
void scr_create_frame_start(Context * context)
{
}

/*****************************************************************************/
void scr_create_init()
{
	currentCharacter = -1;

	LockGuard guard(characterMarqueeArrayLock);
	characterMarqueeArray.clear();

	network_request_playable_character_list(*(context_get_player()->getConnection()));
}
/*****************************************************************************/
static void init_sfx(Connection & connection)
{
	try
	{
		if (isMusicPlaying == false)
		{
			if (sfx_play(connection, getDataManager().get<std::string>("", CLIENT_CONF_FILE,
			{ CLIENT_KEY_CREATE_CHARACTER_SFX }), MUSIC_CHANNEL, LOOP) != -1)
			{
				isMusicPlaying = true;
			}

			sfx_set_volume(MUSIC_CHANNEL, getDataManager().getNoExcept<int>("", CLIENT_CONF_FILE,
			{ CLIENT_KEY_CREATE_CHARACTER_SFX_VOLUME }, 100));
		}
	} catch (...)
	{
	}
}
/*****************************************************************************/
static void sort_characterMarqueeArray()
{
	std::sort(characterMarqueeArray.begin(), characterMarqueeArray.end(), [](const auto c1, const auto c2)
	{	if(c1.getType() == c2.getType())
		{
			return (c1.getName() < c2.getName());
		}
		else
		{
			return (c1.getType() < c2.getType());
		}});
}

/*****************************************************************************/
void scr_create_compose(Context * context, ItemArray &itemArray)
{
	if (characterMarqueeArray.size() == 0)
	{
		return;
	}

	init_sfx(*(context->getConnection()));

	TTF_Font * fontName = font_get(context, WOG_FONT_FILE, WOG_MENU_FONT_SIZE);
	TTF_Font * fontType = font_get(context, WOG_FONT_FILE, WOG_MENU_FONT_SIZE);
	TTF_Font * font = font_get(context, WOG_FONT_FILE, WOG_MENU_FONT_SIZE);

	register_wheel_cbs(cb_wheel_up, cb_wheel_down);

	// Name box
	int sw = 0;
	int sh = 0;
	const SdlSize _sdlOutputSize_1 = sdl_get_output_size(screen_sdl_context());
	sw = _sdlOutputSize_1.w;
	sh = _sdlOutputSize_1.h;

	SdlItem & itemNameBox = add_item(itemArray);

	itemNameBox.setOverlay(true);
	itemNameBox.setBackGroudColor(BACKGROUND_COLOR);
	itemNameBox.setFont(font);
	itemNameBox.setEditable(true);
	itemNameBox.setEditCb([](const std::string &text)
	{	cb_keyboard_text(text);});

	int w = 0;
	int h = 0;
	const SdlSize _sdlStringSize_1 = sdl_get_string_size(font, "111111111122222222223333333333");
	w = _sdlStringSize_1.w;
	h = _sdlStringSize_1.h;
	itemNameBox.setPos(sw / 2 - w / 2, sh - WOG_MENU_FONT_SIZE);
	itemNameBox.setShape(w, h);

	LockGuard guard(characterMarqueeArrayLock);

	int maxHeight = 0;
	for (auto && characterMarquee : characterMarqueeArray)
	{
		marquee_load_anim(context, characterMarquee, CHARACTER_TEMPLATE_TABLE, fontName, fontType);
		if (characterMarquee.getAnim().empty() == false)
		{
			maxHeight = std::max(maxHeight, characterMarquee.getHeight());
		}
	}

	sort_characterMarqueeArray();

	int currentX = 0;
	int characterIndex = -1;
	for (auto && characterMarquee : characterMarqueeArray)
	{
		characterIndex++;

		if (characterMarquee.getAnim().empty() == true)
		{
			continue;
		}

		int midX = currentX + (characterMarquee.getWidth() / 2);
		CharacterMarquee * marqueePtr = &characterMarquee;

		marquee_add_items(itemArray, characterMarquee, midX, maxHeight,
				fontName, fontType,
				[marqueePtr]()
				{	cb_show_item(*marqueePtr->getItem());});

		characterMarquee.getItem()->setOverCb([characterIndex](int, int)
		{	cb_over(characterIndex);});

		currentX += characterMarquee.getWidth() + BORDER;
	}

	if ((currentCharacter != -1) && (characterMarqueeArray[0].getItem() != nullptr))
	{
		cb_show_item(*(characterMarqueeArray[0].getItem()));
	}

	register_navigation_keys(cb_quit, cb_next_character, cb_previous_character);
}

/*****************************************************************************/
void scr_create_add_playable_character(const std::vector<std::string> & idList)
{
	LockGuard guard(characterMarqueeArrayLock);

	for (auto && id : idList)
	{
		CharacterMarquee characterMarquee;

		characterMarquee.setId(id);

		std::string name;
		entry_read_string(CHARACTER_TEMPLATE_TABLE, id, name, { CHARACTER_KEY_NAME });
		if (!name.empty())
		{
			characterMarquee.setName(name);
		}

		std::string type;
		entry_read_string(CHARACTER_TEMPLATE_TABLE, id, type, { CHARACTER_KEY_TYPE });
		if (!type.empty())
		{
			characterMarquee.setType(type);
		}

		characterMarqueeArray.push_back(characterMarquee);
		LOG("Character " + id + " added");
	}

	if (characterMarqueeArray.size() > 0)
	{
		currentCharacter = 0;
	}
}
