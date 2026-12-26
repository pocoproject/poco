//
// TCPServerParams.h
//
// Library: Net
// Package: TCPServer
// Module:  TCPServerParams
//
// Definition of the TCPServerParams class.
//
// Copyright (c) 2005-2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Net_TCPServerParams_INCLUDED
#define Net_TCPServerParams_INCLUDED


#include "Poco/Net/Net.h"
#include "Poco/RefCountedObject.h"
#include "Poco/Timespan.h"
#include "Poco/Thread.h"
#include "Poco/AutoPtr.h"
#include <cstddef>


namespace Poco::Net {


class Net_API TCPServerParams: public Poco::RefCountedObject
	/// This class is used to specify parameters to both the
	/// TCPServer, as well as to TCPServerDispatcher objects.
	///
	/// Subclasses may add new parameters to the class.
{
public:
	using Ptr = Poco::AutoPtr<TCPServerParams>;

	TCPServerParams();
		/// Creates the TCPServerParams.
		///
		/// Sets the following default values:
		///   - threadIdleTime:       10 seconds
		///   - maxThreads:           0
		///   - maxQueued:            64

	void setThreadIdleTime(const Poco::Timespan& idleTime);
		/// Sets the maximum idle time for a thread before
		/// it is terminated.
		///
		/// The default idle time is 10 seconds;

	[[nodiscard]] const Poco::Timespan& getThreadIdleTime() const;
		/// Returns the maximum thread idle time.

	void setMaxQueued(int count);
		/// Sets the maximum number of queued connections.
		/// Must be greater than 0.
		///
		/// If there are already the maximum number of connections
		/// in the queue, new connections will be silently discarded.
		///
		/// The default number is 64.

	[[nodiscard]] int getMaxQueued() const;
		/// Returns the maximum number of queued connections.

	void setMaxThreads(int count);
		/// Sets the maximum number of simultaneous threads
		/// available for this TCPServerDispatcher.
		///
		/// Must be greater than or equal to 0.
		/// If 0 is specified, the TCPServerDispatcher will
		/// set this parameter to the number of available threads
		/// in its thread pool.
		///
		/// The thread pool used by the TCPServerDispatcher
		/// must at least have the capacity for the given
		/// number of threads.

	[[nodiscard]] int getMaxThreads() const;
		/// Returns the maximum number of simultaneous threads
		/// available for this TCPServerDispatcher.

	void setThreadPriority(Poco::Thread::Priority prio);
		/// Sets the priority of TCP server threads
		/// created by TCPServer.

	[[nodiscard]] Poco::Thread::Priority getThreadPriority() const;
		/// Returns the priority of TCP server threads
		/// created by TCPServer.
	//reactor
	[[nodiscard]] bool getReactorMode() const;
		/// Returns the reactor mode.
		///
		/// If true, use reactor mode, else use thread pool mode.
	void setReactorMode(bool reactorMode);
		/// Sets the reactor mode.
		///
		/// If true, use reactor mode, else use thread pool mode.
	[[nodiscard]] int getAcceptorNum() const;
		/// Returns the number of acceptors.

	void setAcceptorNum(int acceptorNum);
		/// Sets the number of acceptors.
		///
		/// The number of acceptors must be greater than 0.
		/// The default is 1.

	[[nodiscard]] bool getUseSelfReactor() const;
		/// Returns true if acceptor's self reactor is used.
		
	void setUseSelfReactor(bool useSelfReactor);
		/// Sets the acceptor's self reactor.
		///
		/// If true, use acceptor's self reactor, else create {_maxThreads} threads to use

	[[nodiscard]] const Poco::Timespan& getSendTimeout() const;
		/// Returns the send timeout applied to accepted connections in reactor
		/// mode. Zero (the default) means no timeout.

	void setSendTimeout(const Poco::Timespan& timeout);
		/// Sets a send timeout on accepted connections (reactor mode only).
		///
		/// In reactor mode HTTP handlers on a handler thread write the response
		/// over a blocking socket, and a handler on the reactor thread waits when
		/// its response would keep more than the maximum pending output size.
		/// Without a send timeout a client that stops reading (suspended laptop,
		/// zero TCP window) blocks that thread forever, and with a reactor thread
		/// every connection multiplexed onto it. A non-zero send timeout turns
		/// that into a TimeoutException that closes the stuck connection instead.
		/// See HTTPReactorServer for the sends that it does not end.
		///
		/// On a non-blocking connection, a non-zero send timeout also closes the
		/// connection when the client takes none of its kept output for that long. A connection
		/// that is suspended without kept output, as after a write to its socket, stays open.
		///
		/// Zero (the default) preserves the historical no-timeout behavior.
		/// HTTPReactorServer then uses HTTPServerParams::getTimeout().

	[[nodiscard]] std::size_t getMaxPendingRequestSize() const;
		/// Returns the maximum size of a not yet completely received request,
		/// in bytes.

	void setMaxPendingRequestSize(std::size_t size);
		/// Sets the maximum number of bytes buffered per connection while a
		/// request is still incomplete; a connection exceeding it is closed.
		/// A connection that keeps sending after the response that ends it is
		/// closed at the same limit. Default 10 MB, 0 disables the limit.
		/// Reactor mode only.
		///
		/// What is received while a handler thread handles a request is limited
		/// on its own; a connection that exceeds it ends after the requests that
		/// are already in its buffer.
		///
		/// The same buffer holds the request body, so the limit must cover the
		/// largest body the server is expected to accept.

	[[nodiscard]] std::size_t getMaxPendingOutputSize() const;
		/// Returns the maximum pending output size, see setMaxPendingOutputSize().

	void setMaxPendingOutputSize(std::size_t size);
		/// Sets the maximum number of bytes of output that a non-blocking connection
		/// of a TCPReactorServer keeps while its socket does not take them.
		/// While output is kept, TCPReactorServerConnection::send() refuses data that
		/// would exceed it; while nothing is kept, it takes data of any size. A
		/// response of an HTTPReactorServer waits for the socket instead, at most the
		/// send timeout each time the client takes nothing. Files sent with
		/// sendFile() do not count. Default 1 MB, 0 disables the limit.

	[[nodiscard]] bool getNonBlocking() const;
		/// Returns true if the sockets of accepted connections are made
		/// non-blocking in reactor mode.

	void setNonBlocking(bool nonBlocking);
		/// Makes the sockets of accepted connections non-blocking (reactor
		/// mode only).
		///
		/// A blocking connection is read once each time its socket becomes
		/// readable, and again for what a secure socket has taken from the
		/// network and not yet handed out, since that is not signalled as
		/// readable again. A handshake or a record that has not arrived in
		/// full makes a blocking read wait, with every other connection of
		/// the reactor waiting behind it. A non-blocking connection is read
		/// as long as there is something to read, up to 16 reads of 4 KB
		/// for one event and whatever a secure socket holds, and a read
		/// that cannot be completed returns to the reactor at once.
		///
		/// A read callback that writes to the connection must then be
		/// prepared for sendBytes() to take less than it was given, or use
		/// TCPReactorServerConnection::send(), which keeps the rest but is
		/// not for a TLS connection.
		/// HTTPReactorServer chooses the mode itself and refuses this setting
		/// with an InvalidArgumentException.
		///
		/// Default false.

	void setNoDelay(bool flag);
		/// Sets whether TCP_NODELAY is enabled on TCP connections when they
		/// are accepted, in thread-pool and reactor mode. A connection handler
		/// may change it later. UNIX-domain connections are not affected.
		/// Default is true.

	[[nodiscard]] bool getNoDelay() const;
		/// Returns true if TCP_NODELAY is enabled on accepted TCP connections.

protected:
	~TCPServerParams() override;
		/// Destroys the TCPServerParams.

private:
	Poco::Timespan _threadIdleTime;
	int _maxThreads = 0;
	int _maxQueued = 64;
	Poco::Thread::Priority _threadPriority = Poco::Thread::PRIO_NORMAL;

	bool _reactorMode = false;
	int _acceptorNum = 1;
	bool _useSelfReactor = false;
	Poco::Timespan _sendTimeout;
	std::size_t _maxPendingRequestSize = 10*1024*1024;
	std::size_t _maxPendingOutputSize = 1024*1024;
	bool _nonBlocking = false;
	bool _noDelay = true;
};


//
// inlines
//
inline const Poco::Timespan& TCPServerParams::getThreadIdleTime() const
{
	return _threadIdleTime;
}


inline int TCPServerParams::getMaxThreads() const
{
	return _maxThreads;
}


inline int TCPServerParams::getMaxQueued() const
{
	return _maxQueued;
}


inline Poco::Thread::Priority TCPServerParams::getThreadPriority() const
{
	return _threadPriority;
}


inline const Poco::Timespan& TCPServerParams::getSendTimeout() const
{
	return _sendTimeout;
}


inline void TCPServerParams::setSendTimeout(const Poco::Timespan& timeout)
{
	_sendTimeout = timeout;
}


inline std::size_t TCPServerParams::getMaxPendingRequestSize() const
{
	return _maxPendingRequestSize;
}


inline void TCPServerParams::setMaxPendingRequestSize(std::size_t size)
{
	_maxPendingRequestSize = size;
}


inline std::size_t TCPServerParams::getMaxPendingOutputSize() const
{
	return _maxPendingOutputSize;
}


inline void TCPServerParams::setMaxPendingOutputSize(std::size_t size)
{
	_maxPendingOutputSize = size;
}


inline bool TCPServerParams::getNonBlocking() const
{
	return _nonBlocking;
}


inline void TCPServerParams::setNonBlocking(bool nonBlocking)
{
	_nonBlocking = nonBlocking;
}


inline void TCPServerParams::setNoDelay(bool flag)
{
	_noDelay = flag;
}


inline bool TCPServerParams::getNoDelay() const
{
	return _noDelay;
}


} // namespace Poco::Net


#endif // Net_TCPServerParams_INCLUDED
