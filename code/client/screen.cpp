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

#include "Camera.h"
#include "client_conf.h"
#include "entry.h"
#include "global.h"
#include "file_client.h"
#include "file.h"
#include "font.h"
#include "log.h"
#include "lua_client.h"
#include "lua_script.h"
#include "network.h"
#include "scr_create.h"
#include "scr_login.h"
#include "scr_play.h"
#include "scr_select.h"
#include "screen.h"
#include "sdl.h"
#include "syntax.h"
#include <atomic>
#include <deque>
#include <limits.h>
#include <memory>

static bool screenRunning = true;
static ItemArray itemArray;
// Written by network receive threads (screen_compose) and by the GUI loop.
static std::atomic<bool> compose{true};

static std::unique_ptr<SdlItem> frameRateItem;
static constexpr int FPS_DISPLAY_PERIOD = 1000;
static Camera camera;
static SdlContext g_sdlCtx;

SdlContext & screen_sdl_context()
{
	return g_sdlCtx;
}

std::string cameraScriptName;

/******************************************************************************
 Called by other thread to request compose update.
 Composing creates anim object.
 Anim object has to be in the thread that
 created the renderer (or maybe the window ?)
 *****************************************************************************/
void screen_compose()
{
	compose = true;
}

/******************************************************************************
 Drop all items. Must be called before freeing contexts: items may hold
 a user pointer or a callback capturing a Context.
 *****************************************************************************/
void screen_clear_items()
{
	itemArray.clear();
}

/******************************************************************************
 Called at start of each frame
 *****************************************************************************/
static void frame_start(Context * context)
{
	switch (camera.getScreen())
	{
	case Screen::SELECT:
		scr_select_frame_start(context);
		break;
	case Screen::CREATE:
		scr_create_frame_start(context);
		break;
	case Screen::PLAY:
		scr_play_frame_start(context);
		break;
	case Screen::LOGIN:
		scr_login_frame_start(context);
		break;
	default:
		break;
	}
}

/******************************************************************************
 create a list of item for the currently selected screen
 return true if composing succeed
 *****************************************************************************/
static bool compose_scr(Context * context)
{
	screen_clear_items();

	sdl_set_background_color(g_sdlCtx, 0, 0, 0, 255);

	switch (camera.getScreen())
	{
	case Screen::SELECT:
		scr_select_compose(context, itemArray);
		break;
	case Screen::CREATE:
		scr_create_compose(context, itemArray);
		break;
	case Screen::PLAY:
		scr_play_compose(context, itemArray);
		break;
	case Screen::LOGIN:
		scr_login_compose(context, itemArray);
		break;
	default:
		break;
	}

	bool ret = false;
	if (itemArray.size() != 0)
	{
		ret = true;
	}

	return ret;
}

/******************************************************************************
 Init screen for first display
 *****************************************************************************/
static void init_scr()
{
	sdl_init_screen(g_sdlCtx);

	switch (camera.getScreen())
	{
	case Screen::SELECT:
		scr_select_init();
		break;
	case Screen::CREATE:
		scr_create_init();
		break;
	case Screen::PLAY:
		scr_play_init();
		break;
	case Screen::LOGIN:
		scr_login_init();
		break;
	default:
		break;
	}
}

/*****************************************************************************/
static void display_fps(Context * ctx)
{
	if (client_conf_get().show_fps == true)
	{
		TTF_Font * font = font_get(ctx, WOG_FONT_FILE, WOG_FONT_SIZE);
		if (font == nullptr)
		{
			return;
		}

		static Uint32 timer = 0;
		static int frameQty = 0;

		frameQty++;
		Uint32 new_timer = SDL_GetTicks();
		if (timer + FPS_DISPLAY_PERIOD < new_timer)
		{
			double sample = (double) frameQty / ((double) new_timer - (double) timer) * (double) FPS_DISPLAY_PERIOD;
			frameQty = 0;
			timer = new_timer;

			frameRateItem = std::make_unique<SdlItem>();
			frameRateItem->setFont(font);
			frameRateItem->setPos(100, 50);
			frameRateItem->setShape(20, 20);
			frameRateItem->setOverlay(true);
			frameRateItem->setText(std::to_string(sample));
		}

		if (frameRateItem != nullptr)
		{
			sdl_blit_item(g_sdlCtx, *frameRateItem);
		}
	}
}

/*****************************************************************************/
static void calculate_camera_position(Context * ctx)
{
	if (cameraScriptName.empty() == true)
	{
		cameraScriptName = getDataManager().getNoExcept<std::string>("", CLIENT_CONF_FILE,
		{ CLIENT_KEY_CAMERA_SCRIPT }, "");

		if (cameraScriptName.empty() == true)
		{
			// No camera script defined. Camera won't move
			return;
		}
	}

	lua_pushlightuserdata(getLuaVm(), (void *) &camera);
	lua_setglobal(getLuaVm(), "current_camera");

	if (lua_execute_script(getLuaVm(), getLuaVmLock(), cameraScriptName, {}) == -1)
	{
		file_request_from_network(*(ctx->getConnection()), SCRIPT_TABLE, cameraScriptName);
	}
}

/*****************************************************************************/
static void execute_draw_script(Context * ctx, const std::string & scriptName, Context * ctxToDraw, SdlItem & item)
{
	lua_pushlightuserdata(getLuaVm(), &item);
	lua_setglobal(getLuaVm(), "current_item");

	lua_pushlightuserdata(getLuaVm(), ctxToDraw);
	lua_setglobal(getLuaVm(), "current_context");

	if (lua_execute_script(getLuaVm(), getLuaVmLock(), scriptName, {}) == -1)
	{
		file_request_from_network(*(ctx->getConnection()), SCRIPT_TABLE, scriptName);
	}
}

/******************************************************************************
 Render the currently selected item list to screen
 *****************************************************************************/
void screen_display(Context * ctx)
{
	while (screenRunning == true)
	{
		Connection *connection = ctx->getConnection();
		if (connection != nullptr)
		{
			network_begin_file_request_batch();
		}

		frame_start(ctx);

		// Consume the request before rebuilding. A network thread may call
		// screen_compose() while compose_scr() runs (e.g. right after an image
		// was received); clearing the flag afterwards would lose that
		// notification and leave the new graphics undrawn until some later
		// event happens to trigger another compose.
		if (compose.exchange(false) == true)
		{
			if (compose_scr(ctx) == false)
			{
				// Nothing was composed (screen still waiting for data).
				compose = true;
			}
		}

		SDL_Event event;
		bool needCompose = false;

		while (SDL_PollEvent(&event) == 1)
		{
			// Let main() shut down cleanly instead of exit() inside sdl_item.
			if (event.type == SDL_QUIT)
			{
				screen_quit();
				continue;
			}

			if (sdl_screen_manager(g_sdlCtx, &event) == true)
			{
				needCompose = true;
			}
			if (sdl_mouse_manager(g_sdlCtx, &event, itemArray) == true)
			{
				// Hover state is applied in place by sdl_mouse_position_manager()
				// every frame, so mouse motion alone does not change the composed
				// item list. Buttons/wheel can trigger callbacks that do.
				if (event.type != SDL_MOUSEMOTION)
				{
					needCompose = true;
				}
			}
			if (camera.getScreen() == Screen::LOGIN)
			{
				// The login form owns all its keys. Never pass them to
				// sdl_keyboard_manager: held keys generate auto-repeat
				// SDL_KEYDOWN events that dereference focusedItem, which is
				// null because the form has no editable SdlItem.
				if (scr_login_handle_event(&event) == true)
				{
					needCompose = true;
				}
			}
			else if (sdl_keyboard_manager(g_sdlCtx, &event) == true)
			{
				needCompose = true;
			}
		}

		if (needCompose == true)
		{
			screen_compose();
		}

		sdl_mouse_position_manager(g_sdlCtx, itemArray);

		sdl_clear(g_sdlCtx);

		std::deque<SdlItem> scriptItems;
		std::vector<SdlItem*> renderList;
		renderList.reserve(itemArray.size());

		for (auto && item : itemArray)
		{
			if (item->getUserPtr() != nullptr)
			{
				Context * ctx_drawn = (Context *) item->getUserPtr();

				std::string draw_script;

				// Drawing script not directly attached to context (i.e. for cursor)
				if (item->getUserString().empty() == false)
				{
					draw_script = item->getUserString();
				}
				else
				{
					getDataManager().tryGet<std::string>(CHARACTER_TABLE,
							ctx_drawn->getId(), { CHARACTER_KEY_DRAW_SCRIPT },
							draw_script);
				}

				if (draw_script.empty() == false)
				{
					scriptItems.push_back(*item);
					execute_draw_script(ctx, draw_script, ctx_drawn, scriptItems.back());
					renderList.push_back(&scriptItems.back());
					continue;
				}
			}

			renderList.push_back(item.get());
		}

		// No camera on LOGIN screen
		if(camera.getScreen() != Screen::LOGIN)
		{
			calculate_camera_position(ctx);
		}

		for (auto * renderItem : renderList)
		{
			sdl_blit_item(g_sdlCtx, *renderItem);
		}

		display_fps(ctx);

		sdl_blit_to_screen(g_sdlCtx);

		Connection *flushConnection = ctx->getConnection();
		if (flushConnection != nullptr)
		{
			network_flush_file_request_batch(*flushConnection);
		}
		else
		{
			network_cancel_file_request_batch();
		}

		sdl_loop_manager(g_sdlCtx);
	}

	return;
}
/*****************************************************************************/
void screen_set_screen(Screen screen)
{
	if (screen != camera.getScreen())
	{
		LOG("Set screen to " + SCREEN_NAME.at(screen));
		camera.setScreen(screen);
		init_scr();
	}
	screen_compose();
}

/*****************************************************************************/
void screen_quit()
{
	screenRunning = false;
}

/*****************************************************************************/
Screen screen_get_current_screen()
{
	return camera.getScreen();
}

/*****************************************************************************/
Camera * screen_get_camera()
{
	return &camera;
}
