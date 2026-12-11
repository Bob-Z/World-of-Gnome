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

#include "Connection.h"

#include "EffectManager.h"
#include "entry.h"
#include "file_client.h"
#include "file.h"
#include "log.h"
#include "network_client.h"
#include "protocol.h"
#include "scr_create.h"
#include "scr_login.h"
#include "scr_select.h"
#include "screen.h"
#include "Selection.h"
#include "textview.h"
#include "ui_play.h"
#include "wog.pb.h"
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

/**************************************
 Return false on error
 **************************************/
static int manage_login_ok(Connection & connection, const pb::LoginOk & login_ok)
{
	connection.setDataToken(login_ok.data_token());
	if (network_open_data_connection(connection) == false)
	{
		// Do not leave the LOGIN screen stuck in "Logging in...".
		scr_login_login_error("Could not open the data connection to the server.");
		return false;
	}
	connection.setConnected(true);
	LOG_USER("Successfully connected");
	scr_login_login_ok();

	return true;
}

/**************************************
 Return false on error
 **************************************/
static int manage_login_nok(Connection & connection, const pb::LoginNok & login_nok)
{
	// Keep the connection marked as connected: the TCP socket stays open so
	// the user can retry from the LOGIN screen. The next LOGIN message on
	// this connection replaces the failed attempt.
	ERR_USER("Check your login and password (they are case sensitive)");
	scr_login_login_nok();

	return true;
}

/**************************************
 Return false on error
 **************************************/
static int manage_playable_character(const pb::PlayableCharacter & playable_character)
{
	std::vector<std::string> idList;
	for (int i = 0; i < playable_character.id().size(); i++)
	{
		idList.push_back(playable_character.id(i));
	}

	scr_create_add_playable_character(idList);
	screen_compose();

	return true;
}

/**************************************
 Return false on error
 **************************************/
static int manage_file(const pb::File& file)
{
	file_add(file.name(), file.data());
	screen_compose();

	return true;
}

/**************************************
 Return false on error
 **************************************/
static int manage_user_character(const pb::UserCharacter& user_character)
{
	scr_select_add_user_character(user_character.id(), user_character.type(), user_character.name());
	screen_compose();

	return true;
}

/**************************************
 Return false on error
 **************************************/
static int manage_context(const pb::Context& incoming_context)
{
	Context receivedContext;
	receivedContext.setCharacterName(incoming_context.character_name());
	receivedContext.setId(incoming_context.id());
	receivedContext.setInGame(incoming_context.in_game());
	receivedContext.setMap(incoming_context.map());
	receivedContext.setNpc(incoming_context.npc());
	receivedContext.setTile(incoming_context.tile_x(), incoming_context.tile_y());
	receivedContext.setType(incoming_context.type());
	receivedContext.setSelectionEquipment(incoming_context.selection().equipment());
	receivedContext.setSelectionContextId(incoming_context.selection().id());
	receivedContext.setSelectionInventory(incoming_context.selection().inventory());
	receivedContext.setSelectionTile(incoming_context.selection().map(), incoming_context.selection().map_coord_tx(),
			incoming_context.selection().map_coord_ty());

	context_add_or_update_from_network_frame(receivedContext);
	screen_compose();

	return true;
}

/**************************************
 Return false on error
 **************************************/
static int manage_text(const pb::Text& text)
{
	textview_add_line(text.text());
	screen_compose();

	return true;
}

/**************************************
 Return false on error
 **************************************/
static int manage_entry(const pb::Entry& entry)
{
	if (entry_update(entry.type(), entry.table(), entry.file(), entry.path(), entry.value()) != -1)
	{
		screen_compose();
	}

	return true;
}

/**************************************
 Return false on error
 **************************************/
static int manage_popup(const pb::PopUp& popup)
{
	std::vector<std::string> data;
	for (int i = 0; i < popup.data().size(); i++)
	{
		data.push_back(popup.data(i));
	}

	ui_play_popup_add(data);
	screen_compose();

	return true;
}

/**************************************
 Return false on error
 **************************************/
static int manage_effect(Connection & connection, const pb::Effect& effect)
{
	std::vector<std::string> params;
	for (int i = 0; i < effect.param().size(); i++)
	{
		params.push_back(effect.param(i));
	}

	EffectManager::processEffectFrame(connection, params);

	return true;
}

/**************************************
 Return false on error
 **************************************/
static int manage_move_start(const pb::MoveStart& move_start)
{
	context_lock_list();
	Context *ctx = context_get_first();
	while (ctx != nullptr)
	{
		if (ctx->getId() == move_start.id())
		{
			if (ctx->getMap() != move_start.map())
			{
				ctx->setMap(move_start.map());
			}
			ctx->setTile(move_start.tile_x(), move_start.tile_y());
			ctx->setRemoteMove(move_start.dx(), move_start.dy(), move_start.cooldown_ms());
			break;
		}
		ctx = ctx->m_next;
	}
	context_unlock_list();
	screen_compose();

	return true;
}

/**************************************
 Return false on error
 **************************************/
static int manage_move_stop(const pb::MoveStop& move_stop)
{
	context_lock_list();
	Context *ctx = context_get_first();
	while (ctx != nullptr)
	{
		if (ctx->getId() == move_stop.id())
		{
			ctx->stopRemoteMove();
			break;
		}
		ctx = ctx->m_next;
	}
	context_unlock_list();
	screen_compose();

	return true;
}

/***********************************
 Return false on error
 ***********************************/
int parse_incoming_data(Connection & connection, const std::string & serializedData)
{
	pb::ServerMessage message;
	if (message.ParseFromString(serializedData) == false)
	{
		ERR_USER("Parsing failed");
	}
	else
	{
		if (message.has_login_ok())
		{
			LOG("[network] Received login OK for user " + connection.getUserName());
			manage_login_ok(connection, message.login_ok());
		}
		else if (message.has_login_nok())
		{
			LOG("[network] Received login NOK for user " + connection.getUserName());
			manage_login_nok(connection, message.login_nok());
		}
		else if (message.has_playable_character())
		{
			LOG("[network] Received playable character for user " + connection.getUserName());
			manage_playable_character(message.playable_character());
		}
		else if (message.has_file())
		{
			LOG("[network] Received file " + message.file().name());
			manage_file(message.file());
		}
		else if (message.has_user_character())
		{
			LOG("[network] Received user " + connection.getUserName() + " character "
					+ message.user_character().name());
			manage_user_character(message.user_character());
		}
		else if (message.has_context())
		{
			LOG("[network] Received context " + message.context().id());
			manage_context(message.context());
		}
		else if (message.has_text())
		{
			LOG("[network] Received text");
			manage_text(message.text());
		}
		else if (message.has_entry())
		{
			LOG("[network] Received entry");
			manage_entry(message.entry());
		}
		else if (message.has_popup())
		{
			LOG("[network] Received pop-up");
			manage_popup(message.popup());
		}
		else if (message.has_effect())
		{
			LOG("[network] Received effect");
			manage_effect(connection, message.effect());
		}
		else if (message.has_move_start())
		{
			LOG("[network] Received move start " + message.move_start().id());
			manage_move_start(message.move_start());
		}
		else if (message.has_move_stop())
		{
			LOG("[network] Received move stop " + message.move_stop().id());
			manage_move_stop(message.move_stop());
		}
		else
		{
			ERR_USER("Unknown message received");
		}
	}

	return true;
}
