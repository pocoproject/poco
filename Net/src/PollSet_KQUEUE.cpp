//
// PollSet_KQUEUE.cpp
//
// Library: Net
// Package: Sockets
// Module:  PollSet
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/PollSet.h"
#include "Poco/Net/SocketImpl.h"
#include "Poco/IOLock.h"
#include "Poco/Mutex.h"
#include "Poco/Timespan.h"
#include <sys/event.h>
#include <fcntl.h>
#include <unistd.h>
#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <vector>
#if !defined(EVFILT_USER)
	#error "PollSet needs EVFILT_USER (macOS 10.6, FreeBSD 8.1)"
#endif


namespace Poco::Net {


namespace {


[[nodiscard]] timespec pollTimespec(const Poco::Timespan& remainingTime)
	/// Returns the remaining time for kevent(), limited to INT_MAX
	/// milliseconds, as pollMilliseconds() limits it for the other
	/// implementations. The time must not be negative.
{
	static constexpr Poco::Timespan::TimeDiff MAX_TIME = std::numeric_limits<int>::max() * Poco::Timespan::MILLISECONDS;
	static constexpr Poco::Timespan::TimeDiff NANOSECONDS_PER_MICROSECOND = 1000;

	poco_assert_dbg (remainingTime >= 0);
	const Poco::Timespan::TimeDiff time = std::min(remainingTime.totalMicroseconds(), MAX_TIME);
	timespec result{};
	result.tv_sec = static_cast<decltype(result.tv_sec)>(time / Poco::Timespan::SECONDS);
	result.tv_nsec = static_cast<decltype(result.tv_nsec)>((time % Poco::Timespan::SECONDS) * NANOSECONDS_PER_MICROSECOND);
	return result;
}


} // namespace


class PollSetImpl final
	/// The implementation of PollSet using kqueue (macOS and FreeBSD).
	/// Its members have the semantics of the PollSet members of the same name.
{
public:
	PollSetImpl();
	~PollSetImpl();

	PollSetImpl(const PollSetImpl&) = delete;
	PollSetImpl(PollSetImpl&&) = delete;
	PollSetImpl& operator = (const PollSetImpl&) = delete;
	PollSetImpl& operator = (PollSetImpl&&) = delete;

	void add(const Socket& socket, int mode);
	void update(const Socket& socket, int mode);
	void remove(const Socket& socket);
	[[nodiscard]] bool has(const Socket& socket) const;
	[[nodiscard]] bool empty() const;
	[[nodiscard]] std::size_t size() const;
	void clear();
	PollSet::SocketModeMap poll(const Poco::Timespan& timeout);
	void wakeUp();

private:
	static constexpr std::uintptr_t WAKE_UP_IDENT = 1;
	// EVFILT_READ and EVFILT_WRITE
	static constexpr std::size_t FILTER_COUNT = 2;

	using FilterChanges = std::array<struct kevent, FILTER_COUNT>;

	[[nodiscard]] static int createQueue();
		/// Returns a new kqueue descriptor, closed on exec, with the wake-up event.

	void trigger();
		/// Triggers the wake-up event. Errors are ignored.

	[[nodiscard]] int applyChanges(std::span<struct kevent> changes, int tolerated);
		/// Sets EV_RECEIPT in each change and applies all changes, also when
		/// some of them fail; the changes are replaced by their results. Returns
		/// the first error that is neither ENOENT nor tolerated, or 0.

	[[nodiscard]] int changeFilters(poco_socket_t fd, SocketImpl* pImpl, int oldMode, int newMode);
		/// Adds the read and write filters of the descriptor that newMode has
		/// and oldMode does not, and deletes those that oldMode has and newMode
		/// does not. Returns the result of applyChanges().

	[[nodiscard]] static FilterChanges deleteChanges(poco_socket_t fd);
		/// Returns the changes that delete both filters of the descriptor.

	// Held while the kernel queue and _sockets are changed together.
	Poco::FastMutex            _changeMutex;
	PollSetSockets             _sockets;
	std::vector<struct kevent> _events;
	const int                  _kqueue;
	const pid_t                _pid;
	IOLock                     _pollLock;
	PollSetWakeUps             _wakeUps;
};


PollSetImpl::PollSetImpl():
	_events(FD_SETSIZE),
	_kqueue(createQueue()),
	_pid(::getpid())
{
}


PollSetImpl::~PollSetImpl()
{
	// A child of fork() does not inherit the queue: there, its number may belong to another descriptor.
	if (::getpid() != _pid) return;

	// Not wakeUp(), which does nothing once the poll lock is closed.
	_pollLock.markClosed();
	trigger();
	_pollLock.wait();
	_wakeUps.close();
	::close(_kqueue);
}


void PollSetImpl::add(const Socket& socket, int mode)
{
	Poco::FastMutex::ScopedLock lock(_changeMutex);
	SocketImpl* pImpl = socket.impl();
	const poco_socket_t fd = pImpl->sockfd();
	const std::optional<int> oldMode = _sockets.mode(pImpl);
	const int newMode = oldMode.value_or(0) | mode;
	// Recorded before the filters are registered: a wait in another thread can
	// return an event of the socket at once, and poll() reports only the events
	// of the sockets in the set.
	_sockets.set(socket, newMode);
	// The filters of another socket with the descriptor are replaced or deleted.
	const int replacedMode = _sockets.hasDescriptor(pImpl) ? 0 : (PollSet::POLL_READ | PollSet::POLL_WRITE) & ~newMode;
	// Also the filters of oldMode: a socket closed and opened again has a new descriptor.
	const int err = changeFilters(fd, pImpl, replacedMode, newMode);
	if (err != 0)
	{
		// A partly applied change must not leave a filter that the set does not record.
		static_cast<void>(changeFilters(fd, pImpl, newMode, oldMode.value_or(0)));
		if (oldMode.has_value()) _sockets.set(socket, *oldMode);
		else _sockets.erase(pImpl);
		SocketImpl::error(err);
	}
	_sockets.takeDescriptor(pImpl);
}


void PollSetImpl::update(const Socket& socket, int mode)
{
	Poco::FastMutex::ScopedLock lock(_changeMutex);
	SocketImpl* pImpl = socket.impl();
	const std::optional<int> oldMode = _sockets.mode(pImpl);
	// As in the epoll implementation, where epoll_ctl() fails with ENOENT.
	if (!oldMode.has_value())
	{
		SocketImpl::error(ENOENT);
	}
	else if (!_sockets.hasDescriptor(pImpl))
	{
		_sockets.set(socket, mode);
	}
	else
	{
		const poco_socket_t fd = pImpl->sockfd();
		const int err = changeFilters(fd, pImpl, *oldMode, mode);
		if (err != 0)
		{
			static_cast<void>(changeFilters(fd, pImpl, mode, *oldMode));
			SocketImpl::error(err);
		}
		else
		{
			_sockets.set(socket, mode);
			_sockets.takeDescriptor(pImpl);
		}
	}
}


void PollSetImpl::remove(const Socket& socket)
{
	Poco::FastMutex::ScopedLock lock(_changeMutex);
	const SocketImpl* pImpl = socket.impl();
	const poco_socket_t fd = pImpl->sockfd();
	if (fd != POCO_INVALID_SOCKET && _sockets.hasDescriptor(pImpl))
	{
		FilterChanges changes = deleteChanges(fd);
		// EBADF: the descriptor was closed, which deleted its filters.
		const int err = applyChanges(changes, EBADF);
		if (err != 0) SocketImpl::error(err);
	}
	_sockets.erase(pImpl);
}


bool PollSetImpl::has(const Socket& socket) const
{
	return !socket.isNull() && _sockets.mode(socket.impl()).has_value();
}


bool PollSetImpl::empty() const
{
	return _sockets.empty();
}


std::size_t PollSetImpl::size() const
{
	return _sockets.size();
}


void PollSetImpl::clear()
{
	// Destroyed after the lock is released: the last reference closes a socket.
	std::vector<Socket> removed;
	Poco::FastMutex::ScopedLock lock(_changeMutex);
	// The removed sockets keep their descriptors open until their filters are deleted.
	removed = _sockets.clear();
	std::vector<struct kevent> changes;
	changes.reserve(FILTER_COUNT*removed.size());
	for (const Socket& socket: removed)
	{
		const poco_socket_t fd = socket.impl()->sockfd();
		if (fd != POCO_INVALID_SOCKET)
		{
			const FilterChanges socketChanges = deleteChanges(fd);
			changes.insert(changes.end(), socketChanges.begin(), socketChanges.end());
		}
	}
	const int err = applyChanges(changes, EBADF);
	if (err != 0) SocketImpl::error(err);
}


PollSet::SocketModeMap PollSetImpl::poll(const Poco::Timespan& timeout)
{
	PollSet::SocketModeMap result;

	ScopedIOLock pollLock(_pollLock);
	if (!pollLock)
		return result;

	PollSetSockets::WaitingScope waitingScope(_sockets);
	const std::size_t count = waitForEvents(pollLock, timeout, _events,
		[this](struct kevent* pEvents, int size, const Poco::Timespan& remainingTime)
		{
			timespec waitTime{};
			const timespec* pTimeout = nullptr;
			if (remainingTime >= 0)
			{
				waitTime = pollTimespec(remainingTime);
				pTimeout = &waitTime;
			}
			return ::kevent(_kqueue, nullptr, 0, pEvents, size, pTimeout);
		});
	if (count == 0)
		return result;

	PollSetSockets::EventScope events(_sockets);

	for (std::size_t i = 0; i < count; ++i)
	{
		const struct kevent& event = _events[i];
		if (event.filter == EVFILT_USER) continue;

		int mode = 0;
		if (event.filter == EVFILT_READ)
			mode = PollSet::POLL_READ;
		else if (event.filter == EVFILT_WRITE)
			mode = PollSet::POLL_WRITE;
		// fflags holds the socket error, for example after a reset.
		if ((event.flags & EV_EOF) != 0 && event.fflags != 0)
			mode |= PollSet::POLL_ERROR;
		events.report(result, event.udata, mode);
	}
	return result;
}


void PollSetImpl::wakeUp()
{
	const PollSetWakeUps::Scope wakeUp(_wakeUps);
	if (wakeUp) trigger();
}


int PollSetImpl::createQueue()
{
	const int fd = ::kqueue();
	if (fd == -1) SocketImpl::error();

	// EV_CLEAR resets the event when a wait takes it, so that triggers
	// before that give one event.
	struct kevent wakeUpEvent{};
	EV_SET(&wakeUpEvent, WAKE_UP_IDENT, EVFILT_USER, EV_ADD | EV_CLEAR, 0, 0, nullptr);
	if (::fcntl(fd, F_SETFD, FD_CLOEXEC) == -1 || ::kevent(fd, &wakeUpEvent, 1, nullptr, 0, nullptr) == -1)
	{
		const int err = errno;
		::close(fd);
		SocketImpl::error(err);
	}
	return fd;
}


void PollSetImpl::trigger()
{
	struct kevent triggerEvent{};
	EV_SET(&triggerEvent, WAKE_UP_IDENT, EVFILT_USER, 0, NOTE_TRIGGER, 0, nullptr);
	::kevent(_kqueue, &triggerEvent, 1, nullptr, 0, nullptr);
}


int PollSetImpl::applyChanges(std::span<struct kevent> changes, int tolerated)
{
	if (changes.empty()) return 0;

	// With EV_RECEIPT, kevent() applies every change and returns a result for
	// each, with EV_ERROR set and the error or 0 in data. The change list may
	// also be the event list.
	for (auto& change: changes)
	{
		change.flags |= EV_RECEIPT;
	}
	const int count = static_cast<int>(changes.size());
	const timespec zeroTimeout{};
	const int rc = ::kevent(_kqueue, changes.data(), count, changes.data(), count, &zeroTimeout);
	if (rc == -1) return errno;

	const std::span<struct kevent> results = changes.first(static_cast<std::size_t>(rc));
	const auto failed = std::ranges::find_if(results, [tolerated](const struct kevent& result)
		{
			return (result.flags & EV_ERROR) != 0 && result.data != 0 && result.data != ENOENT && result.data != tolerated;
		});
	return failed != results.end() ? static_cast<int>(failed->data) : 0;
}


int PollSetImpl::changeFilters(poco_socket_t fd, SocketImpl* pImpl, int oldMode, int newMode)
{
	// Level-triggered filters, as epoll without EPOLLET. POLL_ERROR alone has
	// no filter: errors are reported with the read and write events.
	const auto ident = static_cast<std::uintptr_t>(fd);
	void* const udata = pImpl;
	const int added = newMode & ~oldMode;
	const int deleted = oldMode & ~newMode;
	FilterChanges changes{};
	std::size_t count = 0;
	if ((added & PollSet::POLL_READ) != 0)
		EV_SET(&changes[count++], ident, EVFILT_READ, EV_ADD, 0, 0, udata);
	else if ((deleted & PollSet::POLL_READ) != 0)
		EV_SET(&changes[count++], ident, EVFILT_READ, EV_DELETE, 0, 0, udata);
	if ((added & PollSet::POLL_WRITE) != 0)
		EV_SET(&changes[count++], ident, EVFILT_WRITE, EV_ADD, 0, 0, udata);
	else if ((deleted & PollSet::POLL_WRITE) != 0)
		EV_SET(&changes[count++], ident, EVFILT_WRITE, EV_DELETE, 0, 0, udata);
	return applyChanges(std::span(changes).first(count), 0);
}


PollSetImpl::FilterChanges PollSetImpl::deleteChanges(poco_socket_t fd)
{
	FilterChanges changes{};
	EV_SET(&changes[0], static_cast<std::uintptr_t>(fd), EVFILT_READ, EV_DELETE, 0, 0, nullptr);
	EV_SET(&changes[1], static_cast<std::uintptr_t>(fd), EVFILT_WRITE, EV_DELETE, 0, 0, nullptr);
	return changes;
}


} // namespace Poco::Net
