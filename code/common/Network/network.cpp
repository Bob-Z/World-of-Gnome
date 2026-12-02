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

#include "client_server.h"
#include "Context.h"
#include "DataSent.h"
#include "file.h"
#include "log.h"
#include "syntax.h"
#include "util.h"
#include "network.h"
#include <bits/stdint-uintn.h>
#include <LockGuard.h>
#include <cstdint>
#include <netinet/in.h>
#include <SDL_net.h>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include <wog.pb.h>

namespace
{
std::atomic<bool> networkShutdown { false };
std::mutex fileRequestBatchMutex;
bool fileRequestBatchActive = false;
std::vector<pb::FileReq> fileRequestBatch;
}

void network_request_shutdown()
{
	networkShutdown = true;
}

/*******************************************************************************
 ******************************************************************************/
void network_send_command(Connection &connection,
		const std::string &serialized_data, const bool is_data)
{
	auto data = std::make_unique<DataSent>();

	data->setConnection(&connection);
	data->setSerializedData(serialized_data);
	data->setIsData(is_data);

	// The thread owns the DataSent object and frees it when it finishes.
	std::thread([sent = std::move(data)]()
	{
		sent->send();
	}).detach();
}

/*****************************************************************************/
void network_begin_file_request_batch()
{
	std::lock_guard<std::mutex> guard(fileRequestBatchMutex);
	fileRequestBatchActive = true;
	fileRequestBatch.clear();
}

/*****************************************************************************/
void network_flush_file_request_batch(Connection &connection)
{
	std::vector<pb::FileReq> batch;
	{
		std::lock_guard<std::mutex> guard(fileRequestBatchMutex);
		fileRequestBatchActive = false;
		batch.swap(fileRequestBatch);
	}

	if (batch.empty() == true)
	{
		return;
	}

	pb::ClientMessage message;
	pb::FileReqList *list = message.mutable_file_req_list();
	for (auto &req : batch)
	{
		*list->add_file() = std::move(req);
	}

	LOG("[network] Send FILE request list with " + std::to_string(batch.size()) + " files");
	network_send_command(connection, message.SerializeAsString(), true);
}

/*****************************************************************************/
void network_cancel_file_request_batch()
{
	std::lock_guard<std::mutex> guard(fileRequestBatchMutex);
	fileRequestBatchActive = false;
	fileRequestBatch.clear();
}

/*********************************************************************
 Client request a file
 It adds the local file checksum so that the server only send the file if it is different
 It make sure there are a minimum time between to consecutive request on the same file
 *********************************************************************/
void network_send_req_file(Connection &connection, const std::string &file_name)
{
	LOG("[network] Send request for file : " + file_name);

	// Compute checksum of local file
	const std::string file_path = base_directory + "/" + file_name;

	std::pair<bool, std::string> crc = checksum_file(file_path);
	if (crc.first == false)
	{
		crc.second = "0";
	}

	{
		std::lock_guard<std::mutex> guard(fileRequestBatchMutex);
		if (fileRequestBatchActive == true)
		{
			for (const auto &req : fileRequestBatch)
			{
				if (req.name() == file_name)
				{
					return;
				}
			}
			pb::FileReq req;
			req.set_name(file_name);
			req.set_crc(crc.second);
			fileRequestBatch.push_back(std::move(req));
			return;
		}
	}

	pb::ClientMessage message;
	message.mutable_file()->set_name(file_name);
	message.mutable_file()->set_crc(crc.second);
	std::string serialized_data = message.SerializeAsString();

	LOG("[network] Send FILE request for file : " + file_name);

	network_send_command(connection, serialized_data, true);
}

/*********************************************************************
 Return false on error, true on OK
 *********************************************************************/
bool network_read_bytes(TCPsocket socket, char *data, int size, const std::atomic<bool> * running)
{
	if (socket == 0)
	{
		return false;
	}

	int read = 0;
	int total = 0;

	SDLNet_SocketSet socketSet = SDLNet_AllocSocketSet(1);
	if (socketSet == nullptr)
	{
		return false;
	}
	if (SDLNet_TCP_AddSocket(socketSet, socket) == -1)
	{
		SDLNet_FreeSocketSet(socketSet);
		return false;
	}

	while (total != size)
	{
		if (networkShutdown == true)
		{
			break;
		}
		if (running != nullptr && running->load() == false)
		{
			break;
		}

		// Poll with a short timeout so shutdown does not have to wait for
		// traffic that may never arrive.
		const int ready = SDLNet_CheckSockets(socketSet, 50);
		if (ready <= 0)
		{
			continue;
		}

		read = SDLNet_TCP_Recv(socket, data + total, 1);
		if (read < 1)
		{
			ERR(
					"Read error " + std::to_string(read) + " on socket "
							+ std::to_string(reinterpret_cast<intptr_t>(socket)));
			SDLNet_FreeSocketSet(socketSet);
			return false;
		}
		total += read;
	}

	SDLNet_FreeSocketSet(socketSet);
	return (total == size);
}

/*********************************************************************
 Return false on error or invalid frame, true on OK
 *********************************************************************/
bool network_read_frame(TCPsocket socket, std::string & serialized_data, const std::atomic<bool> * running)
{
	uint32_t frame_size = 0U;

	if (network_read_bytes(socket, reinterpret_cast<char *>(&frame_size), sizeof(uint32_t), running) == false)
	{
		return false;
	}

	frame_size = ntohl(frame_size);
	if (frame_size == 0U || frame_size > NETWORK_MAX_FRAME_SIZE)
	{
		ERR("[network] Invalid frame size: " + std::to_string(frame_size));
		return false;
	}

	std::vector<char> frame(frame_size);
	if (network_read_bytes(socket, frame.data(), static_cast<int>(frame_size), running) == false)
	{
		return false;
	}

	serialized_data.assign(frame.data(), frame.size());
	return true;
}

/*****************************************************************************/
void network_send_file_data(Connection &connection, const std::string &name,
		const std::string &data)
{
	pb::ServerMessage message;
	message.mutable_file()->set_name(name);
	message.mutable_file()->set_data(data);
	std::string serialized_data = message.SerializeAsString();

	LOG("[network] Send file data for " + name);
	network_send_command(connection, serialized_data, true);
}

/*********************************************************************
 filename is relative to the data dir

 send a file to a connection
 return 0 on success
 *********************************************************************/
int network_send_file(Connection &connection, const std::string &file_name)
{
	// Never send files with password
	if (file_name.find(PASSWD_TABLE) != std::string::npos)
	{
		ERR_USER("send_file : Do not serve personal file  \"" + file_name + "\"");
		return -1;
	}

	// Read the file
	std::string data;

	if (file_get_contents(file_name, data) == false)
	{
		ERR_USER("send_file : Error reading file \"" + file_name + "\"");
		return -1;
	}

	network_send_file_data(connection, file_name, data);

	return 0;
}

/*********************************************************************
 send table/file to a context
 return FALSE on success
 *********************************************************************/
int network_send_table_file(Context *context, const std::string &table, const std::string &id)
{
	const std::string file_name = table + "/" + id;

	return network_send_file(*(context->getConnection()), file_name);
}
