//
// PollSet_SELECT.cpp
//
// Library: Net
// Package: Sockets
// Module:  PollSet
//
// Copyright (c) 2016, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/PollSet.h"
#include "Poco/Net/SocketImpl.h"
#include "Poco/Mutex.h"
#include "Poco/IOLock.h"
#include "Poco/Clock.h"
#include <set>


namespace Poco::Net {


//
// Fallback implementation using select()
//
class PollSetImpl
{
public:
	~PollSetImpl()
	{
		// Wait for poll() to exit before freeing memory.
		// Note: select() cannot be woken up, so we just wait for timeout.
		_pollLock.close();
	}

	void add(const Socket& socket, int mode)
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		if (_map.insert_or_assign(socket, mode).second) _addedSockets.insert(socket.impl());
	}

	void remove(const Socket& socket)
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		_map.erase(socket);
		_addedSockets.erase(socket.impl());
	}

	bool has(const Socket& socket) const
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		return _map.find(socket) != _map.end();
	}

	bool empty() const
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		return _map.empty();
	}

	void update(const Socket& socket, int mode)
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		auto it = _map.find(socket);
		// As in the epoll implementation, where epoll_ctl() fails with ENOENT.
		if (it == _map.end()) SocketImpl::error(ENOENT);
		it->second = mode;
	}

	void clear()
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		_map.clear();
		_addedSockets.clear();
	}

	PollSet::SocketModeMap poll(const Poco::Timespan& timeout)
	{
		PollSet::SocketModeMap result;
		fd_set fdRead;
		fd_set fdWrite;
		fd_set fdExcept;
		int nfd = 0;

		ScopedIOLock pollLock(_pollLock);
		if (!pollLock)
			return result;

		FD_ZERO(&fdRead);
		FD_ZERO(&fdWrite);
		FD_ZERO(&fdExcept);

		{
			Poco::FastMutex::ScopedLock lock(_mutex);

			// Only an empty set returns at once. A set whose sockets are all closed
			// waits for the timeout, as select() does with empty descriptor sets.
			if (_map.empty()) return result;

			for (auto it = _map.begin(); it != _map.end(); ++it)
			{
				poco_socket_t fd = it->first.impl()->sockfd();
				if (fd != POCO_INVALID_SOCKET && it->second)
				{
					if (int(fd) > nfd) nfd = int(fd);

					if (it->second & PollSet::POLL_READ)
					{
						FD_SET(fd, &fdRead);
					}
					if (it->second & PollSet::POLL_WRITE)
					{
						FD_SET(fd, &fdWrite);
					}
					if (it->second & PollSet::POLL_ERROR)
					{
						FD_SET(fd, &fdExcept);
					}
				}
			}
			_addedSockets.clear();
		}

		const bool infinite = timeout < 0;
		Poco::Timespan remainingTime(timeout);
		int rc;

		do
		{
			struct timeval tv;
			tv.tv_sec  = (long) remainingTime.totalSeconds();
			tv.tv_usec = (long) remainingTime.useconds();
			const Poco::Clock start;
			rc = ::select(nfd + 1, &fdRead, &fdWrite, &fdExcept, infinite ? nullptr : &tv);
			if (rc < 0 && SocketImpl::lastError() == POCO_EINTR && !infinite)
			{
				const Poco::Timespan waited(start.elapsed());
				if (waited < remainingTime)
					remainingTime -= waited;
				else
					remainingTime = 0;
			}
		}
		while (rc < 0 && SocketImpl::lastError() == POCO_EINTR && !pollLock.isClosed());

		if (pollLock.isClosed())
			return result;

		if (rc < 0) SocketImpl::error();

		Poco::FastMutex::ScopedLock lock(_mutex);

		for (auto it = _map.begin(); it != _map.end(); ++it)
		{
			poco_socket_t fd = it->first.impl()->sockfd();
			// A socket added since the sets were filled may have the number of a
			// polled socket that was removed or closed: the events are not its own.
			if (fd != POCO_INVALID_SOCKET && _addedSockets.find(it->first.impl()) == _addedSockets.end())
			{
				if (FD_ISSET(fd, &fdRead))
				{
					result[it->first] |= PollSet::POLL_READ;
				}
				if (FD_ISSET(fd, &fdWrite))
				{
					result[it->first] |= PollSet::POLL_WRITE;
				}
				if (FD_ISSET(fd, &fdExcept))
				{
					result[it->first] |= PollSet::POLL_ERROR;
				}
			}
		}

		return result;
	}

	void wakeUp()
	{
		// TODO
	}

	std::size_t size() const
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		return _map.size();
	}

private:
	mutable Poco::FastMutex _mutex;
	PollSet::SocketModeMap  _map;
	// The sockets added since poll() filled the descriptor sets
	std::set<const SocketImpl*> _addedSockets;
	IOLock                  _pollLock;
};


} // namespace Poco::Net
