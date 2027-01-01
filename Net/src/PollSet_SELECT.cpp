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
#include "DescriptorSet.h"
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
		checkSetSize(socket.impl()->sockfd());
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
		checkSetSize(socket.impl()->sockfd());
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

			for (const auto& [socket, mode]: _map)
			{
				poco_socket_t fd = socket.impl()->sockfd();
				if (fd != POCO_INVALID_SOCKET && mode)
				{
					if (static_cast<int>(fd) > nfd) nfd = static_cast<int>(fd);

					if (mode & PollSet::POLL_READ)
					{
						addToSet(fd, fdRead);
					}
					if (mode & PollSet::POLL_WRITE)
					{
						addToSet(fd, fdWrite);
					}
					if (mode & PollSet::POLL_ERROR)
					{
						addToSet(fd, fdExcept);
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
			tv.tv_sec  = static_cast<long>(remainingTime.totalSeconds());
			tv.tv_usec = static_cast<long>(remainingTime.useconds());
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

		for (const auto& [socket, mode]: _map)
		{
			poco_socket_t fd = socket.impl()->sockfd();
			// A socket added since the sets were filled may have the number of a
			// polled socket that was removed or closed: the events are not its own.
			if (fd != POCO_INVALID_SOCKET && !_addedSockets.contains(socket.impl()))
			{
				if (isInSet(fd, fdRead))
				{
					result[socket] |= PollSet::POLL_READ;
				}
				if (isInSet(fd, fdWrite))
				{
					result[socket] |= PollSet::POLL_WRITE;
				}
				if (isInSet(fd, fdExcept))
				{
					result[socket] |= PollSet::POLL_ERROR;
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
