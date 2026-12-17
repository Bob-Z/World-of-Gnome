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

#include "const.h"
#include "DataManager.h"
#include "entry.h"
#include "map.h"
#include "mutex.h"
#include "syntax.h"
#include <cstdio>
#include <string>

// Defined in main_server.cpp / main_client.cpp
DataManager & getDataManager();

/************************************************
  Auto-map names: M<X>_<Y>_<Z>
  ************************************************/
std::string map_name_from_coords(int x, int y, int z)
{
	return "M" + std::to_string(x) + "_" + std::to_string(y) + "_"
			+ std::to_string(z);
}

namespace
{
bool parse_int_part(const std::string & text, size_t begin, size_t end, int & value)
{
	if (begin >= end)
	{
		return false;
	}
	try
	{
		size_t consumed = 0;
		value = std::stoi(text.substr(begin, end - begin), &consumed);
		return consumed == end - begin;
	} catch (...)
	{
		return false;
	}
}
}

/************************************************
  Parse an auto-map name. The legacy two-coordinate form is
  accepted and reported with z = 0.
  ************************************************/
bool map_parse_coords(const std::string & name, int & x, int & y, int & z)
{
	if (name.size() < 2 || name[0] != 'M')
	{
		return false;
	}

	const size_t sep1 = name.find('_', 1);
	if (sep1 == std::string::npos)
	{
		return false;
	}
	const size_t sep2 = name.find('_', sep1 + 1);

	if (sep2 == std::string::npos)
	{
		if (parse_int_part(name, 1, sep1, x)
				&& parse_int_part(name, sep1 + 1, name.size(), y))
		{
			z = 0;
			return true;
		}
		return false;
	}

	const size_t sep3 = name.find('_', sep2 + 1);
	if (sep3 != std::string::npos)
	{
		return false;
	}

	return parse_int_part(name, 1, sep1, x)
			&& parse_int_part(name, sep1 + 1, sep2, y)
			&& parse_int_part(name, sep2 + 1, name.size(), z);
}

/************************************************
 create a layer_t struct to be used by t2p_x and t2p_y
 if layer_index == DEFAULT_LAYER or default_layer is nullptr, default value are filled in filled_layer
 return nullptr on error
 returns an owning unique_ptr (nullptr on error)
 ************************************************/
std::unique_ptr<layer_t> map_layer_new(const std::string &map, int layer_index,
		const layer_t *default_layer)
{
	char layer_name[SMALL_BUF];
	char keyword[SMALL_BUF];
	int tiling_index = 0;
	int more;
	auto layer = std::make_unique<layer_t>();

	layer->active = false;

	if (layer_index != DEFAULT_LAYER && default_layer != nullptr)
	{
		sprintf(layer_name, "%s%d", MAP_KEY_LAYER.c_str(), layer_index);
		if (entry_exist(MAP_TABLE, map, { layer_name, MAP_KEY_SET }) == false)
		{
			return nullptr;
		}

		// Automatic tiling
		layer->col_width[0] = default_layer->col_width[0];
		layer->col_height[0] = default_layer->col_height[0];
		layer->row_width[0] = default_layer->row_width[0];
		layer->row_height[0] = default_layer->row_height[0];

		layer->map_w = default_layer->map_w;
		entry_read_int(MAP_TABLE, map, &layer->map_w, { layer_name, MAP_KEY_WIDTH });

		layer->map_h = default_layer->map_h;
		entry_read_int(MAP_TABLE, map, &layer->map_h, { layer_name, MAP_KEY_HEIGHT });

		layer->tile_width = default_layer->tile_width;
		if (entry_read_int(MAP_TABLE, map, &layer->tile_width, { layer_name, MAP_KEY_TILE_WIDTH }) == true)
		{
			layer->col_width[0] = layer->tile_width;
		}

		layer->tile_height = default_layer->tile_height;
		if (entry_read_int(MAP_TABLE, map, &layer->tile_height, { layer_name, MAP_KEY_TILE_HEIGHT }) == true)
		{
			layer->row_height[0] = layer->tile_height;
		}

		layer->map_zoom = default_layer->map_zoom;
		{
			std::string zoom;
			if (getDataManager().tryGet<std::string>(MAP_TABLE, map,
					{ layer_name, MAP_KEY_SPRITE_ZOOM }, zoom))
			{
				layer->map_zoom = std::stod(zoom);
			}
		}

		layer->row_num = default_layer->row_num;
		layer->col_num = default_layer->col_num;
	}
	else
	{
		if (entry_read_int(MAP_TABLE, map, &layer->map_w, { MAP_KEY_WIDTH }) == false)
		{
			return nullptr;
		}
		if (entry_read_int(MAP_TABLE, map, &layer->map_h, { MAP_KEY_HEIGHT }) == false)
		{
			return nullptr;
		}
		if (entry_read_int(MAP_TABLE, map, &layer->tile_width, { MAP_KEY_TILE_WIDTH }) == false)
		{
			return nullptr;
		}
		if (entry_read_int(MAP_TABLE, map, &layer->tile_height, { MAP_KEY_TILE_HEIGHT }) == false)
		{
			return nullptr;
		}

		// Automatic tiling
		layer->col_width[0] = layer->tile_width;
		layer->col_height[0] = 0;
		layer->row_width[0] = 0;
		layer->row_height[0] = layer->tile_height;

		layer->map_zoom = 1.0;
		{
			std::string zoom;
			if (getDataManager().tryGet<std::string>(MAP_TABLE, map,
					{ MAP_KEY_SPRITE_ZOOM }, zoom))
			{
				layer->map_zoom = std::stod(zoom);
			}
		}

		layer->row_num = 1;
		layer->col_num = 1;
	}

	// Custom tiling
	for (tiling_index = 0; tiling_index < MAX_COL; tiling_index++)
	{
		more = false;

		if (layer_index != DEFAULT_LAYER && default_layer != nullptr)
		{
			if (tiling_index > 0)
			{
				layer->col_width[tiling_index] =
						default_layer->col_width[tiling_index];
				layer->col_height[tiling_index] =
						default_layer->col_height[tiling_index];
			}

			sprintf(keyword, "%s%d", MAP_KEY_COL_WIDTH.c_str(), tiling_index);
			if (entry_read_int(MAP_TABLE, map,
					&layer->col_width[tiling_index], { layer_name, keyword }) == true)
			{
				more = true;
			}
			sprintf(keyword, "%s%d", MAP_KEY_COL_HEIGHT.c_str(), tiling_index);
			if (entry_read_int(MAP_TABLE, map,
					&layer->col_height[tiling_index], { layer_name, keyword }) == true)
			{
				more = true;
			}
		}
		else
		{
			if (tiling_index > 0)
			{
				layer->col_width[tiling_index] = 0;
				layer->col_height[tiling_index] = 0;
			}

			sprintf(keyword, "%s%d", MAP_KEY_COL_WIDTH.c_str(), tiling_index);
			if (entry_read_int(MAP_TABLE, map,
					&layer->col_width[tiling_index], { keyword }) == true)
			{
				more = true;
			}
			sprintf(keyword, "%s%d", MAP_KEY_COL_HEIGHT.c_str(), tiling_index);
			if (entry_read_int(MAP_TABLE, map,
					&layer->col_height[tiling_index], { keyword }) == true)
			{
				more = true;
			}
		}
		if (more)
		{
			if (tiling_index > 0)
			{
				layer->col_num++;
			}
		}
	}

	for (tiling_index = 0; tiling_index < MAX_ROW; tiling_index++)
	{
		more = false;

		if (layer_index != DEFAULT_LAYER && default_layer != nullptr)
		{
			if (tiling_index > 0)
			{
				layer->row_width[tiling_index] =
						default_layer->row_width[tiling_index];
				layer->row_height[tiling_index] =
						default_layer->row_height[tiling_index];
			}

			sprintf(keyword, "%s%d", MAP_KEY_ROW_WIDTH.c_str(), tiling_index);
			if (entry_read_int(MAP_TABLE, map,
					&layer->row_width[tiling_index], { layer_name, keyword }) == true)
			{
				more = true;
			}
			sprintf(keyword, "%s%d", MAP_KEY_ROW_HEIGHT.c_str(), tiling_index);
			if (entry_read_int(MAP_TABLE, map,
					&layer->row_height[tiling_index], { layer_name, keyword }) == true)
			{
				more = true;
			}
		}
		else
		{
			if (tiling_index > 0)
			{
				layer->row_width[tiling_index] = 0;
				layer->row_height[tiling_index] = 0;
			}

			sprintf(keyword, "%s%d", MAP_KEY_ROW_WIDTH.c_str(), tiling_index);
			if (entry_read_int(MAP_TABLE, map,
					&layer->row_width[tiling_index], { keyword }) == true)
			{
				more = true;
			}
			sprintf(keyword, "%s%d", MAP_KEY_ROW_HEIGHT.c_str(), tiling_index);
			if (entry_read_int(MAP_TABLE, map,
					&layer->row_height[tiling_index], { keyword }) == true)
			{
				more = true;
			}
		}
		if (more)
		{
			if (tiling_index > 0)
			{
				layer->row_num++;
			}
		}
	}

	for (tiling_index = 0, layer->col_width_total = 0;
			tiling_index < layer->col_num; tiling_index++)
	{
		layer->col_width_total += layer->col_width[tiling_index];
	}
	for (tiling_index = 0, layer->col_height_total = 0;
			tiling_index < layer->col_num; tiling_index++)
	{
		layer->col_height_total += layer->col_height[tiling_index];
	}
	for (tiling_index = 0, layer->row_width_total = 0;
			tiling_index < layer->row_num; tiling_index++)
	{
		layer->row_width_total += layer->row_width[tiling_index];
	}
	for (tiling_index = 0, layer->row_height_total = 0;
			tiling_index < layer->row_num; tiling_index++)
	{
		layer->row_height_total += layer->row_height[tiling_index];
	}

	layer->active = true;

	return layer;
}

/************************************************
 Delete a layer_t struct created by map_layer_new
 ************************************************/
/******************************************************************************
 Convert tiles coordinates into pixels coordinates
 *****************************************************************************/
int map_t2p_x(int x, int y, const layer_t *layer)
{
	int i;
	int res;

	res = (x / layer->col_num) * layer->col_width_total;

	for (i = 0; i < x % layer->col_num; i++)
	{
		res += layer->col_width[i];
	}

	res += (y / layer->row_num) * layer->row_width_total;

	for (i = 0; i < y % layer->row_num; i++)
	{
		res += layer->row_width[i];
	}

	return res;
}

/******************************************************************************
 Convert tiles coordinates into pixels coordinates
 *****************************************************************************/
int map_t2p_y(int x, int y, const layer_t *layer)
{
	int i;
	int res;

	res = (x / layer->col_num) * layer->col_height_total;

	for (i = 0; i < x % layer->col_num; i++)
	{
		res += layer->col_height[i];
	}

	res += (y / layer->row_num) * layer->row_height_total;

	for (i = 0; i < y % layer->row_num; i++)
	{
		res += layer->row_height[i];
	}

	return res;
}
