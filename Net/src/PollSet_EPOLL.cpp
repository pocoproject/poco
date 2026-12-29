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
#include "Poco/Mutex.h"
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
		if ((err) || _epollfd == nullptr)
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
		if (_epollfd != nullptr) close(_epollfd);
#else
		if (_eventfd > 0) close(_eventfd.exchange(0));
		if (_epollfd >= 0) close(_epollfd);
#endif
		_pollLock.wait();
	}

	void add(const Socket& socket, int mode)
	{
		Poco::FastMutex::ScopedLock lock(_changeMutex);
		SocketImpl* sockImpl = socket.impl();
		const std::optional<int> oldMode = _sockets.mode(sockImpl);
		const int newMode = oldMode.value_or(0) | mode;
		// Recorded before the descriptor is registered: a wait in another thread
		// can return an event of the socket at once, and poll() reports only the
		// events of the sockets in the set.
		_sockets.set(socket, newMode);
		const int fd = static_cast<int>(sockImpl->sockfd());
		int err = addFD(fd, newMode, EPOLL_CTL_ADD, sockImpl);
		if (err != 0 && errno == EEXIST) err = addFD(fd, newMode, EPOLL_CTL_MOD, sockImpl);
		if (err == 0 && newMode == 0) err = deleteFD(socket);
		if (err != 0)
		{
			const int code = SocketImpl::lastError();
			if (oldMode.has_value()) _sockets.set(socket, *oldMode);
			else _sockets.erase(sockImpl);
			SocketImpl::error(code);
		}
		_sockets.takeDescriptor(sockImpl);
	}

	void update(const Socket& socket, int mode)
	{
		Poco::FastMutex::ScopedLock lock(_changeMutex);
		int err = updateImpl(socket, mode);
		if (err) SocketImpl::error();
	}

	void remove(const Socket& socket)
	{
		Poco::FastMutex::ScopedLock lock(_changeMutex);
		const int err = _sockets.hasDescriptor(socket.impl()) ? deleteFD(socket) : 0;
		if (err != 0) SocketImpl::error(err);
		_sockets.erase(socket.impl());
	}

	[[nodiscard]] bool has(const Socket& socket) const
	{
		return !socket.isNull() && _sockets.mode(socket.impl()).has_value();
	}

	[[nodiscard]] bool empty() const
	{
		return _sockets.empty();
	}

	void clear()
	{
		// Destroyed after the lock is released: the last reference closes a socket.
		std::vector<Socket> removed;
		Poco::FastMutex::ScopedLock lock(_changeMutex);
		// The descriptors stay: a wait in another thread polls the sockets added after clear().
		// The removed sockets keep their descriptors open until their registrations are deleted.
		removed = _sockets.clear();
		int err = 0;
		for (const Socket& socket: removed)
		{
			const int code = deleteFD(socket);
			if (err == 0) err = code;
		}
		if (err != 0) SocketImpl::error(err);
	}

	PollSet::SocketModeMap poll(const Poco::Timespan& timeout)
	{
		PollSet::SocketModeMap result;

		ScopedIOLock pollLock(_pollLock);
		if (!pollLock)
			return result;

		PollSetSockets::WaitingScope waitingScope(_sockets);
		const std::size_t count = waitForEvents(pollLock, timeout, _events,
			[this](epoll_event* pEvents, int size, const Poco::Timespan& remainingTime)
			{
				return epoll_wait(_epollfd, pEvents, size, pollMilliseconds(remainingTime));
			});
		if (count == 0)
			return result;

		PollSetSockets::EventScope events(_sockets);

		for (std::size_t i = 0; i < count; i++)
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
#ifdef WEPOLL_H_
				// wepoll reports a connection reset by the peer as EPOLLHUP alone.
				if (_events[i].events & (EPOLLERR | EPOLLHUP))
#else
				if (_events[i].events & EPOLLERR)
#endif
					mode |= PollSet::POLL_ERROR;
				events.report(result, pSocketImpl, mode);
			}
			else if (_events[i].events & EPOLLIN) // eventfd signaled
			{
#ifdef WEPOLL_H_
				if (_pEventSocket != nullptr)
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

	[[nodiscard]] std::size_t size() const
	{
		return _sockets.size();
	}

private:
	int updateImpl(const Socket& socket, int mode)
	{
		SocketImpl* sockImpl = socket.impl();
		if (has(socket) && !_sockets.hasDescriptor(sockImpl))
		{
			_sockets.set(socket, mode);
			return 0;
		}
		const int fd = static_cast<int>(sockImpl->sockfd());
		int ret = addFD(fd, mode, EPOLL_CTL_MOD, sockImpl);
		// The descriptor is not registered after mode 0, nor when the socket was closed and opened again.
		if (ret != 0 && errno == ENOENT && has(socket)) ret = addFD(fd, mode, EPOLL_CTL_ADD, sockImpl);
		// epoll reports EPOLLHUP and EPOLLERR of every registered descriptor. For a
		// socket polled for nothing, they would end each wait at once.
		if (ret == 0 && mode == 0) ret = deleteFD(socket);
		if (ret == 0)
		{
			_sockets.set(socket, mode);
			_sockets.takeDescriptor(sockImpl);
		}
		return ret;
	}

	[[nodiscard]] int deleteFD(const Socket& socket)
		/// Returns the error code, or 0 also if closing the socket has removed
		/// its descriptor from the epoll set.
	{
		const poco_socket_t fd = socket.impl()->sockfd();
		struct epoll_event ev{};
		if (fd == POCO_INVALID_SOCKET || epoll_ctl(_epollfd, EPOLL_CTL_DEL, fd, &ev) == 0) return 0;
		return (errno == ENOENT || errno == EBADF) ? 0 : SocketImpl::lastError();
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
		if (_pEventSocket == nullptr)
		{
			_pEventSocket = std::make_unique<DatagramSocket>(eventSA, true);
			_pEventSocket->setBlocking(false);
		}
		return static_cast<int>(_pEventSocket->impl()->sockfd());
	}

	std::unique_ptr<DatagramSocket> _pEventSocket;
#endif // WEPOLL_H_

	// Held while the epoll set and _sockets are changed together.
	Poco::FastMutex  _changeMutex;
	PollSetSockets   _sockets;
	std::vector<struct epoll_event> _events;
	std::atomic<int> _eventfd;
	EPollHandle      _epollfd;
	IOLock          _pollLock;
};


const epoll_event PollSetImpl::EPOLL_NULL_EVENT = {0, {nullptr}};


} // namespace Poco::Net
