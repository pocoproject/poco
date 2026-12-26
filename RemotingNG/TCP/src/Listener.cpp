//
// Listener.cpp
//
// Library: RemotingNG/TCP
// Package: TCP
// Module:  Listener
//
// Copyright (c) 2006-2012, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/RemotingNG/TCP/Listener.h"
#include "Poco/RemotingNG/TCP/Transport.h"
#include "Poco/RemotingNG/TCP/ServerTransport.h"
#include "Poco/RemotingNG/TCP/ServerConnectionFactory.h"
#include "Poco/RemotingNG/TCP/FrameHandler.h"
#include "Poco/RemotingNG/TCP/ChannelStream.h"
#include "Poco/RemotingNG/RemotingException.h"
#include "Poco/RemotingNG/Proxy.h"
#include "Poco/Format.h"
#include "Poco/UUIDGenerator.h"
#include "Poco/UUID.h"
#include "Poco/String.h"


namespace Poco::RemotingNG::TCP {


namespace
{
	struct SubscriberRegistry
		/// The event subscribers of all Listeners, by the ConnectionManager
		/// of their Listener and their path.
	{
		using Key = std::pair<const ConnectionManager*, std::string>;

		Poco::FastMutex mutex;
		std::map<Key, Poco::RemotingNG::EventSubscriber::Ptr> subscribers;
	};

	SubscriberRegistry& subscriberRegistry()
		/// The registry is never destroyed: the last reference to a Listener
		/// can go with a static object, such as the default ConnectionManager,
		/// after the static objects of this file are gone.
	{
		static SubscriberRegistry* pRegistry = new SubscriberRegistry;
		return *pRegistry;
	}

	void addSubscriber(const ConnectionManager& connectionManager, const std::string& path, Poco::RemotingNG::EventSubscriber::Ptr pEventSubscriber)
	{
		SubscriberRegistry& registry = subscriberRegistry();
		Poco::FastMutex::ScopedLock lock(registry.mutex);

		registry.subscribers[SubscriberRegistry::Key(&connectionManager, path)] = pEventSubscriber;
	}

	void removeSubscriber(const ConnectionManager& connectionManager, const std::string& path)
	{
		SubscriberRegistry& registry = subscriberRegistry();
		Poco::FastMutex::ScopedLock lock(registry.mutex);

		registry.subscribers.erase(SubscriberRegistry::Key(&connectionManager, path));
	}

	[[nodiscard]] Poco::AutoPtr<Transport> proxyTransport(const Poco::RemotingNG::EventSubscriber& eventSubscriber)
		/// Returns the Transport of the subscriber's Proxy, or a null pointer
		/// if it has no Proxy, or the Proxy has no TCP Transport.
	{
		Poco::RemotingNG::Proxy* pProxy = eventSubscriber.proxy();
		if (pProxy == nullptr || !pProxy->remoting__isConnected()) return nullptr;
		return Poco::AutoPtr<Transport>(dynamic_cast<Transport*>(&pProxy->remoting__transport()), true);
	}
}


class EventFrameHandler: public FrameHandler
{
public:
	using Ptr = Poco::AutoPtr<EventFrameHandler>;

	EventFrameHandler(Listener::Ptr pListener):
		_pListener(pListener)
	{
	}

	bool handleFrame(Connection::Ptr pConnection, Frame::Ptr pFrame) override
	{
		if (pFrame->type() == Frame::FRAME_TYPE_EVNT && (pFrame->flags() & Frame::FRAME_FLAG_CONT) == 0)
		{
			Poco::SharedPtr<ChannelInputStream> pRequestStream = new ChannelInputStream(pConnection, pFrame->type(), pFrame->channel(), _pListener->getTimeout());
			Poco::SharedPtr<ChannelOutputStream> pReplyStream;
			if ((pFrame->flags() & Frame::FRAME_FLAG_ONEWAY) == 0)
			{
				Poco::UInt16 flags(0);
				if (pFrame->flags() & Frame::FRAME_FLAG_DEFLATE)
					flags |= Frame::FRAME_FLAG_DEFLATE;
				pReplyStream = new ChannelOutputStream(pConnection, Frame::FRAME_TYPE_EVNR, pFrame->channel(), flags);
			}
			ServerTransport::Ptr pServerTransport = new ServerTransport(
				*_pListener, nullptr, pRequestStream, pReplyStream,
				(pFrame->flags() & Frame::FRAME_FLAG_DEFLATE) != 0,
				false);
			_pListener->connectionManager().threadPool().start(*pServerTransport);
			Poco::Thread::yield();
			pServerTransport->waitReady();
			bool queued = pRequestStream->rdbuf()->queue()->handleFrame(pConnection, pFrame);
			poco_assert (queued);
			return true;
		}
		else return false;
	}

private:
	Listener::Ptr _pListener;
};


Poco::FastMutex Listener::_staticMutex;
Listener::Ptr Listener::_pDefaultListener;


Listener::Listener(ConnectionManager& connectionManager):
	Poco::RemotingNG::EventListener("0.0.0.0:0"),
	_connectionManager(connectionManager),
	_timeout(DEFAULT_TIMEOUT, 0),
	_handshakeTimeout(DEFAULT_HANDSHAKE_TIMEOUT, 0),
	_eventSubscriptionTimeout(DEFAULT_EVENT_SUBSCR_TIMEOUT, 0),
	_secure(false)
{
}


Listener::Listener(const std::string& endPoint, ConnectionManager& connectionManager):
	Poco::RemotingNG::EventListener(encodeEndPoint(endPoint)),
	_connectionManager(connectionManager),
	_timeout(DEFAULT_TIMEOUT, 0),
	_handshakeTimeout(DEFAULT_HANDSHAKE_TIMEOUT, 0),
	_eventSubscriptionTimeout(DEFAULT_EVENT_SUBSCR_TIMEOUT, 0),
	_secure(false)
{
	Poco::Net::SocketAddress addr(endPoint);
	Poco::Net::ServerSocket socket(addr);
	_pTCPServer = new Poco::Net::TCPServer(new ServerConnectionFactory(Ptr(this, true)), _connectionManager.threadPool(), socket);
}


Listener::Listener(const std::string& endPoint, Poco::Net::TCPServerParams::Ptr pParams, ConnectionManager& connectionManager):
	Poco::RemotingNG::EventListener(encodeEndPoint(endPoint)),
	_connectionManager(connectionManager),
	_timeout(DEFAULT_TIMEOUT, 0),
	_handshakeTimeout(DEFAULT_HANDSHAKE_TIMEOUT, 0),
	_eventSubscriptionTimeout(DEFAULT_EVENT_SUBSCR_TIMEOUT, 0),
	_secure(false)
{
	Poco::Net::SocketAddress addr(endPoint);
	Poco::Net::ServerSocket socket(addr);
	_pTCPServer = new Poco::Net::TCPServer(new ServerConnectionFactory(Ptr(this, true)), _connectionManager.threadPool(), socket, pParams);
}


Listener::Listener(const std::string& endPoint, const Poco::Net::ServerSocket& socket, Poco::Net::TCPServerParams::Ptr pParams, ConnectionManager& connectionManager):
	Poco::RemotingNG::EventListener(encodeEndPoint(endPoint)),
	_connectionManager(connectionManager),
	_timeout(DEFAULT_TIMEOUT, 0),
	_handshakeTimeout(DEFAULT_HANDSHAKE_TIMEOUT, 0),
	_eventSubscriptionTimeout(DEFAULT_EVENT_SUBSCR_TIMEOUT, 0),
	_secure(socket.secure())
{
	_pTCPServer = new Poco::Net::TCPServer(new ServerConnectionFactory(Ptr(this, true)), _connectionManager.threadPool(), socket, pParams);
}


Listener::~Listener()
{
	try
	{
		for (const auto& subscription: _eventSubscriptions)
		{
			removeSubscriber(_connectionManager, subscription.second->path());
		}
	}
	catch (...)
	{
		poco_unexpected();
	}
}


void Listener::setTimeout(Poco::Timespan timeout)
{
	_timeout = timeout;
}


Poco::Timespan Listener::getTimeout() const
{
	return _timeout;
}


void Listener::setHandshakeTimeout(Poco::Timespan timeout)
{
	_handshakeTimeout = timeout;
}


Poco::Timespan Listener::getHandshakeTimeout() const
{
	return _handshakeTimeout;
}


void Listener::setEventSubscriptionTimeout(Poco::Timespan timeout)
{
	_eventSubscriptionTimeout = timeout;
}


Poco::Timespan Listener::getEventSubscriptionTimeout() const
{
	return _eventSubscriptionTimeout;
}


ConnectionManager& Listener::connectionManager()
{
	return _connectionManager;
}


std::string Listener::subscribeToEvents(Poco::RemotingNG::EventSubscriber::Ptr pEventSubscriber)
{
	Poco::FastMutex::ScopedLock lock(_mutex);

	// The subscriber URI names the subscription to the server and must not be guessable.
	EventSubscription::Ptr pEventSubscription = new EventSubscription(*this, pEventSubscriber->uri(), Poco::UUIDGenerator::defaultGenerator().createRandom().toString(), proxyTransport(*pEventSubscriber));
	// A subscription whose authentication fails is not registered.
	pEventSubscription->authenticate(_connectionManager.getConnection(Poco::URI(pEventSubscriber->uri())));
	EventSubscriptionsMap::iterator it = _eventSubscriptions.find(pEventSubscriber);
	if (it == _eventSubscriptions.end())
	{
		_eventSubscriptions[pEventSubscriber] = pEventSubscription;
	}
	else
	{
		it->second->cancel();
		removeSubscriber(_connectionManager, it->second->path());
		it->second = pEventSubscription;
	}
	// Registered before the subscribe frame is sent: an event that the server sends
	// right after it must find its subscriber.
	addSubscriber(_connectionManager, pEventSubscription->path(), pEventSubscriber);
	try
	{
		pEventSubscription->run();
	}
	catch (...)
	{
		// A subscription that this one replaced stays cancelled and removed.
		removeSubscriber(_connectionManager, pEventSubscription->path());
		_eventSubscriptions.erase(pEventSubscriber);
		throw;
	}
	long interval = static_cast<long>(_eventSubscriptionTimeout.totalMilliseconds()/2);
	_timer.scheduleAtFixedRate(pEventSubscription, interval, interval);
	return pEventSubscription->uri();
}


void Listener::unsubscribeFromEvents(Poco::RemotingNG::EventSubscriber::Ptr pEventSubscriber)
{
	Poco::FastMutex::ScopedLock lock(_mutex);

	EventSubscriptionsMap::iterator it = _eventSubscriptions.find(pEventSubscriber);
	if (it != _eventSubscriptions.end())
	{
		EventSubscription::Ptr pEventSubscription = it->second;
		pEventSubscription->cancel();
		// Removed before the unsubscribe frame is sent: a failed unsubscribe must not
		// leave the subscriber registered.
		removeSubscriber(_connectionManager, pEventSubscription->path());
		_eventSubscriptions.erase(it);
		pEventSubscription->run(); // sends unsubscribe message
	}
}


Poco::RemotingNG::EventSubscriber::Ptr Listener::findEventSubscriber(const std::string& path, Connection::Ptr pConnection) const
{
	if (pConnection->mode() == Connection::MODE_CLIENT)
	{
		SubscriberRegistry& registry = subscriberRegistry();
		Poco::FastMutex::ScopedLock lock(registry.mutex);

		const auto it = registry.subscribers.find(SubscriberRegistry::Key(&_connectionManager, path));
		if (it != registry.subscribers.end())
		{
			return it->second;
		}
		return Poco::RemotingNG::EventSubscriber::Ptr();
	}

	Poco::FastMutex::ScopedLock lock(_mutex);

	for (EventSubscriptionsMap::const_iterator it = _eventSubscriptions.begin(); it != _eventSubscriptions.end(); ++it)
	{
		if (it->second->path() == path)
		{
			return it->first;
		}
	}
	return Poco::RemotingNG::EventSubscriber::Ptr();
}


void Listener::start()
{
	if (_pTCPServer) _pTCPServer->start();
}


void Listener::stop()
{
	if (_pTCPServer) _pTCPServer->stop();
	_pTCPServer = nullptr;
}


const std::string& Listener::protocol() const
{
	return Transport::PROTOCOL;
}


std::string Listener::createURI(const Poco::RemotingNG::Identifiable::TypeId& typeId, const Poco::RemotingNG::Identifiable::ObjectId& objectId)
{
	std::string uri;
	std::string endp = endPoint();

	if (endp.compare(0, 3, "%2f") == 0 || endp.compare(0, 3, "%2F") == 0)
		uri = "remoting.unix://";
	else if (_secure)
		uri = "remoting.tcps://";
	else
		uri = "remoting.tcp://";
	uri += endp;
	uri += '/';
	uri += protocol();
	uri += '/';
	uri += typeId;
	uri += '/';
	uri += objectId;
	return uri;
}


bool Listener::handlesURI(const std::string& /*uri*/)
{
	return false;
}


void Listener::registerObject(Poco::RemotingNG::RemoteObject::Ptr /*pRemoteObject*/, Poco::RemotingNG::Skeleton::Ptr /*pSkeleton*/)
{
}


void Listener::unregisterObject(Poco::RemotingNG::RemoteObject::Ptr /*pRemoteObject*/)
{
}


Listener::EventSubscription::EventSubscription(Listener& listener, const std::string& uri, const std::string& id, Poco::AutoPtr<Transport> pTransport):
	_listener(listener),
	_uri(uri),
	_pTransport(pTransport)
{
	Poco::URI suri(uri);
	Connection::Ptr pConnection = _listener.connectionManager().getConnection(suri);
	if (_listener.endPoint() != "0.0.0.0:0")
		suri.setAuthority(_listener.endPoint());
	else
		suri.setAuthority(pConnection->localAddress().toString());

	suri.setFragment(id);
	_suri = suri.toString();
	// Event messages name the object by its decoded id, whatever percent-encoding the URI used.
	// setPath() decodes its argument, so a '%' of the decoded path is escaped.
	suri.setPath(Poco::replace(suri.getPath(), "%", "%25"));
	_path = suri.getPathEtc().substr(1);
}


const std::string& Listener::EventSubscription::uri() const
{
	return _suri;
}


const std::string& Listener::EventSubscription::path() const
{
	return _path;
}


void Listener::EventSubscription::run()
{
	// The server rejects a frame with a larger payload and aborts the whole connection.
	if (_suri.size() > Frame::FRAME_MAX_PAYLOAD_SIZE)
		throw Poco::RemotingNG::TransportException(Poco::format("Event subscriber URI of %z bytes exceeds the frame payload limit of %d bytes", _suri.size(), static_cast<int>(Frame::FRAME_MAX_PAYLOAD_SIZE)));

	Connection::Ptr pConnection = _listener.connectionManager().getConnection(_uri);
	if (!isCancelled())
	{
		_listener.registerEventFrameHandler(pConnection);
	}
	// The server lets a connection end a subscription of another connection
	// only if both have authenticated with the same credentials.
	authenticate(pConnection);
	Frame::Ptr pFrame = new Frame(isCancelled() ? Frame::FRAME_TYPE_EVUN : Frame::FRAME_TYPE_EVSU, 0, Frame::FRAME_FLAG_EOM, static_cast<Poco::UInt16>(Frame::FRAME_HEADER_SIZE + _suri.size()));
	_suri.copy(pFrame->payloadBegin(), _suri.size());
	pFrame->setPayloadSize(static_cast<Poco::UInt16>(_suri.size()));
	pConnection->sendFrame(pFrame);
}


void Listener::EventSubscription::authenticate(Connection::Ptr pConnection)
{
	if (_pTransport != nullptr) _pTransport->authenticateConnection(pConnection);
}


Poco::AutoPtr<FrameHandler> Listener::registerEventFrameHandler(Connection::Ptr pConnection)
{
	if (!pConnection->hasAttribute("EventFrameHandler"))
	{
		FrameHandler::Ptr pHandler = new EventFrameHandler(Listener::Ptr(this, true));
		pConnection->pushFrameHandler(pHandler);
		pConnection->setAttribute("EventFrameHandler", "");
		return pHandler;
	}
	return nullptr;
}


std::string Listener::encodeEndPoint(const std::string& endPoint)
{
	if (!endPoint.empty() && endPoint[0] == '/')
	{
		std::string encodedEndPoint;
		Poco::URI::encode(endPoint, "/", encodedEndPoint);
		return encodedEndPoint;
	}
	return endPoint;
}


Listener::Ptr Listener::defaultListener()
{
	Poco::FastMutex::ScopedLock lock(_staticMutex);
	if (!_pDefaultListener)
	{
		_pDefaultListener = new Listener;
	}
	return _pDefaultListener;
}


Listener::Ptr Listener::defaultListener(ConnectionManager& cm)
{
	Poco::FastMutex::ScopedLock lock(_staticMutex);
	if (!_pDefaultListener)
	{
		_pDefaultListener = new Listener(cm);
	}
	else if (&_pDefaultListener->connectionManager() != &cm)
	{
		throw Poco::IllegalStateException("A default Listener using a different ConnectionManager already exists");
	}
	return _pDefaultListener;
}


void Listener::makeDefaultListener()
{
	Poco::FastMutex::ScopedLock lock(_staticMutex);
	if (!_pDefaultListener)
	{
		_pDefaultListener.assign(this, true);
	}
	else throw Poco::IllegalStateException("A default Listener already exists");
}


} // namespace Poco::RemotingNG::TCP
