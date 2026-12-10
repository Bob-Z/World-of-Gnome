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

#include "client_conf.h"
#include "client_server.h"
#include "const.h"
#include "Context/ContextContainer.h"
#include "DataManager/DataManagerClient.h"
#include "file_client.h"
#include "file.h"
#include "log.h"
#include "lua_client.h"
#include "mutex.h"
#include "network_client.h"
#include "network.h"
#include "scr_login.h"
#include "screen.h"
#include "sdl.h"
#include "syntax.h"
#include <getopt.h>
#include <SDL2/SDL_mixer.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <Testing.h>

const char optstring[] = "?i:o:u:p:l:f:F:tPmc:DEHar:";
const struct option longopts[] =
{
{ "ip", required_argument, nullptr, 'i' },
{ "port", required_argument, nullptr, 'o' },
{ "user", required_argument, nullptr, 'u' },
{ "pass", required_argument, nullptr, 'p' },
{ "log", required_argument, nullptr, 'l' },
{ "file", required_argument, nullptr, 'f' },
{ "func", required_argument, nullptr, 'F' },
{ "type", no_argument, nullptr, 't' },
{ "fps", no_argument, nullptr, 'P' },
{ "maxfps", no_argument, nullptr, 'm' },
{ "character", required_argument, nullptr, 'c' },
{ "dump_UI", no_argument, nullptr, 'D' },
{ "events", no_argument, nullptr, 'E' },
{ "headless", no_argument, nullptr, 'H' },
{ "auto-login", no_argument, nullptr, 'a' },
{ "record", required_argument, nullptr, 'r' },
{ nullptr, 0, nullptr, 0 } };

ContextContainer contextContainer;
static DataManagerClient dataManager;

/*****************************************************************************/
ContextContainer& getContextContainer()
{
	return contextContainer;
}

/*****************************************************************************/
DataManagerClient& getDataManager()
{
	return dataManager;
}

/*****************************************************************************/
int main(int argc, char **argv)
{
	int maxfps = false;

	base_directory = std::string(getenv("HOME")) + "/.config/wog/client";

	lua_init();

	client_conf_init();

	std::string ip;
	std::string port;
	std::string user;
	std::string pass;
	std::string character;
	bool dumpUi = false;
	bool headless = false;
	bool events = false;
	bool autoLogin = false;
	std::string recordFile;
	int opt_ret = 0;
	while ((opt_ret = getopt_long(argc, argv, optstring, longopts, nullptr))
			!= -1)
	{
		switch (opt_ret)
		{
		case 'i':
			ip = std::string(optarg);
			break;
		case 'o':
			port = std::string(optarg);
			break;
		case 'u':
			user = std::string(optarg);
			break;
		case 'p':
			pass = std::string(optarg);
			break;
		case 'l':
			log_set_level(optarg);
			break;
		case 'f':
			log_add_file_filter(optarg);
			break;
		case 'F':
			log_add_func_filter(optarg);
			break;
		case 't':
			client_conf_get().show_tile_type = true;
			break;
		case 'P':
			client_conf_get().show_fps = true;
			break;
		case 'm':
			maxfps = true;
			break;
		case 'c':
			character = std::string(optarg);
			break;
		case 'D':
			dumpUi = true;
			break;
		case 'H':
			headless = true;
			break;
		case 'E':
			events = true;
			break;
		case 'a':
			autoLogin = true;
			break;
		case 'r':
			recordFile = std::string(optarg);
			break;
		default:
			printf("HELP:\n\n");
			printf("-i --ip : Set a server IP\n");
			printf("-o --port : Set a server port (default: %u)\n", PORT);
			printf("-u --user: Set a user name\n");
			printf("-p --pass: Set a user password\n");
			printf("-l --log: Set log level\n");
			printf("-f --file: Only display logs from this source file\n");
			printf("-F --func: Only display logs from this function\n");
			printf("-t --type: Show tile type on map\n");
			printf("-P --fps: Show FPS\n");
			printf("-m --maxfps: Display at maximum FPS\n");
			printf("-c --character: Start directly with this character ID\n");
			printf("-D --dump_ui: Dump UI calls to stdout\n");
			printf("-H --headless: Don't call the real UI functions (Game window won't appear)\n");
			printf("   -D and -H are independent and can be combined\n");
			printf("-E --events: Read synthetic UI events from stdin\n");
			printf("   Event format: mouse_move X Y | mouse_down|up BUTTON X Y | key_down|up CODE | wait MS | quit\n");
			printf("-a --auto-login: Skip login screen when server, user and password are given\n");
			printf("-r --record: Record user input to FILE (replay with: -E < FILE, optionally -H)\n");
			exit(0);
		}
	}

	testing_init(dumpUi, headless, events);
	testing_set_record_file(recordFile);
	if (testing_headless_enabled() == false)
	{
		if (sdl_init(screen_sdl_context(), TITLE_NAME, !maxfps) == false)
		{
			ERR("Failed to initialize SDL");
			return 1;
		}
	}

	int Mix_flags = MIX_INIT_FLAC | MIX_INIT_MP3 | MIX_INIT_OGG;
	int result;
	if (Mix_flags != (result = Mix_Init(Mix_flags)))
	{
		ERR_USER(
				"Could not initialize mixer (result:" + std::to_string(result));
		ERR("Mix_Init result: " + std::string(Mix_GetError()));
	}

	Mix_OpenAudio(44100, MIX_DEFAULT_FORMAT, 2, 1024);

	Context *context = context_new();

	Connection connection;
	context->setConnection(&connection);

	// The login form is pre-filled by the command line options. Login itself
	// happens from the GUI thread when the user presses Login/Enter, so the
	// window can be shown and credentials corrected without restarting.
	scr_login_set_credentials(ip, port, user, pass);
	scr_login_set_character(character);
	scr_login_set_auto_login(autoLogin && (user.empty() == false) && (pass.empty() == false));
	scr_login_init();
	screen_set_screen(Screen::LOGIN);

	//Run the main loop
	screen_display(context);

	// Stop the game on the server and make the local receive threads exit,
	// then join them before any global state is destroyed.
	if (context->isInGame() == true)
	{
		network_request_stop(connection);
	}
	network_request_shutdown();
	network_wait_threads();

	SDLNet_Quit();

	sdl_cleanup(screen_sdl_context());
	return 0;
}
