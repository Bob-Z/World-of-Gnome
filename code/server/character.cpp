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

#include "character.h"

#include "action.h"
#include "auto_map.h"
#include "client_server.h"
#include "const.h"
#include "context_server.h"
#include "Context.h"
#include "global.h"
#include "log.h"
#include "map_server.h"
#include "network_server.h"
#include "npc.h"
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <entry.h>
#include <file.h>
#include <stdlib.h>
#include <string>
#include <syntax.h>
#include <util.h>
#include <vector>

/*********************************************
 Send playable character templates
 *********************************************/
void character_playable_send_list(Connection &connection)
{
	std::string marquee;
	DIR *dir;
	struct dirent *ent;

	// Read all files in character template directory
	const std::string file_path = base_directory + "/"
			+ CHARACTER_TEMPLATE_TABLE;

	dir = opendir(file_path.c_str());
	if (dir == nullptr)
	{
		return;
	}

	std::vector<std::string> array;

	while ((ent = readdir(dir)) != nullptr)
	{
		// skip hidden file
		if (ent->d_name[0] == '.')
		{
			continue;
		}

		if (entry_read_string(CHARACTER_TEMPLATE_TABLE, ent->d_name, marquee, { CHARACTER_KEY_MARQUEE }) == true)
		{
			if (marquee[0] == '\0')
			{
				continue;
			}
		}
		else
		{
			std::vector<std::string> marquee_list;
			if (entry_read_list(CHARACTER_TEMPLATE_TABLE, ent->d_name,
					marquee_list, { CHARACTER_KEY_MARQUEE }) == false)
			{
				LOG_DESIGN(std::string(ent->d_name) + " has no marquee");
				continue;
			}
			if (marquee_list[0][0] == '\0')
			{
				continue;
			}
		}

		// add file name to network frame
		array.push_back(std::string(ent->d_name));
	}

	closedir(dir);

	network_send_playable_character(connection, array);
}

/*****************************************************************************/
void character_user_send(Connection &connection, const std::string &id)
{
	std::string type;
	std::string name;

	if (entry_read_string(CHARACTER_TABLE, id, type, { CHARACTER_KEY_TYPE }) == false)
	{
		ERR("Cannot read CHARACTER_KEY_TYPE for character " + id);
		return;
	}

	if (entry_read_string(CHARACTER_TABLE, id, name, { CHARACTER_KEY_NAME }) == false)
	{
		ERR("Cannot read CHARACTER_KEY_NAME for character " + id);
		return;
	}

	LOG("Sending character " + id + " to user " + connection.getUserName());

	network_send_user_character(connection, id, type, name);
}

/*****************************************************************************/
void character_user_send_list(Connection &connection)
{
	std::vector<std::string> characterList;

	try
	{
		characterList = getDataManager().get<std::vector<std::string>>(
				USERS_TABLE, connection.getUserName(),
				{ USERS_CHARACTER_LIST });
	} catch (...)
	{
		LOG_USER("No character available for user " + connection.getUserName());
		return;
	}

	for (auto &name : characterList)
	{
		character_user_send(connection, name);
	}
}

/*****************************
 Disconnect a character.
 This kill a NPC AI thread
 return -1 if fails
 *****************************/
int character_disconnect(const char *id)
{
	Context *ctx;

	LOG("Disconnecting " + std::string(id));

	ctx = context_find(id);
	if (ctx == nullptr)
	{
		return -1;
	}

	ctx->setInGame(false);
	if (ctx->getConnection() != nullptr)
	{
		ctx->getConnection()->setConnected(false);
	}
	context_spread(ctx);

	if (ctx->isNpcActive())
	{
		ctx->wakeUp();
	}

	return 0;
}
/*****************************
 Kick a character out of the game
 It does not disconnect it.
 An NPC could re pop from an out of game state.
 A player can go back in game after choosing a new character id
 return -1 if fails
 *****************************/
int character_out_of_game(const char *id)
{
	Context *ctx;

	ERR("Kicking " + std::string(id) + " out of the game");

	ctx = context_find(id);
	ctx->setInGame(false);
	context_spread(ctx);

	if (ctx->isNpcActive())
	{
		ctx->wakeUp();
	}

	return 0;
}

/******************************************************
 Create a new character based on the specified template
 return the id of the newly created character
 the returned string MUST BE FREED by caller
 return nullptr if fails
 *******************************************************/
std::pair<bool, std::string> character_create_from_template(Context *ctx,
		const char *my_template, const char *map, int layer, int x, int y)
{
	const std::pair<bool, std::string> new_id = file_new(
			CHARACTER_TABLE);

	if (file_copy(CHARACTER_TEMPLATE_TABLE, my_template, CHARACTER_TABLE,
			new_id.second) == false)
	{
		file_delete(CHARACTER_TABLE, new_id.second);
		return std::pair<bool, std::string>
		{ false, "" };
	}

// Check if new character is allowed to be created here
	if (map_check_tile(ctx, new_id.second.c_str(), map, layer, x, y) == 0)
	{
		entry_destroy(CHARACTER_TABLE, new_id.second);
		file_delete(CHARACTER_TABLE, new_id.second);

		return std::pair<bool, std::string>
		{ false, "" };
	}

	if (entry_write_string(CHARACTER_TABLE, new_id.second, map, { CHARACTER_KEY_MAP }) == false)
	{
		entry_destroy(CHARACTER_TABLE, new_id.second);
		file_delete(CHARACTER_TABLE, new_id.second);
		return std::pair<bool, std::string>
		{ false, "" };
	}

	if (entry_write_int(CHARACTER_TABLE, new_id.second, x, { CHARACTER_KEY_TILE_X }) == false)
	{
		entry_destroy(CHARACTER_TABLE, new_id.second);
		file_delete(CHARACTER_TABLE, new_id.second);
		return std::pair<bool, std::string>
		{ false, "" };
	}

	if (entry_write_int(CHARACTER_TABLE, new_id.second, y, { CHARACTER_KEY_TILE_Y }) == false)
	{
		entry_destroy(CHARACTER_TABLE, new_id.second);
		file_delete(CHARACTER_TABLE, new_id.second);
		return std::pair<bool, std::string>
		{ false, "" };
	}

	if (layer != -1)
	{
		if (entry_write_int(CHARACTER_TABLE, new_id.second, layer, { CHARACTER_LAYER }) == false)
		{
			entry_destroy(CHARACTER_TABLE, new_id.second);
			file_delete(CHARACTER_TABLE, new_id.second);
			return std::pair<bool, std::string>
			{ false, "" };
		}
	}

	return new_id;
}

/***********************************************************************
 ***********************************************************************/
static void execute_aggro(Context *agressor, const Context &target,
		const std::string &script, int aggro_dist)
{
	int dist;
	const char *param[] =
	{ nullptr, nullptr, nullptr };

	dist = agressor->tileDistance(target);

	if (dist <= aggro_dist)
	{
		param[1] = "1";
	}
	else
	{
		param[1] = "0";
	}

	param[0] = target.getId().c_str();
	param[2] = nullptr;

	std::vector<std::string> params;
	int i = 0;
	while (param[i] != nullptr)
	{
		params.push_back(std::string(param[i]));
		i++;
	}

	action_execute_script(agressor, script, params);
}

/***********************************************************************
 Call aggro script for each context in every NPC context aggro dist
 ***********************************************************************/
void character_update_aggro(Context *agressor)
{
	Context *target = nullptr;
	Context *npc = nullptr;
	int aggro_dist;
	std::string aggro_script;

	if (agressor == nullptr)
	{
		return;
	}

	if (agressor->getMap() == "")
	{
		return;
	}

	if (agressor->getId() == "")
	{
		return;
	}

// If the current context is an NPC it might be an aggressor: compute its aggro
	if (character_get_npc(agressor->getId()))
	{
		if (entry_read_int(CHARACTER_TABLE, agressor->getId(),
				&aggro_dist, { CHARACTER_KEY_AGGRO_DIST }) == true)
		{
			if (entry_read_string(CHARACTER_TABLE, agressor->getId(),
					aggro_script, { CHARACTER_KEY_AGGRO_SCRIPT }) == true)
			{
				target = context_get_first();

				while (target != nullptr)
				{
					// Skip current context
					if (agressor == target)
					{
						target = target->m_next;
						continue;
					}
					if (target->getId() == "")
					{
						target = target->m_next;
						continue;
					}
					if (target->getMap() == "")
					{
						target = target->m_next;
						continue;
					}

					// Skip if not on the same map
					if (agressor->getMap() != target->getMap())
					{
						target = target->m_next;
						continue;
					}
					execute_aggro(agressor, *target, aggro_script, aggro_dist);
					target = target->m_next;
				}
			}
		}
	}

// Compute aggro of all other NPC to the current context
	target = agressor;
	npc = context_get_first();

	while (npc != nullptr)
	{
		// Skip current context
		if (target == npc)
		{
			npc = npc->m_next;
			continue;
		}
		if (npc->getId() == "")
		{
			npc = npc->m_next;
			continue;
		}
		if (npc->getMap() == "")
		{
			npc = npc->m_next;
			continue;
		}
		if (npc->isNpc() == false)
		{
			npc = npc->m_next;
			continue;
		}
		// Skip if not on the same map
		if (npc->getMap() != target->getMap())
		{
			npc = npc->m_next;
			continue;
		}

		if (entry_read_int(CHARACTER_TABLE, npc->getId(), &aggro_dist, { CHARACTER_KEY_AGGRO_DIST }) == false)
		{
			npc = npc->m_next;
			continue;
		}
		if (entry_read_string(CHARACTER_TABLE, npc->getId(), aggro_script, { CHARACTER_KEY_AGGRO_SCRIPT }) == false)
		{
			npc = npc->m_next;
			continue;
		}

		execute_aggro(npc, *target, aggro_script, aggro_dist);

		npc = npc->m_next;
	}
}
/*************************************************************
 *************************************************************/
static void do_set_pos(Context *ctx, const std::string &map, int x, int y,
		bool change_map)
{
	ctx->setMap(map);
	ctx->setTile(x, y);

	entry_write_string(CHARACTER_TABLE, ctx->getId(), map, { CHARACTER_KEY_MAP });
	entry_write_int(CHARACTER_TABLE, ctx->getId(), x, { CHARACTER_KEY_TILE_X });
	entry_write_int(CHARACTER_TABLE, ctx->getId(), y, { CHARACTER_KEY_TILE_Y });

	context_spread(ctx);
	if (change_map == true)
	{
		context_request_other_context(ctx);
	}
}

/*************************************************************
 Move every context on the same coordinate as platform context
 *************************************************************/
static void platform_move(Context *platform, const std::string &map, int x,
		int y, bool change_map)
{
	Context *current = context_get_first();
	int is_platform;

	if (entry_read_int(CHARACTER_TABLE, platform->getId(), &is_platform, { CHARACTER_KEY_PLATFORM }) == false)
	{
		return;
	}

	if (!is_platform)
	{
		return;
	}

	while (current)
	{
		if (current == platform)
		{
			current = current->m_next;
			continue;
		}
		if ((platform->getTileX() == current->getTileX())
				&& (platform->getTileY() == current->getTileY())
				&& (platform->getMap() == current->getMap()))
		{
			do_set_pos(current, map, x, y, change_map);
		}
		current = current->m_next;
	}
}

/******************************************************
 return 0 if new position OK or if position has not changed.
 return -1 if the position was not set (because tile not allowed or out of bound)
 ******************************************************/
int character_set_pos(Context *ctx, const std::string &map, int x, int y)
{
	std::vector<std::string> event_id;
	std::string script;
	std::vector<std::string> param;
	bool change_map = false;
	int width = x + 1;
	int height = y + 1;
	int warpx = 0;
	int warpy = 0;
	int ctx_layer = 0;
	char layer_name[SMALL_BUF];
	int ret_value;
	int layer;

	if (ctx == nullptr)
	{
		return -1;
	}

// Do nothing if no move
	if ((ctx->getMap() == map) && (ctx->getTileX() == x)
			&& (ctx->getTileY() == y))
	{
		return 0;
	}

	// In auto_map mode a character may only appear on an existing map.
	// Create the destination map and its neighbours when needed.
	auto_map_ensure(ctx, map);

	ctx_layer = 0;
	entry_read_int(CHARACTER_TABLE, ctx->getId(), &ctx_layer, { CHARACTER_LAYER });
	sprintf(layer_name, "%s%d", MAP_KEY_LAYER.c_str(), ctx_layer);

	entry_read_int(MAP_TABLE, map, &width, { MAP_KEY_WIDTH });
	entry_read_int(MAP_TABLE, map, &height, { MAP_KEY_HEIGHT });
	entry_read_int(MAP_TABLE, map, &warpx, { MAP_KEY_WARP_X });
	entry_read_int(MAP_TABLE, map, &warpy, { MAP_KEY_WARP_Y });

// Offscreen script
	entry_read_string(MAP_TABLE, map, script, { MAP_OFFSCREEN });
	if (!script.empty() && (x < 0 || y < 0 || x >= width || y >= height))
	{
		std::vector<std::string> params;
		params.push_back(std::to_string(x));
		params.push_back(std::to_string(y));

		ret_value = action_execute_script(ctx, script, params);

		return ret_value;
	}
	if (script.empty() == false)
	{
	}

// Coordinates warping
	if (x < 0)
	{
		if (warpy == 0)
		{
			return -1;
		}
		x = width - 1;
	}
	if (y < 0)
	{
		if (warpy == 0)
		{
			return -1;
		}
		y = height - 1;
	}
	if (x >= width)
	{
		if (warpx == 0)
		{
			return -1;
		}
		x = 0;
	}
	if (y >= height)
	{
		if (warpy == 0)
		{
			return -1;
		}
		y = 0;
	}

// Check if this character is allowed to go to the target tile
	layer = ctx_layer;
	while (layer >= 0)
	{
		ret_value = map_check_tile(ctx, ctx->getId().c_str(), map, layer, x, y);
		// not allowed
		if (ret_value == 0)
		{
			return -1;
		}
		// allowed
		if (ret_value == 1)
		{
			break;
		}
		layer--;
	}

	if (layer < 0)
	{
		return -1;
	}

	if (ctx->getMap() != map)
	{
		change_map = true;
	}

// If this character is a platform, move all characters on it
	platform_move(ctx, map, x, y, change_map);

	do_set_pos(ctx, map, x, y, change_map);

	event_id = map_get_event(map, ctx_layer, x, y);

	{
		for (size_t i = 0; i < event_id.size(); i++)
		{
			script.clear();
			if (entry_read_string(MAP_TABLE, map, script, { layer_name, MAP_ENTRY_EVENT_LIST, event_id[i], MAP_EVENT_SCRIPT }) == true)
			{
				entry_read_list(MAP_TABLE, map, param, { layer_name, MAP_ENTRY_EVENT_LIST, event_id[i], MAP_EVENT_PARAM });
			}
			else if (entry_read_string(MAP_TABLE, map, script, { MAP_ENTRY_EVENT_LIST, event_id[i], MAP_EVENT_SCRIPT }) == true)
			{
				entry_read_list(MAP_TABLE, map, param, { MAP_ENTRY_EVENT_LIST, event_id[i], MAP_EVENT_PARAM });
			}

			if (script.empty())
			{
				continue;
			}

			std::vector<std::string> params;
			int k = 0;
			if (!param.empty())
			{
				while (k < (int)param.size())
				{
					params.push_back(param[k]);
					k++;
				}
			}
			action_execute_script(ctx, script, params);
			param.clear();
		}
	}

	character_update_aggro(ctx);
	return 0;
}

/*********************************************************
 Set NPC to the value passed.
 If the value is != 0 , the NPC is instantiated
 return -1 on error
 *********************************************************/
int character_set_npc(const char *id, int npc)
{
	if (entry_write_int(CHARACTER_TABLE, id, npc, { CHARACTER_KEY_NPC }) == false)
	{
		return -1;
	}

	if (npc)
	{
		instantiate_npc(id);
	}

	return 0;
}

/*********************************************************
 Get NPC value.
 return 0 if not NPC
 return 1 if NPC
 *********************************************************/
int character_get_npc(const std::string &id)
{
	int npc;

	if (entry_read_int(CHARACTER_TABLE, id, &npc, { CHARACTER_KEY_NPC }) == false)
	{
		return 0;
	}

	return npc;
}

/*********************************************************
 return -1 if error
 *********************************************************/
int character_set_portrait(const char *id, const char *portrait)
{
	Context *ctx;

	if (entry_write_string(CHARACTER_TABLE, id, portrait, { CHARACTER_KEY_PORTRAIT }) == false)
	{
		return -1;
	}

	ctx = context_find(id);
	network_send_character_file(ctx);

	return true;
}

/*********************************************************
 Get character portrait.
 must be freed
 *********************************************************/
std::string character_get_portrait(const char *id)
{
	std::string portrait;

	if (entry_read_string(CHARACTER_TABLE, id, portrait, { CHARACTER_KEY_PORTRAIT }) == false)
	{
		return std::string();
	}

	return portrait;
}

/*********************************************************
 Set AI script name
 return -1 on error
 *********************************************************/
int character_set_ai_script(const char *id, const char *script_name)
{
	if (entry_write_string(CHARACTER_TABLE, id, script_name, { CHARACTER_KEY_AI }) == false)
	{
		return -1;
	}

	return 0;
}

/*********************************************************
 Wake-up NPC. Execute it's AI script immediately
 return -1 on error
 *********************************************************/
int character_wake_up(const char *id)
{
	Context *ctx = nullptr;

	ctx = context_find(id);

// Wake up NPC
	ctx->setNextExecutionTick(0);
	ctx->wakeUp();

	return 0;
}

/***********************************
 Write a new filename in a character's sprite list
 return false on error
 ***********************************/
int character_set_sprite(const char *id, int index, const char *filename)
{
	if (id == nullptr || filename == nullptr)
	{
		return false;
	}

	if (entry_write_list_index(CHARACTER_TABLE, id, filename, index, { CHARACTER_KEY_SPRITE }) == false)
	{
		return false;
	}

	return true;
}

/******************************************************************************
 Write a new filename in a character's sprite direction list
 return false on error
 *****************************************************************************/
int character_set_sprite_dir(const std::string &id, const std::string &dir,
		int index, const std::string &filename)
{
	std::string key;

	if (id.size() == 0 || filename.size() == 0 || dir.size() == 0)
	{
		return false;
	}

	switch (dir[0])
	{
	case 'N':
	case 'n':
		key = CHARACTER_KEY_DIR_N_SPRITE;
		break;
	case 'S':
	case 's':
		key = CHARACTER_KEY_DIR_S_SPRITE;
		break;
	case 'W':
	case 'w':
		key = CHARACTER_KEY_DIR_W_SPRITE;
		break;
	case 'E':
	case 'e':
		key = CHARACTER_KEY_DIR_E_SPRITE;
		break;
	default:
		return false;
		break;
	}

	if (entry_write_list_index(CHARACTER_TABLE, id, filename,
			index, { key }) == false)
	{
		return false;
	}

	return true;
}

/***********************************
 Write a new filename in a character's moving sprite list
 return false on error
 ***********************************/
int character_set_sprite_move(const char *id, const char *dir, int index,
		const char *filename)
{
	std::string key;

	if (id == nullptr || filename == nullptr || dir == nullptr)
	{
		return false;
	}

	switch (dir[0])
	{
	case 'N':
	case 'n':
		key = CHARACTER_KEY_MOV_N_SPRITE;
		break;
	case 'S':
	case 's':
		key = CHARACTER_KEY_MOV_S_SPRITE;
		break;
	case 'W':
	case 'w':
		key = CHARACTER_KEY_MOV_W_SPRITE;
		break;
	case 'E':
	case 'e':
		key = CHARACTER_KEY_MOV_E_SPRITE;
		break;
	default:
		return false;
		break;
	}

	if (entry_write_list_index(CHARACTER_TABLE, id, filename, index, { key }) == false)
	{
		return false;
	}

	return true;
}

/***********************************
 Broadcast character file to other context
 ***********************************/
void character_broadcast(const char *character)
{
	context_broadcast_character(character);
}
