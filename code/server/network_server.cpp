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

#include <atomic>
#include <const.h>
#include "Context.h"
#include <cstring>
#include <iomanip>
#include <log.h>
#include <memory>
#include <mutex>
#include <netinet/in.h>
#include <network.h>
#include "network_server.h"
#include <protocol.h>
#include <random>
#include <SDL_net.h>
#include <sstream>
#include <thread>
#include <stdlib.h>
#include <string>
#include <syntax.h>
#include <unordered_map>
#include <utility>
#include <util.h>
#include <vector>
#include <wog.pb.h>

#include "Effect.h"
#include "network.h"

/*********************************************************************
 *********************************************************************/
void network_send_text(const std::string & id, const std::string & text)
{
	Context * context = context_find(id);
	if (context == nullptr)
	{
		ERR_DESIGN("Could not find context " + id);
		return;
	}

	if (context->getConnection() == nullptr)
	{
		ERR("No connection for context " + id);
		return;
	}

	pb::ServerMessage message;
	message.mutable_text()->set_text(text);
	std::string serialized_data = message.SerializeAsString();

	LOG("[network] Send text " + text + " to " + id);
	network_send_command(*(context->getConnection()), serialized_data, false);
}

/*******************************************************************************
 Broadcast text to all in game players
 ******************************************************************************/
void network_broadcast_text(Context * context, const std::string & text)
{
	(void)context;

	pb::ServerMessage message;
	message.mutable_text()->set_text(text);
	const std::string serialized_data = message.SerializeAsString();

	std::vector<Connection*> targets;
	context_lock_list();
	for (Context * ctx = context_get_first(); ctx != nullptr; ctx = ctx->m_next)
	{
		if (ctx->isNpc() == true)
		{
			continue;
		}

		// Skip if not in game
		if (ctx->isInGame() == false)
		{
			continue;
		}

		Connection * connection = ctx->getConnection();
		if (connection == nullptr || connection->getUserName() == "")
		{
			continue;
		}

		targets.push_back(connection);
	}
	context_unlock_list();

	for (Connection * connection : targets)
	{
		if (connection->isConnected() == true)
		{
			network_send_command(*connection, serialized_data, false);
		}
	}
}

/*******************************************************************************
 Server send a user's character
 ******************************************************************************/
void network_send_user_character(Connection & connection, const std::string & id, const std::string & type, const std::string & name)
{
	pb::ServerMessage message;
	message.mutable_user_character()->set_id(id);
	message.mutable_user_character()->set_type(type);
	message.mutable_user_character()->set_name(name);
	std::string serialized_data = message.SerializeAsString();

	LOG("[network] Send user " + connection.getUserName() + " character " + name);
	network_send_command(connection, serialized_data, false);
}

/*******************************************************************************
 Server send the full character's file to client
 ******************************************************************************/
void network_send_character_file(Context * context)
{
	const std::string file_name = CHARACTER_TABLE + "/" + context->getId();

	network_send_file(*(context->getConnection()), file_name);
}

/*******************************************************************************
 Asks to update an int entry on  a context
 ******************************************************************************/
void network_send_entry_int(Context * context, const char * table, const char * file, const char *path, int value)
{
	pb::ServerMessage message;
	message.mutable_entry()->set_type(ENTRY_TYPE_INT);
	message.mutable_entry()->set_table(table);
	message.mutable_entry()->set_file(file);
	message.mutable_entry()->set_path(path);
	message.mutable_entry()->set_value(std::to_string(value));

	std::string serialized_data = message.SerializeAsString();

	LOG("[network] Send entry " + std::string(table) + "/" + std::string(file) + "/" + std::string(path) + " = " + std::to_string(value));
	network_send_command(*(context->getConnection()), serialized_data, false);
}

/*******************************************************************************
 Asks to update an int entry on all in_game players
 ******************************************************************************/
void network_broadcast_entry_int(const char * table, const char * file, const char * path, int value, bool same_map_only)
{
	pb::ServerMessage message;
	message.mutable_entry()->set_type(ENTRY_TYPE_INT);
	message.mutable_entry()->set_table(table);
	message.mutable_entry()->set_file(file);
	message.mutable_entry()->set_path(path);
	message.mutable_entry()->set_value(std::to_string(value));
	const std::string serialized_data = message.SerializeAsString();

	std::vector<Connection*> targets;
	context_lock_list();

	std::string target_map;
	if (same_map_only == true)
	{
		Context * target = context_find(file);
		if (target == nullptr)
		{
			context_unlock_list();
			return;
		}
		target_map = target->getMap();
	}

	for (Context * ctx = context_get_first(); ctx != nullptr; ctx = ctx->m_next)
	{
		if (ctx->isNpc() == true)
		{
			continue;
		}
		// Skip if not in game
		if (ctx->isInGame() == false)
		{
			continue;
		}
		// Skip if not on the same map
		if (same_map_only == true && target_map != ctx->getMap())
		{
			continue;
		}

		Connection * connection = ctx->getConnection();
		if (connection != nullptr)
		{
			targets.push_back(connection);
		}
	}

	context_unlock_list();

	for (Connection * connection : targets)
	{
		if (connection->isConnected() == true)
		{
			network_send_command(*connection, serialized_data, false);
		}
	}
}

/*******************************************************************************
 ******************************************************************************/
static void data_connection_loop(Connection *boundConnection, TCPsocket socket)
{
	boundConnection->setSocketData(socket);
	boundConnection->setSocketReader(true, std::this_thread::get_id());

	while (boundConnection->isConnected() == true)
	{
		std::string serialized_data;
		if (network_read_frame(socket, serialized_data, boundConnection->connectedFlag()) == false)
		{
			break;
		}

		if (parse_incoming_data(*boundConnection, serialized_data) == false)
		{
			break;
		}
	}

	boundConnection->closeSocket(true);
	LOG("[network] Data socket closed");
}

/*******************************************************************************
 ******************************************************************************/
static void new_connection(TCPsocket socket)
{
	Connection connection;
	bool dataBound = false;

	connection.setSocket(socket);
	connection.setConnected(true);

	while (connection.isConnected() == true)
	{
		std::string serialized_data;
		if (network_read_frame(socket, serialized_data, connection.connectedFlag()) == false)
		{
			break;
		}

		pb::ClientMessage message;
		if (message.ParseFromString(serialized_data) == true && message.has_data_login())
		{
			Connection *boundConnection =
					network_find_connection_by_data_token(message.data_login().token());
			if (boundConnection == nullptr)
			{
				ERR_USER("[network] Unknown data login token");
				break;
			}

			LOG("[network] Data socket bound for user " + boundConnection->getUserName());
			dataBound = true;
			data_connection_loop(boundConnection, socket);
			break;
		}

		if (parse_incoming_data(connection, serialized_data) == false)
		{
			break;
		}
	}

	if (dataBound == true)
	{
		connection.setSocket(0);
		connection.setConnected(false);
		return;
	}

	network_unregister_data_connection(connection);

	std::string contextId = connection.getContextId();

	if (contextId.empty() == false)
	{
		Context * context = context_find(contextId);
		if (context != nullptr)
		{
			context_spread(context);
			context_write_to_file(context);
			context_free(context);
		}
	}

	LOG_USER("Client disconnected");
}

namespace
{
std::atomic<bool> serverStopRequested { false };
std::mutex connectionRegistryMutex;
std::unordered_map<std::string, Connection*> connectionByToken;

struct ConnectionThread
{
	std::thread thread;
	std::shared_ptr<std::atomic<bool> > done;
};

std::mutex connectionThreadsMutex;
std::vector<ConnectionThread> connectionThreads;

void reap_finished_connection_threads()
{
	std::lock_guard<std::mutex> guard(connectionThreadsMutex);
	for (auto it = connectionThreads.begin(); it != connectionThreads.end();)
	{
		if (it->done->load() == true)
		{
			if (it->thread.joinable())
			{
				it->thread.join();
			}
			it = connectionThreads.erase(it);
		}
		else
		{
			++it;
		}
	}
}

void join_connection_threads()
{
	std::vector<ConnectionThread> threads;
	{
		std::lock_guard<std::mutex> guard(connectionThreadsMutex);
		threads.swap(connectionThreads);
	}

	for (auto & entry : threads)
	{
		if (entry.thread.joinable())
		{
			entry.thread.join();
		}
	}
}
}

/*****************************************************************************/
void network_server_stop()
{
	serverStopRequested = true;
}

/*****************************************************************************/
void network_init(Uint16 port)
{
	IPaddress IP;
	IPaddress * remoteIp = nullptr;
	TCPsocket socket = 0;
	SDLNet_SocketSet server_set;

	if (SDLNet_Init() < 0)
	{
		ERR_USER("Can't init SDL: " + std::string(SDLNet_GetError()) + "\n");
		return;
	}

	// Resolving the host using nullptr make network interface to listen
	if (SDLNet_ResolveHost(&IP, nullptr, port) < 0)
	{
		ERR_USER("Cannot listen on port " + std::to_string(port) + ": " + std::string(SDLNet_GetError()) + "\n");
		return;
	}

	// Open a connection with the IP provided (listen on the host's port)
	if ((socket = SDLNet_TCP_Open(&IP)) == 0)
	{
		ERR_USER("Cannot open port " + std::to_string(port) + ": " + std::string(SDLNet_GetError()) + "\n");
		return;
	}

	server_set = SDLNet_AllocSocketSet(1);
	SDLNet_TCP_AddSocket(server_set, socket);

	LOG_USER("Waiting for connections on port: " + std::to_string(port));

	// Wait for a connection. Use a finite timeout so a SIGINT can be noticed.
	while (serverStopRequested == false)
	{
		SDLNet_CheckSockets(server_set, 100);
		/* check for pending connection.
		 * If there is one, accept that, and open a new socket for communicating */
		TCPsocket clientSocket = 0;
		if ((clientSocket = SDLNet_TCP_Accept(socket)))
		{
			// Get the remote address
			if ((remoteIp = SDLNet_TCP_GetPeerAddress(clientSocket)) == nullptr)
			{
				ERR_USER("Can't get peer address: " + std::string(SDLNet_GetError()));
			}

			//LOG_USER("Host connected: " + std::string(SDLNet_Read32(&remote_IP->host)) + " " + std::to_string(SDLNet_Read16(&remote_IP->port)) + "\n");
			LOG_USER("Host connected: " + std::string(SDLNet_ResolveIP(remoteIp)) + ":" + std::to_string(SDLNet_Read16(&remoteIp->port)) + " with socket " + std::to_string(reinterpret_cast<intptr_t>(clientSocket)) + "\n");

			reap_finished_connection_threads();

			auto done = std::make_shared<std::atomic<bool> >(false);
			std::thread thread([clientSocket, done]()
			{
				new_connection(clientSocket);
				done->store(true);
			});

			ConnectionThread entry;
			entry.thread = std::move(thread);
			entry.done = done;

			std::lock_guard<std::mutex> guard(connectionThreadsMutex);
			connectionThreads.push_back(std::move(entry));
		}
	}

	join_connection_threads();

	SDLNet_FreeSocketSet(server_set);
	SDLNet_TCP_Close(socket);
	SDLNet_Quit();

	LOG_USER("Server stopped");

	return;
}

/*******************************************************************************
 Sends popup screen data to context
 dialog is a nullptr terminated array of string:
 "action" <action name> <param>  // if action_name is popup_end, this action close the pop-up
 "image" <image name>
 "text"  <text>
 "eol" end of line
 "eop" end of paragraph
 ******************************************************************************/
void network_send_popup(const std::string & contextId, const std::vector<std::string> & popupData)
{
	Context * context = context_find(contextId);
	if (context == nullptr)
	{
		ERR("[network] No context with ID " + contextId);
		return;
	}

	pb::ServerMessage message;

	for (auto && data : popupData)
	{
		message.mutable_popup()->add_data(data);
	}

	std::string serialized_data = message.SerializeAsString();

	LOG("[network] Send pop-up");
	network_send_command(*(context->getConnection()), serialized_data, false);
}

/*******************************************************************************
 Broadcast effect
 p_Type is the effect's target (either a context or a map)
 p_TargetId is the name of the target (either a context ID or map ID)
 p_Parameters is an array of parameter string
 ******************************************************************************/
void network_broadcast_effect(EffectType type, const std::string & targetId, const std::vector<std::string> & paramArray)
{
	pb::ServerMessage message;
	for (auto && param : paramArray)
	{
		message.mutable_effect()->add_param(param);
	}
	const std::string serialized_data = message.SerializeAsString();

	std::vector<std::pair<Connection*, std::string> > targets;
	context_lock_list();

	Context * first = context_get_first();
	if (first == nullptr)
	{
		context_unlock_list();
		return;
	}

	std::string target_map;
	switch (type)
	{
	case EffectType::CONTEXT:
		target_map = first->getMap();
		break;
	case EffectType::MAP:
		target_map = targetId;
		break;
	default:
		ERR_DESIGN("network_broadcast_effect: Unknown EffectType");
		context_unlock_list();
		return;
	}

	for (Context * ctx = first; ctx != nullptr; ctx = ctx->m_next)
	{
		if (ctx->getMap() == "")
		{
			continue;
		}

		if (ctx->isNpc() == true)
		{
			continue;
		}

		if (ctx->isInGame() == false)
		{
			continue;
		}

		if (target_map != ctx->getMap())
		{
			continue;
		}

		Connection * connection = ctx->getConnection();
		if (connection != nullptr)
		{
			targets.push_back(std::make_pair(connection, ctx->getId()));
		}
	}

	context_unlock_list();

	for (auto & target : targets)
	{
		if (target.first->isConnected() == true)
		{
			LOG("[network] Send effect to " + target.second);
			network_send_command(*(target.first), serialized_data, false);
		}
	}
}

/*********************************************************************
 **********************************************************************/
std::string network_generate_data_token()
{
	std::random_device rd;
	std::mt19937 gen(rd());
	std::uniform_int_distribution<uint32_t> dist(0, 0xffffffffU);

	std::ostringstream oss;
	for (int i = 0; i < 4; ++i)
	{
		oss << std::hex << std::setfill('0') << std::setw(8) << dist(gen);
	}
	return oss.str();
}

/*****************************************************************************/
void network_register_data_connection(Connection & connection)
{
	std::lock_guard<std::mutex> guard(connectionRegistryMutex);
	const std::string token = connection.getDataToken();
	if (token.empty() == false)
	{
		connectionByToken[token] = &connection;
	}
}

/*****************************************************************************/
void network_unregister_data_connection(Connection & connection)
{
	std::lock_guard<std::mutex> guard(connectionRegistryMutex);
	const std::string token = connection.getDataToken();
	if (token.empty() == false)
	{
		auto it = connectionByToken.find(token);
		if (it != connectionByToken.end() && it->second == &connection)
		{
			connectionByToken.erase(it);
		}
	}
}

/*****************************************************************************/
Connection * network_find_connection_by_data_token(const std::string & token)
{
	std::lock_guard<std::mutex> guard(connectionRegistryMutex);
	auto it = connectionByToken.find(token);
	if (it == connectionByToken.end())
	{
		return nullptr;
	}
	return it->second;
}

/*****************************************************************************/
void network_send_login_ok(Connection & connection, const std::string & dataToken)
{
	pb::ServerMessage message;
	message.mutable_login_ok()->set_data_token(dataToken);
	std::string serialized_data = message.SerializeAsString();

	LOG("[network] Send LOGIN OK");
	network_send_command(connection, serialized_data, false);
}

/*****************************************************************************/
void network_send_login_nok(Connection & connection)
{
	pb::ServerMessage message;
	message.mutable_login_nok()->Clear();
	std::string serialized_data = message.SerializeAsString();

	LOG("[network] Send LOGIN NOK");
	network_send_command(connection, serialized_data, false);
}

/*****************************************************************************/
void network_send_playable_character(Connection & connection, const std::vector<std::string> & idArray)
{
	pb::ServerMessage message;

	auto *playable = message.mutable_playable_character();
	for (auto && id : idArray)
	{
		playable->add_id(id);
	}

	std::string serialized_data = message.SerializeAsString();

	LOG("[network] Send " + std::to_string(idArray.size()) + " playable characters list");
	network_send_command(connection, serialized_data, false);
}

/******************************************************************************
 send a source context's data to a destination context
 *****************************************************************************/
void network_send_context_to_context(Context * dest_ctx, Context * src_ctx)
{
	if (dest_ctx->isNpc() == true)
	{
		return;
	}

	pb::ServerMessage message;
	message.mutable_context()->set_character_name(src_ctx->getCharacterName());
	message.mutable_context()->set_npc(src_ctx->isNpc());
	message.mutable_context()->set_map(src_ctx->getMap());
	message.mutable_context()->set_in_game(src_ctx->isInGame());
	message.mutable_context()->set_tile_x(src_ctx->getTileX());
	message.mutable_context()->set_tile_y(src_ctx->getTileY());
	message.mutable_context()->set_type(src_ctx->getType());
	message.mutable_context()->set_id(src_ctx->getId());
	message.mutable_context()->mutable_selection()->set_id(src_ctx->getSelectionContextId());
	message.mutable_context()->mutable_selection()->set_map(src_ctx->getSelectionMap());
	message.mutable_context()->mutable_selection()->set_map_coord_tx(src_ctx->getSelectionMapTx());
	message.mutable_context()->mutable_selection()->set_map_coord_ty(src_ctx->getSelectionMapTy());
	message.mutable_context()->mutable_selection()->set_equipment(src_ctx->getSelectionEquipment());
	message.mutable_context()->mutable_selection()->set_inventory(src_ctx->getSelectionInventory());

	std::string serialized_data = message.SerializeAsString();

	LOG("[network] Send context of " + src_ctx->getId() + " to " + dest_ctx->getId());
	network_send_command(*(dest_ctx->getConnection()), serialized_data, false);
}

/******************************************************************************
 send movement start for a source context to a destination context
 *****************************************************************************/
void network_send_move_start_to_context(Context * dest_ctx, Context * src_ctx, int dx, int dy, int cooldownMs)
{
	if (dest_ctx->isNpc() == true)
	{
		return;
	}

	pb::ServerMessage message;
	auto * move = message.mutable_move_start();
	move->set_id(src_ctx->getId());
	move->set_map(src_ctx->getMap());
	move->set_tile_x(src_ctx->getTileX());
	move->set_tile_y(src_ctx->getTileY());
	move->set_dx(dx);
	move->set_dy(dy);
	move->set_cooldown_ms(cooldownMs);

	std::string serialized_data = message.SerializeAsString();

	LOG("[network] Send move start of " + src_ctx->getId() + " to " + dest_ctx->getId());
	network_send_command(*(dest_ctx->getConnection()), serialized_data, false);
}

/******************************************************************************
 send movement stop for a source context to a destination context
 *****************************************************************************/
void network_send_move_stop_to_context(Context * dest_ctx, Context * src_ctx)
{
	if (dest_ctx->isNpc() == true)
	{
		return;
	}

	pb::ServerMessage message;
	message.mutable_move_stop()->set_id(src_ctx->getId());

	std::string serialized_data = message.SerializeAsString();

	LOG("[network] Send move stop of " + src_ctx->getId() + " to " + dest_ctx->getId());
	network_send_command(*(dest_ctx->getConnection()), serialized_data, false);
}
