#include "client_server.h"
#include "Context.h"
#include "DataManager.h"

#include <SDL2/SDL.h>
#include <iostream>
#include <string>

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

static void test_create_free()
{
	Context * ctx = context_new();
	if (ctx == nullptr)
	{
		CHECK(ctx != nullptr);
		return;
	}
	ctx->setId("test-id");
	CHECK(ctx->getId() == "test-id");
	context_free(ctx);
}

static void test_shutdown_empty()
{
	CHECK(context_is_shutting_down() == false);
	context_shutdown();
	CHECK(context_is_shutting_down() == true);
}

int main()
{
	if (SDL_Init(0) != 0)
	{
		std::cerr << "SDL_Init failed: " << SDL_GetError() << std::endl;
		return 1;
	}

	test_create_free();
	test_shutdown_empty();

	SDL_Quit();

	if (failures != 0)
	{
		std::cerr << failures << " test(s) failed" << std::endl;
		return 1;
	}

	std::cout << "ok" << std::endl;
	return 0;
}
