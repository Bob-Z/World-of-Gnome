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

#include "client_server.h"
#include "file.h"
#include "log.h"
#include "syntax.h"
#include <map>
#include <mutex>
#include <SDL_mixer.h>
#include <SDL_rwops.h>
#include <string>

static std::map<std::string, Mix_Chunk*> g_SoundList;
// sfx_play can be reached from the render thread and from effect scripts
// running on the network receive thread.
static std::mutex g_SoundListMutex;

/*****************************************************************************/
int sfx_play(Connection & connection, const std::string & fileName, int channel, int loops)
{
	std::lock_guard<std::mutex> guard(g_SoundListMutex);

	auto iter = g_SoundList.find(fileName);

	if (iter != g_SoundList.end())
	{
		return Mix_PlayChannel(channel, iter->second, loops);
	}

	const std::string tableFilename = SFX_TABLE + "/" + fileName;
	const std::string fullName = base_directory + "/" + tableFilename;

	file_lock(tableFilename);

	SDL_RWops * fileDesc = SDL_RWFromFile(fullName.c_str(), "r");
	if (fileDesc == nullptr)
	{
		std::string errorText = std::string("sfx_play: cannot open ") + fullName;
		ERR_DESIGN(errorText);
		file_update(&connection, tableFilename);
		file_unlock(tableFilename);
		return -1;
	}

	Mix_Chunk * chunk = Mix_LoadWAV_RW(fileDesc, 1);
	if (chunk == nullptr)
	{
		std::string l_Err = std::string("sfx_play: cannot read ") + fullName;
		ERR_DESIGN(l_Err);
		file_update(&connection, tableFilename);
		file_unlock(tableFilename);
		return -1;
	}

	g_SoundList[fileName] = chunk;

	file_unlock(tableFilename);

	return Mix_PlayChannel(channel, chunk, loops);
}

/*****************************************************************************/
void sfx_stop(int channel)
{
	Mix_HaltChannel(channel);
}

/*****************************************************************************/
void sfx_fade_out(int channel, int ms)
{
	Mix_FadeOutChannel(channel, ms);
}

/*****************************************************************************/
void sfx_set_volume(int channel, int volumePerCent)
{
	Mix_Volume(channel, volumePerCent * MIX_MAX_VOLUME / 100);
}
