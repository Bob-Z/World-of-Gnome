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

#ifndef COMMON_NETWORK_CONNECTION_H_
#define COMMON_NETWORK_CONNECTION_H_

#include "const.h"
#include "Lock.h"
#include <SDL2/SDL_net.h>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

class Connection
{
public:
	Connection();
	virtual ~Connection();

	void send(const std::string &m_serializedData, const bool m_isData);
	void enqueueSend(std::string serializedData, bool isData);
	void disconnect();

	/* Close a single socket. Only the thread that reads a socket may close it:
	 * SDLNet_TCP_Recv() keeps using the TCPsocket while blocking, so closing it
	 * from another thread frees memory still in use by the reader. */
	void closeSocket(bool isData);
	void setSocketReader(bool isData, std::thread::id readerThread);

	// Return by value: the string is protected by a mutex, so a reference
	// would be invalid as soon as the lock is released.
	std::string getHostName() const;
	void setHostName(const std::string& hostName);

	Uint16 getPort() const;
	void setPort(Uint16 port);

	TCPsocket getSocket() const;
	void setSocket(TCPsocket socket);

	TCPsocket getSocketData() const;
	void setSocketData(TCPsocket socketData);

	bool isConnected() const;
	void setConnected(bool connected);
	bool isAuthenticated() const;
	void setAuthenticated(bool authenticated);
	const std::atomic<bool> * connectedFlag() const;

	std::string getUserName() const;
	void setUserName(const std::string& userName);

	std::string getDataToken() const;
	void setDataToken(const std::string& dataToken);

	const std::string& getContextId() const;
	void setContextId(const std::string& contextId);

private:
	struct SharedIoState
	{
		TCPsocket socket = 0;
		Lock lockSend;
		TCPsocket socketData = 0;
		Lock lockSendData;
	};

	static void sendOnIo(const std::shared_ptr<SharedIoState> & io,
			const std::shared_ptr<std::atomic<bool> > & connected,
			const std::string & userName,
			const std::string & data,
			bool isData);

	std::shared_ptr<SharedIoState> m_io;

	mutable Lock m_lockHostName;
	std::string m_hostName;
	Uint16 m_port = PORT;
	mutable Lock m_lockUserName;
	std::string m_userName;
	mutable Lock m_lockDataToken;
	std::string m_dataToken;

	// Transport connection. Written from the GUI thread and read/written by
	// network threads. Authentication is tracked separately.
	std::shared_ptr<std::atomic<bool> > m_connected;
	std::atomic<bool> m_authenticated;

	std::thread::id m_socketReader;
	std::thread::id m_socketDataReader;

	std::string m_contextId;

	struct SendItem
	{
		std::string data;
		std::string userName;
		bool isData;
	};

	struct SendChannelState
	{
		std::mutex mutex;
		std::condition_variable cv;
		std::deque<SendItem> queue;
		bool stop = false;
		std::atomic<bool> exited{false};
		std::atomic<bool> orphaned{false};
	};

	struct SendChannel
	{
		std::shared_ptr<SendChannelState> state = std::make_shared<SendChannelState>();
		std::thread thread;
	};

	void sendWorker(std::shared_ptr<SendChannelState> state,
			std::shared_ptr<SharedIoState> io,
			std::shared_ptr<std::atomic<bool> > connected);

	SendChannel m_sendChannel;
	SendChannel m_sendDataChannel;
};

#endif /* COMMON_NETWORK_CONNECTION_H_ */
