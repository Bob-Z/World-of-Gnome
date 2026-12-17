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

#include "action.h"
#include "auto_map.h"
#include "character.h"
#include "context_server.h"
#include "Context.h"
#include "DataManager.h"
#include "global.h"
#include "network_server.h"
#include "ScramSha256.h"
#include <client_server.h>
#include <cstdint>
#include <cstring>
#include <entry.h>
#include <file.h>
#include <log.h>
#include <network.h>
#include <protocol.h>
#include <stdlib.h>
#include <string>
#include <syntax.h>
#include <thread>
#include <util.h>
#include <utility>
#include <vector>
#include <wog.pb.h>

#include <memory>
#include <mutex>
#include <stdexcept>
#include <unordered_map>

namespace
{

std::mutex scramServerSessionsMutex;
std::unordered_map<Connection *, std::shared_ptr<scram::ServerSession> > scramServerSessions;

std::shared_ptr<scram::ServerSession> scramServerFind(Connection & connection)
{
	std::lock_guard<std::mutex> guard(scramServerSessionsMutex);
	const auto it = scramServerSessions.find(&connection);
	if (it == scramServerSessions.end())
	{
		return nullptr;
	}
	return it->second;
}

void scramServerStore(Connection & connection,
		const std::shared_ptr<scram::ServerSession> & session)
{
	std::lock_guard<std::mutex> guard(scramServerSessionsMutex);
	scramServerSessions[&connection] = session;
}

void scramServerErase(Connection & connection)
{
	std::lock_guard<std::mutex> guard(scramServerSessionsMutex);
	scramServerSessions.erase(&connection);
}

void scramReset(Connection & connection)
{
	scramServerErase(connection);
	connection.setAuthenticated(false);
}

json scramVerifierJson(const scram::Verifier & verifier)
{
	json result = json::object();
	result[PASSWD_KEY_SCRAM_SALT] = verifier.salt;
	result[PASSWD_KEY_SCRAM_ITERATIONS] = verifier.iterations;
	result[PASSWD_KEY_SCRAM_STORED_KEY] = verifier.storedKey;
	result[PASSWD_KEY_SCRAM_SERVER_KEY] = verifier.serverKey;
	return result;
}

// Convert an existing {"password": "..."} account to a SCRAM verifier.
// The original password is removed after a new verifier has been generated.
bool scramMigrateLegacyPassword(const std::string & user)
{
	const std::string filePath = PASSWD_TABLE + "/" + user;
	json & accountRef = getDataManager().getJson(filePath);
	if (accountRef.is_object() == false)
	{
		return false;
	}

	const auto legacyPassword = accountRef.find(PASSWD_KEY_PASSWORD);
	if (legacyPassword == accountRef.end())
	{
		return true;
	}
	if (legacyPassword->is_string() == false)
	{
		return false;
	}

	const std::string password = legacyPassword->get<std::string>();
	const scram::Verifier verifier = scram::makeVerifier(password);
	json updated = accountRef;
	updated.erase(PASSWD_KEY_PASSWORD);
	updated[PASSWD_KEY_SCRAM] = scramVerifierJson(verifier);

	if (file_write(filePath, updated.dump(2)) == false)
	{
		ERR_USER("[network] Could not write migrated SCRAM verifier for user " + user);
		return false;
	}
	accountRef = updated;
	LOG_USER("[network] Migrated legacy plaintext password for user " + user);
	return true;
}

bool scramReadVerifierKey(const json & source, const std::string & key,
		std::string & output)
{
	const auto value = source.find(key);
	if (value == source.end() || value->is_string() == false)
	{
		return false;
	}
	output = value->get<std::string>();
	return true;
}

bool scramLoadVerifier(const std::string & user, scram::Verifier & verifier)
{
	if (scramMigrateLegacyPassword(user) == false)
	{
		return false;
	}

	const json & account = getDataManager().getJson(PASSWD_TABLE + "/" + user);
	if (account.is_object() == false)
	{
		return false;
	}

	const auto scramJson = account.find(PASSWD_KEY_SCRAM);
	if (scramJson == account.end() || scramJson->is_object() == false)
	{
		return false;
	}

	if (scramReadVerifierKey(*scramJson, PASSWD_KEY_SCRAM_SALT, verifier.salt) == false
			|| scramReadVerifierKey(*scramJson, PASSWD_KEY_SCRAM_STORED_KEY,
					verifier.storedKey) == false
			|| scramReadVerifierKey(*scramJson, PASSWD_KEY_SCRAM_SERVER_KEY,
					verifier.serverKey) == false)
	{
		return false;
	}

	const auto iterations = scramJson->find(PASSWD_KEY_SCRAM_ITERATIONS);
	if (iterations == scramJson->end()
			|| (iterations->is_number_integer() == false
					&& iterations->is_number_unsigned() == false))
	{
		return false;
	}

	if (iterations->is_number_unsigned())
	{
		const unsigned long long iterationsValue = iterations->get<unsigned long long>();
		if (iterationsValue == 0ULL || iterationsValue > scram::MAX_ITERATIONS)
		{
			return false;
		}
		verifier.iterations = static_cast<std::uint32_t>(iterationsValue);
	}
	else
	{
		const long long iterationsValue = iterations->get<long long>();
		if (iterationsValue <= 0
				|| static_cast<unsigned long long>(iterationsValue) > scram::MAX_ITERATIONS)
		{
			return false;
		}
		verifier.iterations = static_cast<std::uint32_t>(iterationsValue);
	}

	try
	{
		if (scram::base64Decode(verifier.salt).empty()
				|| scram::base64Decode(verifier.storedKey).size() != scram::KEY_SIZE
				|| scram::base64Decode(verifier.serverKey).size() != scram::KEY_SIZE)
		{
			return false;
		}
	}
	catch (const std::invalid_argument &)
	{
		return false;
	}

	return true;
}

void scramLoginReject(Connection & connection, const std::string & user,
		const std::string & reason)
{
	scramReset(connection);
	ERR_USER("[network] " + reason + " for user " + user);
	network_send_login_nok(connection);
}

}

void network_scram_server_disconnect(Connection & connection)
{
	scramReset(connection);
}

/*****************************************************************************/
static void manage_scram_client_first(Connection &connection, const pb::Login &login)
{
	std::string user;
	try
	{
		user = scram::saslPrepare(login.user());
	}
	catch (const std::exception &)
	{
		scramLoginReject(connection, login.user(), "Invalid username");
		return;
	}

	scramReset(connection);
	if (user.empty())
	{
		scramLoginReject(connection, user, "Empty username");
		return;
	}

	try
	{
		scram::Verifier verifier;
		if (scramLoadVerifier(user, verifier) == false)
		{
			scramLoginReject(connection, user, "Unknown user or invalid verifier");
			return;
		}

		const std::shared_ptr<scram::ServerSession> session =
				std::make_shared<scram::ServerSession>(user, login.client_nonce(),
						verifier);
		scramServerStore(connection, session);
		network_send_scram_server_first(connection, session->combinedNonce(),
				session->saltBase64(), session->iterations());
	}
	catch (const std::exception & e)
	{
		ERR_USER(std::string("[network] SCRAM login setup failed for user ")
				+ user + ": " + e.what());
		scramLoginReject(connection, user, "Secure login failed");
	}
}

/*****************************************************************************/
static void manage_scram_client_final(Connection &connection,
		const pb::ScramClientFinal &clientFinal)
{
	const std::shared_ptr<scram::ServerSession> session = scramServerFind(connection);
	if (session == nullptr)
	{
		scramLoginReject(connection, connection.getUserName(),
				"SCRAM client-final without client-first");
		return;
	}

	bool verified = false;
	try
	{
		verified = session->verifyClientFinal(clientFinal.nonce(), clientFinal.proof());
	}
	catch (const std::exception & e)
	{
		ERR_USER(std::string("[network] SCRAM verification error: ") + e.what());
	}

	if (verified == false)
	{
		scramLoginReject(connection, session->user(), "Wrong login");
		return;
	}

	const std::string serverSignature = session->serverSignatureBase64();
	scramServerErase(connection);

	connection.setUserName(session->user());
	connection.setConnected(true);
	connection.setAuthenticated(true);

	const std::string dataToken = network_generate_data_token();
	connection.setDataToken(dataToken);
	network_register_data_connection(connection);
	network_send_login_ok(connection, dataToken, serverSignature);
	// Notify the client at connection time that maps are generated on the fly.
	network_send_auto_map(connection);

	LOG_USER("[network] SCRAM-SHA-256 login successful for user "
			+ connection.getUserName());
}

/*****************************************************************************/
static void manage_start(Connection &connection, const pb::Start &start)
{
	connection.setContextId(start.id());

	Context *context = context_new();
	context->setId(start.id());
	context->setInGame(true);
	context->setConnection(&connection);

	// A missing character file resolves to an empty JSON value; a real
	// character file is an object (even when optional keys are absent).
	if (getDataManager().getJson(CHARACTER_TABLE + "/" + start.id()).is_object()
			== false)
	{
		ERR_USER("Cannot start with character " + start.id() + ": character not found");
		context_free(context);
		connection.setContextId("");
		connection.disconnect();
		return;
	}

	context->update_from_file();

	// A player may start on a map that does not exist yet in auto_map mode.
	auto_map_ensure(context, context->getMap());

	context_spread(context);
	context_request_other_context(context);

	LOG("[network] received start request for ID " + start.id() + " and user " + connection.getUserName());
}

/*****************************************************************************/
static void manage_stop(Connection &connection, const pb::Stop &stop)
{
	Context *context = context_find(connection.getContextId());

	if (context->isInGame() == true)
	{
		context->setInGame(false);
		context->setMap("");
		context->setPreviousMap("");
		context->setId("");
		context_spread(context);
	}
}

/*****************************************************************************/
static void manage_playable_character_list(Connection &connection)
{
	character_playable_send_list(connection);
}

/*****************************************************************************/
static void manage_user_character_list(Connection &connection)
{
	character_user_send_list(connection);
}

/*****************************************************************************/
static void manage_create(Connection &connection, const pb::Create &create)
{
	const std::pair<bool, std::string> file_name = file_new(CHARACTER_TABLE,
			create.name());

	if (file_name.first == false)
	{
		ERR_USER(create.name() + " already exists");
		return;
	}

	if (file_copy(CHARACTER_TEMPLATE_TABLE, create.id(),
	CHARACTER_TABLE, create.name()) == false)
	{
		ERR_USER("Error copying character template " + create.id() + " to character " + create.name() + " (maybe template doesn't exists ?)");
		file_delete(CHARACTER_TABLE, create.name());
		return;
	}

	if (entry_write_string(CHARACTER_TABLE, create.name(),
			create.name(), { CHARACTER_KEY_NAME }) == false)
	{
		ERR_USER("Error setting character name " + create.name());
		file_delete(CHARACTER_TABLE, create.name());
		return;
	}

	try
	{
		getDataManager().add(USERS_TABLE, connection.getUserName(),
		{ USERS_CHARACTER_LIST }, create.name());
	} catch (...)
	{
		ERR_USER(
				"Error adding character " + create.name() + " to user "
						+ connection.getUserName());
		file_delete(CHARACTER_TABLE, create.name());
		return;
	}

	character_user_send(connection, create.name());

	LOG("Successfully created: ID=" + create.id() + ", NAME=" + create.name());
}

/*****************************************************************************/
static void manage_action(Connection &connection, const pb::Action &action)
{
	std::vector<std::string> params;
	for (int i = 0; i < action.params_size(); i++)
	{
		params.push_back(action.params(i));
	}

	const std::string contextId = connection.getContextId();
	const std::string actionName = action.action();
	Context *context = context_find(contextId);
	if (context == nullptr)
	{
		return;
	}

	if (action_try_run_move(context, actionName, params))
	{
		return;
	}

	std::thread([contextId, actionName, params]()
	{
		Context *context = context_find(contextId);
		if (context == nullptr)
		{
			return;
		}
		action_run_or_execute(context, actionName, params);
	}).detach();
}

/*****************************************************************************/
static void manage_action_stop(Connection &connection,
		const pb::ActionStop &action)
{
	Context *context = context_find(connection.getContextId());
	action_stop(context, action.action());
}

/*****************************************************************************/
static void manage_file(Connection &connection, const std::string &name,
		const std::string &clientCrc)
{
	const std::string file_path = base_directory + "/" + name;

	std::pair<bool, std::string> crc = checksum_file(file_path);

	if (crc.first == false)
	{
		ERR_USER("Required file " + file_path + " doesn't exists");
		return;
	}

	if (clientCrc == crc.second)
	{
		LOG("Client has already newest " + name + " file");
		return;
	}

	network_send_file(connection, name);
}

/**************************************
 Return false on error
 **************************************/
int parse_incoming_data(Connection &connection,
		const std::string &serialized_data)
{
	pb::ClientMessage message;
	if (message.ParseFromString(serialized_data) == false)
	{
		ERR_USER("Parsing failed");
	}
	else
	{
		if (message.has_login())
		{
			LOG("[network] Received SCRAM-SHA-256 login request for user " + message.login().user());
			manage_scram_client_first(connection, message.login());
		}
		else if (message.has_scram_client_final())
		{
			LOG("[network] Received SCRAM-SHA-256 client-final");
			manage_scram_client_final(connection, message.scram_client_final());
		}
		else if (connection.isAuthenticated() == false)
		{
			ERR_USER("Request from not authenticated client, close connection");
		}
		else if (message.has_file())
		{
			LOG("[network] Received file request for " + message.file().name());
			manage_file(connection, message.file().name(), message.file().crc());
		}
		else if (message.has_file_req_list())
		{
			LOG("[network] Received file request list with "
					+ std::to_string(message.file_req_list().file_size())
					+ " files");
			for (int i = 0; i < message.file_req_list().file_size(); ++i)
			{
				const pb::FileReq &fileReq = message.file_req_list().file(i);
				manage_file(connection, fileReq.name(), fileReq.crc());
			}
		}
		else if (message.has_start())
		{
			LOG("[network] Received start");
			manage_start(connection, message.start());
		}
		else if (message.has_stop())
		{
			LOG("[network] Received stop request for ID " + connection.getUserName() + " of user " + context_find(connection.getContextId())->getId());
			manage_stop(connection, message.stop());
		}
		else if (message.has_playable_character_list())
		{
			LOG("[network] Received playable character list request");
			manage_playable_character_list(connection);
		}
		else if (message.has_user_character_list())
		{
			LOG("[network] Received user character list request for user " + message.user_character_list().user());
			manage_user_character_list(connection);
		}
		else if (message.has_create())
		{
			LOG("[network] Received create ID " + message.create().id() + " with name " + message.create().name());
			manage_create(connection, message.create());
		}
		else if (message.has_action())
		{
			LOG("[network] Received action " + message.action().action());
			manage_action(connection, message.action());
		}
		else if (message.has_action_stop())
		{
			LOG("[network] Received action stop " + message.action_stop().action());
			manage_action_stop(connection, message.action_stop());
		}
		else
		{
			ERR_USER("Unknown message received");
		}
	}

	return true;
}
