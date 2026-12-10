/*
 World of Gnome is a 2D multiplayer role playing game.
 Copyright (C) 2013-2020 carabobz@gmail.com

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
#include "file_client.h"
#include "file.h"
#include "font.h"
#include "global.h"
#include "imageDB.h"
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

static std::vector<CharacterMarquee> characterMarqueeArray;
static long centeredCharacter = -1;
static std::string sfxFileName;
static bool isMusicPlaying = false;

/*****************************************************************************/
static void cb_quit()
{
	screen_quit();
}

/*****************************************************************************/
static void center_item()
{
	if (centeredCharacter == -1)
	{
		return;
	}

	int x = characterMarqueeArray[centeredCharacter].getX();
	int y = characterMarqueeArray[centeredCharacter].getY();

	if ((x == CharacterMarquee::NO_COORD) || (y == CharacterMarquee::NO_COORD))
	{
		return;
	}

	Camera * camera = screen_get_camera();
	camera->setX(x + (characterMarqueeArray[centeredCharacter].getWidth() / 2));
	camera->setY(y + (characterMarqueeArray[centeredCharacter].getHeight() / 2));

	return;
}

/*****************************************************************************/
static void cb_select(Context * ctx, long characterIndex)
{
	if (characterIndex == -1)
	{
		return;
	}

	ctx->setId(characterMarqueeArray[characterIndex].getId());
	ctx->setCharacterName(characterMarqueeArray[characterIndex].getName());
	ctx->setInGame(true);

	file_request_from_network(*(ctx->getConnection()), CHARACTER_TABLE, ctx->getId());

	sdl_free_mousecb(screen_sdl_context());

	if (sfxFileName.size() != 0)
	{
		sfx_stop(MUSIC_CHANNEL);
		isMusicPlaying = false;
	}

	screen_set_screen(Screen::PLAY);
}

/*****************************************************************************/
static void cb_select_current(Context * ctx)
{
	if (centeredCharacter == -1)
	{
		return;
	}

	cb_select(ctx, centeredCharacter);
}

/*****************************************************************************/
static void cb_next_character()
{
	if (centeredCharacter == -1)
	{
		centeredCharacter = 0;
	}

	centeredCharacter++;

	if (centeredCharacter >= static_cast<int>(characterMarqueeArray.size()))
	{
		centeredCharacter = characterMarqueeArray.size() - 1;
	}

	if (characterMarqueeArray.size() != 0)
	{
		center_item();
	}
}

/*****************************************************************************/
static void cb_previous_character()
{
	centeredCharacter--;
	if (centeredCharacter < 0)
	{
		centeredCharacter = 0;
	}

	if (characterMarqueeArray.size() != 0)
	{
		center_item();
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
static void cb_icon_add_clicked()
{
	sfx_stop(MUSIC_CHANNEL);
	isMusicPlaying = false;

	screen_set_screen(Screen::CREATE);
}

/*****************************************************************************/
void scr_select_frame_start(Context * context)
{
}

/*****************************************************************************/
void scr_select_init()
{
	centeredCharacter = -1;
}

/*****************************************************************************/
static void init_sfx(Connection & connection)
{
	try
	{
		if (isMusicPlaying == false)
		{
			if (sfx_play(connection, getDataManager().get<std::string>("", CLIENT_CONF_FILE,
			{ CLIENT_KEY_SELECT_CHARACTER_SFX }), MUSIC_CHANNEL, LOOP) != -1)
			{
				isMusicPlaying = true;
			}

			sfx_set_volume(MUSIC_CHANNEL, getDataManager().getNoExcept<int>("", CLIENT_CONF_FILE,
			{ CLIENT_KEY_SELECT_CHARACTER_SFX_VOLUME }, 100));
		}
	} catch (...)
	{

	}
}

/*****************************************************************************/
static void compose_add_icon(Context * context, ItemArray &itemArray)
{
	try
	{
		std::shared_ptr<SiAnim> anim = imageDB_get_anim(context, getDataManager().get<std::string>("", CLIENT_CONF_FILE,
		{ CLIENT_KEY_SELECT_CHARACTER_ADD_ICON }));

		SdlItem & item = add_item(itemArray);
		item.setAnim(anim);

		int sw = 0;
		int sh = 0;
		const SdlSize _sdlOutputSize_1 = sdl_get_output_size(screen_sdl_context());
	sw = _sdlOutputSize_1.w;
	sh = _sdlOutputSize_1.h;

		int x = sw / 2 - (anim->getWidth() / 2);
		int y = sh - anim->getHeight();
		item.setPos(x, y);
		item.setShape(anim->getWidth(), anim->getHeight());
		item.setOverlay(true);

		item.setClickLeftCb([]()
		{	cb_icon_add_clicked();});
		item.setClickRightCb([]()
		{	cb_icon_add_clicked();});
	} catch (...)
	{
	}
}

/*****************************************************************************/
void scr_select_compose(Context * context, ItemArray &itemArray)
{
	TTF_Font * fontName = font_get(context, WOG_FONT_FILE, WOG_MENU_FONT_SIZE);
	TTF_Font * fontType = font_get(context, WOG_FONT_FILE, WOG_MENU_FONT_SIZE);

	init_sfx(*(context->getConnection()));

	register_wheel_cbs(cb_wheel_up, cb_wheel_down);

	compose_add_icon(context, itemArray);

	{
		LockGuard guard(characterSelectLock);

		int maxHeight = 0;
		for (auto && characterMarquee : characterMarqueeArray)
		{
			marquee_load_anim(context, characterMarquee, CHARACTER_TABLE, fontName, fontType);
			if (characterMarquee.getAnim().empty() == false)
			{
				maxHeight = std::max(maxHeight, characterMarquee.getAnim()[0]->getHeight());
			}
		}

		// Create item list
		int index = -1;
		int currentX = 0;

		for (auto && characterMarquee : characterMarqueeArray)
		{
			index++;

			if (characterMarquee.getAnim().empty() == true)
			{
				continue;
			}

			int midX = currentX + (characterMarquee.getWidth() / 2);

			// Selection uses right-click and double-left-click only.
			marquee_add_items(itemArray, characterMarquee, midX, maxHeight,
					fontName, fontType, std::function<void()>());

			SdlItem * item = characterMarquee.getItem();
			item->setClickRightCb([context, index]()
			{	cb_select(context, index);});
			item->setDoubleClickLeftCb([context, index]()
			{	cb_select(context, index);});

			currentX += characterMarquee.getWidth() + BORDER;
		}

		// Marquee sizes may change as images/fonts arrive, so re-center on
		// every compose using the currently selected character.
		if (characterMarqueeArray.size() > 0)
		{
			if ((centeredCharacter < 0)
					|| (centeredCharacter >= static_cast<long>(characterMarqueeArray.size())))
			{
				centeredCharacter = 0;
			}

			center_item();
		}
	}

	register_navigation_keys(cb_quit, cb_next_character, cb_previous_character,
			[context]()
			{	cb_select_current(context);});
}

/*****************************************************************************/
void scr_select_add_user_character(const std::string & id, const std::string & type, const std::string & name)
{
	LockGuard guard(characterSelectLock);

	CharacterMarquee characterMarquee;

	characterMarquee.setId(id);
	characterMarquee.setType(type);
	characterMarquee.setName(name);
	characterMarquee.setWidth(0);

	characterMarqueeArray.push_back(characterMarquee);

	LOG_DESIGN("Character " + id + " / " + type + " / " + name + " added");
}
