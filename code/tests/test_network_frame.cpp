#include "client_server.h"
#include "DataManager.h"
#include "Network/network.h"

#include <SDL2/SDL.h>
#include <SDL2/SDL_net.h>
#include <arpa/inet.h>
#include <atomic>
#include <cstdint>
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

#define REQUIRE(cond) do { \
	if (!(cond)) { \
		std::cerr << "FATAL: " << __FILE__ << ":" << __LINE__ << " " << #cond << std::endl; \
		++failures; \
		return; \
	} \
} while (0)

static bool send_all(TCPsocket sock, const void * data, int len)
{
	const char * p = static_cast<const char *>(data);
	int sent = 0;
	while (sent < len)
	{
		int n = SDLNet_TCP_Send(sock, p + sent, len - sent);
		if (n <= 0)
		{
			return false;
		}
		sent += n;
	}
	return true;
}

static TCPsocket open_server(Uint16 & port)
{
	for (Uint16 candidate = 42510; candidate < 42600; ++candidate)
	{
		IPaddress ip;
		if (SDLNet_ResolveHost(&ip, nullptr, candidate) != 0)
		{
			continue;
		}
		TCPsocket server = SDLNet_TCP_Open(&ip);
		if (server != nullptr)
		{
			port = candidate;
			return server;
		}
	}
	return nullptr;
}

static void connect_pair(TCPsocket & server, TCPsocket & client, TCPsocket & accepted)
{
	server = nullptr;
	client = nullptr;
	accepted = nullptr;

	Uint16 port = 0;
	server = open_server(port);
	REQUIRE(server != nullptr);

	std::thread connector([&]()
	{
		IPaddress cip;
		if (SDLNet_ResolveHost(&cip, "127.0.0.1", port) == 0)
		{
			for (int i = 0; i < 100 && client == nullptr; ++i)
			{
				client = SDLNet_TCP_Open(&cip);
				if (client == nullptr)
				{
					SDL_Delay(10);
				}
			}
		}
	});

	for (int i = 0; i < 200 && accepted == nullptr; ++i)
	{
		accepted = SDLNet_TCP_Accept(server);
		if (accepted == nullptr)
		{
			SDL_Delay(10);
		}
	}
	connector.join();

	REQUIRE(accepted != nullptr);
	REQUIRE(client != nullptr);
}

static void test_reject_zero_size()
{
	TCPsocket server = nullptr;
	TCPsocket client = nullptr;
	TCPsocket accepted = nullptr;
	connect_pair(server, client, accepted);
	if (server == nullptr || client == nullptr || accepted == nullptr)
	{
		return;
	}

	uint32_t zero = htonl(0);
	CHECK(send_all(client, &zero, sizeof(zero)) == true);

	std::string out;
	std::atomic<bool> running{true};
	CHECK(network_read_frame(accepted, out, &running) == false);

	SDLNet_TCP_Close(client);
	SDLNet_TCP_Close(accepted);
	SDLNet_TCP_Close(server);
}

static void test_valid_frame()
{
	TCPsocket server = nullptr;
	TCPsocket client = nullptr;
	TCPsocket accepted = nullptr;
	connect_pair(server, client, accepted);
	if (server == nullptr || client == nullptr || accepted == nullptr)
	{
		return;
	}

	const std::string payload = "hello";
	uint32_t len = htonl(static_cast<uint32_t>(payload.size()));
	CHECK(send_all(client, &len, sizeof(len)) == true);
	CHECK(send_all(client, payload.data(), static_cast<int>(payload.size())) == true);

	std::string out;
	std::atomic<bool> running{true};
	CHECK(network_read_frame(accepted, out, &running) == true);
	CHECK(out == payload);

	SDLNet_TCP_Close(client);
	SDLNet_TCP_Close(accepted);
	SDLNet_TCP_Close(server);
}

int main()
{
	if (SDLNet_Init() < 0)
	{
		std::cerr << "SDLNet_Init failed: " << SDLNet_GetError() << std::endl;
		return 1;
	}

	test_reject_zero_size();
	test_valid_frame();

	SDLNet_Quit();

	if (failures != 0)
	{
		std::cerr << failures << " test(s) failed" << std::endl;
		return 1;
	}

	std::cout << "ok" << std::endl;
	return 0;
}
