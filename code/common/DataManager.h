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
#include <stdexcept>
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
			LockedJson locked(*this, table, file);
			const json &node = resolvePathChecked(locked.value(), resourcePath,
					table, file);
			return node.get<T>();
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
			LockedJson locked(*this, table, file);

			const json *node = findPath(locked.value(), resourcePath);
			if (node == nullptr)
			{
				return false;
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

	// Non-throwing variant: false when the path does not exist.
	bool tryGetKeys(const std::string &table, const std::string &file,
			const std::vector<std::string> &resourcePath,
			std::vector<std::string> &keys);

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
	// Owns the pool lock and the JSON file for the duration of an operation.
	class LockedJson
	{
	public:
		LockedJson(DataManager &dm, const std::string &table, const std::string &file)
			: m_guard(dm.m_poolLock),
			  m_filePath(dm.getFilePath(table, file)),
			  m_json(dm.getJson(m_filePath))
		{
		}

		json & value() { return m_json; }
		const std::string & filePath() const { return m_filePath; }

	private:
		LockGuard m_guard;
		std::string m_filePath;
		json &m_json;
	};

	static json &resolvePath(json &root, const std::vector<std::string> &path);
	static const json &resolvePath(const json &root, const std::vector<std::string> &path);
	// Non-throwing lookup: nullptr when the path is missing or not traversable.
	static const json *findPath(const json &root, const std::vector<std::string> &path);
	static json &resolveOrCreatePath(json &root, const std::vector<std::string> &path);
	static json &resolveParentPath(json &root, const std::vector<std::string> &path);
	static const json &resolvePathChecked(const json &root,
			const std::vector<std::string> &path,
			const std::string &table, const std::string &file);

	json& loadJsonFile(const std::string &filePath);

	std::unordered_map<std::string, json> m_jsonPool;

	Lock m_poolLock;
};

/*****************************************************************************/
template<typename T>
inline bool DataManager::set(const std::string & table, const std::string & file,
		const std::vector<std::string> & resourcePath, const T & value)
{
	LockedJson locked(*this, table, file);

	try
	{
		json &jsonFile = locked.value();
		resolveOrCreatePath(jsonFile, resourcePath) = value;

		file_write(locked.filePath(), jsonFile.dump(2));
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
