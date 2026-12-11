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
#include "scr_login.h"
#include "ScramSha256.h"
#include "wog.pb.h"
#include <arpa/inet.h>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <unordered_map>

namespace
{
std::thread recvThread;
std::thread dataRecvThread;

std::mutex scramMutex;
std::unordered_map<Connection *, std::shared_ptr<scram::ClientSession> > scramSessions;

std::shared_ptr<scram::ClientSession> scramFind(Connection & connection)
{
	std::lock_guard<std::mutex> guard(scramMutex);
	const auto it = scramSessions.find(&connection);
	if (it == scramSessions.end())
	{
		return nullptr;
	}
	return it->second;
}

void scramErase(Connection & connection)
{
	std::lock_guard<std::mutex> guard(scramMutex);
	scramSessions.erase(&connection);
}

void scramSendFinal(Connection & connection, const std::string & nonce,
		const std::string & proof)
{
	pb::ClientMessage message;
	message.mutable_scram_client_final()->set_nonce(nonce);
	message.mutable_scram_client_final()->set_proof(proof);
	network_send_command(connection, message.SerializeAsString(), false);
}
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
 sends a SCRAM-SHA-256 login request, the answer is read asynchronously.
 The reusable password is used locally to prove knowledge; it is not sent.
 **********************************************************************/
bool network_login(Connection & connection, const std::string & user_name, const std::string & password)
{
	scramErase(connection);

	std::shared_ptr<scram::ClientSession> session;
	try
	{
		session = std::make_shared<scram::ClientSession>(user_name, password);
	}
	catch (const std::exception & e)
	{
		ERR_USER(std::string("[network] Could not prepare secure login: ") + e.what());
		scr_login_login_error("Secure login rejected this user name or password.");
		return false;
	}

	{
		std::lock_guard<std::mutex> guard(scramMutex);
		scramSessions[&connection] = session;
	}

	pb::ClientMessage message;
	message.mutable_login()->set_user(session->user());
	message.mutable_login()->set_client_nonce(session->clientNonce());
	const std::string serialized_data = message.SerializeAsString();

	LOG("[network] Send SCRAM-SHA-256 LOGIN");
	network_send_command(connection, serialized_data, false);
	return true;
}

/*********************************************************************
 Reply to SCRAM server-first with ClientProof. The password itself is
 never placed in a network message.
 **********************************************************************/
bool network_scram_server_first(Connection & connection, const std::string & nonce,
		const std::string & salt, unsigned int iterations)
{
	const std::shared_ptr<scram::ClientSession> session = scramFind(connection);
	if (session == nullptr)
	{
		ERR_USER("[network] SCRAM server-first without an active client session");
		return false;
	}

	try
	{
		const std::string proof = session->clientFinalProof(nonce, salt, iterations);
		scramSendFinal(connection, nonce, proof);
	}
	catch (const std::exception & e)
	{
		ERR_USER(std::string("[network] SCRAM server-first rejected: ") + e.what());
		scramErase(connection);
		return false;
	}

	return true;
}

/*********************************************************************
 Verify server-final (ServerSignature) before considering login complete.
 **********************************************************************/
bool network_scram_verify_server_final(Connection & connection,
		const std::string & serverSignature)
{
	const std::shared_ptr<scram::ClientSession> session = scramFind(connection);
	bool valid = false;
	if (session != nullptr)
	{
		valid = session->verifyServerFinal(serverSignature);
	}
	scramErase(connection);
	return valid;
}

/*********************************************************************/
void network_scram_clear(Connection & connection)
{
	scramErase(connection);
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
		std::string serialized_data;
		if (network_read_frame(connection->getSocket(), serialized_data, connection->connectedFlag()) == false)
		{
			break;
		}

		if (parse_incoming_data(*connection, serialized_data) == false)
		{
			break;
		}
	}

	LOG_USER("Socket closed on server side.");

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
		std::string serialized_data;
		if (network_read_frame(connection->getSocketData(), serialized_data, connection->connectedFlag()) == false)
		{
			break;
		}

		if (parse_incoming_data(*connection, serialized_data) == false)
		{
			break;
		}
	}

	LOG_USER("Socket closed on server side.");

	connection->closeSocket(true);

	screen_quit();
}

/*********************************************************************
 return false on error
 *********************************************************************/
int network_connect(Connection & connection, const std::string & host_name, Uint16 port)
{
	IPaddress ip;
	TCPsocket socket;

	LOG_USER("Trying to connect to " + host_name + ":" + std::to_string(port));

	if (SDLNet_Init() < 0)
	{
		ERR_USER("Can't init SDLNet: " + std::string(SDLNet_GetError()) + "\n");
		return false;
	}

	if (SDLNet_ResolveHost(&ip, host_name.c_str(), port) < 0)
	{
		ERR_USER("Can't resolve " + host_name + ":" + std::to_string(port) + " : " + std::string(SDLNet_GetError()) + "\n");
		return false;
	}

	if ((socket = SDLNet_TCP_Open(&ip)) == 0)
	{
		ERR_USER("Can't connect to " + host_name + ":" + std::to_string(port) + " : " + std::string(SDLNet_GetError()) + "\n");
		return false;
	}

	LOG_USER("Connected to " + host_name + ":" + std::to_string(port));

	connection.setHostName(host_name);
	connection.setPort(port);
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
	const Uint16 port = connection.getPort();

	if (SDLNet_ResolveHost(&ip, connection.getHostName().c_str(), port) < 0)
	{
		ERR_USER("Can't resolve " + connection.getHostName() + ":" + std::to_string(port) + " : " + std::string(SDLNet_GetError()));
		return false;
	}

	if ((socket = SDLNet_TCP_Open(&ip)) == 0)
	{
		ERR_USER("Can't open data connection to " + connection.getHostName() + ":" + std::to_string(port) + " : " + std::string(SDLNet_GetError()));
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
