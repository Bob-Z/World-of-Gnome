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

#include "ChatBox.h"
#include <memory>
#include "client_conf.h"
#include "const.h"
#include "entry.h"
#include "font.h"
#include "global.h"
#include "imageDB.h"
#include "item.h"
#include "log.h"
#include "network_client.h"
#include "protocol.h"
#include "scr_play.h"
#include "screen.h"
#include "SdlItemCore.h"
#include "syntax.h"
#include "textview.h"
#include "ui_play.h"
#include "ui_input.h"
#include "ui_items.h"
#include "util.h"
#include <algorithm>
#include <cmath>
#include <mutex>
#include <set>
#include <stack>
#include <string>
#include <thread>
#include <vector>

static const std::string FONT = "Ubuntu-C.ttf";
static constexpr int FONT_SIZE = 30;
static const std::string TEXT_FONT = "Ubuntu-C.ttf";
static constexpr int TEXT_FONT_SIZE = 15;
static const std::string ITEM_FONT = "Ubuntu-C.ttf";
static constexpr int ITEM_FONT_SIZE = 15;
static const std::string SPEAK_FONT = "Ubuntu-C.ttf";
static constexpr int SPEAK_FONT_SIZE = 32;

static const std::string POPUP_TAG_IMAGE = "image";
static const std::string POPUP_TAG_TEXT = "text";
static const std::string POPUP_TAG_ACTION = "action";
static const std::string POPUP_TAG_EOL = "eol";
static const std::string POPUP_TAG_EOP = "eop";
static const std::string POPUP_TAG_END = "popup_end";

static constexpr Uint32 BACKGROUND_COLOR = 0xFFFFFF40;

static UiType currentUi = UiType::MAIN;
static std::string lastAction;

// main UI
static std::vector<std::string> attributeText;
static std::string textBuffer;

// inventory UI
static std::vector<std::string> inventoryArray;

// popup UI
static constexpr int MOUSE_WHEEL_SCROLL = 20;
static std::stack<std::vector<std::string>> popupFifo;

struct ActionParam
{
	std::string action;
	std::string param;
};

static int popupOffset = 0;

// Horizontal action bar scrolling, in pixels. Wheel events move the target
// offset and the bar eases toward it so it glides instead of jumping.
static constexpr Uint32 ACTION_SCROLL_DURATION = 160;
static double actionScrollCurrent = 0.0;
static double actionScrollFrom = 0.0;
static double actionScrollTarget = 0.0;
static Uint32 actionScrollStartTick = 0;
static int actionScrollMax = 0;
static int actionScrollStep = 0;

/*****************************************************************************/
static void draw_background(Context *ctx, ItemArray &itemArray)
{
	static std::shared_ptr<SiAnim> bgAnim;

	const SdlSize _sdlOutputSize_1 = sdl_get_output_size(screen_sdl_context());
	bgAnim = anim_create_color(screen_sdl_context(), _sdlOutputSize_1.w, _sdlOutputSize_1.h, BACKGROUND_COLOR);

	SdlItem &item = add_item(itemArray);

	item.setPos(0, 0);
	item.setAnim(bgAnim);
	item.setOverlay(true);
}

static void stop_movement_actions();

/*****************************************************************************/
void ui_play_set(const UiType type)
{
	// Leaving the main UI removes its movement key callbacks (screen_compose()
	// clears all key callbacks). Without them, the key-up event that normally
	// stops a movement action would be lost and the character would keep
	// walking by herself while a popup or the inventory is displayed.
	if (type != UiType::MAIN)
	{
		stop_movement_actions();
	}

	currentUi = type;
	screen_compose();
}

/*****************************************************************************/
UiType ui_play_get()
{
	return currentUi;
}

/*****************************************************************************/
const std::string& ui_play_get_last_action()
{
	return lastAction;
}

/*****************************************************************************/
static void cb_main_quit()
{
	if (ui_play_get() == UiType::MAIN)
	{
		context_get_player()->setInGame(false);
		network_request_stop(*(context_get_player()->getConnection()));

		// Items can hold a pointer to (or a callback capturing) a Context.
		// Drop them before the contexts below are freed.
		screen_clear_items();

		Context *currentCtx = context_get_first();
		while (currentCtx != nullptr)
		{
			Context *nextCtx = currentCtx->m_next;
			if (currentCtx != context_get_player())
			{
				currentCtx->setInGame(false);

				LOG("Waiting for " + currentCtx->getId());
				std::thread &npcThread = currentCtx->getNpcThread();
				if (npcThread.joinable() == true)
				{
					npcThread.join();
				}
				LOG(currentCtx->getId() + " exited");

				context_free(currentCtx);
			}
			currentCtx = nextCtx;
		}

		screen_set_screen(Screen::SELECT);
	}
}

/*****************************************************************************/
struct MovementKey
{
	SDL_Scancode down;
	SDL_Scancode up;
	int dx;
	int dy;
};

static const MovementKey movementKeys[] =
{
	{ SDL_SCANCODE_UP, SDL_SCANCODE_UP, 0, -1 },
	{ SDL_SCANCODE_KP_8, SDL_SCANCODE_KP_8, 0, -1 },
	{ SDL_SCANCODE_DOWN, SDL_SCANCODE_DOWN, 0, 1 },
	{ SDL_SCANCODE_KP_2, SDL_SCANCODE_KP_2, 0, 1 },
	{ SDL_SCANCODE_LEFT, SDL_SCANCODE_LEFT, -1, 0 },
	{ SDL_SCANCODE_KP_4, SDL_SCANCODE_KP_4, -1, 0 },
	{ SDL_SCANCODE_RIGHT, SDL_SCANCODE_RIGHT, 1, 0 },
	{ SDL_SCANCODE_KP_6, SDL_SCANCODE_KP_6, 1, 0 },
	{ SDL_SCANCODE_KP_7, SDL_SCANCODE_KP_7, -1, -1 },
	{ SDL_SCANCODE_KP_9, SDL_SCANCODE_KP_9, 1, -1 },
	{ SDL_SCANCODE_KP_1, SDL_SCANCODE_KP_1, -1, 1 },
	{ SDL_SCANCODE_KP_3, SDL_SCANCODE_KP_3, 1, 1 },
};

static std::set<SDL_Scancode> pressedMovementKeys;
static std::vector<std::string> currentMovementActions;
// Movement state is shared between the SDL thread (key callbacks) and the
// network thread (which opens popups when the player leaves a map).
static std::mutex movementMutex;

/*****************************************************************************/
static int clamp_movement_component(const int value)
{
	if (value < 0)
	{
		return -1;
	}
	if (value > 0)
	{
		return 1;
	}
	return 0;
}

/*****************************************************************************/
static const std::string& movement_action_key(const int dx, const int dy)
{
	static const std::string empty;

	if (dx == 0 && dy == -1)
	{
		return CLIENT_KEY_ACTION_MOVE_UP;
	}
	if (dx == 0 && dy == 1)
	{
		return CLIENT_KEY_ACTION_MOVE_DOWN;
	}
	if (dx == -1 && dy == 0)
	{
		return CLIENT_KEY_ACTION_MOVE_LEFT;
	}
	if (dx == 1 && dy == 0)
	{
		return CLIENT_KEY_ACTION_MOVE_RIGHT;
	}
	if (dx == -1 && dy == -1)
	{
		return CLIENT_KEY_ACTION_MOVE_UP_LEFT;
	}
	if (dx == 1 && dy == -1)
	{
		return CLIENT_KEY_ACTION_MOVE_UP_RIGHT;
	}
	if (dx == -1 && dy == 1)
	{
		return CLIENT_KEY_ACTION_MOVE_DOWN_LEFT;
	}
	if (dx == 1 && dy == 1)
	{
		return CLIENT_KEY_ACTION_MOVE_DOWN_RIGHT;
	}

	return empty;
}

/*****************************************************************************/
static bool read_movement_action(const int dx, const int dy, std::string &actionName)
{
	actionName.clear();

	const std::string &actionKey = movement_action_key(dx, dy);
	if (actionKey.empty())
	{
		return false;
	}

	try
	{
		actionName = getDataManager().get<std::string>("", CLIENT_CONF_FILE, { actionKey });
	} catch (...)
	{
		return false;
	}

	return actionName.empty() == false;
}

/*****************************************************************************/
static bool movement_action_listed(const std::vector<std::string> &actions, const std::string &actionName)
{
	return std::find(actions.begin(), actions.end(), actionName) != actions.end();
}

/*****************************************************************************/
static void update_movement_action()
{
	int dx = 0;
	int dy = 0;

	for (const SDL_Scancode scancode : pressedMovementKeys)
	{
		for (const MovementKey &key : movementKeys)
		{
			if (key.down == scancode)
			{
				dx += key.dx;
				dy += key.dy;
				break;
			}
		}
	}

	dx = clamp_movement_component(dx);
	dy = clamp_movement_component(dy);

	std::vector<std::string> nextMovementActions;
	std::string actionName;
	if (dx != 0 || dy != 0)
	{
		if (read_movement_action(dx, dy, actionName))
		{
			nextMovementActions.push_back(actionName);
		}
		else if (dx != 0 && dy != 0)
		{
			// Games without a configured diagonal action retain per-axis movement.
			if (read_movement_action(dx, 0, actionName))
			{
				nextMovementActions.push_back(actionName);
			}
			if (read_movement_action(0, dy, actionName))
			{
				if (movement_action_listed(nextMovementActions, actionName) == false)
				{
					nextMovementActions.push_back(actionName);
				}
			}
		}
	}

	if (nextMovementActions == currentMovementActions)
	{
		return;
	}

	Context *ctx = context_get_player();
	if (ctx == nullptr)
	{
		return;
	}
	Connection *connection = ctx->getConnection();
	if (connection == nullptr)
	{
		return;
	}

	// Stop removed actions first, then start newly required actions. Actions
	// already running (including one axis of a per-axis diagonal) are left alone.
	for (const std::string &currentAction : currentMovementActions)
	{
		if (movement_action_listed(nextMovementActions, currentAction) == false)
		{
			network_send_action_stop(*connection, currentAction);
		}
	}
	for (const std::string &nextAction : nextMovementActions)
	{
		if (movement_action_listed(currentMovementActions, nextAction) == false)
		{
			network_send_action(*connection, nextAction, {});
		}
	}

	currentMovementActions = nextMovementActions;
}

/*****************************************************************************/
static void stop_movement_actions()
{
	std::lock_guard<std::mutex> guard(movementMutex);

	Context *ctx = context_get_player();
	Connection *connection = ctx != nullptr ? ctx->getConnection() : nullptr;
	if (connection != nullptr)
	{
		for (const std::string &action : currentMovementActions)
		{
			network_send_action_stop(*connection, action);
		}
	}

	currentMovementActions.clear();
	pressedMovementKeys.clear();
}

/*****************************************************************************/
static int compose_attribute(Context *ctx, ItemArray &itemArray)
{
	TTF_Font *font = font_get(ctx, FONT, FONT_SIZE);

	attributeText.clear();

	std::vector<std::string> nameArray;
	if (entry_get_group_list(CHARACTER_TABLE, ctx->getId(), nameArray, { ATTRIBUTE_GROUP }) == false)
	{
		return 0;
	}

	int attributeHeight = 0;
	int y = 0;

	for (size_t index = 0; index < nameArray.size(); index++)
	{
		int value;
		if (entry_read_int(CHARACTER_TABLE, ctx->getId(), &value, { ATTRIBUTE_GROUP, nameArray[index], ATTRIBUTE_CURRENT }) == false)
		{
			continue;
		}

		attributeText.push_back(
				nameArray[index] + ": " + std::to_string(value));

		SdlItem &item = add_item(itemArray);

		item.setOverlay(true);
		item.setText(attributeText.back());
		item.setFont(font);

		int w = 0;
		int h = 0;
		const SdlSize _sdlStringSize_1 = sdl_get_string_size(item.getFont(), item.getText());
		w = _sdlStringSize_1.w;
		h = _sdlStringSize_1.h;

		item.setPos(0, y);
		item.setShape(w, h);

		y += h;
		if (attributeHeight < y)
		{
			attributeHeight = y;
		}

	}

	return attributeHeight;
}

/*****************************************************************************/
void ui_play_cb_action(const std::string &action)
{
	network_send_action(*(context_get_player()->getConnection()), action, {});

	if (action.size() > 0)
	{
		lastAction = action;
	}
	else
	{
		lastAction.clear();
	}
}

/*****************************************************************************/
static void action_scroll_start(const Uint32 tick)
{
	actionScrollFrom = actionScrollCurrent;
	actionScrollStartTick = tick;
}

/*****************************************************************************/
static void cb_wheel_up_action()
{
	if (actionScrollTarget <= 0.0)
	{
		return;
	}

	actionScrollTarget -= (actionScrollStep > 0) ? actionScrollStep : 1;
	if (actionScrollTarget < 0.0)
	{
		actionScrollTarget = 0.0;
	}

	action_scroll_start(SDL_GetTicks());
	screen_compose();
}

/*****************************************************************************/
static void cb_wheel_down_action()
{
	if (actionScrollTarget >= actionScrollMax)
	{
		return;
	}

	actionScrollTarget += (actionScrollStep > 0) ? actionScrollStep : 1;
	if (actionScrollTarget > actionScrollMax)
	{
		actionScrollTarget = actionScrollMax;
	}

	action_scroll_start(SDL_GetTicks());
	screen_compose();
}

/*****************************************************************************/
void ui_play_frame_start()
{
	if ((currentUi != UiType::MAIN) || (actionScrollCurrent == actionScrollTarget))
	{
		return;
	}

	const Uint32 elapsed = SDL_GetTicks() - actionScrollStartTick;
	double progress = 1.0;
	if (ACTION_SCROLL_DURATION > 0)
	{
		progress = static_cast<double>(elapsed)
				/ static_cast<double>(ACTION_SCROLL_DURATION);
	}

	if (progress >= 1.0)
	{
		actionScrollCurrent = actionScrollTarget;
	}
	else
	{
		// Ease-out cubic: fast start, gentle landing.
		const double remaining = 1.0 - progress;
		const double eased = 1.0 - (remaining * remaining * remaining);
		actionScrollCurrent = actionScrollFrom
				+ ((actionScrollTarget - actionScrollFrom) * eased);
	}

	screen_compose();
}

/*****************************************************************************/
static int compose_action(Context *ctx, ItemArray &itemArray)
{
	int action_bar_height = 0;

	const SdlSize _sdlOutputSize_2 = sdl_get_output_size(screen_sdl_context());
	const int sw = _sdlOutputSize_2.w;
	const int sh = _sdlOutputSize_2.h;

	// Read action list for current user
	std::vector<std::string> actionArray;
	if (entry_read_list(CHARACTER_TABLE, ctx->getId(), actionArray, { CHARACTER_KEY_ACTION }) == false)
	{
		return 0;
	}

	struct PlacedAction
	{
		size_t itemIndex;
		int width;
	};
	std::vector<PlacedAction> placedArray;
	int totalWidth = 0;

	for (int i = 0; i < (int)actionArray.size(); i++)
	{
		std::vector<std::string> iconArray;

		if (getDataManager().tryGet<std::vector<std::string>>(ACTION_TABLE,
				actionArray[i], { ACTION_KEY_ICON }, iconArray) == false)
		{
			// Some action files store a single icon name instead of a list
			std::string iconName;
			if (getDataManager().tryGet<std::string>(ACTION_TABLE,
					actionArray[i], { ACTION_KEY_ICON }, iconName) == true
					&& iconName.empty() == false && iconName != "none")
			{
				iconArray.push_back(iconName);
			}
		}

		std::vector<std::string> iconArrayStd;
		for (std::string &icon : iconArray)
		{
			if (icon.empty() == false && icon != "none")
			{
				iconArrayStd.push_back(icon);
			}
		}
		if (iconArrayStd.empty())
		{
			continue;
		}

		const size_t itemIndex = itemArray.size();
		SdlItem &item = add_item(itemArray);

		// icon_layout is optional; default to TOP_LEFT
		SdlItem::Layout layout = SdlItem::Layout::TOP_LEFT;
		int layoutRead = 0;
		getDataManager().tryGet<int>(ACTION_TABLE, actionArray[i],
				{ ACTION_KEY_ICON_LAYOUT }, layoutRead);
		layout = static_cast<SdlItem::Layout>(layoutRead);
		item.setLayout(layout);

		item.setOverlay(true);

		std::string action = actionArray[i];
		item.setClickLeftCb([action]()
		{	ui_play_cb_action(action);});

		item.setWheelUpCb([]()
		{	cb_wheel_up_action();});
		item.setWheelDownCb([]()
		{	cb_wheel_down_action();});

		// load image
		std::vector<std::shared_ptr<SiAnim>> animArray = imageDB_get_anim_array(ctx,
				iconArrayStd);
		item.setAnim(animArray);
		item.setPos(0, sh - animArray[0]->getHeight());

		placedArray.push_back({ itemIndex, animArray[0]->getWidth() });
		totalWidth += animArray[0]->getWidth();
		if (action_bar_height < animArray[0]->getHeight())
		{
			action_bar_height = animArray[0]->getHeight();
		}

		std::vector<std::string> iconOver;
		if (getDataManager().tryGet<std::vector<std::string>>(
				ACTION_TABLE, actionArray[i], { ACTION_KEY_ICON_OVER },
				iconOver))
		{
			std::vector<std::string> iconOverStd;
			for (std::string &icon : iconOver)
			{
				iconOverStd.push_back(icon);
			}

			animArray.clear();
			animArray = imageDB_get_anim_array(ctx, iconOverStd);
			item.setAnimOver(animArray);
		}

		std::vector<std::string> iconClick;
		if (getDataManager().tryGet<std::vector<std::string>>(
				ACTION_TABLE, actionArray[i], { ACTION_KEY_ICON_CLICK },
				iconClick))
		{
			std::vector<std::string> iconClickStd;
			for (std::string &icon : iconClick)
			{
				iconClickStd.push_back(icon);
			}

			animArray.clear();
			animArray = imageDB_get_anim_array(ctx, iconClickStd);
			item.setAnimClick(animArray);
		}

	}

	// Clamp the scroll offset now that the full bar width is known.
	actionScrollMax = std::max(0, totalWidth - sw);
	if (actionScrollTarget > actionScrollMax)
	{
		actionScrollTarget = actionScrollMax;
	}
	if (actionScrollCurrent > actionScrollMax)
	{
		actionScrollCurrent = actionScrollMax;
	}
	if (placedArray.empty() == false)
	{
		actionScrollStep = placedArray[0].width;
	}

	// Lay the icons out from the current scroll offset.
	int x = -static_cast<int>(std::lround(actionScrollCurrent));
	for (const PlacedAction &placed : placedArray)
	{
		SdlItem &item = *itemArray[placed.itemIndex];
		item.setPos(x, item.getRect().y);
		x += placed.width;
	}

	return action_bar_height;
}

/*****************************************************************************/
static void cb_select_slot(const std::string &id)
{
	Context *ctx = context_get_player();

	try
	{
		network_send_action(*(ctx->getConnection()),
				getDataManager().get<std::string>("", CLIENT_CONF_FILE,
				{ CLIENT_KEY_ACTION_SELECT_EQUIPMENT }), { id });
	} catch (...)
	{
	}
}

/*****************************************************************************/
static void show_inventory()
{
	ui_play_set(UiType::INVENTORY);
}

/*****************************************************************************/
static void compose_equipment(Context *ctx, ItemArray &itemArray)
{
	std::shared_ptr<SiAnim> anim;
	std::shared_ptr<SiAnim> anim2;
	std::shared_ptr<SiAnim> anim3;

#if 0
	std::string name;
#endif
	std::string iconName;
	std::string equippedName;
#if 0
	std::string equipped_text;
#endif
	std::string equippedIconName;
	std::string inventoryIconName;
	static std::shared_ptr<SiAnim> inventoryIconAnim;

	int sw = 0;
	const SdlSize _sdlOutputSize_3 = sdl_get_output_size(screen_sdl_context());
	sw = _sdlOutputSize_3.w;

	std::vector<std::string> slot_list;
	entry_get_group_list(CHARACTER_TABLE, ctx->getId(), slot_list, { EQUIPMENT_GROUP });

	int max_h = 0;
	int max_w = 0;
	int y = 0;
	int x = 0;
	int h1;
	int index = 0;
	while (index < (int)slot_list.size())
	{
#if 0
		// Get the slot name
		if(entry_read_string(CHARACTER_TABLE,ctx->m_id,item_name, { EQUIPMENT_GROUP, slot_list[index], EQUIPMENT_NAME }) == false )
		{
			name = slot_list[index];
		}
		else
		{
			name = item_name;
		}
#endif
		h1 = 0;
		// Get the slot icon
		if (entry_read_string(CHARACTER_TABLE, ctx->getId(), iconName, { EQUIPMENT_GROUP, slot_list[index], EQUIPMENT_ICON }) == false)
		{
			continue;
		}
		else
		{
			// load image
			anim = imageDB_get_anim(ctx, iconName);

			SdlItem &item = add_item(itemArray);

			x = sw - anim->getWidth();
			h1 = anim->getHeight();
			item.setOverlay(true);
			item.setPos(x, y);
			item.setAnim(anim);

			std::string slot = slot_list[index];
			item.setClickLeftCb([slot]()
			{	cb_select_slot(slot);});

			if (anim->getWidth() > max_w)
			{
				max_w = anim->getWidth();
			}
			if (anim->getHeight() > max_h)
			{
				max_h = anim->getHeight();
			}
		}

		// Is there an equipped object ?
		std::string tmpEquippedName;
		if (entry_read_string(CHARACTER_TABLE, ctx->getId(),
				tmpEquippedName, { EQUIPMENT_GROUP, slot_list[index], EQUIPMENT_EQUIPPED }) == true)
		{
			equippedName = tmpEquippedName;
		}

		if (equippedName.empty() == false)
		{
#if 0
			// Get the equipped object name
			if(entry_read_string(ITEM_TABLE,equippedName,equipped_text, { ITEM_NAME }) == false )
			{
				ERR_DESIGN("Can't read object " + equippedName + " name in equipment slot " + slot_list[index]);
			}
#endif
			// Get its icon
			equippedIconName = item_get_string(equippedName, ITEM_ICON);
			if (equippedIconName.empty())
			{
				ERR_DESIGN("Can't read icon for item " + equippedName
						+ " in equipment slot " + slot_list[index]);
			}

			if (equippedIconName.empty() == false)
			{
				SdlItem &item = add_item(itemArray);

				anim2 = imageDB_get_anim(ctx, equippedIconName);

				item.setOverlay(true);
				item.setPos(x - anim->getWidth(), y);
				item.setAnim(anim2);

				std::string slot = slot_list[index];
				item.setClickLeftCb([slot]()
				{	cb_select_slot(slot);});

				if (h1 < anim->getHeight())
				{
					h1 = anim->getHeight();
				}
			}
		}

		// Draw selection cursor
		std::string cursor_equipment =
				getDataManager().getNoExcept<std::string>("", CLIENT_CONF_FILE,
				{ CLIENT_KEY_CURSOR_EQUIPMENT }, "");

		if (cursor_equipment.empty() == false)
		{
			if (ctx->getSelectionEquipment() == slot_list[index])
			{
				anim3 = imageDB_get_anim(ctx, cursor_equipment);

				SdlItem &item = add_item(itemArray);

				// Center on icon
				item.setOverlay(true);
				item.setPos(x - (anim3->getWidth() - anim->getWidth()) / 2,
						y - (anim3->getHeight() - anim->getWidth()) / 2);
				item.setAnim(anim3);
			}
		}

		if (h1 > anim->getHeight())
		{
			y += h1;
		}
		else
		{
			y += anim->getHeight();
		}

		index++;
	}

	// Draw selected item
	const std::string &inventory = ctx->getSelectionInventory();

	if (inventory != "")
	{
		inventoryIconName = item_get_string(inventory, ITEM_ICON);
		if (inventoryIconName.empty())
		{
			ERR_DESIGN("Can't read item " + inventory + "'s icon name");
		}

		if (!inventoryIconName.empty())
		{
			SdlItem &item = add_item(itemArray);

			anim = imageDB_get_anim(ctx, inventoryIconName);

			item.setOverlay(true);
			item.setPos(sw - anim->getWidth(), y);
			item.setAnim(anim);

			item.setClickLeftCb([]()
			{	show_inventory();});
		}
	}
	else
	{
		if (max_w == 0)
		{
			max_w = 32;
		}
		if (max_h == 0)
		{
			max_h = 32;
		}

		if (inventoryIconAnim == nullptr)
		{
			inventoryIconAnim = anim_create_color(screen_sdl_context(), max_w, max_h, 0x7f7f7f7f);
		}

		SdlItem &item = add_item(itemArray);

		item.setOverlay(true);
		item.setPos(sw - inventoryIconAnim->getWidth(), y);
		item.setAnim(inventoryIconAnim);

		item.setClickLeftCb([]()
		{	show_inventory();});
	}
}

/*****************************************************************************/
static void keyboard_text(std::string text)
{
	network_send_action(*(context_get_player()->getConnection()), WOG_CHAT, { text });
	textBuffer.clear();
	screen_compose();
}

/****************************
 ****************************/
static void cb_print_coord()
{
	Context *ctx = context_get_player();

	int mapWidth = 0;
	entry_read_int(MAP_TABLE, ctx->getMap(), &mapWidth, { MAP_KEY_WIDTH });

	std::string text = "x= " + std::to_string(scr_play_get_current_x()) + " y="
			+ std::to_string(scr_play_get_current_y());
	textview_add_line(text);

	screen_compose();
}

/*****************************************************************************/
static void main_compose(Context *ctx, ItemArray &itemArray)
{
	static ChatBox chatBox(nullptr, keyboard_text);
	// The font file may still be downloading when the PLAY screen opens
	// (e.g. with --character); keep refreshing until it is available.
	chatBox.setFont(font_get(ctx, TEXT_FONT, TEXT_FONT_SIZE));

	int attribute_height = compose_attribute(ctx, itemArray);
	int action_bar_height = compose_action(ctx, itemArray);
	chatBox.compose(itemArray, attribute_height, action_bar_height);

	compose_equipment(ctx, itemArray);

	sdl_add_down_key_cb(screen_sdl_context(), SDL_SCANCODE_I, show_inventory);
	for (const MovementKey &key : movementKeys)
	{
		const SDL_Scancode scancode = key.down;
		sdl_add_down_key_cb(screen_sdl_context(), key.down, [scancode]()
		{
			std::lock_guard<std::mutex> guard(movementMutex);
			pressedMovementKeys.insert(scancode);
			update_movement_action();
		});
		sdl_add_up_key_cb(screen_sdl_context(), key.up, [scancode]()
		{
			std::lock_guard<std::mutex> guard(movementMutex);
			pressedMovementKeys.erase(scancode);
			update_movement_action();
		});
	}

	sdl_add_down_key_cb(screen_sdl_context(), SDL_SCANCODE_ESCAPE, cb_main_quit);
	sdl_add_down_key_cb(screen_sdl_context(), SDL_SCANCODE_SCROLLLOCK, cb_print_coord);
}

/*****************************************************************************/
static void cb_inventory_quit()
{
	ui_play_set(UiType::MAIN);
}

/*****************************************************************************/
void cb_inventory_select(const std::string &itemId)
{
	Context *ctx = context_get_player();

	try
	{
		network_send_action(*(ctx->getConnection()),
				getDataManager().get<std::string>("", CLIENT_CONF_FILE,
				{ CLIENT_KEY_ACTION_SELECT_INVENTORY }), { itemId });
	} catch (...)
	{
	}
}

/*****************************************************************************/
static void compose_inventory(Context *ctx, ItemArray &itemArray)
{
	std::string description;
	TTF_Font *font = font_get(ctx, ITEM_FONT, ITEM_FONT_SIZE);

	inventoryArray.clear();

	draw_background(ctx, itemArray);

	// read data from file
	std::vector<std::string> inventoryList;
	if (entry_read_list(CHARACTER_TABLE, ctx->getId(), inventoryList, { CHARACTER_KEY_INVENTORY }) == false)
	{
		return;
	}

	for (size_t i = 0; i < inventoryList.size(); i++)
	{
		inventoryArray.push_back(inventoryList[i]);
	}

	int x = 0;

	for (auto &&inventoryId : inventoryArray)
	{
		std::shared_ptr<SiAnim> anim;

		// Icon is mandatory for now
		const std::string iconName = item_get_string(inventoryId, ITEM_ICON);
		if (iconName.empty())
		{
			continue;
		}
		anim = imageDB_get_anim(ctx, iconName);

		const std::string label = item_get_string(inventoryId, ITEM_NAME, inventoryId);
		description = item_get_string(inventoryId, ITEM_DESC);

		int quantity = resource_get_quantity(inventoryId);

		if (quantity > 0)
		{
			int w = 0;

			SdlItem &item = add_item(itemArray);

			item.setPos(x, 0);
			item.setAnim(anim);
			if (quantity > 1)
			{
				item.setText(std::to_string(quantity));

				static constexpr Uint32 BACKGROUND_COLOR = 0xFFFFFF40;
				item.setBackGroudColor(BACKGROUND_COLOR);
				item.setFont(font);
				const SdlSize _sdlStringSize_2 = sdl_get_string_size(item.getFont(), item.getText());
				w = _sdlStringSize_2.w;
			}

			item.setOverlay(true);
			if (w > anim->getWidth())
			{
				x += w;
			}
			else
			{
				x += anim->getWidth();
			}

			std::string itemId = inventoryId;
			item.setClickLeftCb([itemId]()
			{	cb_inventory_select(itemId);});
		}
	}
}

/*****************************************************************************/
static void compose_inventory_select(Context *ctx,
		ItemArray &itemArray)
{
	const std::string &inventorySelected = ctx->getSelectionInventory();

	if (inventorySelected == "")
	{
		return;
	}

	std::string cursor_inventory = getDataManager().getNoExcept<std::string>("",
			CLIENT_CONF_FILE,
			{ CLIENT_KEY_CURSOR_INVENTORY }, "");

	if (cursor_inventory.empty() == true)
	{
		return;
	}

	std::shared_ptr<SiAnim> animCursor = imageDB_get_anim(ctx, cursor_inventory);

	inventoryArray.clear();

	// read data from file
	std::vector<std::string> inventoryList;
	if (entry_read_list(CHARACTER_TABLE, ctx->getId(), inventoryList, { CHARACTER_KEY_INVENTORY }) == false)
	{
		return;
	}

	for (size_t i = 0; i < inventoryList.size(); i++)
	{
		inventoryArray.push_back(inventoryList[i]);
	}

	int x = 0;
	bool isItemFound = false;
	std::shared_ptr<SiAnim> iconAnim;

	for (auto &&inventory : inventoryArray)
	{
		const std::string icon_name = item_get_string(inventory, ITEM_ICON);
		if (icon_name.empty())
		{
			ERR_DESIGN("Can't read item " + inventory + " icon name");
		}

		iconAnim = imageDB_get_anim(ctx, icon_name);

		x += iconAnim->getWidth();

		if (inventory == inventorySelected)
		{
			isItemFound = true;
			break;
		}

	}

	if (isItemFound == true)
	{
		SdlItem &item = add_item(itemArray);

		item.setPos(x, 0);
		item.setAnim(animCursor);
		item.setOverlay(true);
	}
}

/*****************************************************************************/
static void inventory_compose(Context *ctx, ItemArray &itemArray)
{
	compose_inventory(ctx, itemArray);
	compose_inventory_select(ctx, itemArray);

	sdl_add_down_key_cb(screen_sdl_context(), SDL_SCANCODE_I, cb_inventory_quit);
	sdl_add_down_key_cb(screen_sdl_context(), SDL_SCANCODE_ESCAPE, cb_inventory_quit);
	sdl_add_down_key_cb(screen_sdl_context(), SDL_SCANCODE_SPACE, cb_inventory_quit);
}

/*****************************************************************************/
static void cb_popup_quit()
{
	popupOffset = 0;

	popupFifo.pop();

	if (popupFifo.size() == 0)
	{
		ui_play_set(UiType::MAIN);
	}
}

/*****************************************************************************/
void cb_popup(const ActionParam &actionParam)
{
	Context *player = context_get_player();

	cb_popup_quit();

	network_send_action(*(player->getConnection()), actionParam.action, { actionParam.param });

	screen_compose();
}

/*****************************************************************************/
static void cb_wheel_up()
{
	popupOffset -= MOUSE_WHEEL_SCROLL;
	if (popupOffset < 0)
	{
		popupOffset = 0;
	}
	screen_compose();
}

/*****************************************************************************/
static void cb_wheel_down()
{
	popupOffset += MOUSE_WHEEL_SCROLL;
	screen_compose();
}

/*****************************************************************************/
static void compose_popup(Context *ctx, ItemArray &itemArray)
{
	if (popupFifo.size() == 0)
	{
		return;
	}

	draw_background(ctx, itemArray);

	TTF_Font *font = font_get(ctx, SPEAK_FONT, SPEAK_FONT_SIZE);

	register_wheel_cbs(cb_wheel_up, cb_wheel_down);

	std::vector<std::string> popupData = popupFifo.top();

	int x = 0;
	int y = 0;
	int width = 0;
	int height = 0;
	int maxHeight = 0;
	std::unique_ptr<ActionParam> actionParams;

	for (auto iter = popupData.cbegin(); iter != popupData.cend(); ++iter)
	{
		if (*iter == POPUP_TAG_IMAGE)
		{
			if (++iter == popupData.cend())
			{
				break;
			}
			std::shared_ptr<SiAnim> anim = imageDB_get_anim(ctx, *iter);

			SdlItem &item = add_item(itemArray);

			item.setPos(x, y - popupOffset);
			item.setAnim(anim);
			item.setOverlay(true);

			if (actionParams != nullptr)
			{
				ActionParam params = *actionParams;
				item.setClickLeftCb([params]()
				{	cb_popup(params);});
				actionParams.reset();
			}
			x += anim->getWidth();
			if (maxHeight < anim->getHeight())
			{
				maxHeight = anim->getHeight();
			}
			continue;
		}
		if (*iter == POPUP_TAG_TEXT)
		{
			if (++iter == popupData.cend())
			{
				break;
			}

			SdlItem &item = add_item(itemArray);

			item.setText(*iter);
			item.setFont(font);
			const SdlSize _sdlStringSize_3 = sdl_get_string_size(item.getFont(), item.getText());
			width = _sdlStringSize_3.w;
			height = _sdlStringSize_3.h;
			item.setPos(x, y - popupOffset);
			item.setShape(width, height);
			item.setOverlay(true);

			if (actionParams != nullptr)
			{
				ActionParam params = *actionParams;
				item.setClickLeftCb([params]()
				{	cb_popup(params);});
				actionParams.reset();
			}
			x += width;
			if (maxHeight < height)
			{
				maxHeight = height;
			}
			continue;
		}
		if (*iter == POPUP_TAG_ACTION)
		{
			actionParams = std::make_unique<ActionParam>();
			// get action
			if (++iter == popupData.cend())
			{
				break;
			}
			actionParams->action = *iter;
			// get param
			if (++iter == popupData.cend())
			{
				break;
			}
			actionParams->param = *iter;
			continue;
		}
		if (*iter == POPUP_TAG_EOL)
		{
			y += maxHeight;
			maxHeight = 0;
			x = 0;
		}
		if (*iter == POPUP_TAG_EOP)
		{
			y += maxHeight;
			maxHeight = 0;
			x = 0;
		}
	}
}

/*****************************************************************************/
void ui_play_popup_add(const std::vector<std::string> &data)
{
	popupFifo.push(data);

	ui_play_set(UiType::POPUP);
}

/*****************************************************************************/
static void popup_compose(Context *ctx, ItemArray &itemArray)
{
	compose_popup(ctx, itemArray);

	sdl_add_down_key_cb(screen_sdl_context(), SDL_SCANCODE_ESCAPE, cb_popup_quit);
	sdl_add_down_key_cb(screen_sdl_context(), SDL_SCANCODE_SPACE, cb_popup_quit);
}

/*****************************************************************************/
void ui_play_compose(Context *ctx, ItemArray &itemArray)
{
	switch (currentUi)
	{
	case UiType::MAIN:
		main_compose(ctx, itemArray);
		break;
	case UiType::INVENTORY:
		inventory_compose(ctx, itemArray);
		break;
	case UiType::POPUP:
		popup_compose(ctx, itemArray);
		break;
	default:
		ERR_USER("Wrong UI type");
		break;
	}
}
/******************************************************************************
 Called once
 *****************************************************************************/
void ui_play_init()
{
	textBuffer.clear();
	actionScrollCurrent = 0.0;
	actionScrollFrom = 0.0;
	actionScrollTarget = 0.0;
	actionScrollStartTick = 0;
	actionScrollMax = 0;
	actionScrollStep = 0;
}
