/*
 World of Gnome is a 2D multiplayer role playing game.
 Copyright (C) 2019-2020 carabobz@gmail.com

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
#include "DataManager.h"
#include "file.h"
#include "log.h"
#include <fstream>
#include <string>

/*****************************************************************************/
DataManager::DataManager() :
		m_jsonPool(), m_poolLock()
{
}

/*****************************************************************************/
DataManager::~DataManager()
{
}

/*****************************************************************************/
json &DataManager::resolvePath(json &root, const std::vector<std::string> &path)
{
	json *node = &root;
	for (const auto &res : path)
	{
		node = &node->at(res);
	}
	return *node;
}

/*****************************************************************************/
const json &DataManager::resolvePath(const json &root, const std::vector<std::string> &path)
{
	const json *node = &root;
	for (const auto &res : path)
	{
		node = &node->at(res);
	}
	return *node;
}

/*****************************************************************************/
const json *DataManager::findPath(const json &root, const std::vector<std::string> &path)
{
	const json *node = &root;
	for (const auto &res : path)
	{
		if (node->is_object() == false)
		{
			return nullptr;
		}

		const auto it = node->find(res);
		if (it == node->end())
		{
			return nullptr;
		}
		node = &(*it);
	}
	return node;
}

/*****************************************************************************/
json &DataManager::resolveOrCreatePath(json &root, const std::vector<std::string> &path)
{
	json *node = &root;
	for (const auto &res : path)
	{
		if (!node->is_object() || !node->contains(res))
		{
			(*node)[res] = json::object();
		}
		node = &(*node)[res];
	}
	return *node;
}

/*****************************************************************************/
json &DataManager::resolveParentPath(json &root, const std::vector<std::string> &path)
{
	json *node = &root;
	for (size_t i = 0; i + 1 < path.size(); i++)
	{
		node = &node->at(path[i]);
	}
	return *node;
}

/*****************************************************************************/
const json &DataManager::resolvePathChecked(const json &root,
		const std::vector<std::string> &path,
		const std::string &table, const std::string &file)
{
	const json *node = &root;
	for (const auto &res : path)
	{
		// Avoid raising a json exception (and noisy ERR log) when the
		// file/value is not loaded yet (null).
		if (node->is_null())
		{
			throw std::out_of_range("JSON null on table: \"" + table
					+ "\", file: \"" + file + "\"");
		}
		node = &node->at(res);
	}
	return *node;
}

/*****************************************************************************/
void DataManager::add(const std::string & table, const std::string & file, const std::vector<std::string> & resource, const std::string & toAdd)
{
	LockedJson locked(*this, table, file);

	try
	{
		resolvePath(locked.value(), resource).push_back(toAdd);
	} catch (json::exception& e)
	{
		ERR("JSON : " + std::string(e.what()));
		throw;
	} catch (...)
	{
		ERR("JSON error");
		throw;
	}

	file_write(locked.filePath(), locked.value().dump(2));
}

/*****************************************************************************/
std::vector<std::string> DataManager::getKeys(const std::string & table,
		const std::string & file, const std::vector<std::string> & resourcePath)
{
	LockedJson locked(*this, table, file);
	const json &node = resolvePath(locked.value(), resourcePath);

	std::vector<std::string> keys;
	if (node.is_object())
	{
		for (auto it = node.begin(); it != node.end(); ++it)
		{
			keys.push_back(it.key());
		}
	}

	return keys;
}

/*****************************************************************************/
bool DataManager::tryGetKeys(const std::string &table, const std::string &file,
		const std::vector<std::string> &resourcePath,
		std::vector<std::string> &keys)
{
	LockedJson locked(*this, table, file);
	const json *node = findPath(locked.value(), resourcePath);
	if (node == nullptr)
	{
		return false;
	}

	keys.clear();
	if (node->is_object())
	{
		for (auto it = node->begin(); it != node->end(); ++it)
		{
			keys.push_back(it.key());
		}
	}

	return true;
}

/*****************************************************************************/
bool DataManager::has(const std::string & table, const std::string & file,
		const std::vector<std::string> & resourcePath)
{
	LockGuard guard(m_poolLock);

	try
	{
		const std::string filePath = getFilePath(table, file);

		json *jsonFile = nullptr;
		const auto it = m_jsonPool.find(filePath);
		if (it != m_jsonPool.end())
		{
			jsonFile = &it->second;
		}
		else
		{
			// Avoid network side effects: only check/load files that exist locally.
			const std::string fullPath = base_directory + "/" + filePath;
			std::ifstream stream(fullPath);
			if (stream.good() == false)
			{
				return false;
			}

			jsonFile = &loadJsonFile(filePath);
		}

		return findPath(*jsonFile, resourcePath) != nullptr;
	} catch (...)
	{
		return false;
	}
}

/*****************************************************************************/
bool DataManager::erase(const std::string & table, const std::string & file,
		const std::vector<std::string> & resourcePath)
{
	LockedJson locked(*this, table, file);

	try
	{
		if (resourcePath.empty())
		{
			return false;
		}

		json &jsonFile = locked.value();
		json &parent = resolveParentPath(jsonFile, resourcePath);
		const bool erased = parent.erase(resourcePath.back()) > 0;
		if (erased)
		{
			file_write(locked.filePath(), jsonFile.dump(2));
		}

		return erased;
	} catch (json::exception& e)
	{
		ERR("JSON : " + std::string(e.what()));
	} catch (...)
	{
		ERR("JSON error");
	}

	return false;
}

/*****************************************************************************/
void DataManager::reset(const std::string & filePath)
{
	LockGuard guard(m_poolLock);

	try
	{
		m_jsonPool.erase(filePath);
		LOG("Remove JSON file " + filePath);
	} catch (...)
	{
		// filePath is not in JSON pool
	}
}

/*****************************************************************************/
std::string DataManager::getFilePath(const std::string & table, const std::string & file)
{
	std::string filePath;

	if (table.empty() == true)
	{
		filePath = file;
	}
	else
	{
		filePath = table + "/" + file;
	}

	return filePath;
}

/*****************************************************************************/
json & DataManager::getJson(const std::string & filePath)
{
	const auto it = m_jsonPool.find(filePath);
	if (it != m_jsonPool.end())
	{
		return it->second;
	}

	requestMissingFile(filePath);

	return loadJsonFile(filePath);
}

/*****************************************************************************/
void DataManager::requestMissingFile(const std::string & filePath)
{
	// No-op on the server: all data files are local there.
}

/*****************************************************************************/
json & DataManager::loadJsonFile(const std::string & filePath)
{
	json object;
	const std::string fullPath = base_directory + "/" + filePath;
	std::ifstream stream(fullPath);
	if (!stream.good())
	{
		object = nullptr;
	}
	else
	{
		stream.seekg(0, std::ios::end);
		const std::streampos size = stream.tellg();
		stream.seekg(0, std::ios::beg);

		if (size <= 0)
		{
			// Newly created files are empty; treat as an empty object so the
			// first write can populate them without a spurious parse error.
			object = json::object();
		}
		else
		{
			try
			{
				stream >> object;
			} catch (const std::exception &e)
			{
				// Missing files / directory paths / unreadable files are treated as an
				// empty JSON value instead of terminating the process.
				ERR("JSON : cannot read " + filePath + " : " + e.what());
				object = nullptr;
			}
		}
	}

	const auto it = m_jsonPool.insert(std::pair<std::string, json>(filePath, object)).first;

	if(object != nullptr)
	{
		LOG("[DataManager] File " + filePath + " loaded");
	}

	return it->second;
}
