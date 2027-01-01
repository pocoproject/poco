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
#include "Poco/IOLock.h"
#include "Poco/Mutex.h"
#include "Poco/Clock.h"
#include <algorithm>
#include <atomic>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <thread>
#include <type_traits>
#include <unordered_map>
#include <vector>


namespace Poco::Net {


#if defined(POCO_HAVE_FD_EPOLL) || (defined(POCO_HAVE_FD_POLL) && !defined(POCO_HAVE_FD_KQUEUE))


namespace {


int pollMilliseconds(const Poco::Timespan& remainingTime)
	/// Returns the remaining time in milliseconds for epoll_wait() and poll(),
	/// rounded up and limited to INT_MAX; a negative time is returned as -1,
	/// which they take as no timeout.
{
	if (remainingTime < 0) return -1;
	// Rounded up: a rest of less than a millisecond would be a wait of 0, which returns at once.
	const Poco::Int64 milliseconds = remainingTime.totalMilliseconds() + (remainingTime.totalMicroseconds() % 1000 != 0 ? 1 : 0);
	return static_cast<int>(std::min<Poco::Int64>(milliseconds, std::numeric_limits<int>::max()));
}


} // namespace


#endif


#if defined(POCO_HAVE_FD_EPOLL) || defined(POCO_HAVE_FD_KQUEUE) || defined(POCO_HAVE_FD_POLL)


class PollSetWakeUps final
	/// The wake-ups of a PollSet in progress. A wake-up uses the wake-up
	/// descriptor only within a Scope, and the PollSet closes the descriptor
	/// only after close(), so that no wake-up writes to a closed descriptor or
	/// to another one that was given its number. Unlike IOLock, it supports
	/// wake-ups by several threads at a time.
{
public:
	PollSetWakeUps() = default;
	~PollSetWakeUps() = default;
	PollSetWakeUps(const PollSetWakeUps&) = delete;
	PollSetWakeUps(PollSetWakeUps&&) = delete;
	PollSetWakeUps& operator = (const PollSetWakeUps&) = delete;
	PollSetWakeUps& operator = (PollSetWakeUps&&) = delete;

	void close();
		/// Refuses further wake-ups and waits until those in progress have ended.

	class Scope;

private:
	std::atomic<bool> _closed{false};
	std::atomic<int>  _inProgress{0};
};


class PollSetWakeUps::Scope final
	/// A wake-up in progress, unless the wake-ups are closed.
{
public:
	POCO_NODISCARD_CTOR explicit Scope(PollSetWakeUps& wakeUps);
		/// Starts a wake-up.

	~Scope();
		/// Ends the wake-up.

	Scope() = delete;
	Scope(const Scope&) = delete;
	Scope(Scope&&) = delete;
	Scope& operator = (const Scope&) = delete;
	Scope& operator = (Scope&&) = delete;

	[[nodiscard]] explicit operator bool() const;
		/// Returns true if the wake-up descriptor can be used.

private:
	PollSetWakeUps& _wakeUps;
	bool            _open;
};


void PollSetWakeUps::close()
{
	_closed = true;
	// Not atomic wait(): the last Scope would have to notify after its decrement,
	// when the PollSet may be destroyed already. A wake-up does not block for long.
	while (_inProgress != 0) std::this_thread::yield();
}


PollSetWakeUps::Scope::Scope(PollSetWakeUps& wakeUps):
	_wakeUps(wakeUps)
{
	// Counted before _closed is read: either close() sees the count, or this sees _closed.
	++_wakeUps._inProgress;
	_open = !_wakeUps._closed;
}


PollSetWakeUps::Scope::~Scope()
{
	--_wakeUps._inProgress;
}


PollSetWakeUps::Scope::operator bool() const
{
	return _open;
}


#endif


#if defined(POCO_HAVE_FD_EPOLL) || defined(POCO_HAVE_FD_KQUEUE)


namespace {


[[nodiscard]] bool keepWaiting(const Poco::Clock& start, Poco::Timespan& remainingTime)
	/// Deducts the time elapsed since start from remainingTime.
	/// Returns false if no time remains.
{
	const Poco::Timespan waited(start.elapsed());
	if (waited < remainingTime)
	{
		remainingTime -= waited;
		return true;
	}
	return false;
}


template <typename Event, typename Wait>
[[nodiscard]] std::size_t waitForEvents(const ScopedIOLock& pollLock, const Poco::Timespan& timeout, std::vector<Event>& events, const Wait& wait)
	/// Calls wait() with the event list, its size and the remaining time until
	/// it returns events, the timeout expires or the poll lock is closed. A wait
	/// that a signal interrupts or that ends early is repeated while time remains;
	/// a negative timeout waits without limit. wait() returns what epoll_wait()
	/// and kevent() return. Doubles the event list after a wait that filled it.
	/// Returns the number of events, or 0. Throws through Socket::error() if
	/// a wait fails while the poll lock is not closed.
{
	static_assert(std::is_invocable_r_v<int, const Wait&, Event*, int, const Poco::Timespan&>,
		"wait() must take the event list, its size and the remaining time, and return an int");

	const bool infinite = timeout < 0;
	Poco::Timespan remainingTime(timeout);
	while (true)
	{
		const Poco::Clock start;
		const int rc = wait(events.data(), static_cast<int>(events.size()), remainingTime);
		if (rc == 0)
		{
			if (!pollLock.isClosed() && keepWaiting(start, remainingTime)) continue;
			return 0;
		}
		if (rc > 0)
		{
			// if we are hitting the events limit, resize it; even without resizing, the subsequent
			// calls would round-robin through the remaining ready sockets, but it's better to give
			// the call enough room once we start hitting the boundary
			if (static_cast<std::size_t>(rc) >= events.size())
			{
				events.resize(events.size()*2);
			}
			return static_cast<std::size_t>(rc);
		}
		// if interrupted and there's still time left, keep waiting
		if (Socket::lastError() == POCO_EINTR)
		{
			if (!pollLock.isClosed() && (infinite || keepWaiting(start, remainingTime))) continue;
			return 0;
		}
		if (pollLock.isClosed()) return 0;
		Socket::error();
		return 0;
	}
}


} // namespace


class PollSetSockets final
	/// The sockets of a PollSet that is implemented on a kernel event queue,
	/// keyed by their SocketImpl, with their modes. Records the sockets
	/// removed while poll() waits, whose events poll() does not report.
{
public:
	PollSetSockets() = default;
	~PollSetSockets() = default;
	PollSetSockets(const PollSetSockets&) = delete;
	PollSetSockets(PollSetSockets&&) = delete;
	PollSetSockets& operator = (const PollSetSockets&) = delete;
	PollSetSockets& operator = (PollSetSockets&&) = delete;

	[[nodiscard]] std::optional<int> mode(const SocketImpl* pImpl) const;
		/// Returns the mode of the socket, or no value if it is not in the set.

	void set(const Socket& socket, int mode);
		/// Adds the socket with the given mode, or replaces its mode.

	void erase(const SocketImpl* pImpl);
		/// Removes the socket. While poll() waits, records it as removed.

	void takeDescriptor(const SocketImpl* pImpl);
		/// Makes the socket the one that the registration of its descriptor reports.

	[[nodiscard]] bool hasDescriptor(const SocketImpl* pImpl) const;
		/// Returns false if the registration of its descriptor reports
		/// another socket of the set.

	[[nodiscard]] bool empty() const;
		/// Returns true if the set has no sockets.

	[[nodiscard]] std::size_t size() const;
		/// Returns the number of sockets in the set.

	[[nodiscard]] std::vector<Socket> clear();
		/// Removes all sockets and returns them. While poll() waits, records
		/// them as removed.

	class WaitingScope;
	class EventScope;

private:
	using SocketMap = std::map<const void*, std::pair<Socket, int>>;

	mutable Poco::FastMutex _mutex;
	SocketMap               _socketMap;
	// The socket that the registration of a descriptor reports
	std::unordered_map<poco_socket_t, const SocketImpl*> _descriptors;
	// The sockets removed since poll() started waiting, recorded only
	// while _waiting is set, so that the set does not grow between polls
	std::set<const void*>   _removedSockets;
	bool                    _waiting = false;
};


class PollSetSockets::WaitingScope final
	/// Sets the waiting state for the time poll() waits and takes the events,
	/// and resets it on every exit, also when the wait fails and poll() throws.
{
public:
	POCO_NODISCARD_CTOR explicit WaitingScope(PollSetSockets& sockets);
		/// Forgets the sockets recorded as removed by the previous poll()
		/// and sets the waiting state.

	~WaitingScope();
		/// Resets the waiting state.

	WaitingScope() = delete;
	WaitingScope(const WaitingScope&) = delete;
	WaitingScope(WaitingScope&&) = delete;
	WaitingScope& operator = (const WaitingScope&) = delete;
	WaitingScope& operator = (WaitingScope&&) = delete;

private:
	PollSetSockets& _sockets;
};


class PollSetSockets::EventScope final
	/// Holds the lock of the set while poll() maps the events of one wait.
{
public:
	POCO_NODISCARD_CTOR explicit EventScope(const PollSetSockets& sockets);
		/// Locks the set.

	~EventScope() = default;

	EventScope() = delete;
	EventScope(const EventScope&) = delete;
	EventScope(EventScope&&) = delete;
	EventScope& operator = (const EventScope&) = delete;
	EventScope& operator = (EventScope&&) = delete;

	void report(PollSet::SocketModeMap& result, const void* pImpl, int mode) const;
		/// Adds mode to the entry of the socket in result, unless mode is 0,
		/// the socket is not in the set, or it was removed while poll() waited.

private:
	const PollSetSockets&       _sockets;
	Poco::FastMutex::ScopedLock _lock;
};


std::optional<int> PollSetSockets::mode(const SocketImpl* pImpl) const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	if (const auto it = _socketMap.find(pImpl); it != _socketMap.end()) return it->second.second;
	return std::nullopt;
}


void PollSetSockets::set(const Socket& socket, int mode)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	_socketMap[socket.impl()] = {socket, mode};
}


void PollSetSockets::erase(const SocketImpl* pImpl)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	const auto it = _descriptors.find(pImpl->sockfd());
	if (it != _descriptors.end() && it->second == pImpl) _descriptors.erase(it);
	if (_socketMap.erase(pImpl) != 0 && _waiting) _removedSockets.insert(pImpl);
}


void PollSetSockets::takeDescriptor(const SocketImpl* pImpl)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	_descriptors[pImpl->sockfd()] = pImpl;
}


bool PollSetSockets::hasDescriptor(const SocketImpl* pImpl) const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	const poco_socket_t fd = pImpl->sockfd();
	const auto it = _descriptors.find(fd);
	if (it == _descriptors.end() || it->second == pImpl) return true;
	// A socket closed while in the set leaves its entry behind, also when it is removed and destroyed.
	return !_socketMap.contains(it->second) || it->second->sockfd() != fd;
}


bool PollSetSockets::empty() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	return _socketMap.empty();
}


std::size_t PollSetSockets::size() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	return _socketMap.size();
}


std::vector<Socket> PollSetSockets::clear()
{
	SocketMap removed;
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		if (_waiting)
		{
			for (const auto& entry: _socketMap)
			{
				_removedSockets.insert(entry.first);
			}
		}
		removed.swap(_socketMap);
		_descriptors.clear();
	}
	std::vector<Socket> sockets;
	sockets.reserve(removed.size());
	std::ranges::transform(removed, std::back_inserter(sockets), [](const auto& entry) { return entry.second.first; });
	return sockets;
}


PollSetSockets::WaitingScope::WaitingScope(PollSetSockets& sockets):
	_sockets(sockets)
{
	Poco::FastMutex::ScopedLock lock(_sockets._mutex);
	_sockets._removedSockets.clear();
	_sockets._waiting = true;
}


PollSetSockets::WaitingScope::~WaitingScope()
{
	try
	{
		Poco::FastMutex::ScopedLock lock(_sockets._mutex);
		_sockets._waiting = false;
	}
	catch (...)
	{
		poco_unexpected();
	}
}


PollSetSockets::EventScope::EventScope(const PollSetSockets& sockets):
	_sockets(sockets),
	_lock(sockets._mutex)
{
}


void PollSetSockets::EventScope::report(PollSet::SocketModeMap& result, const void* pImpl, int mode) const
{
	if (mode == 0) return;
	// A socket removed while poll() waited may have been destroyed and its
	// address given to a socket added since, which the event is not for.
	const auto it = _sockets._socketMap.find(pImpl);
	if (it != _sockets._socketMap.end() && !_sockets._removedSockets.contains(pImpl))
		result[it->second.first] |= mode;
}


#endif


} // namespace Poco::Net


#if defined(POCO_HAVE_FD_EPOLL)
#include "PollSet_EPOLL.cpp"
#elif defined(POCO_HAVE_FD_KQUEUE)
#include "PollSet_KQUEUE.cpp"
#elif defined(POCO_HAVE_FD_POLL)
#include "PollSet_POLL.cpp"
#else
#include "PollSet_SELECT.cpp"
#endif


namespace Poco::Net {


namespace
{
	void checkDescriptor(const Socket& socket)
	{
		// The poll() and select() implementations ignore a socket without a
		// descriptor, while epoll_ctl() fails; checking here makes all of them reject it.
		const SocketImpl* pImpl = socket.impl();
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
	if (socket.isNull()) return;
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


std::size_t PollSet::size() const
{
	return _pImpl->size();
}


void PollSet::wakeUp()
{
	_pImpl->wakeUp();
}


} // namespace Poco::Net
