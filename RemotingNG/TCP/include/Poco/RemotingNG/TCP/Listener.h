//
// Listener.h
//
// Library: RemotingNG/TCP
// Package: TCP
// Module:  Listener
//
// Definition of the Listener class.
//
// Copyright (c) 2006-2012, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef RemotingNG_TCP_Listener_INCLUDED
#define RemotingNG_TCP_Listener_INCLUDED


#include "Poco/RemotingNG/TCP/TCP.h"
#include "Poco/RemotingNG/TCP/ConnectionManager.h"
#include "Poco/RemotingNG/TCP/Timer.h"
#include "Poco/RemotingNG/TCP/Transport.h"
#include "Poco/RemotingNG/EventListener.h"
#include "Poco/Net/TCPServerParams.h"
#include "Poco/Net/TCPServer.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/BasicEvent.h"
#include "Poco/SharedPtr.h"
#include "Poco/Mutex.h"
#include "Poco/AtomicCounter.h"
#include <map>


namespace Poco::RemotingNG::TCP {


class RemotingNGTCP_API Listener: public Poco::RemotingNG::EventListener
	/// The RemotingNG Listener implementation for the TCP transport.
	///
	/// The threads of a Listener are all obtained from the thread pool
	/// of its ConnectionManager: those driving the connections it accepts,
	/// as well as those serving requests and delivering events.
	///
	/// A server sends a client on TCP the events of its subscriptions
	/// over the connection the client subscribed on, also if the
	/// client's Listener has an endpoint of its own. A client on a UNIX
	/// domain socket gets them at the endpoint of its Listener.
{
public:
	using Ptr = Poco::AutoPtr<Listener>;

	Poco::BasicEvent<Connection::Ptr> connectionAccepted;
		/// Fired when a new client connection has been accepted.

	Listener(ConnectionManager& connectionManager = ConnectionManager::defaultManager());
		/// Creates a passive Event Listener.
		///
		/// This method is used to set up a passive Event Listener
		/// on the client. No TCPServer will be created.
		///
		/// A single instance can be used for all connections an
		/// application uses. The defaultListener() method can be
		/// used to obtain such a shared Event Listener object.
		/// Creating the Event Listener explicitly is not recommended,
		/// unless a non-default ConnectionManager has to be used.

	Listener(const std::string& endPoint, ConnectionManager& connectionManager = ConnectionManager::defaultManager());
		/// Creates a Listener for the given endpoint,
		/// which must be in <host>:<port> format.
		///
		/// This method will create a Poco::Net::ServerSocket,
		/// bind it to the given endpoint address, and set
		/// up a TCPServer instance for accepting incoming
		/// connections.

	Listener(const std::string& endPoint, Poco::Net::TCPServerParams::Ptr pParams, ConnectionManager& connectionManager = ConnectionManager::defaultManager());
		/// Creates a Listener for the given endpoint,
		/// which must be in <host>:<port> format.
		///
		/// This method will create a Poco::Net::ServerSocket,
		/// bind it to the given endpoint address, and set
		/// up a TCPServer instance (using the given params)
		/// for accepting incoming connections.

	Listener(const std::string& endPoint, const Poco::Net::ServerSocket& socket, Poco::Net::TCPServerParams::Ptr pParams, ConnectionManager& connectionManager = ConnectionManager::defaultManager());
		/// Creates a Listener for the given endpoint,
		/// which must be in <host>:<port> format.
		///
		/// This method will use the given server socket, and set
		/// up a TCPServer instance (using the given params)
		/// for accepting incoming connections.
		///
		/// Note that the given server socket can be a
		/// Poco::Net::SecureServerSocket in order to set up
		/// a secure connection.

	~Listener() override;
		/// Destroys the Listener.

	void setTimeout(Poco::Timespan timeout);
		/// Sets the receive timeout for connections.

	[[nodiscard]] Poco::Timespan getTimeout() const;
		/// Returns the receive timeout for connections.

	void setHandshakeTimeout(Poco::Timespan timeout);
		/// Sets the handshake timeout for connections.

	[[nodiscard]] Poco::Timespan getHandshakeTimeout() const;
		/// Returns the handshake timeout for connections.

	void setEventSubscriptionTimeout(Poco::Timespan timeout);
		/// Sets the timeout for event subscriptions.

	[[nodiscard]] Poco::Timespan getEventSubscriptionTimeout() const;
		/// Returns the timeout for event subscriptions.

	[[nodiscard]] ConnectionManager& connectionManager();
		/// Returns the ConnectionManager used by the Listener.

	[[nodiscard]] static Ptr defaultListener();
		/// Returns the Listener instance used for event subscriptions.
		///
		/// The first call to this method will create the default Listener
		/// instance, using the default ConnectionManager.

	[[nodiscard]] static Ptr defaultListener(ConnectionManager& cm);
		/// Returns the Listener instance used for event subscriptions.
		///
		/// The first call to this method (unless the no-argument version has been
		/// called first) will create the default Listener
		/// instance using the given ConnectionManager. Subsequent calls to
		/// this method must specify the same ConnectionManager instance
		/// or use the no-argument version. Specifying a different
		/// ConnectionManager instance in a subsequent call will result
		/// in a Poco::IllegalStateException being thrown.

	void makeDefaultListener();
		/// Makes the Listener the default Listener, returned by defaultListener().
		///
		/// Can only be called if there is no default Listener already set, or,
		/// in other words, if defaultListener() has not been called yet.
		///
		/// Throws a Poco::IllegalStateException if another default Listener has
		/// already been set.

	// Poco::RemotingNG::EventListener
	[[nodiscard]] std::string subscribeToEvents(Poco::RemotingNG::EventSubscriber::Ptr pEventSubscriber) override;
		/// A subscription whose first subscribe fails is not registered.
		/// Throws a Poco::RemotingNG::AuthenticationFailedException if the
		/// server refuses the credentials of the proxy's Transport, and a
		/// Poco::RemotingNG::TransportException if the subscriber URI does
		/// not fit in a frame.

	void unsubscribeFromEvents(Poco::RemotingNG::EventSubscriber::Ptr pEventSubscriber) override;
		/// The subscription is removed even if the unsubscribe frame
		/// cannot be sent.

	// Poco::RemotingNG::Listener
	void start() override;
	void stop() override;
	[[nodiscard]] const std::string& protocol() const override;
	[[nodiscard]] std::string createURI(const Poco::RemotingNG::Identifiable::TypeId& typeId, const Poco::RemotingNG::Identifiable::ObjectId& objectId) override;
	[[nodiscard]] bool handlesURI(const std::string& uri) override;
	void registerObject(Poco::RemotingNG::RemoteObject::Ptr pRemoteObject, Poco::RemotingNG::Skeleton::Ptr pSkeleton) override;
	void unregisterObject(Poco::RemotingNG::RemoteObject::Ptr pRemoteObject) override;

	// internal
	[[nodiscard]] Poco::RemotingNG::EventSubscriber::Ptr findEventSubscriber(const std::string& path, Connection::Ptr pConnection) const;
		/// Returns the subscriber with the given path for an event that
		/// came in over the given connection, or a null pointer if there
		/// is none.
		///
		/// Over a connection that this process opened, the subscribers of
		/// all Listeners with the same ConnectionManager are found: such
		/// Listeners share their connections, and the events of all their
		/// subscribers on a connection are received by one of them. Over
		/// a connection that the Listener accepted, only its own
		/// subscribers are found.

protected:
	Poco::AutoPtr<FrameHandler> registerEventFrameHandler(Connection::Ptr pConnection);
		/// Pushes a handler for the event messages that arrive on the connection, unless
		/// the connection has one. Returns the handler it has pushed, or a null pointer.

private:
	static constexpr long DEFAULT_TIMEOUT = 30;
	static constexpr long DEFAULT_HANDSHAKE_TIMEOUT = 8;
	static constexpr long DEFAULT_EVENT_SUBSCR_TIMEOUT = 60;

	class RemotingNGTCP_API EventSubscription: public TimerTask
	{
	public:
		using Ptr = Poco::AutoPtr<EventSubscription>;

		EventSubscription(Listener& listener, const std::string& uri, const std::string& id, Poco::AutoPtr<Transport> pTransport);
		void run() override;
		void authenticate(Connection::Ptr pConnection);
			/// Authenticates the connection with the given Transport, if there
			/// is one. The Transport decides whether the connection needs it.
		[[nodiscard]] const std::string& uri() const;
		[[nodiscard]] const std::string& path() const;

	private:
		Listener& _listener;
		Poco::URI _uri;
		std::string _suri;
		std::string _path;
		Poco::AutoPtr<Transport> _pTransport; // the renewal runs on the timer thread, where the Proxy must not be used
	};

	using EventSubscriptionsMap = std::map<Poco::RemotingNG::EventSubscriber::Ptr, EventSubscription::Ptr>;

	[[nodiscard]] static std::string encodeEndPoint(const std::string& endPoint);

	ConnectionManager& _connectionManager;
	Poco::Timespan _timeout;
	Poco::Timespan _handshakeTimeout;
	Poco::Timespan _eventSubscriptionTimeout;
	bool _secure;
	Poco::SharedPtr<Poco::Net::TCPServer> _pTCPServer;
	EventSubscriptionsMap _eventSubscriptions;
	Timer _timer;
	mutable Poco::FastMutex _mutex;
	static Poco::FastMutex _staticMutex;
	static Ptr _pDefaultListener;

	friend class ServerConnection;
	friend class EventSubscription;
};


} // namespace Poco::RemotingNG::TCP


#endif // RemotingNG_TCP_Listener_INCLUDED
