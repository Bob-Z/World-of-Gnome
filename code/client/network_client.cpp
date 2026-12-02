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

#include "const.h"
#include "log.h"
#include "network.h"
#include "screen.h"
#include "wog.pb.h"
#include <arpa/inet.h>
#include <thread>

namespace
{
std::thread recvThread;
std::thread dataRecvThread;
}

/*****************************************************************************/
void network_wait_threads()
{
	if (recvThread.joinable() == true)
	{
		recvThread.join();
	}
	if (dataRecvThread.joinable() == true)
	{
		dataRecvThread.join();
	}
}

/*********************************************************************
 sends a login request, the answer is asynchronously read by async_recv
 **********************************************************************/
void network_login(Connection & connection, const std::string & user_name, const std::string & password)
{
	pb::ClientMessage message;
	message.mutable_login()->set_user(user_name);
	message.mutable_login()->set_password(password);
	const std::string serialized_data = message.SerializeAsString();

	LOG("[network] Send LOGIN");
	network_send_command(connection, serialized_data, false);
}

/*********************************************************************
 **********************************************************************/
void network_request_start(Connection & connection, const std::string & id)
{
	pb::ClientMessage message;
	message.mutable_start()->set_id(id);
	std::string serialized_data = message.SerializeAsString();

	LOG("[network] Send START");
	network_send_command(connection, serialized_data, false);
}

/*********************************************************************
 **********************************************************************/
void network_request_stop(Connection & connection)
{
	pb::ClientMessage message;
	message.mutable_stop()->Clear();
	std::string serialized_data = message.SerializeAsString();

	LOG("[network] Send STOP");
	network_send_command(connection, serialized_data, false);
}

/*********************************************************************
 request all playable characters list
 *********************************************************************/
void network_request_playable_character_list(Connection & connection)
{
	pb::ClientMessage message;
	message.mutable_playable_character_list()->Clear();
	std::string serialized_data = message.SerializeAsString();

	LOG("[network] Send PLAYABLE_CHARACTER_LIST");
	network_send_command(connection, serialized_data, false);
}

/*****************************************************************************/
void network_request_user_character_list(Connection & connection)
{
	pb::ClientMessage message;
	message.mutable_user_character_list()->set_user(connection.getUserName());
	std::string serialized_data = message.SerializeAsString();

	LOG("[network] request user's characters list");
	network_send_command(connection, serialized_data, false);
}

/*****************************************************************************/
void network_request_character_creation(Connection & connection, const std::string & id, const std::string & name)
{
	pb::ClientMessage message;
	message.mutable_create()->set_id(id);
	message.mutable_create()->set_name(name);
	std::string serialized_data = message.SerializeAsString();

	LOG("[network] Send CREATE ID = " + id + ", NAME = " + name);
	network_send_command(connection, serialized_data, false);
}

/******************************************************************************
 Player sends an action to server
 *****************************************************************************/
void network_send_action(Connection & connection, const std::string & actionFile,
		const std::vector<std::string> &parameters)
{
	if (actionFile.size() == 0)
	{
		ERR_DESIGN("Cannot ask for no action");
		return;
	}

	pb::ClientMessage message;
	message.mutable_action()->set_action(actionFile);

	for (const auto &parameter : parameters)
	{
		message.mutable_action()->add_params(parameter);
	}

	std::string serialized_data = message.SerializeAsString();

	LOG_DESIGN("[network] Send action " + actionFile);
	network_send_command(connection, serialized_data, false);
}

/******************************************************************************
 Player sends an action stop to server
 *****************************************************************************/
void network_send_action_stop(Connection & connection, const std::string & actionFile)
{
	if (actionFile.empty() == true)
	{
		ERR_DESIGN("Cannot ask for no action, stop");
		return;
	}

	pb::ClientMessage message;
	message.mutable_action_stop()->set_action(actionFile);

	std::string serialized_data = message.SerializeAsString();

	LOG("[network] Send action stop " + actionFile);
	network_send_command(connection, serialized_data, false);
}

/*********************************************************************
 Callback from client listening to server in its own thread
 only used for game information transfer
 *********************************************************************/
static void async_recv(Connection * connection)
{
	while (true)
	{
		uint32_t frame_size = 0U;

		if (network_read_bytes(connection->getSocket(), (char *) &frame_size, sizeof(uint32_t),
				connection->connectedFlag()) == false)
		{
			break;
		}

		{
			frame_size = ntohl(frame_size);
			char frame[frame_size];

			if (network_read_bytes(connection->getSocket(), (char *) frame, frame_size,
					connection->connectedFlag()) == false)
			{
				break;
			}

			std::string serialized_data(frame, frame_size);
			if (parse_incoming_data(*connection, serialized_data) == false)
			{
				break;
			}
		}
	}

	ERR_USER("Socket closed on server side.");

	/* Close only the socket this thread reads; the other one may still be in
	 * use by the data receive thread. */
	connection->closeSocket(false);

	screen_quit();
}

/*********************************************************************
 Callback from client listening to server in its own thread
 Only used for data transfers
 *********************************************************************/
static void async_data_recv(Connection * connection)
{

	while (true)
	{
		uint32_t frame_size = 0U;

		if (network_read_bytes(connection->getSocketData(), (char *) &frame_size, sizeof(uint32_t),
				connection->connectedFlag()) == false)
		{
			break;
		}

		{
			frame_size = ntohl(frame_size);
			char frame[frame_size];

			if (network_read_bytes(connection->getSocketData(), (char *) frame, frame_size,
					connection->connectedFlag()) == false)
			{
				break;
			}

			std::string serialized_data(frame, frame_size);
			if (parse_incoming_data(*connection, serialized_data) == false)
			{
				break;
			}
		}
	}

	ERR_USER("Socket closed on server side.");

	connection->closeSocket(true);

	screen_quit();
}

/*********************************************************************
 return false on error
 *********************************************************************/
int network_connect(Connection & connection, const std::string & host_name)
{
	IPaddress ip;
	TCPsocket socket;

	LOG_USER("Trying to connect to " + host_name + ":" + std::to_string(PORT));

	if (SDLNet_Init() < 0)
	{
		ERR_USER("Can't init SDLNet: " + std::string(SDLNet_GetError()) + "\n");
		return false;
	}

	if (SDLNet_ResolveHost(&ip, host_name.c_str(), PORT) < 0)
	{
		ERR_USER("Can't resolve " + host_name + ":" + std::to_string(PORT) + " : " + std::string(SDLNet_GetError()) + "\n");
		return false;
	}

	if ((socket = SDLNet_TCP_Open(&ip)) == 0)
	{
		ERR_USER("Can't connect to " + host_name + ":" + std::to_string(PORT) + " : " + std::string(SDLNet_GetError()) + "\n");
		return false;
	}

	LOG_USER("Connected to " + host_name + ":" + std::to_string(PORT));

	connection.setHostName(host_name);
	connection.setSocket(socket);
	connection.setConnected(true);

	recvThread = std::thread(async_recv, &connection);
	connection.setSocketReader(false, recvThread.get_id());

	return true;
}

/*****************************************************************************/
int network_open_data_connection(Connection & connection)
{
	IPaddress ip;
	TCPsocket socket = 0;

	if (SDLNet_ResolveHost(&ip, connection.getHostName().c_str(), PORT) < 0)
	{
		ERR_USER("Can't resolve " + connection.getHostName() + ":" + std::to_string(PORT) + " : " + std::string(SDLNet_GetError()));
		return false;
	}

	if ((socket = SDLNet_TCP_Open(&ip)) == 0)
	{
		ERR_USER("Can't open data connection to " + connection.getHostName() + ":" + std::to_string(PORT) + " : " + std::string(SDLNet_GetError()));
		return false;
	}

	connection.setSocketData(socket);

	dataRecvThread = std::thread(async_data_recv, &connection);
	connection.setSocketReader(true, dataRecvThread.get_id());

	pb::ClientMessage message;
	message.mutable_data_login()->set_token(connection.getDataToken());
	network_send_command(connection, message.SerializeAsString(), true);

	return true;
}
