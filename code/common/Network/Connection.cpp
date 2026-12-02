/*
 World of Gnome is a 2D multiplayer role playing game.
 Copyright (C) 2019 carabobz@gmail.com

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

#include "LockGuard.h"
#include "log.h"
#include <arpa/inet.h>
#include <functional>
#include <utility>

/*****************************************************************************/
Connection::Connection() :
		m_socket(0), m_lockSend(), m_socketData(0), m_lockSendData(),
		m_lockHostName(), m_hostName(), m_lockUserName(), m_userName(),
		m_connected(false), m_socketReader(), m_socketDataReader()
{
	m_sendChannel.thread = std::thread(&Connection::sendWorker, this, std::ref(m_sendChannel));
	m_sendDataChannel.thread = std::thread(&Connection::sendWorker, this, std::ref(m_sendDataChannel));
}

/*****************************************************************************/
Connection::~Connection()
{
	disconnect();
}

/*****************************************************************************/
std::string Connection::getHostName() const
{
	LockGuard guard(m_lockHostName);
	return m_hostName;
}

/*****************************************************************************/
void Connection::setHostName(const std::string& hostName)
{
	LockGuard guard(m_lockHostName);
	m_hostName = hostName;
}

/*****************************************************************************/
TCPsocket Connection::getSocket() const
{
	return m_socket;
}

/*****************************************************************************/
void Connection::setSocket(TCPsocket socket)
{
	m_socket = socket;
}

/*****************************************************************************/
TCPsocket Connection::getSocketData() const
{
	return m_socketData;
}

/*****************************************************************************/
void Connection::setSocketData(TCPsocket socketData)
{
	m_socketData = socketData;
}

/*****************************************************************************/
bool Connection::isConnected() const
{
	return m_connected;
}

/*****************************************************************************/
void Connection::setConnected(bool connected)
{
	m_connected = connected;
}

/*****************************************************************************/
const std::atomic<bool> * Connection::connectedFlag() const
{
	return &m_connected;
}

/*****************************************************************************/
std::string Connection::getUserName() const
{
	LockGuard guard(m_lockUserName);
	return m_userName;
}

/*****************************************************************************/
void Connection::setUserName(const std::string& userName)
{
	LockGuard guard(m_lockUserName);
	m_userName = userName;
}

/*****************************************************************************/
std::string Connection::getDataToken() const
{
	LockGuard guard(m_lockDataToken);
	return m_dataToken;
}

/*****************************************************************************/
void Connection::setDataToken(const std::string& dataToken)
{
	LockGuard guard(m_lockDataToken);
	m_dataToken = dataToken;
}

/*****************************************************************************/
void Connection::send(const std::string &m_serializedData, const bool m_isData)
{
	if (isConnected() == false)
	{
		return;
	}

	TCPsocket socket = 0;
	Lock * lock = nullptr;

	if (m_isData == true && getSocketData() != 0)
	{
		socket = getSocketData();
		lock = &m_lockSendData;
	}
	else
	{
		socket = getSocket();
		lock = &m_lockSend;
	}

	if (socket == 0)
	{
		LOG("socket " + std::to_string(reinterpret_cast<intptr_t>(socket)) + " is disconnected");
		return;
	}

	LockGuard guard(*lock);

	//send frame size
	uint32_t length = htonl(static_cast<uint32_t>(m_serializedData.size()));

	int l_BytesWritten = SDLNet_TCP_Send(socket, &length, sizeof(length));
	if (l_BytesWritten != sizeof(length))
	{
		ERR_USER("Could not send command to " + getUserName());
		setConnected(false);
	}
	else
	{
		//LOG("sent " + std::to_string(l_BytesWritten) + " bytes on socket " + std::to_string(l_Socket));

		//send frame
		l_BytesWritten = SDLNet_TCP_Send(socket, m_serializedData.c_str(), m_serializedData.size());
		if (l_BytesWritten != static_cast<int>(m_serializedData.size()))
		{
			ERR_USER("Could not send command to " + getUserName());
			setConnected(false);
		}
	}

	//LOG("sent " + std::to_string(l_BytesWritten) + " bytes on socket " + std::to_string(l_Socket));
}

/*****************************************************************************/
void Connection::setSocketReader(bool isData, std::thread::id readerThread)
{
	if (isData)
	{
		m_socketDataReader = readerThread;
	}
	else
	{
		m_socketReader = readerThread;
	}
}

/*****************************************************************************/
void Connection::closeSocket(bool isData)
{
	LockGuard guard(isData ? m_lockSendData : m_lockSend);

	TCPsocket &socket = isData ? m_socketData : m_socket;
	std::thread::id reader = isData ? m_socketDataReader : m_socketReader;

	/* A reader thread is still inside SDLNet_TCP_Recv() on this socket; only
	 * that thread may close it, otherwise we free memory it is using. */
	if (socket == nullptr
			|| (reader != std::thread::id {}
					&& reader != std::this_thread::get_id()))
	{
		return;
	}

	LOG("Disconnecting user " + getUserName());

	setConnected(false);
	SDLNet_TCP_Close(socket);
	socket = nullptr;
}

/*****************************************************************************/
void Connection::disconnect()
{
	setConnected(false);

	auto stopChannel = [this](SendChannel & channel)
	{
		{
			std::lock_guard<std::mutex> guard(channel.mutex);
			channel.stop = true;
		}
		channel.cv.notify_all();
		if (channel.thread.joinable() && channel.thread.get_id() != std::this_thread::get_id())
		{
			channel.thread.join();
		}
	};

	stopChannel(m_sendChannel);
	stopChannel(m_sendDataChannel);

	closeSocket(false);
	closeSocket(true);
}

/*****************************************************************************/
const std::string& Connection::getContextId() const
{
	return m_contextId;
}

/*****************************************************************************/
void Connection::setContextId(const std::string& contextId)
{
	LOG("User " + getUserName() + " select ID " + contextId);
	m_contextId = contextId;
}

/*****************************************************************************/
void Connection::enqueueSend(std::string serializedData, bool isData)
{
	SendChannel & channel = (isData == true) ? m_sendDataChannel : m_sendChannel;

	{
		std::lock_guard<std::mutex> guard(channel.mutex);
		if (channel.stop == true)
		{
			return;
		}
		SendItem item;
		item.data = std::move(serializedData);
		item.isData = isData;
		channel.queue.push_back(std::move(item));
	}
	channel.cv.notify_one();
}

/*****************************************************************************/
void Connection::sendWorker(SendChannel & channel)
{
	while (true)
	{
		SendItem item;
		{
			std::unique_lock<std::mutex> guard(channel.mutex);
			channel.cv.wait(guard, [&channel]()
			{
				return channel.stop == true || channel.queue.empty() == false;
			});

			if (channel.stop == true && channel.queue.empty() == true)
			{
				return;
			}

			item = std::move(channel.queue.front());
			channel.queue.pop_front();
		}

		send(item.data, item.isData);
	}
}
