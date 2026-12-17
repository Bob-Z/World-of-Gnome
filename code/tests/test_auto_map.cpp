#include "client_server.h"
#include "DataManager.h"
#include "map.h"

#include <cstdlib>
#include <iostream>
#include <string>

class Context;

std::string base_directory;
int client_server = 1;

static DataManager dataManager;

DataManager & getDataManager()
{
	return dataManager;
}

void register_lua_functions(Context * /*context*/)
{
}

static int failures = 0;

#define CHECK(cond) do { \
	if (!(cond)) { \
		std::cerr << "FAIL: " << __FILE__ << ":" << __LINE__ << " " << #cond << std::endl; \
		++failures; \
	} \
} while (0)

static void test_name_from_coords()
{
	CHECK(map_name_from_coords(0, 0, 0) == "M0_0_0");
	CHECK(map_name_from_coords(-1, -1, 0) == "M-1_-1_0");
	CHECK(map_name_from_coords(1, -2, 3) == "M1_-2_3");
}

static void test_parse_coords()
{
	int x = 99;
	int y = 99;
	int z = 99;

	CHECK(map_parse_coords("M0_0_0", x, y, z) == true);
	CHECK(x == 0 && y == 0 && z == 0);

	CHECK(map_parse_coords("M-1_-1_0", x, y, z) == true);
	CHECK(x == -1 && y == -1 && z == 0);

	CHECK(map_parse_coords("M1_-2_3", x, y, z) == true);
	CHECK(x == 1 && y == -2 && z == 3);

	// Legacy two-coordinate names are read as layer 0.
	CHECK(map_parse_coords("M0_0", x, y, z) == true);
	CHECK(x == 0 && y == 0 && z == 0);

	// Non auto-map names and malformed names are rejected.
	CHECK(map_parse_coords("C0", x, y, z) == false);
	CHECK(map_parse_coords("inn", x, y, z) == false);
	CHECK(map_parse_coords("M0_0_0_0", x, y, z) == false);
	CHECK(map_parse_coords("M0_x_0", x, y, z) == false);
	CHECK(map_parse_coords("M0", x, y, z) == false);
}

int main()
{
	test_name_from_coords();
	test_parse_coords();

	if (failures != 0)
	{
		std::cerr << failures << " test(s) failed" << std::endl;
		return EXIT_FAILURE;
	}
	std::cout << "All auto_map tests passed" << std::endl;
	return EXIT_SUCCESS;
}
