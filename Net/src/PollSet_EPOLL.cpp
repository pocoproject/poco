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
#include "Poco/IOLock.h"
#include <atomic>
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
		int newMode = _sockets.mode(socket.impl()).value_or(0) | mode;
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
		_sockets.erase(socket.impl());
	}

	bool has(const Socket& socket) const
	{
		return _sockets.mode(socket.impl()).has_value();
	}

	bool empty() const
	{
		return _sockets.empty();
	}

	void clear()
	{
		(void) _sockets.clear();
		close(_epollfd);
#ifdef WEPOLL_H_
		_epollfd = epoll_create(1);
		if (!_epollfd) SocketImpl::error();
#else
		_epollfd = epoll_create1(EPOLL_CLOEXEC);
		if (_epollfd < 0) SocketImpl::error();
#endif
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

		PollSetSockets::WaitingScope waitingScope(_sockets);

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

		PollSetSockets::EventScope events(_sockets);

		for (int i = 0; i < rc; i++)
		{
			// A copy: epoll_event is packed on x86_64, so a reference to its data member is misaligned.
			const void* const pSocketImpl = _events[i].data.ptr;
			if (pSocketImpl != nullptr) // skip eventfd
			{
				int mode = 0;
				if (_events[i].events & (EPOLLIN | EPOLLRDNORM | EPOLLHUP))
					mode |= PollSet::POLL_READ;
				if (_events[i].events & (EPOLLOUT | EPOLLWRNORM))
					mode |= PollSet::POLL_WRITE;
				if (_events[i].events & EPOLLERR)
					mode |= PollSet::POLL_ERROR;
				events.report(result, pSocketImpl, mode);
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
		return _sockets.size();
	}

private:
	int updateImpl(const Socket& socket, int mode)
	{
		SocketImpl* sockImpl = socket.impl();
		poco_check_ptr(sockImpl);
		int ret = addFD(static_cast<int>(sockImpl->sockfd()), mode, EPOLL_CTL_MOD, sockImpl);
		if (ret == 0) _sockets.set(socket, mode);
		return ret;
	}

	int addImpl(const Socket& socket, int mode)
	{
		SocketImpl* sockImpl = socket.impl();
		poco_check_ptr(sockImpl);
		int newMode = _sockets.mode(sockImpl).value_or(0) | mode;
		int ret = addFD(static_cast<int>(sockImpl->sockfd()), newMode, EPOLL_CTL_ADD, sockImpl);
		if (ret == 0) _sockets.set(socket, newMode);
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

	PollSetSockets   _sockets;
	std::vector<struct epoll_event> _events;
	std::atomic<int> _eventfd;
	EPollHandle      _epollfd;
	IOLock          _pollLock;
};


const epoll_event PollSetImpl::EPOLL_NULL_EVENT = {0, {nullptr}};


} // namespace Poco::Net
