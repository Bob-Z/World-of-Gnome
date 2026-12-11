#include "client_server.h"
#include "DataManager.h"
#include "Network/Connection.h"

#include <SDL2/SDL_net.h>
#include <atomic>
#include <chrono>
#include <iostream>
#include <string>
#include <thread>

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

static int failures = 0;

#define CHECK(cond) do { \
	if (!(cond)) { \
		std::cerr << "FAIL: " << __FILE__ << ":" << __LINE__ << " " << #cond << std::endl; \
		++failures; \
	} \
} while (0)

static void test_disconnect_joins_workers()
{
	Connection connection;
	connection.setConnected(false);

	for (int i = 0; i < 2000; ++i)
	{
		connection.enqueueSend("payload", i % 2 == 0);
	}

	auto start = std::chrono::steady_clock::now();
	connection.disconnect();
	auto elapsed = std::chrono::steady_clock::now() - start;

	CHECK(elapsed < std::chrono::seconds(3));
}

static void test_enqueue_after_disconnect()
{
	Connection connection;
	connection.disconnect();
	connection.enqueueSend("late", false);
	connection.enqueueSend("late-data", true);
	CHECK(connection.isConnected() == false);
}

static void test_transport_and_authentication_are_distinct()
{
	Connection connection;
	CHECK(connection.isConnected() == false);
	CHECK(connection.isAuthenticated() == false);

	connection.setConnected(true);
	CHECK(connection.isConnected() == true);
	CHECK(connection.isAuthenticated() == false);

	connection.setAuthenticated(true);
	CHECK(connection.isAuthenticated() == true);

	connection.setConnected(false);
	CHECK(connection.isAuthenticated() == true);
	connection.disconnect();
	CHECK(connection.isAuthenticated() == false);
}

int main()
{
	if (SDLNet_Init() < 0)
	{
		std::cerr << "SDLNet_Init failed: " << SDLNet_GetError() << std::endl;
		return 1;
	}

	test_disconnect_joins_workers();
	test_enqueue_after_disconnect();
	test_transport_and_authentication_are_distinct();

	SDLNet_Quit();

	if (failures != 0)
	{
		std::cerr << failures << " test(s) failed" << std::endl;
		return 1;
	}

	std::cout << "ok" << std::endl;
	return 0;
}
