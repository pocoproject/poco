//
// PollSet_EPOLL.cpp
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
#include <atomic>
#include <set>
#ifdef POCO_OS_FAMILY_WINDOWS
	#include "Poco/Net/DatagramSocket.h"
	#include "Poco/Net/SocketAddress.h"
	#include "wepoll.h"
	#include <memory>
#else
	#include <sys/epoll.h>
	#include <sys/eventfd.h>
#endif


namespace Poco::Net {


//
// Implementation using epoll (Linux) or wepoll (Windows)
//


#ifdef WEPOLL_H_
namespace
{
	int close(HANDLE h)
	{
		return epoll_close(h);
	}
}
#endif // WEPOLL_H_


class PollSetImpl
{
public:
	using Mutex = Poco::FastMutex;
	using ScopedLock = Mutex::ScopedLock;
	using SocketMode = std::pair<Socket, int>;
	using SocketMap = std::map<void*, SocketMode>;

	static const epoll_event EPOLL_NULL_EVENT;

	PollSetImpl(): _events(FD_SETSIZE, EPOLL_NULL_EVENT),
#ifdef WEPOLL_H_
		_eventfd(eventfd(0, 0)),
		_epollfd(epoll_create(1))
#else
		_eventfd(eventfd(0, EFD_CLOEXEC)),
		_epollfd(epoll_create1(EPOLL_CLOEXEC))
#endif
	{
		int err = addFD(_eventfd, PollSet::POLL_READ, EPOLL_CTL_ADD);
#ifdef WEPOLL_H_
		if ((err) || !_epollfd)
#else
		if ((err) || (_epollfd < 0))
#endif
		{
			SocketImpl::error();
		}
	}

	~PollSetImpl()
	{
		// Signal shutdown, close fds to wake up epoll_wait(), then wait
		// for poll() to exit before freeing memory (since epoll_wait()
		// writes to _events).
		_pollLock.markClosed();
#ifdef WEPOLL_H_
		if (_epollfd) close(_epollfd);
#else
		if (_eventfd > 0) close(_eventfd.exchange(0));
		if (_epollfd >= 0) close(_epollfd);
#endif
		_pollLock.wait();
	}

	void add(const Socket& socket, int mode)
	{
		int newMode = getNewMode(socket.impl(), mode);
		int err = addImpl(socket, newMode);
		if (err)
		{
			if (errno == EEXIST) update(socket, newMode);
			else SocketImpl::error();
		}
	}

	void update(const Socket& socket, int mode)
	{
		int err = updateImpl(socket, mode);
		if (err) SocketImpl::error();
	}

	void remove(const Socket& socket)
	{
		poco_socket_t fd = socket.impl()->sockfd();
		struct epoll_event ev;
		ev.events = 0;
		ev.data.ptr = nullptr;

		// Closing a socket has removed its descriptor from the epoll set.
		if (fd != POCO_INVALID_SOCKET && epoll_ctl(_epollfd, EPOLL_CTL_DEL, fd, &ev) != 0)
			SocketImpl::error();
		ScopedLock lock(_mutex);
		if (_socketMap.erase(socket.impl()) != 0 && _waiting) _removedSockets.insert(socket.impl());
	}

	bool has(const Socket& socket) const
	{
		SocketImpl* sockImpl = socket.impl();
		ScopedLock lock(_mutex);
		return sockImpl &&
			(_socketMap.find(sockImpl) != _socketMap.end());
	}

	bool empty() const
	{
		ScopedLock lock(_mutex);
		return _socketMap.empty();
	}

	void clear()
	{
		{
			ScopedLock lock(_mutex);

			close(_epollfd);
			if (_waiting)
			{
				for (const auto& entry: _socketMap)
				{
					_removedSockets.insert(entry.first);
				}
			}
			_socketMap.clear();
#ifdef WEPOLL_H_
			_epollfd = epoll_create(1);
			if (!_epollfd) SocketImpl::error();
#else
			_epollfd = epoll_create1(EPOLL_CLOEXEC);
			if (_epollfd < 0) SocketImpl::error();
#endif
		}
#ifndef WEPOLL_H_
		close(_eventfd.exchange(0));
		_eventfd = eventfd(0, EFD_CLOEXEC);
#endif
		addFD(_eventfd, PollSet::POLL_READ, EPOLL_CTL_ADD);
	}

	PollSet::SocketModeMap poll(const Poco::Timespan& timeout)
	{
		PollSet::SocketModeMap result;
		const bool infinite = timeout < 0;
		Poco::Timespan remainingTime(timeout);
		int rc;

		ScopedIOLock pollLock(_pollLock);
		if (!pollLock)
			return result;

		WaitingScope waitingScope(*this);

		while (true)
		{
			Poco::Timestamp start;
			rc = epoll_wait(_epollfd, _events.data(), static_cast<int>(_events.size()), pollMilliseconds(remainingTime));
			if (rc == 0)
			{
				if (!pollLock.isClosed() && keepWaiting(start, remainingTime)) continue;
				return result;
			}

			// if we are hitting the events limit, resize it; even without resizing, the subseqent
			// calls would round-robin through the remaining ready sockets, but it's better to give
			// the call enough room once we start hitting the boundary
			if (rc > 0 && static_cast<size_t>(rc) >= _events.size())
			{
				_events.resize(_events.size()*2);
			}
			else if (rc < 0)
			{
				// if interrupted and there's still time left, keep waiting
				if (SocketImpl::lastError() == POCO_EINTR)
				{
					if (!pollLock.isClosed() && (infinite || keepWaiting(start, remainingTime))) continue;
				}
				else if (pollLock.isClosed())
				{
					return result;
				}
				else SocketImpl::error();
			}
			break;
		}

		ScopedLock lock(_mutex);

		for (int i = 0; i < rc; i++)
		{
			// A copy: epoll_event is packed on x86_64, so a reference to its data member is misaligned.
			void* const pSocketImpl = _events[i].data.ptr;
			if (pSocketImpl != nullptr) // skip eventfd
			{
				// A socket removed while epoll_wait() ran may have been destroyed and its
				// address given to a socket added since, which the event is not for.
				SocketMap::iterator it = _socketMap.find(pSocketImpl);
				if (it != _socketMap.end() && _removedSockets.find(it->first) == _removedSockets.end())
				{
					if (_events[i].events & (EPOLLIN | EPOLLRDNORM | EPOLLHUP))
						result[it->second.first] |= PollSet::POLL_READ;
					if (_events[i].events & (EPOLLOUT | EPOLLWRNORM))
						result[it->second.first] |= PollSet::POLL_WRITE;
					if (_events[i].events & EPOLLERR)
						result[it->second.first] |= PollSet::POLL_ERROR;
				}
			}
			else if (_events[i].events & EPOLLIN) // eventfd signaled
			{
#ifdef WEPOLL_H_
				if (_pEventSocket)
				{
					char val;
					Poco::Net::SocketAddress sa;
					_pEventSocket->receiveFrom(&val, sizeof(val), sa);
				}
#else
				std::uint64_t val;
				if (read(_eventfd, &val, sizeof(val)) < 0)
					poco_debugger_msg("eventfd read failed");
#endif
			}
		}
		return result;
	}

	void wakeUp()
	{
		if (_pollLock.isClosed())
			return;
#ifdef WEPOLL_H_
		char val = 1;
		_pEventSocket->sendTo(&val, sizeof(val), _pEventSocket->address());
#else
		// This is guaranteed to write into a valid fd,
		// or 0 (meaning PollSet is being destroyed).
		// Errors are ignored.
		std::uint64_t val = 1;
		[[maybe_unused]] auto n = write(_eventfd, &val, sizeof(val));
#endif
	}

	std::size_t size() const
	{
		ScopedLock lock(_mutex);
		return _socketMap.size();
	}

private:
	int getNewMode(SocketImpl* sockImpl, int mode)
	{
		ScopedLock lock(_mutex);
		auto it = _socketMap.find(sockImpl);
		if (it != _socketMap.end())
			mode |= it->second.second;
		return mode;
	}

	void socketMapUpdate(const Socket& socket, int mode)
	{
		SocketImpl* sockImpl = socket.impl();
		ScopedLock lock(_mutex);
		_socketMap[sockImpl] = {socket, mode};
	}

	int updateImpl(const Socket& socket, int mode)
	{
		SocketImpl* sockImpl = socket.impl();
		poco_check_ptr(sockImpl);
		int ret = addFD(static_cast<int>(sockImpl->sockfd()), mode, EPOLL_CTL_MOD, sockImpl);
		if (ret == 0) socketMapUpdate(socket, mode);
		return ret;
	}

	int addImpl(const Socket& socket, int mode)
	{
		SocketImpl* sockImpl = socket.impl();
		poco_check_ptr(sockImpl);
		int newMode = getNewMode(sockImpl, mode);
		int ret = addFD(static_cast<int>(sockImpl->sockfd()), newMode, EPOLL_CTL_ADD, sockImpl);
		if (ret == 0) socketMapUpdate(socket, newMode);
		return ret;
	}

	int addFD(int fd, int mode, int op, void* ptr = nullptr)
	{
		struct epoll_event ev{};
		ev.events = 0;
		if (mode & PollSet::POLL_READ)
			ev.events |= EPOLLIN;
		if (mode & PollSet::POLL_WRITE)
			ev.events |= EPOLLOUT;
		if (mode & PollSet::POLL_ERROR)
			ev.events |= EPOLLERR;
		ev.data.ptr = ptr;
		return epoll_ctl(_epollfd, op, fd, &ev);
	}

	static bool keepWaiting(const Poco::Timestamp& start, Poco::Timespan& remainingTime)
	{
		Poco::Timestamp end;
		Poco::Timespan waited = end - start;
		if (waited < remainingTime)
		{
			remainingTime -= waited;
			return true;
		}
		return false;
	}

	class WaitingScope
		/// Sets _waiting for the time poll() waits and the events are taken,
		/// and resets it on every exit, also when epoll_wait() fails and
		/// poll() throws.
	{
	public:
		POCO_NODISCARD_CTOR explicit WaitingScope(PollSetImpl& pollSet): _pollSet(pollSet)
		{
			ScopedLock lock(_pollSet._mutex);
			_pollSet._removedSockets.clear();
			_pollSet._waiting = true;
		}

		~WaitingScope()
		{
			try
			{
				ScopedLock lock(_pollSet._mutex);
				_pollSet._waiting = false;
			}
			catch (...)
			{
				poco_unexpected();
			}
		}

		WaitingScope() = delete;
		WaitingScope(const WaitingScope&) = delete;
		WaitingScope(WaitingScope&&) = delete;
		WaitingScope& operator = (const WaitingScope&) = delete;
		WaitingScope& operator = (WaitingScope&&) = delete;

	private:
		PollSetImpl& _pollSet;
	};

#ifndef WEPOLL_H_
	using EPollHandle = std::atomic<int>;
#else // WEPOLL_H_
	using EPollHandle = std::atomic<HANDLE>;

	int eventfd(int, int)
	{
		static const SocketAddress eventSA("127.0.0.238"s, 0);
		if (!_pEventSocket)
		{
			_pEventSocket.reset(new DatagramSocket(eventSA, true));
			_pEventSocket->setBlocking(false);
		}
		return static_cast<int>(_pEventSocket->impl()->sockfd());
	}

	std::unique_ptr<DatagramSocket> _pEventSocket;
#endif // WEPOLL_H_

	mutable Mutex _mutex;
	SocketMap     _socketMap;
	// The sockets removed since poll() started epoll_wait(), recorded only
	// while _waiting is set, so that the set does not grow between polls
	std::set<void*> _removedSockets;
	bool            _waiting = false;
	std::vector<struct epoll_event> _events;
	std::atomic<int> _eventfd;
	EPollHandle      _epollfd;
	IOLock          _pollLock;
};


const epoll_event PollSetImpl::EPOLL_NULL_EVENT = {0, {nullptr}};


} // namespace Poco::Net
