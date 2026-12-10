#include "client_server.h"
#include "DataManager.h"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

class Context;

std::string base_directory;
int client_server = 0;

static DataManager dataManager;

DataManager & getDataManager()
{
	return dataManager;
}

void register_lua_functions(Context * /*context*/)
{
}

static void write_json(const std::filesystem::path & path, const std::string & content)
{
	std::filesystem::create_directories(path.parent_path());
	std::ofstream out(path);
	out << content;
}

static int failures = 0;

#define CHECK(cond) do { \
	if (!(cond)) { \
		std::cerr << "FAIL: " << __FILE__ << ":" << __LINE__ << " " << #cond << std::endl; \
		++failures; \
	} \
} while (0)

static void test_set_get_has()
{
	write_json(std::filesystem::path(base_directory) / "test/table.json", "{\n  \"value\": 1\n}\n");
	dataManager.reset("test/table.json");

	CHECK(dataManager.has("test", "table.json", { "value" }) == true);
	CHECK(dataManager.get<int>("test", "table.json", { "value" }) == 1);

	CHECK(dataManager.set<int>("test", "table.json", { "value" }, 42) == true);
	CHECK(dataManager.get<int>("test", "table.json", { "value" }) == 42);
}

static void test_try_get_missing()
{
	dataManager.reset("test/missing.json");
	int value = 123;
	CHECK(dataManager.tryGet<int>("test", "missing.json", { "nope" }, value) == false);
}

static void test_has_no_side_effect_for_missing_file()
{
	std::filesystem::remove(std::filesystem::path(base_directory) / "test/absent.json");
	dataManager.reset("test/absent.json");

	CHECK(dataManager.has("test", "absent.json", { "k" }) == false);
	CHECK(std::filesystem::exists(std::filesystem::path(base_directory) / "test/absent.json") == false);
}

static void test_has_missing_key()
{
	write_json(std::filesystem::path(base_directory) / "test/table2.json", "{\n  \"value\": 1\n}\n");
	dataManager.reset("test/table2.json");
	CHECK(dataManager.has("test", "table2.json", { "nope" }) == false);
}

static void test_add_and_erase()
{
	write_json(std::filesystem::path(base_directory) / "test/list.json", "{\n  \"items\": [\"a\"]\n}\n");
	dataManager.reset("test/list.json");

	dataManager.add("test", "list.json", { "items" }, "b");
	std::vector<std::string> items = dataManager.get<std::vector<std::string> >("test", "list.json", { "items" });
	CHECK(items.size() == 2);
	CHECK(items[0] == "a");
	CHECK(items[1] == "b");

	CHECK(dataManager.erase("test", "list.json", { "items" }) == true);
	CHECK(dataManager.has("test", "list.json", { "items" }) == false);
}

int main()
{
	base_directory = (std::filesystem::temp_directory_path() / "wog-tests-datamanager").string();
	std::filesystem::remove_all(base_directory);
	std::filesystem::create_directories(base_directory);

	test_set_get_has();
	test_try_get_missing();
	test_has_no_side_effect_for_missing_file();
	test_has_missing_key();
	test_add_and_erase();

	std::filesystem::remove_all(base_directory);

	if (failures != 0)
	{
		std::cerr << failures << " test(s) failed" << std::endl;
		return 1;
	}

	std::cout << "ok" << std::endl;
	return 0;
}
