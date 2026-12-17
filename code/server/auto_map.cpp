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

#include "auto_map.h"

#include "action.h"
#include "client_server.h"
#include "Context.h"
#include "DataManager.h"
#include "entry.h"
#include "global.h"
#include "LockGuard.h"
#include "log.h"
#include "lua_script.h"
#include "map.h"
#include "mutex.h"
#include "syntax.h"
#include <filesystem>
#include <memory>
#include <string>

namespace
{
const std::string SERVER_CONF_FILE { "server.json" };
constexpr int MAX_MAP_SIZE = 1024;

bool enabled = false;
int mapSize = 0;
std::string createScript;
Lock vmLock;
lua_State * vm = nullptr;
// The Lua bindings need a Context; give them a private one whose id is set
// to the character that triggered the creation before each script call.
std::unique_ptr<Context> vmContext;

/*****************************************************************************/
bool map_exists(const std::string & name)
{
	return entry_exist(MAP_TABLE, name, { MAP_KEY_WIDTH });
}

/*****************************************************************************/
bool create_map(const std::string & name, int x, int y, int z, Context * context)
{
	if (vm == nullptr || vmContext == nullptr)
	{
		return false;
	}

	vmContext->setId(context->getId());

	const std::vector<std::string> params =
	{ name, std::to_string(x), std::to_string(y), std::to_string(z),
			std::to_string(mapSize) };
	const int result = lua_execute_script(vm, vmLock, createScript, params);
	if (result < 0)
	{
		ERR_DESIGN("auto_map: could not create map " + name + " with script "
				+ createScript);
		return false;
	}

	LOG_DESIGN("auto_map: created map " + name);
	return true;
}
}

/*****************************************************************************/
void auto_map_init()
{
	enabled = false;
	mapSize = 0;
	createScript.clear();

	int size = 0;
	std::string script;
	DataManager & dataManager = getDataManager();

	if (dataManager.tryGet<int>("", SERVER_CONF_FILE,
			{ "auto_map", "map_size" }, size) == false
			|| size <= 0 || size > MAX_MAP_SIZE)
	{
		return;
	}
	if (dataManager.tryGet<std::string>("", SERVER_CONF_FILE,
			{ "auto_map", "create_map_script" }, script) == false
			|| script.empty())
	{
		return;
	}

	const std::string scriptPath = base_directory + "/" + SCRIPT_TABLE + "/"
			+ script;
	if (std::filesystem::exists(scriptPath) == false)
	{
		ERR_USER("auto_map: create_map_script not found: " + scriptPath);
		return;
	}

	vmContext = std::make_unique<Context>();
	vm = action_new_lua_vm(vmContext.get());
	if (vm == nullptr)
	{
		ERR_USER("auto_map: could not create Lua VM");
		vmContext.reset();
		return;
	}

	mapSize = size;
	createScript = script;
	enabled = true;

	LOG_USER("auto_map enabled (map_size=" + std::to_string(mapSize)
			+ ", script=" + createScript + ")");
}

/*****************************************************************************/
bool auto_map_enabled()
{
	return enabled;
}

/*****************************************************************************/
int auto_map_get_map_size()
{
	return mapSize;
}

/*****************************************************************************/
void auto_map_ensure(Context * context, const std::string & map)
{
	if (enabled == false || context == nullptr)
	{
		return;
	}

	int center_x = 0;
	int center_y = 0;
	int center_z = 0;
	if (map_parse_coords(map, center_x, center_y, center_z) == false)
	{
		// Hand-made maps (e.g. C0, inn, ...) are not managed by auto_map.
		return;
	}

	LockGuard guard(vmLock);

	for (int dy = -1; dy <= 1; dy++)
	{
		for (int dx = -1; dx <= 1; dx++)
		{
			const int x = center_x + dx;
			const int y = center_y + dy;
			const std::string name = map_name_from_coords(x, y, center_z);
			if (map_exists(name) == true)
			{
				continue;
			}
			create_map(name, x, y, center_z, context);
		}
	}
}
