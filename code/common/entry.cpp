/*
 World of Gnome is a 2D multiplayer role playing game.
 Copyright (C) 2013-2020 carabobz@gmail.com

 This program is free software; you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program; if not, write to the Free Software Foundation,
 Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301  USA
 */

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "DataManager.h"
#include "LockGuard.h"
#include "log.h"
#include "mutex.h"
#include "protocol.h"

Lock entryListLock;

// Defined in main_server.cpp / main_client.cpp
DataManager & getDataManager();

/*****************************************************************************/
static std::vector<std::string> splitPath(const std::string &path)
{
	std::vector<std::string> result;
	size_t start = 0;

	while (start < path.size())
	{
		size_t pos = path.find('.', start);
		if (pos == std::string::npos)
		{
			result.push_back(path.substr(start));
			break;
		}
		if (pos > start)
		{
			result.push_back(path.substr(start, pos - start));
		}
		start = pos + 1;
	}

	return result;
}

/*****************************************************************************/
static bool containsKey(DataManager &dm, const std::string &table, const std::string &file,
		const std::vector<std::string> &path, const std::string &key)
{
	std::vector<std::string> keys;
	if (dm.tryGetKeys(table, file, path, keys) == false)
	{
		return false;
	}

	for (const auto &k : keys)
	{
		if (k == key)
		{
			return true;
		}
	}

	return false;
}

/*****************************************************************************/
static bool groupExists(DataManager &dm, const std::string &table, const std::string &file,
		const std::vector<std::string> &path)
{
	std::vector<std::string> keys;
	return dm.tryGetKeys(table, file, path, keys);
}

/*****************************************************************************/
static std::string make_group_tag(const int index)
{
	char tag[16];
	sprintf(tag, "A%05x", index);
	return std::string(tag);
}

/*****************************************************************************/
static std::string __get_unused_group_on_path(const std::string &table, const std::string &file,
		const std::vector<std::string> &path)
{
	DataManager &dm = getDataManager();

	for (int index = 0;; index++)
	{
		const std::string tag = make_group_tag(index);
		if (!containsKey(dm, table, file, path, tag))
		{
			return tag;
		}
	}
}

/*****************************************************************************/
static std::string __get_unused_group(const std::string &table, const std::string &file,
		const std::vector<std::string> &path)
{
	DataManager &dm = getDataManager();

	for (int index = 0;; index++)
	{
		const std::string tag = make_group_tag(index);
		if (groupExists(dm, table, file, path)
				&& containsKey(dm, table, file, path, tag))
		{
			continue;
		}

		std::vector<std::string> fullPath = path;
		fullPath.push_back(tag);

		if (dm.set(table, file, fullPath, json::object()))
		{
			return tag;
		}
	}
}

/*****************************************************************************/
static std::string __copy_group(const std::string &src_table, const std::string &src_file,
		const std::string &dst_table, const std::string &dst_file, const std::string &group_name,
		const std::vector<std::string> &path)
{
	std::vector<std::string> srcPath = path;
	srcPath.push_back(group_name);

	DataManager &dm = getDataManager();

	json value;
	try
	{
		value = dm.get<json>(src_table, src_file, srcPath);
	} catch (...)
	{
		return std::string();
	}

	std::string group_name_used = group_name;

	if (groupExists(dm, dst_table, dst_file, srcPath))
	{
		group_name_used = __get_unused_group_on_path(dst_table, dst_file, path);
	}

	std::vector<std::string> dstPath = path;
	dstPath.push_back(group_name_used);

	if (!dm.set(dst_table, dst_file, dstPath, value))
	{
		return std::string();
	}

	return group_name_used;
}

/*****************************************************************************/
void entry_remove(const std::string &filename)
{
	LOG("Removing entry : " + filename);
}

/*****************************************************************************/
int entry_read_int(const std::string &table, const std::string &file, int *res,
		const std::vector<std::string> &path)
{
	LockGuard guard(entryListLock);

	int value = 0;
	if (getDataManager().tryGet<int>(table, file, path, value) == false)
	{
		return false;
	}

	*res = value;
	return true;
}

/*****************************************************************************/
bool entry_read_string(const std::string &table, const std::string &file,
		std::string &res, const std::vector<std::string> &path)
{
	LockGuard guard(entryListLock);

	res.clear();

	return getDataManager().tryGet<std::string>(table, file, path, res);
}

/*****************************************************************************/
static bool __read_list_index(const std::string &table, const std::string &file,
		std::string &res, int index, const std::vector<std::string> &path)
{
	res.clear();

	LockGuard guard(entryListLock);

	std::vector<std::string> list;
	if (getDataManager().tryGet<std::vector<std::string> >(table, file, path,
			list) == false)
	{
		return false;
	}

	if (index >= 0 && (size_t) index < list.size())
	{
		res = list[index];
		return true;
	}

	return false;
}

/*****************************************************************************/
bool entry_read_list_index(const std::string &table, const std::string &file,
		std::string &res, int index, const std::vector<std::string> &path)
{
	return __read_list_index(table, file, res, index, path);
}

/*****************************************************************************/
static int __read_list(const std::string &table, const std::string &file,
		std::vector<std::string> &res, const std::vector<std::string> &path)
{
	res.clear();

	LockGuard guard(entryListLock);

	if (getDataManager().tryGet<std::vector<std::string> >(table, file, path,
			res) == false || res.empty())
	{
		res.clear();
		return false;
	}

	return true;
}

/*****************************************************************************/
int entry_read_list(const std::string &table, const std::string &file,
		std::vector<std::string> &res, const std::vector<std::string> &path)
{
	return __read_list(table, file, res, path);
}

/*****************************************************************************/
int entry_write_int(const std::string &table, const std::string &file, int data,
		const std::vector<std::string> &path)
{
	return getDataManager().set<int>(table, file, path, data);
}

/*****************************************************************************/
int entry_write_string(const std::string &table, const std::string &file,
		const std::string &data, const std::vector<std::string> &path)
{
	return getDataManager().set<std::string>(table, file, path, data);
}

/*****************************************************************************/
int entry_write_list_index(const std::string &table, const std::string &file,
		const std::string &data, int index, const std::vector<std::string> &path)
{
	int ret = false;

	if (index < 0)
	{
		return false;
	}

	try
	{
		DataManager &dm = getDataManager();
		std::vector<std::string> list = dm.get<std::vector<std::string> >(table,
				file, path);

		if ((int) list.size() <= index)
		{
			list.resize(index + 1);
		}
		list[index] = data;

		ret = dm.set<std::vector<std::string> >(table, file, path, list);
	} catch (...)
	{
	}

	return ret;
}

/*****************************************************************************/
int entry_write_list(const std::string &table, const std::string &file,
		const std::vector<std::string> &data, const std::vector<std::string> &path)
{
	return getDataManager().set<std::vector<std::string> >(table, file, path, data);
}

/*****************************************************************************/
int entry_add_to_list(const std::string &table, const std::string &file,
		const std::string &to_be_added, const std::vector<std::string> &path)
{
	int ret = false;

	try
	{
		DataManager &dm = getDataManager();
		std::vector<std::string> list = dm.get<std::vector<std::string> >(table,
				file, path);

		list.push_back(to_be_added);

		ret = dm.set<std::vector<std::string> >(table, file, path, list);
	} catch (...)
	{
	}

	return ret;
}

/*****************************************************************************/
int entry_remove_group(const std::string &table, const std::string &file, const std::string &group,
		const std::vector<std::string> &parentPath)
{
	std::vector<std::string> path = parentPath;
	path.push_back(group);

	return getDataManager().erase(table, file, path);
}

/*****************************************************************************/
std::string entry_get_unused_list_entry(const std::string &table, const std::string &file,
		const std::vector<std::string> &path)
{
	DataManager &dm = getDataManager();

	std::vector<std::string> list;
	try
	{
		list = dm.get<std::vector<std::string> >(table, file, path);
	} catch (...)
	{
	}

	std::string tag;
	int index = 0;
	for (;; index++)
	{
		tag = make_group_tag(index);
		if (std::find(list.begin(), list.end(), tag) == list.end())
		{
			break;
		}
	}

	try
	{
		list.push_back(tag);
		dm.set<std::vector<std::string> >(table, file, path, list);
	} catch (...)
	{
		return std::string();
	}

	return tag;
}

/*****************************************************************************/
std::string entry_get_unused_group(const std::string &table, const std::string &file,
		const std::vector<std::string> &path)
{
	return __get_unused_group(table, file, path);
}

/*****************************************************************************/
int entry_get_group_list(const std::string &table, const std::string &file,
		std::vector<std::string> &res, const std::vector<std::string> &path)
{
	int ret = false;

	res.clear();

	std::vector<std::string> keys;
	if (getDataManager().tryGetKeys(table, file, path, keys) == true)
	{
		res = std::move(keys);
		ret = (res.empty() == false);
	}

	return ret;
}

/*****************************************************************************/
int entry_remove_from_list(const std::string &table, const std::string &file,
		const std::string &to_be_removed, const std::vector<std::string> &path)
{
	int ret = false;

	try
	{
		DataManager &dm = getDataManager();
		std::vector<std::string> list = dm.get<std::vector<std::string> >(table,
				file, path);

		for (size_t i = 0; i < list.size(); i++)
		{
			if (list[i] == to_be_removed)
			{
				list.erase(list.begin() + i);
				ret = dm.set<std::vector<std::string> >(table, file, path,
						list);
				break;
			}
		}
	} catch (...)
	{
	}

	return ret;
}

/*****************************************************************************/
int entry_list_create(const std::string &table, const std::string &file,
		const std::vector<std::string> &path)
{
	if (getDataManager().has(table, file, path))
	{
		return true;
	}

	return getDataManager().set<std::vector<std::string> >(table, file, path,
			std::vector<std::string>());
}

/*****************************************************************************/
int entry_group_create(const std::string &table, const std::string &file,
		const std::vector<std::string> &path)
{
	if (getDataManager().has(table, file, path))
	{
		return true;
	}

	return getDataManager().set<json>(table, file, path, json::object());
}

/*****************************************************************************/
std::string entry_copy_group(const std::string &src_table, const std::string &src_file,
		const std::string &dst_table, const std::string &dst_file, const std::string &group_name,
		const std::vector<std::string> &path)
{
	return __copy_group(src_table, src_file, dst_table, dst_file, group_name,
			path);
}

/*****************************************************************************/
int entry_update(const std::string &type, const std::string &table,
		const std::string &file, const std::string &path,
		const std::string &value)
{
	DataManager &dm = getDataManager();
	std::vector<std::string> pathVec = splitPath(path);

	if (type == ENTRY_TYPE_INT)
	{
		return dm.set<int>(table, file, pathVec, std::stoi(value));
	}
	else if (type == ENTRY_TYPE_STRING)
	{
		return dm.set<std::string>(table, file, pathVec, value);
	}

	return true;
}

/*****************************************************************************/
int entry_destroy(const std::string &table, const std::string &file)
{
	const std::string filePath = table + "/" + file;

	getDataManager().reset(filePath);
	entry_remove(filePath);

	return true;
}

/*****************************************************************************/
static bool __exist(const char *table, const char *file,
		const std::vector<std::string> &path)
{
	std::vector<std::string> keys;
	return getDataManager().tryGetKeys(table, file, path, keys);
}

/*****************************************************************************/
bool entry_exist(const std::string &table, const std::string &file,
		const std::vector<std::string> &path)
{
	return __exist(table.c_str(), file.c_str(), path);
}
