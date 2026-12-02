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

#ifndef NETWORK_H
#define NETWORK_H

#include "Connection.h"
#include "Context.h"
#include <atomic>
#include <cstdint>
#include <SDL_net.h>
#include <string>

constexpr uint32_t NETWORK_MAX_FRAME_SIZE = 64U * 1024U * 1024U;

bool network_read_bytes(TCPsocket socket, char * data, int size, const std::atomic<bool> * running = nullptr);
// Reads a length-prefixed frame: uint32_t size (network byte order) + payload.
// Rejects zero or oversized frames to avoid unbounded allocations.
bool network_read_frame(TCPsocket socket, std::string & serialized_data, const std::atomic<bool> * running = nullptr);
// Makes blocking reads return false so receive threads can exit at shutdown.
void network_request_shutdown();
void network_send_command(Connection & connection, const std::string & serialized_data, const bool p_IsData);
int network_send_file(Connection & connection, const std::string & filename);
void network_send_file_data(Connection & connection, const std::string & name, const std::string & data);
int network_send_table_file(Context * context, const std::string & table, const std::string & filename);
void network_send_req_file(Connection & connection, const std::string & file_name);
void network_begin_file_request_batch();
void network_flush_file_request_batch(Connection & connection);
void network_cancel_file_request_batch();

// The code of this function is in parser_client.c and parser_server.c
int parse_incoming_data(Connection & connection, const std::string & serialized_data);
#endif
