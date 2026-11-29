/*
 World of Gnome is a 2D multiplayer role playing game.
 Copyright (C) 2016-2020 carabobz@gmail.com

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

#include "Context.h"
#include "font.h"

#include "client_server.h"
#include "file.h"
#include <SDL2/SDL.h>
#include <string>
#include <unordered_map>

namespace
{
// A font file can be requested at several sizes (e.g. the login title and
// its body text). Key the cache by both file name and size, otherwise the
// first size requested wins for every later call.
std::unordered_map<std::string, TTF_Font *> font_list;

std::string cache_key(const std::string & filename, int size)
{
	return filename + "#" + std::to_string(size);
}
}

/*****************************************************************************/
TTF_Font * font_get(Context * ctx, const std::string & filename, int size)
{
	TTF_Font * font = nullptr;

	file_lock(filename);

	const std::string key = cache_key(filename, size);
	auto iter = font_list.find(key);
	if (iter != font_list.end())
	{
		font = iter->second;
		file_unlock(filename);
		return font;
	}

	font = TTF_OpenFont((base_directory + "/" + filename).c_str(), size);

	if (font == nullptr)
	{
		// Before the first connection the client directory may be empty.
		// A copy of the font is installed next to the binary at build time.
		char * basePath = SDL_GetBasePath();
		if (basePath != nullptr)
		{
			font = TTF_OpenFont((std::string(basePath) + filename).c_str(), size);
			SDL_free(basePath);
		}
	}

	if (font != nullptr)
	{
		font_list[key] = font;
		file_unlock(filename);
		return font;
	}

	file_update(ctx->getConnection(), filename);

	file_unlock(filename);

	return nullptr;
}
