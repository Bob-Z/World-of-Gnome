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

#ifndef COMMON_DATAMANAGER_H_
#define COMMON_DATAMANAGER_H_

#include "Lock.h"
#include "LockGuard.h"
#include "file.h"
#include "log.h"
#include <nlohmann/json.hpp>
#include <string>
#include <unordered_map>
#include <vector>

using json = nlohmann::json;

class DataManager
{
public:
	DataManager();
	virtual ~DataManager();

	void add(const std::string &table, const std::string &file,
			const std::vector<std::string> &resourcePath,
			const std::string &toAdd);

	/*************************************************************************/
	template<typename T>
	T get(const std::string &table, const std::string &file,
			const std::vector<std::string> &resourcePath)
	{
		try
		{
			std::string filePath = getFilePath(table, file);

			LockGuard guard(m_poolLock);

			const json *node = &getJson(filePath);

			for (const auto &res : resourcePath)
			{
				// Avoid raising a json exception (and noisy ERR log) when the
				// file/value is not loaded yet (null).
				if (node->is_null())
				{
					throw std::out_of_range("JSON null on table: \"" + table + "\", file: \"" + file + "\"");
				}
				node = &node->at(res);
			}

			return node->get<T>();
		} catch (json::exception &e)
		{
			ERR("JSON error on table: \"" + table + "\", file: \"" + file + "\" : " + std::string(e.what()));
			throw;
		} catch (const std::out_of_range &)
		{
			// Missing/null path: propagate without the generic ERR log.
			throw;
		} catch (...)
		{
			ERR("JSON error on table: \"" + table + "\", file: \"" + file + "\"");
			throw;
		}
	}

	/*************************************************************************/
	template<typename T>
	T getNoExcept(const std::string &table, const std::string &file,
			const std::vector<std::string> &resourcePath, const T &defaultValue)
	{
		T value = defaultValue;
		tryGet<T>(table, file, resourcePath, value);
		return value;
	}

	/*************************************************************************/
	// Quiet typed read: false on missing key or wrong type (no error log).
	template<typename T>
	bool tryGet(const std::string &table, const std::string &file,
			const std::vector<std::string> &resourcePath, T &out)
	{
		try
		{
			std::string filePath = getFilePath(table, file);

			LockGuard guard(m_poolLock);

			const json *node = &getJson(filePath);

			for (auto &res : resourcePath)
			{
				node = &node->at(res);
			}

			out = node->get<T>();
			return true;
		} catch (...)
		{
			return false;
		}
	}

	void reset(const std::string &filePath);

	template<typename T>
	bool set(const std::string &table, const std::string &file,
			const std::vector<std::string> &resourcePath, const T &value);

	std::vector<std::string> getKeys(const std::string &table,
			const std::string &file, const std::vector<std::string> &resourcePath);

	bool erase(const std::string &table, const std::string &file,
			const std::vector<std::string> &resourcePath);

	bool has(const std::string &table, const std::string &file,
			const std::vector<std::string> &resourcePath);

	json& getJson(const std::string &filePath);

protected:
	std::string getFilePath(const std::string &table, const std::string &file);

	// Called when a file is not yet in the pool; the client overrides this to
	// ask the server for the missing file.
	virtual void requestMissingFile(const std::string &filePath);

private:
	json& loadJsonFile(const std::string &filePath);

	std::unordered_map<std::string, json> m_jsonPool;

	Lock m_poolLock;
};

/*****************************************************************************/
template<typename T>
inline bool DataManager::set(const std::string & table, const std::string & file,
		const std::vector<std::string> & resourcePath, const T & value)
{
	const std::string filePath = getFilePath(table, file);

	LockGuard guard(m_poolLock);

	json &jsonFile = getJson(filePath);

	try
	{
		json *reference = &jsonFile;

		for (auto & res : resourcePath)
		{
			if (!reference->is_object() || !reference->contains(res))
			{
				(*reference)[res] = json::object();
			}
			reference = &((*reference)[res]);
		}

		*reference = value;

		file_write(filePath, jsonFile.dump(2));
		return true;
	} catch (json::exception& e)
	{
		ERR("JSON error on table:" + table + ", file:" + file + " : " + std::string(e.what()));
	} catch (...)
	{
		ERR("JSON error on table:" + table + ", file:" + file);
	}

	return false;
}

#endif /* COMMON_DATAMANAGER_H_ */
