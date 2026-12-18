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

#include "auto_map_client.h"
#include "Camera.h"
#include <algorithm>
#include <functional>
#include <memory>
#include <mutex>
#include <unordered_map>
#include "client_conf.h"
#include "const.h"
#include "entry.h"
#include "file.h"
#include "file_client.h"
#include "FileReceivedObserver.h"
#include "font.h"
#include "global.h"
#include "imageDB.h"
#include "item.h"
#include "log.h"
#include "map.h"
#include "network_client.h"
#include "network.h"
#include "screen.h"
#include "SdlItemCore.h"
#include "sfx.h"
#include "syntax.h"
#include "textview.h"
#include "ui_input.h"
#include "ui_items.h"
#include "ui_play.h"
#include "util.h"
#include <limits.h>

static constexpr int SFX_VOLUME_MAX = 100;

#define NORTH (1<<0)
#define SOUTH (1<<1)
#define EAST (1<<2)
#define WEST (1<<3)

enum class Align
{
	CENTER, LOWER
};

#define MAX_LAYER	(100)

static bool isMapChanged = false;
static int currentMapX = -1;
static int currentMapY = -1;
static std::unique_ptr<layer_t> defaultLayer;
static std::string sfx;
static bool isMusicPlaying = false;

static std::mutex neighborLayerCacheMutex;
static std::unordered_map<std::string, std::shared_ptr<layer_t>> neighborLayerCache;

// One map drawn on screen. In auto_map mode the character's map is drawn
// together with its eight neighbours, each shifted by the size of a map.
struct MapDrawPart
{
	std::string name;
	int offsetX = 0;
	int offsetY = 0;
	const layer_t * layer = nullptr;
	std::shared_ptr<layer_t> ownedLayer;
};

class ScrPlayMapObserver: public FileReceivedObserver
{
public:
	void fileReceived(const std::string &filePath) override
	{
		const std::string prefix = MAP_TABLE + "/";
		if (filePath.rfind(prefix, 0) != 0)
		{
			return;
		}
		const std::string mapName = filePath.substr(prefix.size());
		std::lock_guard<std::mutex> guard(neighborLayerCacheMutex);
		neighborLayerCache.erase(mapName);
	}
};

static ScrPlayMapObserver scrPlayMapObserver;

/*****************************************************************************/
template<typename Anim>
static void align_sprite_on_tile(int &x, int &y, const Align align,
		const Anim &anim, const layer_t &layer, const double zoom)
{
	if (align == Align::CENTER)
	{
		x -= ((anim.getWidth() * layer.map_zoom * zoom) - layer.tile_width) / 2;
		y -= ((anim.getHeight() * layer.map_zoom * zoom) - layer.tile_height) / 2;
	}
	else if (align == Align::LOWER)
	{
		x -= ((anim.getWidth() * layer.map_zoom * zoom) - layer.tile_width) / 2;
		y -= (anim.getHeight() * layer.map_zoom * zoom) - layer.tile_height;
	}
}

/*****************************************************************************/
int scr_play_get_current_x()
{
	return currentMapX;
}

/*****************************************************************************/
int scr_play_get_current_y()
{
	return currentMapY;
}

/*****************************************************************************/
static void cb_select_sprite(const std::string &id)
{
	try
	{
		network_send_action(*(context_get_player()->getConnection()),
				getDataManager().get<std::string>("", CLIENT_CONF_FILE,
				{ CLIENT_KEY_ACTION_SELECT_CHARACTER }), { id });
	} catch (...)
	{
	}
}

/*****************************************************************************/
static void cb_redo_sprite(const std::string &id)
{
	cb_select_sprite(id);

	const std::string &lastAction = ui_play_get_last_action();
	if (lastAction.size() > 0)
	{
		ui_play_cb_action(lastAction);
	}
}

/*****************************************************************************/
static void cb_zoom()
{
	Camera *camera = screen_get_camera();

	camera->setZoom(camera->getZoom() + 1);
}

/*****************************************************************************/
static void cb_unzoom()
{
	Camera *camera = screen_get_camera();

	camera->setZoom(camera->getZoom() - 1);
}

/******************************************************************************
 Select sprite image to display
 Return nullptr if no sprite can be found
 Returned anim_t ** must be FREED
 *****************************************************************************/
static std::vector<std::shared_ptr<SiAnim>> select_sprite(Context *ctx)
{
	std::vector<std::string> spriteList;
	Context *playerContext = context_get_player();

	// Try to find a sprite depending on the orientation
	std::string spriteName;
	if (ctx->getOrientation() & NORTH)
	{
		entry_read_string(CHARACTER_TABLE, ctx->getId(), spriteName, { CHARACTER_KEY_DIR_N_SPRITE });
	}
	if ((ctx->getOrientation() & SOUTH) && spriteName.empty())
	{
		entry_read_string(CHARACTER_TABLE, ctx->getId(), spriteName, { CHARACTER_KEY_DIR_S_SPRITE });
	}
	if ((ctx->getOrientation() & EAST) && spriteName.empty())
	{
		entry_read_string(CHARACTER_TABLE, ctx->getId(), spriteName, { CHARACTER_KEY_DIR_E_SPRITE });
	}
	if ((ctx->getOrientation() & WEST) && spriteName.empty())
	{
		entry_read_string(CHARACTER_TABLE, ctx->getId(), spriteName, { CHARACTER_KEY_DIR_W_SPRITE });
	}

	if (!spriteName.empty())
	{
		std::vector<std::string> spriteNameArray;
		spriteNameArray.push_back(spriteName);
		return imageDB_get_anim_array(playerContext, spriteNameArray);
	}

	// Try sprite lists
	if (ctx->getOrientation() & NORTH)
	{
		entry_read_list(CHARACTER_TABLE, ctx->getId(), spriteList, { CHARACTER_KEY_DIR_N_SPRITE });
	}
	if ((ctx->getOrientation() & SOUTH) && spriteList.empty())
	{
		entry_read_list(CHARACTER_TABLE, ctx->getId(), spriteList, { CHARACTER_KEY_DIR_S_SPRITE });
	}
	if ((ctx->getOrientation() & EAST) && spriteList.empty())
	{
		entry_read_list(CHARACTER_TABLE, ctx->getId(), spriteList, { CHARACTER_KEY_DIR_E_SPRITE });
	}
	if ((ctx->getOrientation() & WEST) && spriteList.empty())
	{
		entry_read_list(CHARACTER_TABLE, ctx->getId(), spriteList, { CHARACTER_KEY_DIR_W_SPRITE });
	}

	if (!spriteList.empty())
	{
		std::vector<std::string> spriteNameArray;
		for (size_t i = 0; i < spriteList.size(); i++)
		{
			spriteNameArray.push_back(spriteList[i]);
		}

		return imageDB_get_anim_array(playerContext, spriteNameArray);
	}

	// try default sprite file
	if (entry_read_string(CHARACTER_TABLE, ctx->getId(), spriteName, { CHARACTER_KEY_SPRITE }) == true)
	{
		if (!spriteName.empty())
		{
			std::vector<std::string> spriteNameArray;
			spriteNameArray.push_back(spriteName);
			return imageDB_get_anim_array(playerContext, spriteNameArray);
		}
	}

	// try default sprite list
	if (entry_read_list(CHARACTER_TABLE, ctx->getId(), spriteList, { CHARACTER_KEY_SPRITE }) == true)
	{
		std::vector<std::string> spriteNameArray;
		for (size_t i = 0; i < spriteList.size(); i++)
		{
			spriteNameArray.push_back(spriteList[i]);
		}

		return imageDB_get_anim_array(playerContext, spriteNameArray);
	}

	// No sprite data available (yet) for this context; skip silently.
	// This can happen when a context is known before its character data is synced.
	return {};
}

/******************************************************************************
 Draw a single sprite
 if image_file_name is not nullptr, this file is used as an image rather than the normal sprite image
 *****************************************************************************/
static void set_up_sprite(Context *ctx, const std::string & mapName,
		int offsetX, int offsetY, ItemArray &itemArray)
{
	if (ctx->getMap().size() == 0)
	{
		return;
	}
	if (ctx->isInGame() == false)
	{
		return;
	}
	if (ctx->getMap() != mapName)
	{
		return;
	}

	Uint32 currentTime = sdl_get_global_time(screen_sdl_context());

	// Force position when the player has changed map
	bool forcePosition = false;
	if (isMapChanged == true)
	{
		ctx->setAnimationTick(currentTime);
		forcePosition = true;
	}
	// Force position when this context has changed map
	if (ctx->isMapChanged() == true)
	{
		ctx->setAnimationTick(currentTime);
		ctx->setMapChanged(false);
		forcePosition = true;
	}

	if (ctx->getAnimationTick() == 0)
	{
		ctx->setAnimationTick(currentTime);
	}

	// Detect sprite movement, initiate animation
	if ((ctx->isPositionChanged() == true) && (forcePosition == false))
	{
		ctx->setPositionChanged(false);

		/* flip need to remember previous direction to avoid resetting a
		 east -> west flip when a sprite goes to north for instance.
		 On the contrary rotation must not remember previous state, or
		 the rotation will be wrong.
		 Hence the distinction between orientation (no memory) and
		 direction (memory). */
		ctx->setOrientation(0);
		// Compute direction
		if (ctx->getTileX() > ctx->getPreviousTileX())
		{
			ctx->setDirection(ctx->getDirection() & ~WEST);
			ctx->setDirection(ctx->getDirection() | EAST);

			ctx->setOrientation(ctx->getOrientation() | EAST);
		}
		if (ctx->getTileX() < ctx->getPreviousTileX())
		{
			ctx->setDirection(ctx->getDirection() & ~EAST);
			ctx->setDirection(ctx->getDirection() | WEST);

			ctx->setOrientation(ctx->getOrientation() | WEST);
		}
		if (ctx->getTileY() > ctx->getPreviousTileY())
		{
			ctx->setDirection(ctx->getDirection() & ~NORTH);
			ctx->setDirection(ctx->getDirection() | SOUTH);

			ctx->setOrientation(ctx->getOrientation() | SOUTH);
		}
		if (ctx->getTileY() < ctx->getPreviousTileY())
		{
			ctx->setDirection(ctx->getDirection() & ~SOUTH);
			ctx->setDirection(ctx->getDirection() | NORTH);

			ctx->setOrientation(ctx->getOrientation() | NORTH);
		}
	}

	// Select sprite to display
	std::vector<std::shared_ptr<SiAnim>> animArray;

	animArray = select_sprite(ctx);
	if (animArray.size() == 0)
	{
		return;
	}

	// Get position in pixel
	int px = map_t2p_x(ctx->getTileX(), ctx->getTileY(), defaultLayer.get());
	int py = map_t2p_y(ctx->getTileX(), ctx->getTileY(), defaultLayer.get());

	// Get per sprite zoom
	std::string zoomStr;
	double zoom = 1.0;
	if (entry_read_string(CHARACTER_TABLE, ctx->getId(), zoomStr, { CHARACTER_KEY_ZOOM }) == true)
	{
		zoom = std::stod(zoomStr);
	}

	// Align sprite on tile
	int align = 0;
	entry_read_int(CHARACTER_TABLE, ctx->getId(), &align, { CHARACTER_KEY_ALIGN });
	Align spriteAlign = static_cast<Align>(align);
	align_sprite_on_tile(px, py, spriteAlign, *animArray[0], *defaultLayer, zoom);

	// Add Y offset
	int spriteOffsetY = 0;
	entry_read_int(CHARACTER_TABLE, ctx->getId(), &spriteOffsetY, { CHARACTER_KEY_OFFSET_Y });
	py += spriteOffsetY;

	px += offsetX;
	py += offsetY;

	// Set sprite to item
	SdlItem *item = &add_item(itemArray);

	item->setPos(px, py);
	item->setAnimStartTick(ctx->getAnimationTick());
	item->setAnim(animArray);

	// Get rotation configuration
	int angle = 0;
	if ((ctx->getOrientation() & NORTH) && (ctx->getOrientation() & EAST))
	{
		entry_read_int(CHARACTER_TABLE, ctx->getId(), &angle, { CHARACTER_KEY_DIR_NE_ROT });
		item->setAngle(static_cast<double>(angle));
	}
	else if ((ctx->getOrientation() & SOUTH) && (ctx->getOrientation() & EAST))
	{
		entry_read_int(CHARACTER_TABLE, ctx->getId(), &angle, { CHARACTER_KEY_DIR_SE_ROT });
		item->setAngle(static_cast<double>(angle));
	}
	else if ((ctx->getOrientation() & SOUTH) && (ctx->getOrientation() & WEST))
	{
		entry_read_int(CHARACTER_TABLE, ctx->getId(), &angle, { CHARACTER_KEY_DIR_SW_ROT });
		item->setAngle(static_cast<double>(angle));
	}
	else if ((ctx->getOrientation() & NORTH) && (ctx->getOrientation() & WEST))
	{
		entry_read_int(CHARACTER_TABLE, ctx->getId(), &angle, { CHARACTER_KEY_DIR_NW_ROT });
		item->setAngle(static_cast<double>(angle));
	}
	else if (ctx->getOrientation() & NORTH)
	{
		entry_read_int(CHARACTER_TABLE, ctx->getId(), &angle, { CHARACTER_KEY_DIR_N_ROT });
		item->setAngle(static_cast<double>(angle));
	}
	else if (ctx->getOrientation() & SOUTH)
	{
		entry_read_int(CHARACTER_TABLE, ctx->getId(), &angle, { CHARACTER_KEY_DIR_S_ROT });
		item->setAngle(static_cast<double>(angle));
	}
	else if (ctx->getOrientation() & WEST)
	{
		entry_read_int(CHARACTER_TABLE, ctx->getId(), &angle, { CHARACTER_KEY_DIR_W_ROT });
		item->setAngle(static_cast<double>(angle));
	}
	else if (ctx->getOrientation() & EAST)
	{
		entry_read_int(CHARACTER_TABLE, ctx->getId(), &angle, { CHARACTER_KEY_DIR_E_ROT });
		item->setAngle(static_cast<double>(angle));
	}

	// Get flip configuration
	int forceFlip = 0;
	entry_read_int(CHARACTER_TABLE, ctx->getId(), &forceFlip, { CHARACTER_KEY_FORCE_FLIP });

	int moveStatus = ctx->getDirection();
	if (forceFlip == true)
	{
		moveStatus = ctx->getOrientation();
	}

	int flip = 0;
	if (angle == 0)
	{
		if (moveStatus & NORTH)
		{
			entry_read_int(CHARACTER_TABLE, ctx->getId(), &flip, { CHARACTER_KEY_DIR_N_FLIP });
		}
		if (moveStatus & SOUTH)
		{
			entry_read_int(CHARACTER_TABLE, ctx->getId(), &flip, { CHARACTER_KEY_DIR_S_FLIP });
		}
		if (moveStatus & WEST)
		{
			entry_read_int(CHARACTER_TABLE, ctx->getId(), &flip, { CHARACTER_KEY_DIR_W_FLIP });
		}
		if (moveStatus & EAST)
		{
			entry_read_int(CHARACTER_TABLE, ctx->getId(), &flip, { CHARACTER_KEY_DIR_E_FLIP });
		}

		switch (flip)
		{
		case 1:
			item->setFlip(SDL_FLIP_HORIZONTAL);
			break;
		case 2:
			item->setFlip(SDL_FLIP_VERTICAL);
			break;
		case 3:
			item->setFlip(
					static_cast<SDL_RendererFlip>(SDL_FLIP_HORIZONTAL
							| SDL_FLIP_VERTICAL));
			break;
		default:
			item->setFlip(SDL_FLIP_NONE);
		}
	}

	item->setClickLeftCb([ctx]()
	{	cb_select_sprite(ctx->getId());});
	item->setClickRightCb([ctx]()
	{	cb_redo_sprite(ctx->getId());});

	item->setZoomX(zoom * defaultLayer->map_zoom);
	item->setZoomY(zoom * defaultLayer->map_zoom);

	item->setUserPtr(ctx);
}

/*****************************************************************************/
struct MapDrawJob
{
	int sortY = 0;
	int sortX = 0;
	std::function<void(ItemArray &)> emit;
};

struct SpriteRef
{
	Context * ctx = nullptr;
	std::string map;
	int layer = 0;
};

static std::vector<SpriteRef> collect_sprite_refs()
{
	std::vector<SpriteRef> refs;
	Context *ctx = context_get_player();
	context_lock_list();

	while (ctx != nullptr)
	{
		const std::string map = ctx->getMap();
		if (map.empty() == false)
		{
			int layer = 0;
			entry_read_int(CHARACTER_TABLE, ctx->getId(), &layer, { CHARACTER_LAYER });
			refs.push_back({ ctx, map, layer });
		}
		ctx = ctx->m_next;
	}

	context_unlock_list();
	return refs;
}

static void collect_sprite(int layerIndex, const std::string & mapName,
		int offsetX, int offsetY, const std::vector<SpriteRef> & sprites,
		std::vector<MapDrawJob> &jobs)
{
	for (const auto & sprite : sprites)
	{
		if (sprite.layer != layerIndex || sprite.map != mapName)
		{
			continue;
		}

		MapDrawJob job;
		job.sortY = map_t2p_y(sprite.ctx->getTileX(), sprite.ctx->getTileY(), defaultLayer.get()) + offsetY;
		job.sortX = map_t2p_x(sprite.ctx->getTileX(), sprite.ctx->getTileY(), defaultLayer.get()) + offsetX;
		job.emit = [spriteCtx = sprite.ctx, mapName, offsetX, offsetY](ItemArray &itemArray)
		{
			set_up_sprite(spriteCtx, mapName, offsetX, offsetY, itemArray);
		};
		jobs.push_back(std::move(job));
	}
}

/*****************************************************************************/
static void collect_item(int layerIndex, const std::string & mapName,
		int offsetX, int offsetY, std::vector<MapDrawJob> &jobs)
{
	Context *ctx = context_get_player();

	TTF_Font *font = font_get(ctx, WOG_FONT_FILE, WOG_FONT_SIZE);

	std::string layerName;
	layerName = MAP_KEY_LAYER + std::to_string(layerIndex);

	std::vector<std::string> itemId;
	if (entry_get_group_list(MAP_TABLE, mapName, itemId, { layerName, MAP_ENTRY_ITEM_LIST }) == false)
	{
		return;
	}

	for (size_t i = 0; i < itemId.size(); i++)
	{
		int tileX = 0;
		if (entry_read_int(MAP_TABLE, mapName, &tileX, { layerName, MAP_ENTRY_ITEM_LIST, itemId[i], MAP_ITEM_TILE_X }) == false)
		{
			continue;
		}

		int tileY = 0;
		if (entry_read_int(MAP_TABLE, mapName, &tileY, { layerName, MAP_ENTRY_ITEM_LIST, itemId[i], MAP_ITEM_TILE_Y }) == false)
		{
			continue;
		}

		const std::string spriteName = item_get_string(itemId[i], ITEM_SPRITE);
		if (spriteName.empty())
		{
			continue;
		}
		const Align spriteAlign = static_cast<Align>(
				item_get_int(itemId[i], ITEM_ALIGN, 0));
		const int spriteOffsetY = item_get_int(itemId[i], ITEM_OFFSET_Y, 0);

		std::shared_ptr<SiAnim> anim = imageDB_get_anim(ctx, spriteName);

		int x = map_t2p_x(tileX, tileY, defaultLayer.get());
		int y = map_t2p_y(tileX, tileY, defaultLayer.get());
		int sortY = y + offsetY;
		int sortX = x + offsetX;
		// Align on tile
		align_sprite_on_tile(x, y, spriteAlign, *anim, *defaultLayer, 1.0);

		y += spriteOffsetY;
		x += offsetX;
		y += offsetY;

		std::string text;
		if (font != nullptr)
		{
			int quantity = resource_get_quantity(itemId[i]);
			text = std::to_string(quantity);
		}

		MapDrawJob job;
		job.sortY = sortY;
		job.sortX = sortX;
		job.emit = [x, y, anim, zoom = defaultLayer->map_zoom, font, text](ItemArray &itemArray)
		{
			SdlItem *item = &add_item(itemArray);
			item->setPos(x, y);
			item->setAnim(anim);
			item->setZoomX(zoom);
			item->setZoomY(zoom);

			if (font != nullptr)
			{
				item->setText(text);
				item->setFont(font);
			}
		};
		jobs.push_back(std::move(job));
	}
}

/*****************************************************************************/
static void cb_select_map(SdlItem *item)
{
	Context *ctx = context_get_player();

	std::string map = item->getUserString();
	if (map.empty() == true)
	{
		map = ctx->getMap();
	}
	std::string x = std::to_string(item->getUser1());
	std::string y = std::to_string(item->getUser2());

	try
	{
		network_send_action(*(ctx->getConnection()),
				getDataManager().get<std::string>("", CLIENT_CONF_FILE,
				{ CLIENT_KEY_ACTION_SELECT_TILE }), { map, x, y });
	} catch (...)
	{
	}
}

/*****************************************************************************/
static void cb_redo_map(SdlItem *item)
{
	cb_select_map(item);

	const std::string &lastAction = ui_play_get_last_action();
	if (lastAction.size() > 0)
	{
		ui_play_cb_action(lastAction);
	}
}

/*****************************************************************************/
static void cb_over(SdlItem *item)
{
	currentMapX = item->getUser1();
	currentMapY = item->getUser2();
}

/*****************************************************************************/
static void compose_map_button(const MapDrawPart & part, ItemArray &itemArray)
{
	Context *ctx = context_get_player();

	std::shared_ptr<SiAnim> anim;

	try
	{
		anim = imageDB_get_anim(ctx,
				getDataManager().get<std::string>("", CLIENT_CONF_FILE,
				{ CLIENT_KEY_CURSOR_OVER_TILE }));
	} catch (...)
	{
	}

	const layer_t * layer = part.layer;
	int x = 0;
	int y = 0;
	for (y = 0; y < layer->map_h; y++)
	{
		for (x = 0; x < layer->map_w; x++)
		{
			SdlItem *item = &add_item(itemArray);

			item->setPos(map_t2p_x(x, y, layer) + part.offsetX,
					map_t2p_y(x, y, layer) + part.offsetY);
			item->setShape(layer->tile_width, layer->tile_height);
			item->setUser1(x);
			item->setUser2(y);
			item->setUserString(part.name);
			item->setClickLeftCb([item]()
			{	cb_select_map(item);});
			item->setClickRightCb([item]()
			{	cb_redo_map(item);});
			item->setOverCb([item](int x, int y)
			{	cb_over(item);});
			item->setAnimOver(anim);
		}
	}
}

/*****************************************************************************/
static void compose_map_set(int layerIndex, const std::string & mapName,
		const layer_t * baseLayer, int offsetX, int offsetY, ItemArray &itemArray)
{
	Context *ctx = context_get_player();

	std::string layerName = MAP_KEY_LAYER
			+ std::to_string(layerIndex);
	std::vector<std::string> tileSet;
	if (entry_read_list(MAP_TABLE, mapName, tileSet, { layerName, MAP_KEY_SET }) == false)
	{
		return;
	}

	auto layer = map_layer_new(mapName, layerIndex, baseLayer);
	if (layer == nullptr)
	{
		return;
	}

	int x = 0;
	int y = 0;
	for (size_t i = 0; i < tileSet.size(); i++)
	{
		// Skip empty tile
		if (tileSet[i][0] != 0)
		{
			SdlItem *item = &add_item(itemArray);

			item->setPos(map_t2p_x(x, y, layer.get()) + offsetX,
					map_t2p_y(x, y, layer.get()) + offsetY);

			item->setAnim(imageDB_get_anim(ctx, tileSet[i]));
		}

		x++;
		if (x >= layer->map_w)
		{
			x = 0;
			y++;
		}
	}

}

/*****************************************************************************/
static void collect_map_scenery(int layerIndex, const std::string & mapName,
		int offsetX, int offsetY,
		std::vector<MapDrawJob> &jobs,
		ItemArray &itemArray)
{
	Context *ctx = context_get_player();

	std::string layerName = MAP_KEY_LAYER
			+ std::to_string(layerIndex);
	std::vector<std::string> sceneryList;
	if (entry_get_group_list(MAP_TABLE, mapName, sceneryList, { layerName, MAP_KEY_SCENERY }) == false)
	{
		return;
	}

	for (size_t i = 0; i < sceneryList.size(); i++)
	{
		int x = 0;
		int y = 0;
		if (entry_read_int(MAP_TABLE, mapName, &x, { layerName, MAP_KEY_SCENERY, sceneryList[i], MAP_KEY_SCENERY_X }) == false)
		{
			continue;
		}
		if (entry_read_int(MAP_TABLE, mapName, &y, { layerName, MAP_KEY_SCENERY, sceneryList[i], MAP_KEY_SCENERY_Y }) == false)
		{
			continue;
		}

		std::string imageName;
		if (entry_read_string(MAP_TABLE, mapName, imageName, { layerName, MAP_KEY_SCENERY, sceneryList[i], MAP_KEY_SCENERY_IMAGE }) == false)
		{
			continue;
		}

		std::shared_ptr<SiAnim> anim = imageDB_get_anim(ctx, imageName);
		const int px = x + offsetX;
		const int py = y + offsetY;

		// Scenery not full screen (i.e. not at origin 0,0) is treated as
		// character/NPC for sorting order, so it Y-sorts with sprites.
		if ((x != 0) || (y != 0))
		{
			MapDrawJob job;
			job.sortY = py + anim->getHeight();
			job.sortX = px;
			job.emit = [px, py, anim](ItemArray &itemArray)
			{
				SdlItem *item = &add_item(itemArray);
				item->setPos(px, py);
				item->setAnim(anim);
			};
			jobs.push_back(std::move(job));
		}
		else
		{
			SdlItem *item = &add_item(itemArray);
			item->setPos(px, py);
			item->setAnim(anim);
		}
	}
}

/*****************************************************************************/
static void compose_type(int layerIndex, const std::string & mapName,
		const layer_t * baseLayer, int offsetX, int offsetY, ItemArray &itemArray)
{
	if (client_conf_get().show_tile_type == false)
	{
		return;
	}

	Context *ctx = context_get_player();

	std::string layerName = MAP_KEY_LAYER
			+ std::to_string(layerIndex);
	if (entry_exist(MAP_TABLE, mapName, { layerName, MAP_KEY_TYPE }) == false)
	{
		return;
	}

	TTF_Font *font = font_get(ctx, WOG_FONT_FILE, WOG_FONT_SIZE);

	int x = 0;
	int y = 0;
	for (x = 0; x < baseLayer->map_w; x++)
	{
		for (y = 0; y < baseLayer->map_h; y++)
		{
			std::string type;
			if (entry_read_list_index(MAP_TABLE, mapName, type,
					x + y * baseLayer->map_w, { layerName, MAP_KEY_TYPE }) == false)
			{
				continue;
			}

			if (type.empty())
			{
				continue;
			}

			SdlItem *item = &add_item(itemArray);
			item->setText(type);
			item->setFont(font);

			int w = 0;
			int h = 0;
			const SdlSize _sdlStringSize_1 = sdl_get_string_size(item->getFont(), item->getText());
			w = _sdlStringSize_1.w;
			h = _sdlStringSize_1.h;
			item->setPos(map_t2p_x(x, y, baseLayer) + offsetX,
					map_t2p_y(x, y, baseLayer) + offsetY);
			item->setShape(w, h);
		}
	}
}

/******************************************************************************
 Compose select cursor
 *****************************************************************************/
static void compose_select(const std::vector<MapDrawPart> & parts,
		ItemArray &itemArray)
{
	Context *ctx = context_get_player();

	// Tile selection
	std::string cursor_tile = getDataManager().getNoExcept<std::string>("",
			CLIENT_CONF_FILE,
			{ CLIENT_KEY_CURSOR_TILE }, "");

	if (cursor_tile.empty() == false)
	{
		// Show the cursor on any drawn map, including the neighbours in
		// auto_map mode.
		const MapDrawPart * selectionPart = nullptr;
		for (const MapDrawPart & part : parts)
		{
			if (part.name == ctx->getSelectionMap())
			{
				selectionPart = &part;
				break;
			}
		}

		if (selectionPart != nullptr)
		{
			int pos_tx = ctx->getSelectionMapTx();
			int pos_ty = ctx->getSelectionMapTy();

			if (pos_tx != -1 && pos_ty != -1)
			{
				SdlItem *item = &add_item(itemArray);

				item->setAnim(imageDB_get_anim(ctx, cursor_tile));

				// get pixel coordinate from tile coordinate
				int x = map_t2p_x(pos_tx, pos_ty, selectionPart->layer);
				int y = map_t2p_y(pos_tx, pos_ty, selectionPart->layer);
				item->setPos(x + selectionPart->offsetX,
						y + selectionPart->offsetY);
			}
		}
	}

	// Sprite selection

	std::string cursorCharacterDrawScript = getDataManager().getNoExcept<
			std::string>("", CLIENT_CONF_FILE,
	{ CLIENT_KEY_CURSOR_CHARACTER_DRAW_SCRIPT }, "");

	if (cursorCharacterDrawScript.empty() == false)
	{
		Context *selected_context = nullptr;
		selected_context = context_find(ctx->getSelectionContextId());
		if (selected_context == nullptr)
		{
			return;
		}

		SdlItem *item = &add_item(itemArray);

		item->setUserPtr(selected_context);
		item->setUserString(cursorCharacterDrawScript);
	}
}

/******************************************************************************
  In auto_map mode the character's map is drawn together with its eight
  neighbours. Each neighbour is shifted by the size of the character's map.
  *****************************************************************************/
static std::vector<MapDrawPart> compose_get_maps(const Context * context)
{
	std::vector<MapDrawPart> parts;
	if (defaultLayer == nullptr || defaultLayer->active == 0)
	{
		return parts;
	}

	if (auto_map_client_enabled() == false)
	{
		parts.push_back({ context->getMap(), 0, 0, defaultLayer.get(), nullptr });
		return parts;
	}

	int center_x = 0;
	int center_y = 0;
	int center_z = 0;
	if (map_parse_coords(context->getMap(), center_x, center_y, center_z) == false)
	{
		parts.push_back({ context->getMap(), 0, 0, defaultLayer.get(), nullptr });
		return parts;
	}

	const int mapWidth = defaultLayer->map_w * defaultLayer->col_width_total;
	const int mapHeight = defaultLayer->map_h * defaultLayer->row_height_total;
	parts.reserve(9);

	for (int dy = -1; dy <= 1; dy++)
	{
		for (int dx = -1; dx <= 1; dx++)
		{
			const int mx = center_x + dx;
			const int my = center_y + dy;
			const std::string name = map_name_from_coords(mx, my, center_z);
			// Use a stable global origin so crossing a map boundary does not
			// shift every already-visible map/NPC.
			const int offsetX = mx * mapWidth;
			const int offsetY = my * mapHeight;

			if (dx == 0 && dy == 0)
			{
				parts.push_back({ name, offsetX, offsetY, defaultLayer.get(), nullptr });
				continue;
			}

			std::shared_ptr<layer_t> layer;
			{
				std::lock_guard<std::mutex> guard(neighborLayerCacheMutex);
				const auto it = neighborLayerCache.find(name);
				if (it != neighborLayerCache.end())
				{
					layer = it->second;
				}
			}

			if (layer == nullptr)
			{
				auto loaded = map_layer_new(name, DEFAULT_LAYER, nullptr);
				if (loaded == nullptr || loaded->active == 0)
				{
					continue;
				}
				layer = std::shared_ptr<layer_t>(std::move(loaded));
				std::lock_guard<std::mutex> guard(neighborLayerCacheMutex);
				neighborLayerCache[name] = layer;
			}

			parts.push_back({ name, offsetX, offsetY, layer.get(), layer });
		}
	}

	return parts;
}

/*****************************************************************************/
void scr_play_frame_start(Context *context)
{
	ui_play_frame_start();
}

/*****************************************************************************/
void scr_play_init()
{
	static bool observerRegistered = false;
	if (observerRegistered == false)
	{
		file_add_observer(&scrPlayMapObserver);
		observerRegistered = true;
	}

	// Register this character to receive server notifications
	Context *context = context_get_player();
	network_request_start(*(context->getConnection()), context->getId());
	ui_play_init();
}

/*****************************************************************************/
void scr_play_compose(Context *context, ItemArray &itemArray)
{
	if (context->getMap() == "")
	{
		if (context->update_from_file() == false)
		{
			return;
		}
	}

	sdl_clean_key_cb(screen_sdl_context());
	register_wheel_cbs(cb_zoom, cb_unzoom);

	isMapChanged = context->isMapChanged();

	if (isMapChanged == true)
	{
		const std::string map_file_path = MAP_TABLE + "/"
				+ context->getMap();
		network_send_req_file(*(context->getConnection()), map_file_path);

		defaultLayer = map_layer_new(context->getMap(), DEFAULT_LAYER, nullptr);
		{
			std::lock_guard<std::mutex> guard(neighborLayerCacheMutex);
			neighborLayerCache.clear();
		}
	}

	// The map file may still have been in flight on the first compose (async
	// download). Retry until the data is available, otherwise no tiles are drawn.
	if (defaultLayer == nullptr && context->getMap() != "")
	{
		defaultLayer = map_layer_new(context->getMap(), DEFAULT_LAYER, nullptr);
	}

	const std::vector<MapDrawPart> parts = compose_get_maps(context);
	if (parts.empty() == false)
	{ // Make sure map data are available
		const std::vector<SpriteRef> spriteRefs = collect_sprite_refs();
		for (int layerIndex = 0; layerIndex < MAX_LAYER; layerIndex++)
		{
			for (const MapDrawPart & part : parts)
			{
				compose_map_set(layerIndex, part.name, part.layer,
						part.offsetX, part.offsetY, itemArray);
			}

			std::vector<MapDrawJob> mapDrawJobs;
			for (const MapDrawPart & part : parts)
			{
				collect_map_scenery(layerIndex, part.name, part.offsetX,
						part.offsetY, mapDrawJobs, itemArray);
				collect_item(layerIndex, part.name, part.offsetX, part.offsetY, mapDrawJobs);
				collect_sprite(layerIndex, part.name, part.offsetX, part.offsetY, spriteRefs, mapDrawJobs);
			}

			std::sort(mapDrawJobs.begin(), mapDrawJobs.end(),
					[](const MapDrawJob &a, const MapDrawJob &b)
					{
						if (a.sortY != b.sortY)
						{
							return a.sortY < b.sortY;
						}
						return a.sortX < b.sortX;
					});

			for (auto &job : mapDrawJobs)
			{
				job.emit(itemArray);
			}

			for (const MapDrawPart & part : parts)
			{
				compose_type(layerIndex, part.name, part.layer,
						part.offsetX, part.offsetY, itemArray);
			}
		}

		for (const MapDrawPart & part : parts)
		{
			compose_map_button(part, itemArray);
		}
		compose_select(parts, itemArray);
		ui_play_compose(context, itemArray);
	}

	int bg_red = 0;
	int bg_blue = 0;
	int bg_green = 0;
	entry_read_int(MAP_TABLE, context->getMap(), &bg_red, { MAP_KEY_BG_RED });
	entry_read_int(MAP_TABLE, context->getMap(), &bg_blue, { MAP_KEY_BG_BLUE });
	entry_read_int(MAP_TABLE, context->getMap(), &bg_green, { MAP_KEY_BG_GREEN });
	sdl_set_background_color(screen_sdl_context(), bg_red, bg_blue, bg_green, 255);

	std::string old_sfx;
	old_sfx = sfx;
	sfx.clear();

	entry_read_string(MAP_TABLE, context->getMap(), sfx, { MAP_SFX });

	if (old_sfx.empty() == false)
	{
		if (!sfx.empty())
		{
			if (old_sfx != sfx)
			{
				sfx_stop(MUSIC_CHANNEL);
				isMusicPlaying = false;
			}
		}
		else // sfx.empty()
		{
			if (isMusicPlaying)
			{
				sfx_fade_out(MUSIC_CHANNEL, MUSIC_FADE_MS);
				isMusicPlaying = false;
			}
		}
	}

	if ((!sfx.empty()) && (sfx[0] != '\0'))
	{
		if (isMusicPlaying == false)
		{
			if (sfx_play(*(context->getConnection()), sfx,
					MUSIC_CHANNEL, LOOP) != -1)
			{
				isMusicPlaying = true;
			}
			int sfx_volume = SFX_VOLUME_MAX;
			entry_read_int(MAP_TABLE, context->getMap(), &sfx_volume, { MAP_SFX_VOLUME });
			sfx_set_volume(MUSIC_CHANNEL, sfx_volume);
		}
	}
}
