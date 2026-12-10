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

/* This manage an image data base */

#include "screen.h"
#include "imageDB.h"

#include "client_server.h"
#include "Context.h"
#include "file.h"

#include "LockGuard.h"
#include "log.h"
#include "mutex.h"
#include "reader.h"
#include "sdl.h"
#include "syntax.h"
#include <memory>
#include <string>
#include <vector>

static Lock imageDbLock;

static std::map<std::string, std::shared_ptr<SiAnim>> imageArray;

static std::shared_ptr<SiAnim> & default_anim()
{
	static std::shared_ptr<SiAnim> anim = sdl_get_minimal_anim(screen_sdl_context());
	return anim;
}

/*****************************************************************************/
static std::shared_ptr<SiAnim> image_load(const std::string &fileName)
{
	const std::string filePath = base_directory + "/" + fileName;

	return anim_load(screen_sdl_context(), filePath);
}

/*****************************************************************************/
std::shared_ptr<SiAnim> imageDB_get_anim(Context *context,
		const std::string &imageName)
{
	const std::string fileName = IMAGE_TABLE + "/" + imageName;

	LockGuard guard(imageDbLock);

	// Search for a previously loaded anim
	auto iter = imageArray.find(fileName);
	if (iter != imageArray.end())
	{
		return iter->second;
	}

	// Try to load from a file
	file_lock(fileName);

	auto anim = image_load(fileName);

	if (anim != nullptr)
	{
		imageArray[fileName] = anim;
		file_unlock(fileName);
		return anim;
	}

	// Request an update to the server
	file_update(context->getConnection(), fileName);

	file_unlock(fileName);

	return default_anim();
}

/*****************************************************************************/
std::vector<std::shared_ptr<SiAnim>> imageDB_get_anim_array(Context *context,
		const std::vector<std::string> &imageNameArray)
{
	std::vector<std::shared_ptr<SiAnim>> animArray;

	for (auto &&imageName : imageNameArray)
	{
		animArray.push_back(imageDB_get_anim(context, imageName));
	}

	return animArray;
}

/*****************************************************************************/
void image_DB_remove(const std::string &fileName)
{
	LOG("Image remove: " + fileName);

	// Clean-up old anim if any
	LockGuard guard(imageDbLock);

	// Dropping the cache entry does not destroy the anim if it is still
	// referenced by an SdlItem: those items hold shared_ptrs to it.
	imageArray.erase(fileName);
}
