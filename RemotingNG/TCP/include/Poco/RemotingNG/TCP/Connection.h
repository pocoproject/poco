//
// Connection.h
//
// Library: RemotingNG/TCP
// Package: TCP
// Module:  Connection
//
// Definition of the Connection class.
//
// Copyright (c) 2006-2012, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef RemotingNG_TCP_Connection_INCLUDED
#define RemotingNG_TCP_Connection_INCLUDED


#include "Poco/RemotingNG/TCP/TCP.h"
#include "Poco/RemotingNG/TCP/FrameFactory.h"
#include "Poco/RemotingNG/AttributedObject.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Runnable.h"
#include "Poco/RefCountedObject.h"
#include "Poco/AutoPtr.h"
#include "Poco/Clock.h"
#include "Poco/ObjectPool.h"
#include "Poco/BasicEvent.h"
#include "Poco/Event.h"
#include "Poco/Mutex.h"
#include "Poco/Logger.h"
#include "Poco/AtomicCounter.h"
#include "Poco/Exception.h"
#include "Poco/ThreadPool.h"
#include <atomic>
#include <memory>
#include <vector>
#include <set>


namespace Poco::RemotingNG::TCP {


class FrameHandler;


class RemotingNGTCP_API Connection: public Poco::Runnable, public Poco::RemotingNG::AttributedObject, public Poco::RefCountedObject
	/// This class represents a TCP connection between a client
	/// and a server.
	///
	/// A Connection is used by multiple proxies simultaneously.
	/// It is also used to send event messages from a server
	/// to a client.
	///
	/// A Connection is split up into multiple channels, with
	/// each channel belonging to exactly one Proxy or EventSubscriber.
	///
	/// Messages sent between the client and the server are split
	/// up into frames, with each frame being transmitted
	/// on a specific channel.
	///
	/// Each connection is handled by a thread. Incoming requests
	/// or event messages will typically be handled by a separate thread
	/// obtained from a ThreadPool, but this is outside the scope of
	/// the Connection object.
{
public:
	using Ptr = Poco::AutoPtr<Connection>;

	enum class ConnectionMode
	{
		MODE_CLIENT,
			/// A connection created by a client.

		MODE_SERVER
			/// A connection created by a server.
	};

	using enum ConnectionMode;

	enum class ConnectionState
	{
		STATE_PRE_HANDSHAKE,
			/// The connection has been established, but no handshake
			///(HELO) frames have been exchanged.

		STATE_HANDSHAKE,
			/// The first handshake frame has been sent, and the
			/// connection is waiting for the peer's handshake frame.

		STATE_ESTABLISHED,
			/// The connection is ready.

		STATE_CLOSING_ACTIVE,
			/// The connection is being actively closed and a
			/// BYE frame has been sent to the peer. Waiting
			/// for the confirming BYE frame from the peer.

		STATE_CLOSING_PASSIVE,
			/// A BYE frame has been received and a confirming
			/// BYE frame will be sent.

		STATE_ABORTED,
			/// The connection has been forcefully closed, without
			/// a closing handshake, due to a protocol violation.

		STATE_CLOSED
			/// The connection has been orderly closed.
	};

	using enum ConnectionState;

	Poco::BasicEvent<Connection::Ptr> connectionEstablished;
		/// Fired after the handshake is complete and the
		/// connection has been established.

	Poco::BasicEvent<Connection::Ptr> connectionClosing;
		/// Fired when the connection is about to be closed.

	Poco::BasicEvent<Connection::Ptr> connectionClosed;
		/// Fired after the connection has been closed.

	Poco::BasicEvent<Connection::Ptr> connectionAborted;
		/// Fired after the connection has been aborted.

	Connection(const Poco::Net::StreamSocket& socket, ConnectionMode mode);
		/// Creates the Connection for the given socket and endpoint mode.

	~Connection() override;
		/// Destroys the Connection.

	Connection() = delete;
	Connection(const Connection&) = delete;
	Connection& operator = (const Connection&) = delete;

	[[nodiscard]] Poco::UInt32 id() const;
		/// Returns the ID of the connection. This is unique within the
		/// server or client process among all connections.

	[[nodiscard]] ConnectionMode mode() const;
		/// Returns the connection mode.

	[[nodiscard]] ConnectionState state() const;
		/// Returns the connection state.

	[[nodiscard]] bool secure() const;
		/// Returns true iff the connection uses a secure socket.

	void sendFrame(Frame::Ptr pFrame);
		/// Send a single frame.
		/// The connection must be in STATE_ESTABLISHED.

	void addCapability(Poco::UInt32 capability);
		/// Adds the given capability to the connection.
		///
		/// This must be done before the connection handshake takes place.

	[[nodiscard]] bool hasCapability(Poco::UInt32 capability);
		/// Returns true if the connection has the given capability.

	[[nodiscard]] bool peerHasCapability(Poco::UInt32 capability);
		/// Returns true if the peer has the given capability.
		///
		/// Peer capabilities will be available after the connection handshake.

	void setIdleTimeout(Poco::Timespan timeout);
		/// Sets the timeout after an idle connection is closed.

	[[nodiscard]] Poco::Timespan getIdleTimeout() const;
		/// Returns the idle connection timeout.

	void setHandshakeTimeout(Poco::Timespan timeout);
		/// Sets the timeout for the HELO handshake.

	[[nodiscard]] Poco::Timespan getHandshakeTimeout() const;
		/// Returns the timeout for the HELO handshake.

	[[nodiscard]] Poco::Net::SocketAddress remoteAddress() const;
		/// Returns the remote peer's socket address.

	[[nodiscard]] Poco::Net::SocketAddress localAddress() const;
		/// Returns the socket's local address.

	[[nodiscard]] Poco::Net::StreamSocket socket() const;
		/// Returns the underlying socket.

	void close();
		/// Orderly closes the connection.

	void abort();
		/// Aborts the connection.

	[[nodiscard]] Poco::UInt32 allocChannel();
		/// Allocates a channel number.

	void releaseChannel(Poco::UInt32 channel);
		/// Releases the given channel number.

	void pushFrameHandler(Poco::AutoPtr<FrameHandler> pHandler);
		/// Pushes the FrameHandler to the internal stack.

	void popFrameHandler(Poco::AutoPtr<FrameHandler> pHandler);
		/// Removes the FrameHandler from the internal stack.

	void start(Poco::ThreadPool& threadPool);
		/// Runs the connection on a thread obtained from the given
		/// thread pool.
		///
		/// Returns as soon as that thread holds a reference to the
		/// connection of its own, which it keeps until it ends. The
		/// caller, who must hold one during the call, may give up
		/// its reference at any time afterwards.
		///
		/// Throws a Poco::NoThreadAvailableException if the thread
		/// pool has no thread for the connection.

	[[nodiscard]] bool waitReady(Poco::Timespan timeout = 2*TIMEOUT_HELO);
		/// Waits until the connection is established, until the
		/// handshake has failed, or until the given timeout expires.
		///
		/// Returns true if the connection has been established.
		/// If the handshake has failed, handshakeError() returns
		/// the exception that made it fail.

	[[nodiscard]] const Poco::Exception* handshakeError() const;
		/// Returns the exception that ended the connection's thread
		/// before the connection was established, or a null pointer
		/// if there is none.
		///
		/// The exception is owned by the connection.

	void returnFrame(Frame::Ptr pFrame);
		/// Returns the frame to the pool.

protected:
	void run() override;
		/// Handle incoming frames.

	void runImpl();
		/// Handle incoming frames.

	void processFrame(Frame::Ptr pFrame);
		/// Process a single frame.

	void receiveHELO();
		/// Waits for and receives the initial HELO frame.

	void sendHELO();
		/// Sends the initial HELO frame.

	void receiveBYE();
		/// Waits for and receives the final BYE frame.

	void sendBYE();
		/// Sends the final BYE frame.

	void sendProtocolFrame(Frame::Ptr pFrame);
		/// Send a single protocol frame.

	[[nodiscard]] Frame::Ptr receiveFrame();
		/// Receives the next frame from the connection,
		/// or returns null if no frame has been received
		/// within a certain time.

	int receiveNBytes(char* buffer, int bytes);
		/// Receive exactly the given number of bytes.

	void handshakeFailed(const Poco::Exception& exc);
		/// Keeps the exception and ends waitReady(), if the
		/// connection has not been established.

private:
	// Timeouts in microseconds
	static constexpr int TIMEOUT_POLL  =  200000;
	static constexpr int TIMEOUT_HELO  = 8000000;
	static constexpr int TIMEOUT_BYE   = 2000000;
	static constexpr int TIMEOUT_FRAME =  500000;

	using FramePool = Poco::ObjectPool<Frame, Frame::Ptr, FrameFactory>;
	using FrameHandlerVec = std::vector<Poco::AutoPtr<FrameHandler>>;

	Poco::Net::StreamSocket _socket;
	Poco::UInt32 _id;
	Poco::Timespan _idleTimeout;
	Poco::Timespan _handshakeTimeout;
	ConnectionMode _mode;
	std::atomic<ConnectionState> _state;
	FramePool _framePool;
	FrameHandlerVec _frameHandlers;
	FrameHandlerVec _tmpFrameHandlers;
	std::set<Poco::UInt32> _capabilities;
	std::set<Poco::UInt32> _peerCapabilities;
	std::set<Poco::UInt32> _allocatedChannels;
	Poco::UInt32 _nextChannel = 1;
	Poco::Clock _lastFrame;
	Poco::Event _ready;
	Poco::Event _started;
	std::unique_ptr<Poco::Exception> _pHandshakeError;
	Poco::Logger& _logger;
	mutable Poco::FastMutex _mutex;

	static Poco::AtomicCounter _idCounter;

	friend class ServerConnection;
};


//
// inlines
//
inline Poco::UInt32 Connection::id() const
{
	return _id;
}


inline Poco::Timespan Connection::getIdleTimeout() const
{
	return _idleTimeout;
}


inline Poco::Timespan Connection::getHandshakeTimeout() const
{
	return _handshakeTimeout;
}


inline Connection::ConnectionMode Connection::mode() const
{
	return _mode;
}


inline Connection::ConnectionState Connection::state() const
{
	return _state.load(std::memory_order_relaxed);
}


inline void Connection::returnFrame(Frame::Ptr pFrame)
{
	_framePool.returnObject(pFrame);
}


} // namespace Poco::RemotingNG::TCP


#endif // RemotingNG_TCP_Connection_INCLUDED
