//
// PollSet_POLL.cpp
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
#include <algorithm>
#include <atomic>
#include <ranges>
#include <set>
#ifndef _WIN32
	#include <poll.h>
	#include "Poco/Clock.h"
	#include "Poco/Pipe.h"
#endif


namespace Poco::Net {


//
// Implementation using poll() (Emscripten)
//
class PollSetImpl
{
public:
	PollSetImpl()
	{
#if defined(FD_CLOEXEC)
		// Poco::Pipe creates inheritable descriptors, because a pipe is
		// usually passed to a child process; the wake-up pipe is not.
		if (::fcntl(_pipe.readHandle(), F_SETFD, FD_CLOEXEC) == -1 ||
			::fcntl(_pipe.writeHandle(), F_SETFD, FD_CLOEXEC) == -1)
		{
			SocketImpl::error();
		}
#endif
		pollfd fd{_pipe.readHandle(), POLLIN, 0};
		_pollfds.push_back(fd);
	}

	~PollSetImpl()
	{
		// Signal shutdown, close pipe to wake up poll(), then wait
		// for poll() to exit before freeing memory (since poll()
		// uses the members until it returns).
		_pollLock.markClosed();
		_wakeUps.close();
		try { _pipe.close(); } catch (...) { }
		_pollLock.wait();
	}

	void add(const Socket& socket, int mode)
	{
		Poco::FastMutex::ScopedLockWithUnlock lock(_mutex);
		poco_socket_t fd = socket.impl()->sockfd();
		auto it = _socketMap.find(fd);
		const bool inSet = it != _socketMap.end() && it->second.impl() == socket.impl();
		if (!inSet) _addedSockets.insert(socket.impl());
		if (it != _socketMap.end() && !inSet)
		{
			// The number belonged to a socket closed while in the set. Its pollfd
			// is dropped, so that its mode is not polled for this socket.
			_removeSet.insert(fd);
			_addMap[fd] = mode;
		}
		else
		{
			// The mode of a socket that has a pollfd is added there, as update() sets
			// it; a second pollfd would stay until the socket is removed.
			bool polled = false;
			if (inSet && !_removeSet.contains(fd))
			{
				for (auto& pfd : _pollfds | std::views::drop(1))
				{
					if (pfd.fd == fd)
					{
						setMode(pfd.events, mode);
						polled = true;
					}
				}
			}
			if (!polled) _addMap[fd] |= mode;
		}
		// A pending removal is kept: it drops the pollfd of a removed or replaced
		// socket, while the new mode is added from _addMap after it.
		_socketMap[fd] = socket;
		const bool wake = _changeWakesPoll;
		_changeWakesPoll = false;
		lock.unlock();
		if (wake) writeWakeUpByte();
	}

	void remove(const Socket& socket)
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		_addedSockets.erase(socket.impl());
		poco_socket_t fd = descriptorInSet(socket);
		if (fd == POCO_INVALID_SOCKET) return;
		_removeSet.insert(fd);
		_addMap.erase(fd);
		_socketMap.erase(fd);
	}

	[[nodiscard]] bool has(const Socket& socket) const
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		return !socket.isNull() && descriptorInSet(socket) != POCO_INVALID_SOCKET;
	}

	[[nodiscard]] bool empty() const
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		return _socketMap.empty();
	}

	void update(const Socket& socket, int mode)
	{
		Poco::FastMutex::ScopedLockWithUnlock lock(_mutex);
		poco_socket_t fd = descriptorInSet(socket);
		// As in the epoll implementation, where epoll_ctl() fails with ENOENT.
		if (fd == POCO_INVALID_SOCKET) SocketImpl::error(ENOENT);
		// A socket added since the last poll() has its mode in _addMap.
		if (auto it = _addMap.find(fd); it != _addMap.end()) it->second = mode;
		for (auto& _pollfd : _pollfds)
		{
			if (_pollfd.fd == fd)
			{
				_pollfd.events = 0;
				setMode(_pollfd.events, mode);
			}
		}
		const bool wake = _changeWakesPoll;
		_changeWakesPoll = false;
		lock.unlock();
		if (wake) writeWakeUpByte();
	}

	void clear()
	{
		Poco::FastMutex::ScopedLock lock(_mutex);

		_socketMap.clear();
		_addMap.clear();
		_removeSet.clear();
		_addedSockets.clear();
		_pollfds.resize(1);
	}

	PollSet::SocketModeMap poll(const Poco::Timespan& timeout)
	{
		PollSet::SocketModeMap result;

		ScopedIOLock pollLock(_pollLock);
		if (!pollLock)
			return result;

		const bool infinite = timeout < 0;
		const Poco::Clock start;

		while (true)
		{
			{
				Poco::FastMutex::ScopedLock lock(_mutex);

				if (!_removeSet.empty())
				{
					std::erase_if(_pollfds, [this](const pollfd& pfd) { return _removeSet.contains(pfd.fd); });
					_removeSet.clear();
				}

				_pollfds.reserve(_pollfds.size() + _addMap.size());
				for (const auto& [fd, mode] : _addMap)
				{
					pollfd pfd {.fd = fd, .events = 0, .revents = 0};
					setMode(pfd.events, mode);
					_pollfds.push_back(pfd);
				}
				_addMap.clear();

				// A socket closed while in the set is not polled: its descriptor number
				// may already belong to a socket outside the set.
				const auto closed = std::ranges::remove_if(_pollfds | std::views::drop(1),
					[this](const pollfd& pfd) { return polledSocket(pfd.fd) == nullptr; });
				_pollfds.erase(closed.begin(), closed.end());
				// poll() can report POLLHUP and POLLERR even with no requested events.
				// Omit paused sockets from this wait. Emscripten reports POLLNVAL for fd -1.
				_polledFds.clear();
				_polledFds.reserve(_pollfds.size());
				std::ranges::copy_if(_pollfds, std::back_inserter(_polledFds),
					[](const pollfd& pfd) { return pfd.events != 0; });
				_addedSockets.clear();

				if (_polledFds.empty()) return result;

				_changeWakesPoll = true;
			}

			int rc;

			do
			{
				Poco::Timespan remainingTime(timeout);
				if (!infinite)
				{
					const Poco::Timespan waited(start.elapsed());
					remainingTime = waited < timeout ? timeout - waited : Poco::Timespan(0);
				}
				rc = ::poll(_polledFds.data(), _polledFds.size(), pollMilliseconds(remainingTime));
			}
			while (rc < 0 && SocketImpl::lastError() == POCO_EINTR && !pollLock.isClosed());

			if (pollLock.isClosed())
				return result;

			const int err = rc < 0 ? SocketImpl::lastError() : 0;
			const bool woken = (_polledFds[0].revents & POLLIN) != 0;
			if (woken)
			{
				char c;
				static_cast<void>(_pipe.readBytes(&c, 1));
			}

			Poco::FastMutex::ScopedLock lock(_mutex);

			_changeWakesPoll = false;
			if (rc < 0) SocketImpl::error(err);

			if (!_socketMap.empty())
			{
				for (const pollfd& pfd : _polledFds | std::views::drop(1))
				{
					// A socket added since the copy may have the number of a polled socket
					// that was removed or closed: the events are not its own.
					if (const Socket* pSocket = polledSocket(pfd.fd);
						pSocket != nullptr && !_addedSockets.contains(pSocket->impl()))
					{
						if (pfd.revents & POLLIN)
							result[*pSocket] |= PollSet::POLL_READ;
						if (pfd.revents & POLLOUT)
							result[*pSocket] |= PollSet::POLL_WRITE;
						if (pfd.revents & POLLERR)
							result[*pSocket] |= PollSet::POLL_ERROR;
						if (pfd.revents & POLLHUP)
						{
							if (const int mode = hangUpMode(pfd); mode != 0) result[*pSocket] |= mode;
						}
					}
				}
			}

			const bool wakeUpRequested = woken && _wakeUpRequested.exchange(false);
			const bool expired = !infinite && start.isElapsed(timeout.totalMicroseconds());
			// A wait that ends early without events, or a wake-up by add() or update() alone,
			// waits again: the caller takes an empty result for a timeout.
			if (!result.empty() || (rc > 0 && !woken) || wakeUpRequested || expired) return result;
		}
	}

	void wakeUp()
	{
		if (!_wakeUpRequested.exchange(true)) writeWakeUpByte();
	}

	[[nodiscard]] std::size_t size() const
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		return _socketMap.size();
	}

private:
	[[nodiscard]] poco_socket_t descriptorInSet(const Socket& socket) const
	{
		// Called with _mutex locked.
		if (poco_socket_t fd = socket.impl()->sockfd(); fd != POCO_INVALID_SOCKET)
		{
			auto it = _socketMap.find(fd);
			return (it != _socketMap.end() && it->second == socket) ? fd : POCO_INVALID_SOCKET;
		}

		// A socket without a descriptor, closed while in the set or never added,
		// is looked up by a scan of the set. Only the lookup of a closed socket
		// pays its linear cost, as a socket is to be removed before it is closed.
		auto it = std::find_if(_socketMap.begin(), _socketMap.end(),
			[&socket](const auto& entry) { return entry.second == socket; });
		return it != _socketMap.end() ? it->first : POCO_INVALID_SOCKET;
	}

	[[nodiscard]] const Socket* polledSocket(poco_socket_t fd) const
	{
		// Called with _mutex locked.
		// The socket added with the descriptor may have been closed since, and the
		// number given to a socket outside the set.
		auto it = _socketMap.find(fd);
		if (it == _socketMap.end() || it->second.impl()->sockfd() != fd) return nullptr;
		return &it->second;
	}

	[[nodiscard]] static int hangUpMode([[maybe_unused]] const pollfd& pfd)
	{
#if POCO_OS == POCO_OS_MAC_OS_X
		// macOS sets POLLHUP once either direction has ended, for a reset as for an
		// orderly shutdown, and never sets POLLOUT with it. MSG_PEEK returns the error
		// of a reset and, unlike SO_ERROR, leaves it for the next receive.
		char c;
		if (::recv(pfd.fd, &c, 1, MSG_PEEK | MSG_DONTWAIT) < 0 && SocketImpl::lastError() != POCO_EAGAIN)
			return PollSet::POLL_ERROR;
		if ((pfd.events & POLLOUT) == 0) return 0;
		pollfd output {.fd = pfd.fd, .events = POLLOUT, .revents = 0};
		return ::poll(&output, 1, 0) > 0 ? PollSet::POLL_WRITE : 0;
#else
		return PollSet::POLL_ERROR;
#endif
	}

	void setMode(short& target, int mode)
	{
		if (mode & PollSet::POLL_READ)
			target |= POLLIN;

		if (mode & PollSet::POLL_WRITE)
			target |= POLLOUT;

		// poll() ignores POLLERR here: it tells a socket polled for errors alone from one with mode 0.
		if (mode & PollSet::POLL_ERROR)
			target |= POLLERR;
	}

	void writeWakeUpByte()
	{
		static constexpr char c = 1;
		const PollSetWakeUps::Scope wakeUp(_wakeUps);
		if (wakeUp) static_cast<void>(_pipe.writeBytes(&c, 1));
	}

	mutable Poco::FastMutex         _mutex;
	std::map<poco_socket_t, Socket> _socketMap;
	std::map<poco_socket_t, int>    _addMap;
	std::set<poco_socket_t>         _removeSet;
	std::vector<pollfd>             _pollfds;
	// ::poll() waits on this copy of _pollfds without holding _mutex, so that
	// update() can change _pollfds in the meantime. Only poll() uses it; as
	// with _pollLock, one thread at a time may be in poll().
	std::vector<pollfd>             _polledFds;
	// The sockets added since poll() took the copy, so not polled by it
	std::set<const SocketImpl*>     _addedSockets;
	// Set while ::poll() waits on _polledFds and no add() or update() has woken it yet
	bool                            _changeWakesPoll {false};
	// Set by wakeUp() until poll() returns for it; further calls write no byte
	std::atomic<bool>               _wakeUpRequested {false};
	Poco::Pipe                      _pipe;
	IOLock                         _pollLock;
	PollSetWakeUps                 _wakeUps;
};


} // namespace Poco::Net
