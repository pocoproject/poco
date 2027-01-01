//
// SocketImpl.cpp
//
// Library: Net
// Package: Sockets
// Module:  SocketImpl
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/SocketImpl.h"
#include "Poco/Net/NetException.h"
#include "Poco/Net/StreamSocketImpl.h"
#include "RequireNetwork.h"
#include "Poco/NumberFormatter.h"
#include "Poco/Timestamp.h"
#include "Poco/FileStream.h"
#include "Poco/Error.h"
#include <algorithm>
#include <chrono>
#include <limits>
#include <optional>
#include <thread>
#include <string.h> // FD_SET needs memset on some platforms, so we can't use <cstring>


#if !defined(POCO_OS_FAMILY_WINDOWS) && (defined(POCO_HAVE_FD_EPOLL) || defined(POCO_HAVE_FD_POLL))
	#include <poll.h>
#endif


#if !defined(POCO_HAVE_FD_EPOLL) && !defined(POCO_HAVE_FD_POLL)
	#include "DescriptorSet.h"
#endif


#if defined(sun) || defined(__sun) || defined(__sun__)
#include <unistd.h>
#include <stropts.h>
#endif


#ifdef POCO_OS_FAMILY_WINDOWS
#include "Poco/UnWindows.h"
#else
#include <csignal>
#endif


#if POCO_OS == POCO_OS_MAC_OS_X || POCO_OS == POCO_OS_FREE_BSD
#include <sys/uio.h>
#include <sys/types.h>
#endif


#if (POCO_OS == POCO_OS_LINUX && defined(POCO_HAVE_SENDFILE) && !defined(POCO_EMSCRIPTEN)) || POCO_OS == POCO_OS_GNU_HURD
#include <sys/sendfile.h>
#endif


#if defined(_MSC_VER)
#pragma warning(disable:4996) // deprecation warnings
#endif


using Poco::IOException;
using Poco::TimeoutException;
using Poco::InvalidArgumentException;
using Poco::NumberFormatter;
using Poco::Timespan;


namespace Poco::Net {


#if !defined(POCO_HAVE_ACCEPT4)
namespace
{
	[[nodiscard]] bool setCloseOnExec(poco_socket_t sockfd)
	{
#if defined(POCO_OS_FAMILY_WINDOWS)
		return SetHandleInformation(reinterpret_cast<HANDLE>(sockfd), HANDLE_FLAG_INHERIT, 0) != 0;
#elif defined(FD_CLOEXEC)
		return ::fcntl(sockfd, F_SETFD, FD_CLOEXEC) != -1;
#else
		return true;
#endif
	}
}
#endif // !POCO_HAVE_ACCEPT4


namespace
{
#if defined(POCO_OS_FAMILY_WINDOWS)
	constexpr int SHUTDOWN_RECEIVE = SD_RECEIVE;
	constexpr int SHUTDOWN_SEND = SD_SEND;
	constexpr int SHUTDOWN_BOTH = SD_BOTH;
#else
	constexpr int SHUTDOWN_RECEIVE = SHUT_RD;
	constexpr int SHUTDOWN_SEND = SHUT_WR;
	constexpr int SHUTDOWN_BOTH = SHUT_RDWR;
#endif

	constexpr std::size_t SEND_FILE_BLOCK_SIZE = 8192;
	// with 8 KB blocks, the cost of each read and send call dominates a non-blocking send
	constexpr std::size_t NON_BLOCKING_SEND_FILE_BLOCK_SIZE = 65536;
#if defined(POCO_OS_FAMILY_WINDOWS)
	constexpr std::size_t WINDOWS_SEND_FILE_BLOCK_SIZE = 131072;
#endif

	[[nodiscard]] bool dontWait(int flags)
		/// Returns true if the flags ask for a call that does not wait,
		/// whatever the blocking mode of the socket is.
	{
#if defined(MSG_DONTWAIT)
		return (flags & MSG_DONTWAIT) != 0;
#else
		return false;
#endif
	}

	[[nodiscard]] int withoutSignal(int flags)
		/// Returns the flags for a send that reports a connection closed
		/// by the peer only as an error, and does not raise SIGPIPE.
		/// initSocket() sets SO_NOSIGPIPE for this on macOS and FreeBSD.
	{
#if defined(MSG_NOSIGNAL)
		return flags | MSG_NOSIGNAL;
#else
		return flags;
#endif
	}

#if defined(POCO_OS_FAMILY_WINDOWS)
	[[nodiscard]] int waitForConnect(poco_socket_t sockfd, const Poco::Timespan& timeout, const std::atomic<bool>& aborted)
		/// Waits until a connect in progress has succeeded or failed.
		/// Returns the result of select(): 0 if the timeout expires or
		/// aborted is set first, a negative value if select() fails. A
		/// negative timeout waits without limit.
		///
		/// WSAPoll() does not report a failed connect before Windows 10
		/// version 2004; select() reports it in its exception set.
	{
		// An abort that comes just before select() ends neither the connect nor
		// the wait: select() waits for a part of the time only, and aborted is
		// looked at in between.
		constexpr Poco::Timespan::TimeDiff ABORT_CHECK_INTERVAL = 100*Poco::Timespan::MILLISECONDS;
		const Poco::Clock start;
		int ready = 0;
		bool waiting = true;
		while (ready == 0 && waiting && !aborted)
		{
			Poco::Timespan wait(ABORT_CHECK_INTERVAL);
			if (timeout >= 0)
			{
				const Poco::Timespan remaining = std::max(timeout - start.elapsed(), Poco::Timespan());
				waiting = remaining > wait;
				wait = std::min(wait, remaining);
			}
			fd_set fdWrite;
			fd_set fdExcept;
			FD_ZERO(&fdWrite);
			FD_ZERO(&fdExcept);
			FD_SET(sockfd, &fdWrite);
			FD_SET(sockfd, &fdExcept);
			timeval tv;
			tv.tv_sec = 0;
			tv.tv_usec = static_cast<long>(wait.totalMicroseconds());
			// Windows ignores the first argument of select().
			ready = ::select(0, nullptr, &fdWrite, &fdExcept, &tv);
		}
		return ready;
	}
#endif
}


class SocketImpl::ShortenedTimeout
	/// Shortens the send or receive timeout of the socket for a system call
	/// that is repeated after a signal, and restores it when destroyed.
	///
	/// A call that another thread starts in the same direction on the same
	/// socket sees the shortened timeout. A timeout that another thread sets
	/// in the meantime is kept. A timeout set with setOption() is not known
	/// here: the value given to setReceiveTimeout() or setSendTimeout() is
	/// restored.
{
public:
	enum class Repeat
		/// Whether the repeated system call can block again.
	{
		RETURNS,  /// The repeated call returns without blocking after the readiness poll,
		          /// or makes progress first as sendfile() does; the timeout is left as it is.
		CAN_BLOCK /// The repeated call can block again (send() on a stream socket, recv()
		          /// with MSG_WAITALL); the timeout is shortened to the time that is left.
	};

	POCO_NODISCARD_CTOR ShortenedTimeout(SocketImpl& impl, SelectMode mode, Repeat repeat):
		_impl(impl),
		_mode(mode),
		_repeat(repeat)
	{
	}

	~ShortenedTimeout()
	{
		if (_shortened.has_value())
		{
			try
			{
				// A different value was set by another thread and is kept.
				const Poco::Timespan reported = get();
				if (reported >= _shortened.value() - ROUNDING_STEP && reported <= _shortened.value() + ROUNDING_STEP)
					_impl.setTimeoutOption(_mode, original());
			}
			catch (...)
			{
				// the socket may have been closed in the meantime
			}
		}
	}

	ShortenedTimeout(const ShortenedTimeout&) = delete;
	ShortenedTimeout(ShortenedTimeout&&) = delete;
	ShortenedTimeout& operator = (const ShortenedTimeout&) = delete;
	ShortenedTimeout& operator = (ShortenedTimeout&&) = delete;

	[[nodiscard]] SelectMode mode() const
		/// Returns SELECT_READ for the receive timeout and SELECT_WRITE
		/// for the send timeout.
	{
		return _mode;
	}

	[[nodiscard]] Poco::Timespan original()
		/// Returns the timeout to restore: the one given to setReceiveTimeout()
		/// or setSendTimeout(), or the one the socket reports if that is zero.
	{
		if (!_original.has_value())
		{
			const Poco::Timespan stored = (_mode == SELECT_READ) ? _impl._recvTimeout : _impl._sndTimeout;
			_original = (stored != 0) ? stored : get();
		}
		return _original.value();
	}

	void shorten(const Poco::Timespan& remaining)
		/// Sets the given time that is left as the timeout of the socket
		/// if the repeated call can block again.
	{
		// With broken timeouts there is no socket option to shorten.
		if (_repeat == Repeat::RETURNS || _impl._isBrokenTimeout) return;
		_original = original();
		_impl.setTimeoutOption(_mode, remaining);
		_shortened = remaining;
	}

private:
	// Kernels round a timeout up to a clock tick, Windows truncates to whole milliseconds.
	static constexpr Poco::Timespan::TimeDiff ROUNDING_STEP = 10*Poco::Timespan::MILLISECONDS;

	// Qualified calls: the timeout of this socket, not that of a subclass that wraps another socket.
	[[nodiscard]] Poco::Timespan get()
	{
		return (_mode == SELECT_READ) ? _impl.SocketImpl::getReceiveTimeout() : _impl.SocketImpl::getSendTimeout();
	}

	SocketImpl& _impl;
	const SelectMode _mode;
	const Repeat _repeat;
	std::optional<Poco::Timespan> _original;
	std::optional<Poco::Timespan> _shortened;
};


bool checkIsBrokenTimeout()
{
#if defined(POCO_BROKEN_TIMEOUTS)
	return true;
#endif
	return false;
}


SocketImpl::SocketImpl():
	_sockfd(POCO_INVALID_SOCKET),
	_blocking(true),
	_isBrokenTimeout(checkIsBrokenTimeout())
{
}


SocketImpl::SocketImpl(poco_socket_t sockfd):
	_sockfd(sockfd),
	_blocking(true),
	_isBrokenTimeout(checkIsBrokenTimeout())
{
}


SocketImpl::~SocketImpl()
{
	SocketImpl::close();
}


SocketImpl* SocketImpl::acceptConnection(SocketAddress& clientAddr)
{
	if (_sockfd == POCO_INVALID_SOCKET) throw InvalidSocketException();

	sockaddr_storage buffer;
	struct sockaddr* pSA = reinterpret_cast<struct sockaddr*>(&buffer);
	poco_socklen_t saLen = sizeof(buffer);
	poco_socket_t sd;
#if POCO_OS == POCO_OS_LINUX || POCO_OS == POCO_OS_ANDROID
	Poco::Clock start(0);
	if (_blocking) start.update();
	// The repeated accept() returns at once after the poll; on Linux, accepted sockets inherit the listener's timeout.
	ShortenedTimeout timeout(*this, SELECT_READ, ShortenedTimeout::Repeat::RETURNS);
#endif
	bool interrupted;
	do
	{
#if defined(POCO_HAVE_ACCEPT4)
		sd = ::accept4(_sockfd, pSA, &saLen, SOCK_CLOEXEC);
#else
		sd = ::accept(_sockfd, pSA, &saLen);
#endif
		interrupted = sd == POCO_INVALID_SOCKET && lastError() == POCO_EINTR;
		if (interrupted) throwIfCancelled();
#if POCO_OS == POCO_OS_LINUX || POCO_OS == POCO_OS_ANDROID
		// Only Linux applies the receive timeout of a listening socket to accept();
		// elsewhere accept() waits without a limit.
		if (interrupted && _blocking) waitAfterInterrupt(start, timeout);
#endif
	}
	while (interrupted);
	if (sd != POCO_INVALID_SOCKET)
	{
#if !defined(POCO_HAVE_ACCEPT4)
		if (!setCloseOnExec(sd))
		{
			int err = lastError();
			poco_closesocket(sd);
			error(err);
		}
#endif
		clientAddr = SocketAddress(pSA, saLen);
		return new StreamSocketImpl(sd);
	}
	int err = lastError();
	// Linux reports an expired receive timeout of a listening socket this way.
	if (_blocking && (err == POCO_EAGAIN || err == POCO_EWOULDBLOCK))
		throw TimeoutException(err);
	error(err); // will throw
	return nullptr;
}


void SocketImpl::connect(const SocketAddress& address)
{
	if (_sockfd == POCO_INVALID_SOCKET)
	{
		init(address.af());
	}
	int rc;
	bool interrupted;
	do
	{
#if defined(POCO_VXWORKS)
		rc = ::connect(_sockfd, (sockaddr*) address.addr(), address.length());
#else
		rc = ::connect(_sockfd, address.addr(), address.length());
#endif
		interrupted = rc != 0 && lastError() == POCO_EINTR;
		if (interrupted) throwIfCancelled();
	}
	while (interrupted);
	if (rc != 0)
	{
		int err = lastError();
		error(err, address.toString());
	}
	// the system does not report a shutdown that came before the connect
	if (_aborted) error(POCO_ECONNABORTED, address.toString());
}


void SocketImpl::connect(const SocketAddress& address, const Poco::Timespan& timeout)
{
	if (_sockfd == POCO_INVALID_SOCKET)
	{
		init(address.af());
	}
	setBlocking(false);
	try
	{
#if defined(POCO_VXWORKS)
		int rc = ::connect(_sockfd, (sockaddr*) address.addr(), address.length());
#else
		int rc = ::connect(_sockfd, address.addr(), address.length());
#endif
		if (rc != 0)
		{
			int err = lastError();
			if (err != POCO_EINPROGRESS && err != POCO_EWOULDBLOCK)
				error(err, address.toString());
#if defined(POCO_OS_FAMILY_WINDOWS)
			const int ready = waitForConnect(_sockfd, timeout, _aborted);
			if (_aborted) error(POCO_ECONNABORTED, address.toString());
			if (ready < 0) error(lastError(), address.toString());
			const bool completed = ready > 0;
#else
			// Not every system ends a connect whose socket was shut down before.
			const bool completed = _aborted || poll(timeout, SELECT_READ | SELECT_WRITE | SELECT_ERROR);
#endif
			if (!completed)
				throw Poco::TimeoutException("connect timed out", address.toString());
			err = socketError();
			if (err != 0) error(err, address.toString());
		}
		if (_aborted) error(POCO_ECONNABORTED, address.toString());
	}
	catch (Poco::Exception&)
	{
		setBlocking(true);
		throw;
	}
	setBlocking(true);
}


void SocketImpl::connectNB(const SocketAddress& address)
{
	if (_sockfd == POCO_INVALID_SOCKET)
	{
		init(address.af());
	}
	setBlocking(false);
#if defined(POCO_VXWORKS)
	int rc = ::connect(_sockfd, (sockaddr*) address.addr(), address.length());
#else
	int rc = ::connect(_sockfd, address.addr(), address.length());
#endif
	if (rc != 0)
	{
		int err = lastError();
		if (err != POCO_EINPROGRESS && err != POCO_EWOULDBLOCK)
			error(err, address.toString());
	}
}


void SocketImpl::bind(const SocketAddress& address, bool reuseAddress)
{
	bind(address, reuseAddress, reuseAddress);
}


void SocketImpl::bind(const SocketAddress& address, bool reuseAddress, bool reusePort)
{
	if (_sockfd == POCO_INVALID_SOCKET)
	{
		init(address.af());
	}

#ifdef POCO_HAS_UNIX_SOCKET
	if (address.family() != SocketAddress::Family::UNIX_LOCAL)
#endif
	{
		setReuseAddress(reuseAddress);
		setReusePort(reusePort);
	}

#if defined(POCO_VXWORKS)
	int rc = ::bind(_sockfd, (sockaddr*) address.addr(), address.length());
#else
	int rc = ::bind(_sockfd, address.addr(), address.length());
#endif
	if (rc != 0) error(address.toString());
}


void SocketImpl::bind6(const SocketAddress& address, bool reuseAddress, bool ipV6Only)
{
	bind6(address, reuseAddress, reuseAddress, ipV6Only);
}


void SocketImpl::bind6(const SocketAddress& address, bool reuseAddress, bool reusePort, bool ipV6Only)
{
	if (address.family() != SocketAddress::IPv6)
		throw Poco::InvalidArgumentException("SocketAddress must be an IPv6 address");

	if (_sockfd == POCO_INVALID_SOCKET)
	{
		init(address.af());
	}
#ifdef IPV6_V6ONLY
	setOption(IPPROTO_IPV6, IPV6_V6ONLY, ipV6Only ? 1 : 0);
#else
	if (ipV6Only) throw Poco::NotImplementedException("IPV6_V6ONLY not defined.");
#endif
	setReuseAddress(reuseAddress);
	setReusePort(reusePort);
	int rc = ::bind(_sockfd, address.addr(), address.length());
	if (rc != 0) error(address.toString());
}


void SocketImpl::useFileDescriptor(poco_socket_t fd)
{
	poco_assert (_sockfd == POCO_INVALID_SOCKET);

	_sockfd = fd;
}


void SocketImpl::listen(int backlog)
{
	if (_sockfd == POCO_INVALID_SOCKET) throw InvalidSocketException();

	int rc = ::listen(_sockfd, backlog);
	if (rc != 0) error();
}


void SocketImpl::close()
{
	// The native socket is taken from this object before it is closed, and
	// it is closed only once no shutdown of another thread uses it: the
	// operating system can give its descriptor to the next socket that is
	// opened, and a shutdown must not reach that one.
	const poco_socket_t sockfd = takeSocket();
	if (sockfd != POCO_INVALID_SOCKET)
	{
		poco_closesocket(sockfd);
	}
}


poco_socket_t SocketImpl::releaseSocket()
{
	return takeSocket();
}


poco_socket_t SocketImpl::takeSocket()
{
	const poco_socket_t sockfd = _sockfd.exchange(POCO_INVALID_SOCKET);
	if (sockfd != POCO_INVALID_SOCKET)
	{
		// A shutdown counts itself before it reads the native socket, and
		// this thread reads the count after it has taken the native socket:
		// with sequentially consistent operations, a shutdown that still
		// read the native socket is counted here. Its system call does not
		// wait for the peer, so the wait is short.
#ifdef POCO_HAVE_ATOMIC_WAIT
		int shutdowns = _shutdowns.load();
		// a shutdown that starts after the exchange raises the count for a moment
		while (shutdowns != 0)
		{
			_shutdowns.wait(shutdowns);
			shutdowns = _shutdowns.load();
		}
#else
		// unlike a yield, a sleep lets a preempted shutdown thread of lower priority run
		constexpr std::chrono::milliseconds SHUTDOWN_POLL_INTERVAL(1);
		while (_shutdowns.load() != 0) std::this_thread::sleep_for(SHUTDOWN_POLL_INTERVAL);
#endif
		_aborted = false;
	}
	return sockfd;
}


void SocketImpl::shutdownReceive()
{
	shutdownNative(SHUTDOWN_RECEIVE);
}


int SocketImpl::shutdownSend()
{
	shutdownNative(SHUTDOWN_SEND);
	return 0;
}


int SocketImpl::shutdown()
{
	shutdownNative(SHUTDOWN_BOTH);
	return 0;
}


void SocketImpl::abortConnection()
{
	try
	{
		shutdownNative(SHUTDOWN_BOTH, true);
	}
	catch (const Poco::Exception&)
	{
		// without a native socket or a connection there is nothing to end
	}
}


void SocketImpl::shutdownNative(int how, bool cancelWaiting)
{
	// See takeSocket(): the count is raised before the native socket is read.
	struct Counted
	{
		explicit Counted(std::atomic<int>& count): _count(count) { ++_count; }
		~Counted()
		{
#ifdef POCO_HAVE_ATOMIC_WAIT
			if (--_count == 0) _count.notify_all();
#else
			--_count;
#endif
		}
		std::atomic<int>& _count;
	};
	const Counted counted(_shutdowns);

	const poco_socket_t sockfd = _sockfd.load();
	if (sockfd == POCO_INVALID_SOCKET) throw InvalidSocketException();

	// Before the shutdown, which can fail during a connect: a connect that ends
	// without a look at it has a connection for the shutdown.
	if (cancelWaiting) _aborted = true;
	int rc = ::shutdown(sockfd, how);
#if POCO_OS == POCO_OS_MAC_OS_X
	// macOS refuses SHUT_RDWR after the peer has shut down its sending side.
	if (rc != 0 && how == SHUTDOWN_BOTH && lastError() == POCO_ENOTCONN) rc = ::shutdown(sockfd, SHUTDOWN_SEND);
#endif
	const int err = (rc != 0) ? lastError() : POCO_ENOERR;
#if defined(POCO_OS_FAMILY_WINDOWS)
	// The cancel comes after the shutdown: a call that begins too late for
	// it finds the connection shut down, and does not wait.
	if (cancelWaiting) ::CancelIoEx(reinterpret_cast<HANDLE>(sockfd), nullptr);
#endif
	error(err);
}


void SocketImpl::checkBrokenTimeout(SelectMode mode)
{
	if (_isBrokenTimeout)
	{
		Poco::Timespan timeout = (mode == SELECT_READ) ? _recvTimeout : _sndTimeout;
		if (timeout.totalMicroseconds() != 0)
		{
			if (!poll(timeout, mode))
				throw TimeoutException();
		}
	}
}


void SocketImpl::throwIfCancelled() const
{
#if defined(POCO_OS_FAMILY_WINDOWS)
	if (_sockfd == POCO_INVALID_SOCKET) throw InvalidSocketException();
	error(POCO_EINTR);
#endif
}


void SocketImpl::waitAfterInterrupt(const Poco::Clock& start, ShortenedTimeout& timeout)
{
	throwIfCancelled();
	const Poco::Timespan original = timeout.original();
	if (original > 0)
	{
		// A repeated system call starts its timeout anew, so the time already spent is subtracted.
		const Poco::Timespan elapsed = start.elapsed();
		// Qualified call: the readiness of this socket, not that of a subclass that wraps another socket.
		if (elapsed >= original || !SocketImpl::poll(original - elapsed, timeout.mode()))
			throw TimeoutException();
		// The poll bounds only the wait for readiness; a repeated call that can block again gets the time that is left.
		// At least one millisecond: zero means no timeout, and Windows sets whole milliseconds.
		timeout.shorten(std::max(original - start.elapsed(), Poco::Timespan(Poco::Timespan::MILLISECONDS)));
	}
}


int SocketImpl::sendBytes(const void* buffer, int length, int flags)
{
	const bool blocking = _blocking && !dontWait(flags);
	if (blocking)
	{
		checkBrokenTimeout(SELECT_WRITE);
	}
	int rc;
	Poco::Clock start(0);
	if (blocking) start.update();
	ShortenedTimeout timeout(*this, SELECT_WRITE, ShortenedTimeout::Repeat::CAN_BLOCK);
	bool interrupted;
	do
	{
		if (_sockfd == POCO_INVALID_SOCKET) throw InvalidSocketException();
#if POCO_OS == POCO_OS_MAC_OS_X
		// macOS ignores MSG_DONTWAIT in a send on a blocking socket
		if (_blocking && dontWait(flags) && !SocketImpl::poll(0, SELECT_WRITE)) return -1;
#endif
		// CodeQL [cpp/cleartext-transmission]: base socket layer; encryption handled by SecureSocketImpl
		rc = ::send(_sockfd, reinterpret_cast<const char*>(buffer), length, withoutSignal(flags));
		interrupted = _blocking && rc < 0 && lastError() == POCO_EINTR;
		if (interrupted && blocking) waitAfterInterrupt(start, timeout);
	}
	while (interrupted);
	if (rc < 0)
	{
		int err = lastError();
		if (!blocking && (err == POCO_EAGAIN || err == POCO_EWOULDBLOCK))
			;
		else if (err == POCO_EAGAIN || err == POCO_ETIMEDOUT)
			throw TimeoutException(err);
		else
			error(err);
	}
	return rc;
}


int SocketImpl::sendBytes(const SocketBufVec& buffers, int flags)
{
	if (_blocking)
	{
		checkBrokenTimeout(SELECT_WRITE);
	}
	int rc = 0;
	Poco::Clock start(0);
	if (_blocking) start.update();
	ShortenedTimeout timeout(*this, SELECT_WRITE, ShortenedTimeout::Repeat::CAN_BLOCK);
	bool interrupted;
	do
	{
		if (_sockfd == POCO_INVALID_SOCKET) throw InvalidSocketException();
#if defined(POCO_OS_FAMILY_WINDOWS)
		DWORD sent = 0;
		rc = WSASend(_sockfd, const_cast<LPWSABUF>(&buffers[0]),
					static_cast<DWORD>(buffers.size()), &sent,
					static_cast<DWORD>(flags), nullptr, nullptr);
		if (rc == SOCKET_ERROR) error();
		rc = sent;
#elif defined(POCO_OS_FAMILY_UNIX)
		struct msghdr msgHdr = {};
		msgHdr.msg_iov = const_cast<iovec*>(&buffers[0]);
		msgHdr.msg_iovlen = buffers.size();
		rc = sendmsg(_sockfd, &msgHdr, withoutSignal(0));
#endif
		interrupted = _blocking && rc < 0 && lastError() == POCO_EINTR;
		if (interrupted) waitAfterInterrupt(start, timeout);
	}
	while (interrupted);
	if (rc < 0)
	{
		int err = lastError();
		if (!_blocking && (err == POCO_EAGAIN || err == POCO_EWOULDBLOCK))
			;
		else if (err == POCO_EAGAIN || err == POCO_ETIMEDOUT)
			throw TimeoutException(err);
		else
			error(err);
	}
	return rc;
}


int SocketImpl::receiveBytes(void* buffer, int length, int flags)
{
	const bool blocking = _blocking && !dontWait(flags);
	if (blocking)
	{
		checkBrokenTimeout(SELECT_READ);
	}
	int rc;
	Poco::Clock start(0);
	if (blocking) start.update();
	const ShortenedTimeout::Repeat repeat = (flags & MSG_WAITALL) != 0 ? ShortenedTimeout::Repeat::CAN_BLOCK : ShortenedTimeout::Repeat::RETURNS;
	ShortenedTimeout timeout(*this, SELECT_READ, repeat);
	bool interrupted;
	do
	{
		if (_sockfd == POCO_INVALID_SOCKET) throw InvalidSocketException();
		rc = ::recv(_sockfd, reinterpret_cast<char*>(buffer), length, flags);
		interrupted = blocking && rc < 0 && lastError() == POCO_EINTR;
		if (interrupted) waitAfterInterrupt(start, timeout);
	}
	while (interrupted);
	if (rc < 0)
	{
		int err = lastError();
		if (!blocking && (err == POCO_EAGAIN || err == POCO_EWOULDBLOCK))
			;
		else if (err == POCO_EAGAIN || err == POCO_ETIMEDOUT)
			throw TimeoutException(err);
		else
			error(err);
	}
	return rc;
}


int SocketImpl::receiveBytes(SocketBufVec& buffers, int flags)
{
	if (_blocking)
	{
		checkBrokenTimeout(SELECT_READ);
	}
	int rc = 0;
	Poco::Clock start(0);
	if (_blocking) start.update();
	const ShortenedTimeout::Repeat repeat = (flags & MSG_WAITALL) != 0 ? ShortenedTimeout::Repeat::CAN_BLOCK : ShortenedTimeout::Repeat::RETURNS;
	ShortenedTimeout timeout(*this, SELECT_READ, repeat);
	bool interrupted;
	do
	{
		if (_sockfd == POCO_INVALID_SOCKET) throw InvalidSocketException();
#if defined(POCO_OS_FAMILY_WINDOWS)
		DWORD recvd = 0;
		DWORD dwFlags = static_cast<DWORD>(flags);
		rc = WSARecv(_sockfd, &buffers[0], static_cast<DWORD>(buffers.size()),
					&recvd, &dwFlags, nullptr, nullptr);
		if (rc == SOCKET_ERROR) error();
		rc = recvd;
#elif defined(POCO_OS_FAMILY_UNIX)
		rc = readv(_sockfd, &buffers[0], static_cast<int>(buffers.size()));
#endif
		interrupted = _blocking && rc < 0 && lastError() == POCO_EINTR;
		if (interrupted) waitAfterInterrupt(start, timeout);
	}
	while (interrupted);
	if (rc < 0)
	{
		int err = lastError();
		if (!_blocking && (err == POCO_EAGAIN || err == POCO_EWOULDBLOCK))
			;
		else if (err == POCO_EAGAIN || err == POCO_ETIMEDOUT)
			throw TimeoutException(err);
		else
			error(err);
	}
	return rc;
}


int SocketImpl::receiveBytes(Poco::Buffer<char>& buffer, int flags, const Poco::Timespan& timeout)
{
	const bool blocking = _blocking && !dontWait(flags);
	int rc = 0;
	// Nothing to receive is -1: recv() into an empty buffer would return 0, which callers take as a closed connection.
	if (dontWait(flags) && !poll(0, SELECT_READ)) return -1;
	if (dontWait(flags) || poll(timeout, SELECT_READ))
	{
		int avail = available();
		if (avail < 0) error();
		if (buffer.size() < static_cast<std::size_t>(avail)) buffer.resize(avail);

		bool interrupted;
		do
		{
			if (_sockfd == POCO_INVALID_SOCKET) throw InvalidSocketException();
			rc = ::recv(_sockfd, buffer.begin(), static_cast<int>(buffer.size()), flags);
			interrupted = blocking && rc < 0 && lastError() == POCO_EINTR;
			if (interrupted) throwIfCancelled();
		}
		while (interrupted);
		if (rc < 0)
		{
			int err = lastError();
			if (!blocking && (err == POCO_EAGAIN || err == POCO_EWOULDBLOCK))
				;
			else if (err == POCO_EAGAIN || err == POCO_ETIMEDOUT)
				throw TimeoutException(err);
			else
				error(err);
		}
		if (static_cast<std::size_t>(rc) < buffer.size()) buffer.resize(rc);
	}
	return rc;
}


int SocketImpl::sendTo(const void* buffer, int length, const SocketAddress& address, int flags)
{
	const bool blocking = _blocking && !dontWait(flags);
	int rc;
	Poco::Clock start(0);
	if (blocking) start.update();
	ShortenedTimeout timeout(*this, SELECT_WRITE, ShortenedTimeout::Repeat::RETURNS);
	bool interrupted;
	do
	{
		if (_sockfd == POCO_INVALID_SOCKET) init(address.af());
#if POCO_OS == POCO_OS_MAC_OS_X
		// macOS ignores MSG_DONTWAIT in a send on a blocking socket
		if (_blocking && dontWait(flags) && !SocketImpl::poll(0, SELECT_WRITE)) return -1;
#endif
#if defined(POCO_VXWORKS)
		rc = ::sendto(_sockfd, const_cast<char*>(static_cast<const char*>(buffer)), length, withoutSignal(flags), const_cast<sockaddr*>(address.addr()), address.length());
#else
		rc = ::sendto(_sockfd, reinterpret_cast<const char*>(buffer), length, withoutSignal(flags), address.addr(), address.length());
#endif
		interrupted = _blocking && rc < 0 && lastError() == POCO_EINTR;
		if (interrupted && blocking) waitAfterInterrupt(start, timeout);
	}
	while (interrupted);
	if (rc < 0)
	{
		int err = lastError();
		if (!blocking && (err == POCO_EAGAIN || err == POCO_EWOULDBLOCK))
			;
		else if (err == POCO_EAGAIN || err == POCO_ETIMEDOUT)
			throw TimeoutException(err);
		else
			error(err);
	}
	return rc;
}


int SocketImpl::sendTo(const SocketBufVec& buffers, const SocketAddress& address, int flags)
{
	const bool blocking = _blocking && !dontWait(flags);
	int rc = 0;
	Poco::Clock start(0);
	if (blocking) start.update();
	ShortenedTimeout timeout(*this, SELECT_WRITE, ShortenedTimeout::Repeat::RETURNS);
	bool interrupted;
	do
	{
		if (_sockfd == POCO_INVALID_SOCKET) init(address.af());
#if POCO_OS == POCO_OS_MAC_OS_X
		// macOS ignores MSG_DONTWAIT in a send on a blocking socket
		if (_blocking && dontWait(flags) && !SocketImpl::poll(0, SELECT_WRITE)) return -1;
#endif
#if defined(POCO_OS_FAMILY_WINDOWS)
		DWORD sent = 0;
		rc = WSASendTo(_sockfd, const_cast<LPWSABUF>(&buffers[0]),
						static_cast<DWORD>(buffers.size()), &sent,
						static_cast<DWORD>(flags),
						address.addr(), address.length(), nullptr, nullptr);
		if (rc == SOCKET_ERROR) error();
		rc = sent;
#elif defined(POCO_OS_FAMILY_UNIX)
		struct msghdr msgHdr;
		msgHdr.msg_name = const_cast<sockaddr*>(address.addr());
		msgHdr.msg_namelen = address.length();
		msgHdr.msg_iov = const_cast<iovec*>(&buffers[0]);
		msgHdr.msg_iovlen = buffers.size();
		msgHdr.msg_control = nullptr;
		msgHdr.msg_controllen = 0;
		msgHdr.msg_flags = flags;
		rc = sendmsg(_sockfd, &msgHdr, withoutSignal(flags));
#endif
		interrupted = _blocking && rc < 0 && lastError() == POCO_EINTR;
		if (interrupted && blocking) waitAfterInterrupt(start, timeout);
	}
	while (interrupted);
	if (rc < 0)
	{
		int err = lastError();
		if (!blocking && (err == POCO_EAGAIN || err == POCO_EWOULDBLOCK))
			;
		else if (err == POCO_EAGAIN || err == POCO_ETIMEDOUT)
			throw TimeoutException(err);
		else
			error(err);
	}
	return rc;
}


int SocketImpl::receiveFrom(void* buffer, int length, SocketAddress& address, int flags)
{
	sockaddr_storage abuffer;
	struct sockaddr* pSA = reinterpret_cast<struct sockaddr*>(&abuffer);
	poco_socklen_t saLen = sizeof(abuffer);
	poco_socklen_t* pSALen = &saLen;
	int rc = receiveFrom(buffer, length, &pSA, &pSALen, flags);
	if (rc >= 0)
	{
		address = SocketAddress(pSA, saLen);
	}
	return rc;
}


int SocketImpl::receiveFrom(void* buffer, int length, struct sockaddr** ppSA, poco_socklen_t** ppSALen, int flags)
{
	const bool blocking = _blocking && !dontWait(flags);
	if (blocking)
	{
		checkBrokenTimeout(SELECT_READ);
	}
	int rc;
	Poco::Clock start(0);
	if (blocking) start.update();
	ShortenedTimeout timeout(*this, SELECT_READ, ShortenedTimeout::Repeat::RETURNS);
	bool interrupted;
	do
	{
		if (_sockfd == POCO_INVALID_SOCKET) throw InvalidSocketException();
		rc = ::recvfrom(_sockfd, reinterpret_cast<char*>(buffer), length, flags, *ppSA, *ppSALen);
		interrupted = blocking && rc < 0 && lastError() == POCO_EINTR;
		if (interrupted) waitAfterInterrupt(start, timeout);
	}
	while (interrupted);
	if (rc < 0)
	{
		int err = lastError();
		if (!blocking && (err == POCO_EAGAIN || err == POCO_EWOULDBLOCK))
			;
		else if (err == POCO_EAGAIN || err == POCO_ETIMEDOUT)
			throw TimeoutException(err);
		else
			error(err);
	}
	return rc;
}


int SocketImpl::receiveFrom(SocketBufVec& buffers, SocketAddress& address, int flags)
{
	sockaddr_storage abuffer;
	struct sockaddr* pSA = reinterpret_cast<struct sockaddr*>(&abuffer);
	poco_socklen_t saLen = sizeof(abuffer);
	poco_socklen_t* pSALen = &saLen;
	int rc = receiveFrom(buffers, &pSA, &pSALen, flags);
	if(rc >= 0)
	{
		address = SocketAddress(pSA, saLen);
	}
	return rc;
}


int SocketImpl::receiveFrom(SocketBufVec& buffers, struct sockaddr** pSA, poco_socklen_t** ppSALen, int flags)
{
	const bool blocking = _blocking && !dontWait(flags);
	if (blocking)
	{
		checkBrokenTimeout(SELECT_READ);
	}
	int rc = 0;
	Poco::Clock start(0);
	if (blocking) start.update();
	ShortenedTimeout timeout(*this, SELECT_READ, ShortenedTimeout::Repeat::RETURNS);
	bool interrupted;
	do
	{
		if (_sockfd == POCO_INVALID_SOCKET) throw InvalidSocketException();
#if defined(POCO_OS_FAMILY_WINDOWS)
		DWORD recvd = 0;
		DWORD dwFlags = static_cast<DWORD>(flags);
		rc = WSARecvFrom(_sockfd, &buffers[0], static_cast<DWORD>(buffers.size()),
						&recvd, &dwFlags, *pSA, *ppSALen, nullptr, nullptr);
		if (rc == SOCKET_ERROR) error();
		rc = recvd;
#elif defined(POCO_OS_FAMILY_UNIX)
		struct msghdr msgHdr;
		msgHdr.msg_name = *pSA;
		msgHdr.msg_namelen = **ppSALen;
		msgHdr.msg_iov = &buffers[0];
		msgHdr.msg_iovlen = buffers.size();
		msgHdr.msg_control = nullptr;
		msgHdr.msg_controllen = 0;
		msgHdr.msg_flags = flags;
		rc = recvmsg(_sockfd, &msgHdr, flags);
		if (rc >= 0) **ppSALen = msgHdr.msg_namelen;
#endif
		interrupted = blocking && rc < 0 && lastError() == POCO_EINTR;
		if (interrupted) waitAfterInterrupt(start, timeout);
	}
	while (interrupted);
	if (rc < 0)
	{
		int err = lastError();
		if (!blocking && (err == POCO_EAGAIN || err == POCO_EWOULDBLOCK))
			;
		else if (err == POCO_EAGAIN || err == POCO_ETIMEDOUT)
			throw TimeoutException(err);
		else
			error(err);
	}
	return rc;
}


void SocketImpl::sendUrgent(unsigned char data)
{
	if (_sockfd == POCO_INVALID_SOCKET) throw InvalidSocketException();

	int rc = ::send(_sockfd, reinterpret_cast<const char*>(&data), sizeof(data), withoutSignal(MSG_OOB));
	if (rc < 0) error();
}


std::streamsize SocketImpl::sendFile(FileInputStream& fileInputStream, std::streamoff offset, std::streamsize count)
{
	if (!getBlocking())
	{
		if (secure()) throw NetException("sendFile() not supported for non-blocking secure sockets");
		// On Windows, sendFileNative() is for blocking sockets only.
#if defined(POCO_HAVE_SENDFILE) && !defined(POCO_OS_FAMILY_WINDOWS)
		return sendFileNative(fileInputStream, offset, count);
#else
		return sendFileBlockwise(fileInputStream, offset, count);
#endif
	}

#ifdef POCO_HAVE_SENDFILE
	if (secure())
	{
		return sendFileBlockwise(fileInputStream, offset, count);
	}
	else
	{
		return sendFileNative(fileInputStream, offset, count);
	}
#else
	return sendFileBlockwise(fileInputStream, offset, count);
#endif
}


int SocketImpl::available()
{
	int result = 0;
	ioctl(FIONREAD, result);
#if (POCO_OS != POCO_OS_LINUX)
	if (result && (type() == SOCKET_TYPE_DATAGRAM))
	{
		std::vector<char> buf(result);
		result = recvfrom(sockfd(), &buf[0], result, MSG_PEEK, nullptr, nullptr);
	}
#endif
	return result;
}


bool SocketImpl::secure() const
{
	return false;
}


bool SocketImpl::poll(const Poco::Timespan& timeout, int mode)
{
	poco_socket_t sockfd = _sockfd;
	if (sockfd == POCO_INVALID_SOCKET) throw InvalidSocketException();

#if defined(POCO_HAVE_FD_EPOLL) || defined(POCO_HAVE_FD_POLL)

	// On Linux, poll() needs no additional descriptor, unlike epoll,
	// so it also works when the process has no free descriptor left.
	// On Windows, WSAPoll() needs no wepoll instance for the call. Unlike
	// epoll_wait() of wepoll, it reports a socket that was closed during the
	// wait, which HTTPServerConnection relies on to stop a connection.
	pollfd pollBuf;

	memset(&pollBuf, 0, sizeof(pollfd));
	pollBuf.fd = sockfd;
#ifdef _WIN32
	// Not POLLIN: on Windows it includes POLLRDBAND, and urgent data alone does not let a receive return.
	if (mode & SELECT_READ) pollBuf.events |= POLLRDNORM;
#else
	if (mode & SELECT_READ) pollBuf.events |= POLLIN;
#endif
	if (mode & SELECT_WRITE) pollBuf.events |= POLLOUT;

	Poco::Timespan remainingTime(timeout);
	int rc;
	do
	{
		// A negative timeout is passed as -1, which poll() and WSAPoll() take as no timeout.
		const int milliseconds = (remainingTime < 0) ? -1 : static_cast<int>(std::min<Poco::Int64>(remainingTime.totalMilliseconds(), std::numeric_limits<int>::max()));
		Poco::Timestamp start;
#ifdef _WIN32
		rc = WSAPoll(&pollBuf, 1, milliseconds);
		if (rc < 0 && lastError() == POCO_EINTR) throwIfCancelled();
#else
		rc = ::poll(&pollBuf, 1, milliseconds);
#endif
		if (rc < 0 && lastError() == POCO_EINTR && remainingTime > 0)
		{
			Poco::Timestamp end;
			Poco::Timespan waited = end - start;
			if (waited < remainingTime)
				remainingTime -= waited;
			else
				remainingTime = 0;
		}
	}
	while (rc < 0 && lastError() == POCO_EINTR);
	if (rc < 0) error();
	// A descriptor that is not open is reported as an event, not as a failure of the call.
	if (rc > 0 && (pollBuf.revents & POLLNVAL) != 0)
	{
#ifdef _WIN32
		error(POCO_ENOTSOCK);
#else
		error(EBADF);
#endif
	}
	return rc > 0;

#else

	fd_set fdRead;
	fd_set fdWrite;
	fd_set fdExcept;
	FD_ZERO(&fdRead);
	FD_ZERO(&fdWrite);
	FD_ZERO(&fdExcept);
	if (mode & SELECT_READ)
	{
		addToSet(sockfd, fdRead);
	}
	if (mode & SELECT_WRITE)
	{
		addToSet(sockfd, fdWrite);
	}
	if (mode & SELECT_ERROR)
	{
		addToSet(sockfd, fdExcept);
	}
	Poco::Timespan remainingTime(timeout);
	int errorCode = POCO_ENOERR;
	int rc;
	do
	{
		struct timeval tv;
		tv.tv_sec  = static_cast<long>(remainingTime.totalSeconds());
		tv.tv_usec = static_cast<long>(remainingTime.useconds());
		Poco::Timestamp start;
		// A negative timeout is passed as a null pointer, which select() takes as no timeout.
		rc = ::select(static_cast<int>(sockfd) + 1, &fdRead, &fdWrite, &fdExcept, remainingTime < 0 ? nullptr : &tv);
		if (rc < 0 && (errorCode = lastError()) == POCO_EINTR && remainingTime > 0)
		{
			Poco::Timestamp end;
			Poco::Timespan waited = end - start;
			if (waited < remainingTime)
				remainingTime -= waited;
			else
				remainingTime = 0;
		}
	}
	while (rc < 0 && errorCode == POCO_EINTR);
	if (rc < 0) error(errorCode);
	return rc > 0;

#endif // POCO_HAVE_FD_EPOLL
}


int SocketImpl::getError()
{
	int result;
	getOption(SOL_SOCKET, SO_ERROR, result);
	return result;
}


void SocketImpl::setSendBufferSize(int size)
{
	setOption(SOL_SOCKET, SO_SNDBUF, size);
}


int SocketImpl::getSendBufferSize()
{
	int result;
	getOption(SOL_SOCKET, SO_SNDBUF, result);
	return result;
}


void SocketImpl::setReceiveBufferSize(int size)
{
	setOption(SOL_SOCKET, SO_RCVBUF, size);
}


int SocketImpl::getReceiveBufferSize()
{
	int result;
	getOption(SOL_SOCKET, SO_RCVBUF, result);
	return result;
}


void SocketImpl::setSendTimeout(const Poco::Timespan& timeout)
{
	setTimeoutOption(SELECT_WRITE, timeout);
	_sndTimeout = timeout;
}


Poco::Timespan SocketImpl::getSendTimeout()
{
	Timespan result;
#if defined(_WIN32) && !defined(POCO_BROKEN_TIMEOUTS)
	int value;
	getOption(SOL_SOCKET, SO_SNDTIMEO, value);
	result = static_cast<Timespan::TimeDiff>(value)*1000;
#elif !defined(POCO_BROKEN_TIMEOUTS)
	getOption(SOL_SOCKET, SO_SNDTIMEO, result);
#endif
	if (_isBrokenTimeout)
		result = _sndTimeout;
	return result;
}


void SocketImpl::setReceiveTimeout(const Poco::Timespan& timeout)
{
	setTimeoutOption(SELECT_READ, timeout);
	_recvTimeout = timeout;
}


Poco::Timespan SocketImpl::getReceiveTimeout()
{
	Timespan result;
#if defined(_WIN32) && !defined(POCO_BROKEN_TIMEOUTS)
	int value;
	getOption(SOL_SOCKET, SO_RCVTIMEO, value);
	result = static_cast<Timespan::TimeDiff>(value)*1000;
#elif !defined(POCO_BROKEN_TIMEOUTS)
	getOption(SOL_SOCKET, SO_RCVTIMEO, result);
#endif
	if (_isBrokenTimeout)
		result = _recvTimeout;
	return result;
}


void SocketImpl::setTimeoutOption(SelectMode mode, const Poco::Timespan& timeout)
{
#ifndef POCO_BROKEN_TIMEOUTS
	const int option = (mode == SELECT_READ) ? SO_RCVTIMEO : SO_SNDTIMEO;
#if defined(_WIN32)
	setOption(SOL_SOCKET, option, static_cast<int>(timeout.totalMilliseconds()));
#else
	setOption(SOL_SOCKET, option, timeout);
#endif
#endif
}


SocketAddress SocketImpl::address()
{
	if (_sockfd == POCO_INVALID_SOCKET) throw InvalidSocketException();

	sockaddr_storage buffer;
	struct sockaddr* pSA = reinterpret_cast<struct sockaddr*>(&buffer);
	poco_socklen_t saLen = sizeof(buffer);
	int rc = ::getsockname(_sockfd, pSA, &saLen);
	if (rc == 0)
		return SocketAddress(pSA, saLen);
	else
		error();
	return SocketAddress();
}


SocketAddress SocketImpl::peerAddress()
{
	if (_sockfd == POCO_INVALID_SOCKET) throw InvalidSocketException();

	sockaddr_storage buffer;
	struct sockaddr* pSA = reinterpret_cast<struct sockaddr*>(&buffer);
	poco_socklen_t saLen = sizeof(buffer);
	int rc = ::getpeername(_sockfd, pSA, &saLen);
	if (rc == 0)
		return SocketAddress(pSA, saLen);
	int err = lastError();
#if POCO_OS == POCO_OS_MAC_OS_X
	// macOS reports EINVAL for a socket that has been shut down.
	if (err == POCO_EINVAL) err = POCO_ENOTCONN;
#endif
	error(err);
	return SocketAddress();
}


void SocketImpl::setOption(int level, int option, int value)
{
	setRawOption(level, option, &value, sizeof(value));
}


void SocketImpl::setOption(int level, int option, unsigned value)
{
	setRawOption(level, option, &value, sizeof(value));
}


void SocketImpl::setOption(int level, int option, unsigned char value)
{
	setRawOption(level, option, &value, sizeof(value));
}


void SocketImpl::setOption(int level, int option, const IPAddress& value)
{
	setRawOption(level, option, value.addr(), value.length());
}


void SocketImpl::setOption(int level, int option, const Poco::Timespan& value)
{
	struct timeval tv;
	tv.tv_sec  = static_cast<long>(value.totalSeconds());
	tv.tv_usec = static_cast<long>(value.useconds());

	setRawOption(level, option, &tv, sizeof(tv));
}


void SocketImpl::setRawOption(int level, int option, const void* value, poco_socklen_t length)
{
	if (_sockfd == POCO_INVALID_SOCKET) throw InvalidSocketException();

#if defined(POCO_VXWORKS)
	int rc = ::setsockopt(_sockfd, level, option, (char*) value, length);
#else
	int rc = ::setsockopt(_sockfd, level, option, reinterpret_cast<const char*>(value), length);
#endif
	if (rc == -1)
	{
		int err = lastError();
#if POCO_OS == POCO_OS_MAC_OS_X
		// macOS takes no option for a socket that has been shut down, by a
		// reset of the peer or in both directions, and answers EINVAL, as it
		// then does to getpeername(). No option matters for such a socket
		// any more, and other systems accept it: so it is not an error here.
		if (err == POCO_EINVAL)
		{
			struct sockaddr_storage peer;
			poco_socklen_t peerLength = sizeof(peer);
			if (::getpeername(_sockfd, reinterpret_cast<struct sockaddr*>(&peer), &peerLength) == -1 && lastError() == POCO_EINVAL)
				return;
		}
#endif
		error(err);
	}
}


void SocketImpl::getOption(int level, int option, int& value)
{
	poco_socklen_t len = sizeof(value);
	getRawOption(level, option, &value, len);
}


void SocketImpl::getOption(int level, int option, unsigned& value)
{
	poco_socklen_t len = sizeof(value);
	getRawOption(level, option, &value, len);
}


void SocketImpl::getOption(int level, int option, unsigned char& value)
{
	poco_socklen_t len = sizeof(value);
	getRawOption(level, option, &value, len);
}


void SocketImpl::getOption(int level, int option, Poco::Timespan& value)
{
	struct timeval tv;
	poco_socklen_t len = sizeof(tv);
	getRawOption(level, option, &tv, len);
	value.assign(tv.tv_sec, tv.tv_usec);
}


void SocketImpl::getOption(int level, int option, IPAddress& value)
{
	char buffer[IPAddress::MAX_ADDRESS_LENGTH];
	poco_socklen_t len = sizeof(buffer);
	getRawOption(level, option, buffer, len);
	value = IPAddress(buffer, len);
}


void SocketImpl::getRawOption(int level, int option, void* value, poco_socklen_t& length)
{
	if (_sockfd == POCO_INVALID_SOCKET) throw InvalidSocketException();

	int rc = ::getsockopt(_sockfd, level, option, reinterpret_cast<char*>(value), &length);
	if (rc == -1) error();
}


void SocketImpl::setLinger(bool on, int seconds)
{
	struct linger l;
	l.l_onoff  = on ? 1 : 0;
	l.l_linger = seconds;
	setRawOption(SOL_SOCKET, SO_LINGER, &l, sizeof(l));
}


void SocketImpl::getLinger(bool& on, int& seconds)
{
	struct linger l;
	poco_socklen_t len = sizeof(l);
	getRawOption(SOL_SOCKET, SO_LINGER, &l, len);
	on      = l.l_onoff != 0;
	seconds = l.l_linger;
}


void SocketImpl::setNoDelay(bool flag)
{
	int value = flag ? 1 : 0;
	setOption(IPPROTO_TCP, TCP_NODELAY, value);
}


bool SocketImpl::getNoDelay()
{
	int value(0);
	getOption(IPPROTO_TCP, TCP_NODELAY, value);
	return value != 0;
}


void SocketImpl::setKeepAlive(bool flag, int idleSeconds, int intervalSeconds, int probeCount)
{
	int value = flag ? 1 : 0;
	setOption(SOL_SOCKET, SO_KEEPALIVE, value);
	if (!flag) return;

	// The option names differ across platforms: Linux, Android, the BSDs and
	// Windows 10 1709 / Server 2016 and later spell the idle time TCP_KEEPIDLE,
	// while macOS and iOS call it TCP_KEEPALIVE. The interval and probe count
	// are spelled alike wherever they exist (macOS gained them in 10.9). Each
	// is set only when asked for, so an unspecified timing keeps the system
	// default, and one the platform lacks compiles out.
#if defined(TCP_KEEPIDLE)
	if (idleSeconds > 0) setOption(IPPROTO_TCP, TCP_KEEPIDLE, idleSeconds);
#elif defined(TCP_KEEPALIVE)
	if (idleSeconds > 0) setOption(IPPROTO_TCP, TCP_KEEPALIVE, idleSeconds);
#endif

#if defined(TCP_KEEPINTVL)
	if (intervalSeconds > 0) setOption(IPPROTO_TCP, TCP_KEEPINTVL, intervalSeconds);
#endif

#if defined(TCP_KEEPCNT)
	if (probeCount > 0) setOption(IPPROTO_TCP, TCP_KEEPCNT, probeCount);
#endif
}


bool SocketImpl::getKeepAlive()
{
	int value(0);
	getOption(SOL_SOCKET, SO_KEEPALIVE, value);
	return value != 0;
}


void SocketImpl::setReuseAddress(bool flag)
{
	int value = flag ? 1 : 0;
	setOption(SOL_SOCKET, SO_REUSEADDR, value);
#ifdef POCO_OS_FAMILY_WINDOWS
	value = flag ? 0 : 1;
	setOption(SOL_SOCKET, SO_EXCLUSIVEADDRUSE, value);
#endif
}


bool SocketImpl::getReuseAddress()
{
	bool ret = false;
	int value(0);
	getOption(SOL_SOCKET, SO_REUSEADDR, value);
	ret = (value != 0);
#ifdef POCO_OS_FAMILY_WINDOWS
	value = 0;
	getOption(SOL_SOCKET, SO_EXCLUSIVEADDRUSE, value);
	ret = ret && (value == 0);
#endif
	return ret;
}


void SocketImpl::setReusePort(bool flag)
{
#ifdef SO_REUSEPORT
	try
	{
		int value = flag ? 1 : 0;
		setOption(SOL_SOCKET, SO_REUSEPORT, value);
	}
	catch (const IOException&)
	{
		// ignore error, since not all implementations
		// support SO_REUSEPORT, even if the macro
		// is defined.
	}
#endif
}


bool SocketImpl::getReusePort()
{
#ifdef SO_REUSEPORT
	int value(0);
	getOption(SOL_SOCKET, SO_REUSEPORT, value);
	return value != 0;
#else
	return false;
#endif
}


void SocketImpl::setOOBInline(bool flag)
{
	int value = flag ? 1 : 0;
	setOption(SOL_SOCKET, SO_OOBINLINE, value);
}


bool SocketImpl::getOOBInline()
{
	int value(0);
	getOption(SOL_SOCKET, SO_OOBINLINE, value);
	return value != 0;
}


void SocketImpl::setBroadcast(bool flag)
{
	int value = flag ? 1 : 0;
	setOption(SOL_SOCKET, SO_BROADCAST, value);
}


bool SocketImpl::getBroadcast()
{
	int value(0);
	getOption(SOL_SOCKET, SO_BROADCAST, value);
	return value != 0;
}


void SocketImpl::setBlocking(bool flag)
{
#if !defined(POCO_OS_FAMILY_UNIX)
	int arg = flag ? 0 : 1;
	ioctl(FIONBIO, arg);
#else
	int arg = fcntl(F_GETFL);
	long flags = arg & ~O_NONBLOCK;
	if (!flag) flags |= O_NONBLOCK;
	fcntl(F_SETFL, flags);
#endif
	_blocking = flag;
}


int SocketImpl::socketError()
{
	int result(0);
	getOption(SOL_SOCKET, SO_ERROR, result);
	return result;
}


void SocketImpl::init(int af)
{
	initSocket(af, SOCK_STREAM);
}


void SocketImpl::initSocket(int af, int type, int proto)
{
	poco_assert (_sockfd == POCO_INVALID_SOCKET);

	requireNetwork();
#if defined(POCO_OS_FAMILY_WINDOWS)
	_sockfd = ::WSASocketW(af, type, proto, nullptr, 0, WSA_FLAG_OVERLAPPED | WSA_FLAG_NO_HANDLE_INHERIT);
#elif defined(SOCK_CLOEXEC)
	_sockfd = ::socket(af, type | SOCK_CLOEXEC, proto);
#else
	_sockfd = ::socket(af, type, proto);
#endif
	if (_sockfd == POCO_INVALID_SOCKET)
		error();

#if !defined(POCO_OS_FAMILY_WINDOWS) && !defined(SOCK_CLOEXEC)
	if (!setCloseOnExec(_sockfd))
	{
		int err = lastError();
		poco_closesocket(takeSocket());
		error(err);
	}
#endif

#if defined(__MACH__) && defined(__APPLE__) || defined(__FreeBSD__)
	// A send to a connection closed by the peer raises SIGPIPE, which
	// terminates the process by default. Where MSG_NOSIGNAL is available,
	// the sends use it as well.
	setOption(SOL_SOCKET, SO_NOSIGPIPE, 1);
#endif
}


void SocketImpl::ioctl(poco_ioctl_request_t request, int& arg)
{
#if defined(_WIN32)
	int rc = ioctlsocket(_sockfd, request, reinterpret_cast<u_long*>(&arg));
#elif defined(POCO_VXWORKS)
	int rc = ::ioctl(_sockfd, request, (int) &arg);
#else
	int rc = ::ioctl(_sockfd, request, &arg);
#endif
	if (rc != 0) error();
}


void SocketImpl::ioctl(poco_ioctl_request_t request, void* arg)
{
#if defined(_WIN32)
	int rc = ioctlsocket(_sockfd, request, reinterpret_cast<u_long*>(arg));
#elif defined(POCO_VXWORKS)
	int rc = ::ioctl(_sockfd, request, (int) arg);
#else
	int rc = ::ioctl(_sockfd, request, arg);
#endif
	if (rc != 0) error();
}


#if defined(POCO_OS_FAMILY_UNIX)
int SocketImpl::fcntl(poco_fcntl_request_t request)
{
	int rc = ::fcntl(_sockfd, request);
	if (rc == -1) error();
	return rc;
}


int SocketImpl::fcntl(poco_fcntl_request_t request, long arg)
{
	int rc = ::fcntl(_sockfd, request, arg);
	if (rc == -1) error();
	return rc;
}
#endif


void SocketImpl::reset(poco_socket_t aSocket)
{
	_sockfd = aSocket;
}


void SocketImpl::error()
{
	int err = lastError();
	std::string empty;
	error(err, empty);
}


void SocketImpl::error(const std::string& arg)
{
	error(lastError(), arg);
}


void SocketImpl::error(int code)
{
	std::string arg;
	error(code, arg);
}


void SocketImpl::error(int code, const std::string& arg)
{
	switch (code)
	{
	case POCO_ENOERR: return;
	case POCO_ESYSNOTREADY:
		throw NetException("Net subsystem not ready", arg, code);
	case POCO_ENOTINIT:
		throw NetException("Net subsystem not initialized", arg, code);
	case POCO_EINTR:
		throw IOException("Interrupted", arg, code);
	case POCO_EACCES:
		throw IOException("Permission denied", arg, code);
	case POCO_EFAULT:
		throw IOException("Bad address", arg, code);
	case POCO_EINVAL:
		throw InvalidArgumentException(arg, code);
	case POCO_EMFILE:
		throw IOException("Too many open files", arg, code);
	case POCO_EWOULDBLOCK:
		throw IOException("Operation would block", arg, code);
	case POCO_EINPROGRESS:
		throw IOException("Operation now in progress", arg, code);
	case POCO_EALREADY:
		throw IOException("Operation already in progress", arg, code);
	case POCO_ENOTSOCK:
		throw IOException("Socket operation attempted on non-socket", arg, code);
	case POCO_EDESTADDRREQ:
		throw NetException("Destination address required", arg, code);
	case POCO_EMSGSIZE:
		throw NetException("Message too long", arg, code);
	case POCO_EPROTOTYPE:
		throw NetException("Wrong protocol type", arg, code);
	case POCO_ENOPROTOOPT:
		throw NetException("Protocol not available", arg, code);
	case POCO_EPROTONOSUPPORT:
		throw NetException("Protocol not supported", arg, code);
	case POCO_ESOCKTNOSUPPORT:
		throw NetException("Socket type not supported", arg, code);
	case POCO_ENOTSUP:
		throw NetException("Operation not supported", arg, code);
	case POCO_EPFNOSUPPORT:
		throw NetException("Protocol family not supported", arg, code);
	case POCO_EAFNOSUPPORT:
		throw NetException("Address family not supported", arg, code);
	case POCO_EADDRINUSE:
		throw NetException("Address already in use", arg, code);
	case POCO_EADDRNOTAVAIL:
		throw NetException("Cannot assign requested address", arg, code);
	case POCO_ENETDOWN:
		throw NetException("Network is down", arg, code);
	case POCO_ENETUNREACH:
		throw NetException("Network is unreachable", arg, code);
	case POCO_ENETRESET:
		throw NetException("Network dropped connection on reset", arg, code);
	case POCO_ECONNABORTED:
		throw ConnectionAbortedException(arg, code);
	case POCO_ECONNRESET:
		throw ConnectionResetException(arg, code);
	case POCO_ENOBUFS:
		throw IOException("No buffer space available", arg, code);
	case POCO_EISCONN:
		throw NetException("Socket is already connected", arg, code);
	case POCO_ENOTCONN:
		throw NetException("Socket is not connected", arg, code);
	case POCO_ESHUTDOWN:
		throw NetException("Cannot send after socket shutdown", arg, code);
	case POCO_ETIMEDOUT:
		throw TimeoutException(arg, code);
	case POCO_ECONNREFUSED:
		throw ConnectionRefusedException(arg, code);
	case POCO_EHOSTDOWN:
		throw NetException("Host is down", arg, code);
	case POCO_EHOSTUNREACH:
		throw NetException("No route to host", arg, code);
#if defined(POCO_OS_FAMILY_UNIX)
	case EPIPE:
		throw IOException("Broken pipe", arg, code);
	case EBADF:
		throw IOException("Bad socket descriptor", arg, code);
	case ENOENT:
		throw IOException("Not found", arg, code);
#endif
	default:
		throw IOException(NumberFormatter::format(code), arg, code);
	}
}


#ifdef POCO_HAVE_SENDFILE
#ifdef POCO_OS_FAMILY_WINDOWS


std::streamsize SocketImpl::sendFileNative(FileInputStream& fileInputStream, std::streamoff offset, std::streamsize count)
{
	// Not TransmitFile(): a wait for it has no send timeout.
	const FileIOS::NativeHandle fd = fileInputStream.nativeHandle();
	if (count == 0) count = static_cast<std::streamsize>(fileInputStream.size()) - offset;
	Poco::Buffer<char> buffer(WINDOWS_SEND_FILE_BLOCK_SIZE);
	std::streamsize sent = 0;
	while (sent < count)
	{
		LARGE_INTEGER position;
		position.QuadPart = offset + sent;
		OVERLAPPED overlapped {};
		overlapped.Offset = position.LowPart;
		overlapped.OffsetHigh = static_cast<DWORD>(position.HighPart);
		const std::streamsize size = std::min(static_cast<std::streamsize>(buffer.size()), count - sent);
		DWORD n = 0;
		if (!::ReadFile(fd, buffer.begin(), static_cast<DWORD>(size), &n, &overlapped))
		{
			const DWORD err = ::GetLastError();
			if (err == ERROR_HANDLE_EOF) break;
			error(static_cast<int>(err));
		}
		if (n == 0) break;
		sent += sendBytes(buffer.begin(), static_cast<int>(n));
	}
	return sent;
}


#else


namespace
{
	[[nodiscard]] std::streamoff sendFileUnix(poco_socket_t sd, FileIOS::NativeHandle fd, std::streamoff offset, std::streamsize count, [[maybe_unused]] bool blocking)
		/// Returns the number of bytes sent, or -1 with errno set.
		/// A call that fails after sending a part returns that part if a
		/// signal interrupted it or, on a non-blocking socket, if it failed
		/// with EAGAIN.
	{
		std::streamoff sent = 0;
		#ifdef __USE_LARGEFILE64
			off_t noffset = offset;
			sent = sendfile64(sd, fd, &noffset, count);
		#else
			#if POCO_OS == POCO_OS_LINUX && !defined(POCO_EMSCRIPTEN)
				off_t noffset = offset;
				sent = sendfile(sd, fd, &noffset, count);
			#elif POCO_OS == POCO_OS_MAC_OS_X
				off_t len = count;
				int result = sendfile(fd, sd, offset, &len, nullptr, 0);
				if (result < 0)
				{
					const bool partial = len > 0 && (errno == POCO_EINTR || (!blocking && (errno == POCO_EAGAIN || errno == POCO_EWOULDBLOCK)));
					sent = partial ? len : -1;
				} 
				else 
				{
					sent = len;
				}
			#elif POCO_OS == POCO_OS_FREE_BSD
				off_t sbytes = 0;
				int result = sendfile(fd, sd, offset, count, nullptr, &sbytes, 0);
				if (result < 0)
				{
					const bool partial = sbytes > 0 && (errno == POCO_EINTR || (!blocking && (errno == POCO_EAGAIN || errno == POCO_EWOULDBLOCK)));
					sent = partial ? sbytes : -1;
				} 
				else 
				{
					sent = sbytes;
				}
			#else
				throw Poco::NotImplementedException("native sendfile not implemented for this platform");
			#endif
		#endif
		return sent;
	}	
}


std::streamsize SocketImpl::sendFileNative(FileInputStream& fileInputStream, std::streamoff offset, std::streamsize count)
{
	FileIOS::NativeHandle fd = fileInputStream.nativeHandle();
	if (count == 0) count = fileInputStream.size() - offset;
	const bool blocking = getBlocking();
	std::streamsize sent = 0;
	while (count > 0)
	{
		Poco::Clock start(0);
		if (blocking) start.update();
		ShortenedTimeout timeout(*this, SELECT_WRITE, ShortenedTimeout::Repeat::RETURNS);
		std::streamoff rc = -1;
		bool interrupted = false;
		do
		{
			rc = sendFileUnix(_sockfd, fd, offset, count, blocking);
			interrupted = rc < 0 && errno == POCO_EINTR;
			if (interrupted && blocking) waitAfterInterrupt(start, timeout);
		}
		while (interrupted);
		if (rc > 0)
		{
			sent += rc;
			offset += rc;
			count -= rc;
			// on a non-blocking socket a short count ends the call: the socket is full, the file ended or a signal came
			if (!blocking && count > 0) break;
		}
		else if (rc == 0)
		{
			// the file is shorter than requested or was truncated
			break;
		}
		else if (!blocking && (errno == POCO_EAGAIN || errno == POCO_EWOULDBLOCK))
		{
			// only the first call gets here: a short count ends the loop
			return -1;
		}
		else if (errno == POCO_EAGAIN || errno == POCO_EWOULDBLOCK)
		{
			throw TimeoutException(errno);
		}
		else
		{
			error(errno);
		}
	}
	return sent;
}


#endif // POCO_OS_FAMILY_WINDOWS
#endif // POCO_HAVE_SENDFILE


std::streamsize SocketImpl::sendFileBlockwise(FileInputStream& fileInputStream, std::streamoff offset, std::streamsize count)
{
	const bool blocking = getBlocking();
	// an earlier read or call can have left the stream at its end
	fileInputStream.clear();
	fileInputStream.seekg(offset, std::ios_base::beg);
	Poco::Buffer<char> buffer(blocking ? SEND_FILE_BLOCK_SIZE : NON_BLOCKING_SEND_FILE_BLOCK_SIZE);
	std::size_t bufferSize = buffer.size();
	if (count > 0 && static_cast<std::streamsize>(bufferSize) > count) bufferSize = static_cast<std::size_t>(count);

	std::streamsize len = 0;
	fileInputStream.read(buffer.begin(), bufferSize);
	std::streamsize n = fileInputStream.gcount();
	while (n > 0 && (count == 0 || len < count))
	{
		const int sent = sendBytes(buffer.begin(), static_cast<int>(n));
		if (sent < n)
		{
			// a blocking send that does not take the whole block has found a failed connection
			if (blocking) throw NetException("Cannot send the file, the connection has failed");
			// the caller sends the rest of the block again, from its offset
			if (sent > 0) len += sent;
			return len > 0 ? len : -1;
		}
		len += n;
		if (count > 0 && len < count)
		{
			const std::size_t remaining = count - len;
			if (bufferSize > remaining) bufferSize = remaining;
		}
		if (fileInputStream && (count == 0 || len < count))
		{
			fileInputStream.read(buffer.begin(), bufferSize);
			n = fileInputStream.gcount();
		}
		else n = 0;
	}
	return len;
}


} // namespace Poco::Net
