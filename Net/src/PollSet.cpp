//
// PollSet.cpp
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
#include "Poco/Net/NetException.h"
#include "Poco/Mutex.h"
#include "Poco/IOLock.h"
#include <algorithm>
#include <atomic>
#include <limits>
#include <ranges>
#include <set>


#if defined(POCO_HAVE_FD_EPOLL)
	#ifdef POCO_OS_FAMILY_WINDOWS
		#include "Poco/Net/DatagramSocket.h"
		#include "Poco/Net/SocketAddress.h"
		#include "wepoll.h"
		#include <memory>
	#else
		#include <sys/epoll.h>
		#include <sys/eventfd.h>
	#endif
#elif defined(POCO_HAVE_FD_POLL)
	#ifndef _WIN32
		#include <poll.h>
		#include "Poco/Clock.h"
		#include "Poco/Pipe.h"
	#endif
#endif


namespace Poco::Net {


#if defined(POCO_HAVE_FD_EPOLL) || defined(POCO_HAVE_FD_POLL)


namespace {


int pollMilliseconds(const Poco::Timespan& remainingTime)
	/// Returns the remaining time in milliseconds for epoll_wait() and poll(),
	/// limited to INT_MAX; a negative time is returned as -1, which they take
	/// as no timeout.
{
	if (remainingTime < 0) return -1;
	return static_cast<int>(std::min<Poco::Int64>(remainingTime.totalMilliseconds(), std::numeric_limits<int>::max()));
}


} // namespace


#endif


#if defined(POCO_HAVE_FD_EPOLL)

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


#elif defined(POCO_HAVE_FD_POLL)


//
// BSD/Windows implementation using poll/WSAPoll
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
		else _addMap[fd] |= mode;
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

	bool has(const Socket& socket) const
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		SocketImpl* sockImpl = socket.impl();
		return sockImpl != nullptr && descriptorInSet(socket) != POCO_INVALID_SOCKET;
	}

	bool empty() const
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
				_polledFds = _pollfds;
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
				(void) _pipe.readBytes(&c, 1);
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
						if (pfd.revents & POLLERR || (pfd.revents & POLLHUP))
							result[*pSocket] |= PollSet::POLL_ERROR;
					}
				}
			}

			const bool wakeUpRequested = woken && _wakeUpRequested.exchange(false);
			const bool expired = !infinite && start.isElapsed(timeout.totalMicroseconds());
			// A wake-up by add() or update() alone waits again: the caller takes an empty result for a timeout.
			if (!result.empty() || !woken || wakeUpRequested || expired) return result;
		}
	}

	void wakeUp()
	{
		if (!_wakeUpRequested.exchange(true)) writeWakeUpByte();
	}

	std::size_t size() const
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
			return (it != _socketMap.end() && it->second.impl() == socket.impl()) ? fd : POCO_INVALID_SOCKET;
		}

		// A socket without a descriptor, closed while in the set or never added,
		// is looked up by a scan of the set. Only the lookup of a closed socket
		// pays its linear cost, as a socket is to be removed before it is closed.
		auto it = std::find_if(_socketMap.begin(), _socketMap.end(),
			[&socket](const auto& entry) { return entry.second.impl() == socket.impl(); });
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

	void setMode(short& target, int mode)
	{
		if (mode & PollSet::POLL_READ)
			target |= POLLIN;

		if (mode & PollSet::POLL_WRITE)
			target |= POLLOUT;
	}

	void writeWakeUpByte()
	{
		static constexpr char c = 1;
		if (_pollLock.isClosed())
			return;
		(void) _pipe.writeBytes(&c, 1);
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
};


#else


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
			Poco::Timestamp start;
			rc = ::select(nfd + 1, &fdRead, &fdWrite, &fdExcept, infinite ? nullptr : &tv);
			if (rc < 0 && SocketImpl::lastError() == POCO_EINTR && !infinite)
			{
				Poco::Timestamp end;
				Poco::Timespan waited = end - start;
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


#endif


namespace
{
	void checkDescriptor(const Socket& socket)
	{
		// The poll() and select() implementations ignore a socket without a
		// descriptor, while epoll_ctl() fails; checking here makes all of them reject it.
		const SocketImpl* pImpl = socket.impl();
		poco_check_ptr (pImpl);
		if (pImpl->sockfd() == POCO_INVALID_SOCKET) throw InvalidSocketException();
	}
}


PollSet::PollSet():
	_pImpl(new PollSetImpl)
{
}


PollSet::~PollSet()
{
	delete _pImpl;
}


void PollSet::add(const Socket& socket, int mode)
{
	checkDescriptor(socket);
	_pImpl->add(socket, mode);
}


void PollSet::remove(const Socket& socket)
{
	_pImpl->remove(socket);
}


void PollSet::update(const Socket& socket, int mode)
{
	checkDescriptor(socket);
	_pImpl->update(socket, mode);
}


bool PollSet::has(const Socket& socket) const
{
	return _pImpl->has(socket);
}


bool PollSet::empty() const
{
	return _pImpl->empty();
}


void PollSet::clear()
{
	_pImpl->clear();
}


PollSet::SocketModeMap PollSet::poll(const Poco::Timespan& timeout)
{
	return _pImpl->poll(timeout);
}


int PollSet::count() const
{
	return static_cast<int>(_pImpl->size());
}


std::size_t PollSet::size() const
{
	return _pImpl->size();
}


void PollSet::wakeUp()
{
	_pImpl->wakeUp();
}


} // namespace Poco::Net
