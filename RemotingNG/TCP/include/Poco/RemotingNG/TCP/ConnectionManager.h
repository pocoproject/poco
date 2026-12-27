//
// ConnectionManager.h
//
// Library: RemotingNG/TCP
// Package: TCP
// Module:  ConnectionManager
//
// Definition of the ConnectionManager class.
//
// Copyright (c) 2006-2012, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef RemotingNG_TCP_ConnectionManager_INCLUDED
#define RemotingNG_TCP_ConnectionManager_INCLUDED


#include "Poco/RemotingNG/TCP/TCP.h"
#include "Poco/RemotingNG/TCP/Connection.h"
#include "Poco/RemotingNG/TCP/SocketFactory.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/ThreadPool.h"
#include <map>
#include <set>


namespace Poco::RemotingNG::TCP {


class RemotingNGTCP_API ConnectionManager
	/// The ConnectionManager manages a collection of Connection objects.
	///
	/// Connection objects are either created by a ServerConnection as a result of
	/// an accepted connection request by the server, or by the ConnectionManager,
	/// in the case of client-side Connection objects.
	///
	/// For creation of Connection objects the ConnectionManager uses
	/// a SocketFactory.
	///
	/// A Poco::ThreadPool is used to obtain threads for driving the protocol,
	/// on the client side and, for the connections accepted by a Listener
	/// using the ConnectionManager, on the server side, as well as for
	/// scheduling requests on the server and events on the client.
{
public:
	explicit ConnectionManager(Poco::ThreadPool& threadPool = Poco::ThreadPool::defaultPool());
		/// Creates a ConnectionManager using the default
		/// SocketFactory.
		///
		/// Optionally, a Poco::ThreadPool can be specified
		/// if the default pool should not be used.

	explicit ConnectionManager(SocketFactory::Ptr pSocketFactory, Poco::ThreadPool& threadPool = Poco::ThreadPool::defaultPool());
		/// Creates a ConnectionManager using the
		/// given SocketFactory.
		///
		/// Optionally, a Poco::ThreadPool can be specified
		/// if the default pool should not be used.

	~ConnectionManager();
		/// Destroys the ConnectionManager.

	ConnectionManager(const ConnectionManager&) = delete;
	ConnectionManager& operator = (const ConnectionManager&) = delete;

	void setIdleTimeout(Poco::Timespan timeout);
		/// Sets the timeout after an idle connection is closed.

	[[nodiscard]] Poco::Timespan getIdleTimeout() const;
		/// Returns the idle connection timeout.

	void setHandshakeTimeout(Poco::Timespan timeout);
		/// Sets the timeout for the initial connection handshake.

	[[nodiscard]] Poco::Timespan getHandshakeTimeout() const;
		/// Returns the timeout for the initial connection handshake.

	void registerConnection(Connection::Ptr pConnection);
		/// Registers an existing connection.

	void unregisterConnection(Connection::Ptr pConnection);
		/// Unregisters an existing connection.

	[[nodiscard]] Connection::Ptr findConnection(const Poco::Net::SocketAddress& peerAddress);
		/// Searches for a connection to the given peer address.
		///
		/// If a connection exists, and the connection is in established state,
		/// it is returned. Otherwise, a null pointer is returned.

	[[nodiscard]] Connection::Ptr getConnection(const Poco::URI& endpointURI);
		/// Searches for a connection to the given endpoint.
		///
		/// If a connection exists, and the connection is in established state,
		/// it is returned. Otherwise, a new connection to that endpoint
		/// is created.
		///
		/// If the handshake of a new connection fails, the exception that
		/// made it fail is thrown, as soon as it has failed. If the peer
		/// does not answer within the handshake timeout, a
		/// Poco::TimeoutException is thrown.

	void shutdown();
		/// Closes all connections.

	[[nodiscard]] ThreadPool& threadPool();
		/// Returns a reference to the ConnectionManager's thread pool.

	[[nodiscard]] static ConnectionManager& defaultManager();
		/// Returns the default ConnectionManager instance.

protected:
	[[nodiscard]] Connection::Ptr createConnection(const Poco::URI& endpointURI);

private:
	static constexpr long DEFAULT_IDLE_TIMEOUT      = 60;
	static constexpr long DEFAULT_HANDSHAKE_TIMEOUT = 8;

	using ConnectionMap = std::map<Poco::Net::SocketAddress, Connection::Ptr>;
	using SocketAddressSet = std::set<Poco::Net::SocketAddress>;

	SocketFactory::Ptr _pSocketFactory;
	Poco::Timespan _idleTimeout;
	Poco::Timespan _handshakeTimeout;
	Poco::ThreadPool& _threadPool;
	ConnectionMap _connections;
	SocketAddressSet _pendingConnections;
	Poco::FastMutex _mutex;
};


//
// inlines
//
inline Poco::Timespan ConnectionManager::getIdleTimeout() const
{
	return _idleTimeout;
}


inline Poco::Timespan ConnectionManager::getHandshakeTimeout() const
{
	return _handshakeTimeout;
}


inline Poco::ThreadPool& ConnectionManager::threadPool()
{
	return _threadPool;
}


} // namespace Poco::RemotingNG::TCP


#endif // RemotingNG_TCP_ConnectionManager_INCLUDED
