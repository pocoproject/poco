//
// ServerConnection.cpp
//
// Library: RemotingNG/TCP
// Package: TCP
// Module:  ServerConnection
//
// Copyright (c) 2006-2012, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/RemotingNG/TCP/ServerConnection.h"
#include "Poco/RemotingNG/TCP/ConnectionManager.h"
#include "Poco/RemotingNG/TCP/Connection.h"
#include "Poco/RemotingNG/TCP/FrameHandler.h"
#include "Poco/RemotingNG/TCP/ServerTransport.h"
#include "Poco/RemotingNG/TCP/Transport.h"
#include "Poco/RemotingNG/TCP/ChannelStream.h"
#include "Poco/RemotingNG/TCP/Timer.h"
#include "Poco/RemotingNG/EventDispatcher.h"
#include "Poco/RemotingNG/EventSubscriptionOwner.h"
#include "Poco/RemotingNG/Authorizer.h"
#include "Poco/RemotingNG/RemotingException.h"
#include "Poco/RemotingNG/Context.h"
#include "Poco/RemotingNG/ORB.h"
#include "Poco/RemotingNG/URIUtility.h"
#include "Poco/RemotingNG/Identifiable.h"
#include "Poco/BinaryReader.h"
#include "Poco/MemoryStream.h"
#include "Poco/RefCountedObject.h"
#include "Poco/Runnable.h"
#include "Poco/Thread.h"
#include "Poco/Clock.h"
#include "Poco/URI.h"
#include "Poco/String.h"
#include "Poco/Format.h"
#include "Poco/Ascii.h"
#include "Poco/NumberFormatter.h"
#include "Poco/Exception.h"
#include <atomic>
#include <deque>
#include <vector>


using namespace std::string_literals;


namespace Poco::RemotingNG::TCP {


namespace
{
	void setConnectionValues(Context& context, Connection::Ptr pConnection)
		/// Sets the values of the Context that describe the connection.
	{
		context.setValue("transport"s, Transport::PROTOCOL);
		context.setValue("remoteAddress"s, pConnection->remoteAddress());
		context.setValue("localAddress"s, pConnection->localAddress());
		context.setValue("id"s, pConnection->id());
		context.setValue("connection"s, pConnection.get());
	}


	[[nodiscard]] std::string printable(const std::string& peerText)
		/// Returns text that the peer sent in a form that is safe to log: every
		/// character that is not printable ASCII is written as %XX. A '%' is kept,
		/// so that a percent-encoded URI is logged as it was sent.
	{
		std::string result;
		result.reserve(peerText.size());
		for (const char c: peerText)
		{
			if (Poco::Ascii::isPrintable(static_cast<unsigned char>(c)))
			{
				result += c;
			}
			else
			{
				result += '%';
				result += Poco::NumberFormatter::formatHex(static_cast<unsigned>(static_cast<unsigned char>(c)), 2);
			}
		}
		return result;
	}


	[[nodiscard]] bool eventsOverConnection([[maybe_unused]] const Connection& connection)
		/// Returns true if the events of a subscription made over the connection go over
		/// that connection. A UNIX domain socket has no address to go back to: such a
		/// client, which is on the same machine, gets its events at the socket file of
		/// its event Listener.
	{
#if defined(POCO_OS_FAMILY_UNIX)
		return connection.remoteAddress().family() != Poco::Net::AddressFamily::UNIX_LOCAL;
#else
		return true;
#endif
	}
}


class AuthFrameHandler: public FrameHandler
{
public:
	using Ptr = Poco::AutoPtr<AuthFrameHandler>;

	AuthFrameHandler(Listener::Ptr pListener, CredentialsStore::Ptr pCredentialsStore, Poco::Logger& logger):
		_pListener(pListener),
		_pCredentialsStore(pCredentialsStore),
		_logger(logger)
	{
	}

	bool handleFrame(Connection::Ptr pConnection, Frame::Ptr pFrame) override
	{
		if (pFrame->type() == Frame::FRAME_TYPE_AUTH || pFrame->type() == Frame::FRAME_TYPE_AUTC)
		{
			Poco::UInt64 authToken = 0;
			Authenticator::Ptr pAuthenticator = _pListener->getAuthenticator();
			AuthenticateResult authResult;
			if (pAuthenticator)
			{
				try
				{
					Poco::MemoryInputStream istr(pFrame->payloadBegin(), pFrame->getPayloadSize());
					Poco::BinaryReader reader(istr, Poco::BinaryReader::NETWORK_BYTE_ORDER);

					std::string mechanism;
					Poco::UInt32 conversationID = 0;
					if (pFrame->type() == Frame::FRAME_TYPE_AUTH)
					{
						reader >> mechanism;
					}
					else
					{
						reader >> conversationID;
					}

					Poco::UInt8 size = 0;
					reader >> size;
					Credentials creds;
					if (!mechanism.empty())
					{
						creds.setAttribute(Credentials::ATTR_MECHANISM, mechanism);
					}
					for (Poco::UInt8 i = 0; i < size; i++)
					{
						std::string key;
						std::string value;
						reader >> key >> value;
						creds.setAttribute(key, value);
					}
					if (!reader.good()) throw ProtocolException(Poco::format("Truncated authentication frame received from %s"s, pConnection->remoteAddress().toString()));

					Poco::RemotingNG::ScopedContext scopedContext;
					Context::Ptr pContext = scopedContext.context();
					setConnectionValues(*pContext, pConnection);
					pContext->clearCredentials();

					authResult = pAuthenticator->authenticate(creds, conversationID);
					if (authResult.done())
					{
						authToken = _pCredentialsStore->addCredentials(authResult.credentials());
					}
				}
				catch (Poco::Exception& exc)
				{
					_logger.log(exc);
				}
			}
			sendAUTR(pConnection, pFrame->channel(), authResult, authToken);
			return true;
		}
		else return false;
	}

	void sendAUTR(Connection::Ptr pConnection, Poco::UInt32 channel, const AuthenticateResult& authResult, Poco::UInt64 token)
	{
		Frame::Ptr pFrame = new Frame(Frame::FRAME_TYPE_AUTR, channel, Frame::FRAME_FLAG_EOM, 256);
		Poco::MemoryOutputStream ostr(pFrame->payloadBegin(), pFrame->maxPayloadSize());
		Poco::BinaryWriter writer(ostr, Poco::BinaryWriter::NETWORK_BYTE_ORDER);

		writer << static_cast<Poco::UInt8>(authResult.state());
		writer << authResult.conversationID();

		// Write credentials only if state = continue.
		if (authResult.cont())
		{
			writer << static_cast<Poco::UInt8>(authResult.credentials().countAttributes());

			std::vector<std::string> keys = authResult.credentials().enumerateAttributes();
			for (std::vector<std::string>::const_iterator it = keys.begin(); it != keys.end(); ++it)
			{
				writer << *it << authResult.credentials().getAttribute(*it);
			}
		}
		else
		{
			writer << static_cast<Poco::UInt8>(0);
		}

		if (authResult.done())
		{
			writer << token;
		}

		pFrame->setPayloadSize(static_cast<Poco::UInt16>(ostr.charsWritten()));
		pConnection->sendFrame(pFrame);
	}

private:
	Listener::Ptr _pListener;
	CredentialsStore::Ptr _pCredentialsStore;
	Poco::Logger& _logger;
};


class ConnectionSubscriptionOwner: public Poco::RemotingNG::EventSubscriptionOwner
	/// Owns the event subscriptions made over one connection.
{
public:
	using Ptr = Poco::AutoPtr<ConnectionSubscriptionOwner>;

	ConnectionSubscriptionOwner() = delete;
	ConnectionSubscriptionOwner(CredentialsStore::Ptr pCredentialsStore, Connection::Ptr pConnection);
		/// Creates the owner of the subscriptions made over the connection.

	~ConnectionSubscriptionOwner() override = default;

	void closed();
		/// The connection is gone.

	[[nodiscard]] bool yieldsTo(const Poco::RemotingNG::EventSubscriptionOwner& other) const override;
		/// Yields to anyone once the connection is gone, and to a connection
		/// that holds credentials equal to some of this connection's.

	[[nodiscard]] bool gone() const override;
		/// Returns true once the connection is no longer established.

	[[nodiscard]] Poco::AutoPtr<Poco::RemotingNG::Transport> createEventTransport(const std::string& endpointURI) const override;
		/// Returns a Transport bound to the connection, or a null pointer for a client
		/// on a UNIX domain socket.

private:
	[[nodiscard]] CredentialsStore::Ptr credentialsStore() const;
		/// Returns the CredentialsStore of the connection, or a null pointer
		/// once the connection is closed.

	CredentialsStore::Ptr _pCredentialsStore;
	Connection::Ptr _pConnection;
	const bool _eventsOverConnection; // known after closed() too
	std::atomic<bool> _closed{false};
	mutable Poco::FastMutex _mutex;
};


ConnectionSubscriptionOwner::ConnectionSubscriptionOwner(CredentialsStore::Ptr pCredentialsStore, Connection::Ptr pConnection):
	_pCredentialsStore(pCredentialsStore),
	_pConnection(pConnection),
	_eventsOverConnection(eventsOverConnection(*pConnection))
{
}


void ConnectionSubscriptionOwner::closed()
{
	_closed = true;

	// The subscriptions can outlive the connection: the owner lets go of the connection and its credentials,
	// and a Transport of a subscription keeps only the closed Connection object.
	// They are let go after the lock: this may be the last reference.
	Connection::Ptr pConnection;
	CredentialsStore::Ptr pCredentialsStore;
	{
		Poco::FastMutex::ScopedLock lock(_mutex);

		pConnection.swap(_pConnection);
		pCredentialsStore.swap(_pCredentialsStore);
	}
}


bool ConnectionSubscriptionOwner::yieldsTo(const Poco::RemotingNG::EventSubscriptionOwner& other) const
{
	if (gone()) return true;

	const auto* pOther = dynamic_cast<const ConnectionSubscriptionOwner*>(&other);
	if (pOther == nullptr) return false;

	// Each store is read under the mutex of its own owner, never under both.
	const CredentialsStore::Ptr pCredentialsStore = credentialsStore();
	if (pCredentialsStore == nullptr) return true;
	const CredentialsStore::Ptr pOtherCredentialsStore = pOther->credentialsStore();
	if (pOtherCredentialsStore == nullptr) return false;

	return pCredentialsStore->sharesCredentialsWith(*pOtherCredentialsStore);
}


bool ConnectionSubscriptionOwner::gone() const
{
	if (_closed) return true;

	Poco::FastMutex::ScopedLock lock(_mutex);

	// A connection that is closing can wait for its peer for a while before it is gone.
	return _pConnection == nullptr || _pConnection->state() != Connection::STATE_ESTABLISHED;
}


Poco::AutoPtr<Poco::RemotingNG::Transport> ConnectionSubscriptionOwner::createEventTransport(const std::string& endpointURI) const
{
	if (!_eventsOverConnection) return nullptr;

	Connection::Ptr pConnection;
	{
		Poco::FastMutex::ScopedLock lock(_mutex);

		pConnection = _pConnection;
	}
	// closed() may have come after the EventDispatcher found the owner not gone.
	if (pConnection == nullptr) throw Poco::NotFoundException("event subscriber", endpointURI);

	Poco::AutoPtr<Poco::RemotingNG::Transport> pTransport = new Transport(pConnection);
	pTransport->connect(endpointURI);
	return pTransport;
}


CredentialsStore::Ptr ConnectionSubscriptionOwner::credentialsStore() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);

	return _pCredentialsStore;
}


class SubscriptionChanges: public Poco::Runnable, public Poco::RefCountedObject
	/// The changes to event subscriptions that a connection asks for.
	///
	/// A change is made by the thread of the connection, at once, if the
	/// EventDispatcher is free. That thread never waits for an
	/// EventDispatcher that is busy: it is busy while it delivers an
	/// event, and if that event goes to this connection and wants a
	/// reply, the reply has to pass the very thread that would be waiting.
	/// The change is then made by a thread of the listener's thread pool
	/// as soon as the EventDispatcher is free. Until it has been made, the
	/// changes and the requests that arrive on the connection are kept
	/// and taken up in the order of their arrival, so that none of them
	/// overtakes a change that was asked for before it.
	///
	/// If the thread pool has no thread, what is pending stays pending,
	/// and the timer of the listener asks for a thread again until there
	/// is one or the connection is gone.
{
public:
	using Ptr = Poco::AutoPtr<SubscriptionChanges>;

	static constexpr long RETRY_INTERVAL = 50; // milliseconds
	static constexpr int MAX_REFUSAL_WARNINGS = 8;

	SubscriptionChanges(Listener::Ptr pListener, Connection::Ptr pConnection, CredentialsStore::Ptr pCredentialsStore, Timer& timer, Poco::Logger& logger):
		_pListener(pListener),
		_pCredentialsStore(pCredentialsStore),
		_pOwner(new ConnectionSubscriptionOwner(pCredentialsStore, pConnection)),
		_timer(timer),
		_logger(logger)
	{
	}

	void change(Connection::Ptr pConnection, bool subscribe, const std::string& subscriberURI, const std::string& endpointURI)
		/// Subscribes or unsubscribes the subscriber, now if nothing
		/// is pending and its EventDispatcher is free, otherwise after
		/// what is pending. Events for the subscriber go to endpointURI.
		///
		/// A subscription is made only if the connection meets the
		/// requirement of the EventDispatcher, and a subscription of
		/// another connection is changed only if that connection yields.
	{
		Item item;
		item.type = subscribe ? Item::SUBSCRIBE : Item::UNSUBSCRIBE;
		item.subscriberURI = subscriberURI;
		item.endpointURI = endpointURI;
		item.remoteAddress = pConnection->remoteAddress().toString();
		findEventDispatcher(item);
		if (subscribe)
		{
			// The Authorizer is application code and may block: the check is made before _mutex is locked.
			if (!meetsRequirement(item, pConnection)) return;
			item.expireTime += _pListener->getEventSubscriptionTimeout().totalMicroseconds();
		}

		{
			Poco::FastMutex::ScopedLock lock(_mutex);

			if (!_working && make(item, false)) return;
			_pending.push_back(item);
			if (_working) return;
			_working = true;
			// The thread that is asked for may find the connection gone,
			// and with it everyone else who holds this object.
			_pSelf.assign(this, true);
		}
		if (!start())
		{
			_timer.scheduleAtFixedRate(new Retry(Ptr(this, true)), RETRY_INTERVAL, RETRY_INTERVAL);
		}
	}

	bool defer(ServerTransport::Ptr pServerTransport)
		/// Takes the request over if changes are pending: it is begun
		/// when they have been made. Returns false if nothing is
		/// pending, and the request is the caller's to begin.
	{
		Poco::FastMutex::ScopedLock lock(_mutex);

		if (!_working) return false;
		Item item;
		item.type = Item::REQUEST;
		item.pServerTransport = pServerTransport;
		_pending.push_back(item);
		return true;
	}

	void closed()
		/// The connection is gone.
	{
		_pOwner->closed();

		Poco::FastMutex::ScopedLock lock(_mutex);

		_closed = true;
	}

	void run() override
	{
		Ptr pSelf;
		{
			Poco::FastMutex::ScopedLock lock(_mutex);

			pSelf.swap(_pSelf);
		}
		ServerTransport::Ptr pLastRequest;
		for (;;)
		{
			Item item;
			{
				Poco::FastMutex::ScopedLock lock(_mutex);

				if (_pending.empty())
				{
					_working = false;
					break;
				}
				item = _pending.front();
				_pending.pop_front();
				if (item.type == Item::REQUEST && _pending.empty())
				{
					// Nothing waits behind this request: this thread serves
					// it and needs no other one from the thread pool.
					_working = false;
					pLastRequest = item.pServerTransport;
					break;
				}
			}
			const std::string what(item.type == Item::REQUEST ? "begin a request that waited for an event subscription change"s : "change an event subscription"s);
			try
			{
				if (item.type == Item::REQUEST)
					begin(*_pListener, item.pServerTransport);
				else
					make(item, true);
			}
			catch (Poco::Exception& exc)
			{
				_logger.warning("Failed to %s: %s"s, what, exc.displayText());
			}
			catch (...)
			{
				_logger.warning("Failed to %s."s, what);
			}
		}
		pSelf.reset();
		if (pLastRequest) pLastRequest->run();
	}

	static void begin(Listener& listener, ServerTransport::Ptr pServerTransport)
		/// Has the request served by a thread of the listener's thread pool.
	{
		listener.connectionManager().threadPool().start(*pServerTransport);
		Poco::Thread::yield();
		pServerTransport->waitReady();
	}

private:
	struct Item
	{
		enum Type
		{
			SUBSCRIBE,
			UNSUBSCRIBE,
			REQUEST
		};

		Type type = SUBSCRIBE;
		std::string subscriberURI;
		std::string endpointURI;
		std::string remoteAddress;
		Poco::Clock expireTime;
		Poco::RemotingNG::EventDispatcher::Ptr pEventDispatcher;
		std::string objectPath;
		ServerTransport::Ptr pServerTransport;
	};

	class Retry: public TimerTask
		/// Asks for a thread again, for as long as it takes.
	{
	public:
		explicit Retry(SubscriptionChanges::Ptr pSubscriptionChanges):
			_pSubscriptionChanges(pSubscriptionChanges)
		{
		}

		void run() override
		{
			if (_pSubscriptionChanges->retry()) cancel();
		}

	private:
		SubscriptionChanges::Ptr _pSubscriptionChanges;
	};

	bool start()
		/// Asks the thread pool of the listener for a thread that takes
		/// up what is pending. Returns false if it has none.
		///
		/// The thread of the connection does not do that work in its
		/// place: it would have to wait for the EventDispatcher.
	{
		try
		{
			_pListener->connectionManager().threadPool().start(*this);
			return true;
		}
		catch (Poco::Exception&)
		{
			return false;
		}
	}

	bool retry()
		/// Asks for a thread again. Returns true if there is nothing
		/// left to ask for.
	{
		Ptr pSelf;
		{
			Poco::FastMutex::ScopedLock lock(_mutex);

			if (_closed)
			{
				// With the connection gone nobody waits for what is pending,
				// and a subscription that is neither renewed nor ended expires.
				pSelf.swap(_pSelf);
				_pending.clear();
				_working = false;
				return true;
			}
		}
		return start();
	}

	void findEventDispatcher(Item& item) const;
		/// Looks up the EventDispatcher of the object the subscriber URI
		/// names, and the path of the object.

	[[nodiscard]] bool meetsRequirement(const Item& item, Connection::Ptr pConnection);
		/// Returns true if the connection may subscribe to the events of the
		/// EventDispatcher. Reports the refusal otherwise.

	void refuse(const std::string& message);
		/// Reports a refused change, as a warning for the first refusals
		/// of the connection.

	bool make(const Item& item, bool wait)
		/// Makes the change. If the EventDispatcher is busy, waits for
		/// it, or returns false with nothing changed.
	{
		Poco::RemotingNG::EventDispatcher::Ptr pEventDispatcher = item.pEventDispatcher;
		try
		{
			if (item.type == Item::SUBSCRIBE)
			{
				if (!wait) return pEventDispatcher->trySubscribe(item.subscriberURI, item.endpointURI, item.expireTime, _pOwner);
				pEventDispatcher->subscribe(item.subscriberURI, item.endpointURI, item.expireTime, _pOwner);
			}
			else
			{
				if (!wait) return pEventDispatcher->tryUnsubscribe(item.subscriberURI, _pOwner);
				pEventDispatcher->unsubscribe(item.subscriberURI, _pOwner);
			}
		}
		catch (Poco::RemotingNG::NoPermissionException&)
		{
			refuse(Poco::format("Change of the event subscription of %s from %s refused: the subscription belongs to another connection. It stays as it is."s,
				printable(item.subscriberURI), item.remoteAddress));
		}
		catch (Poco::NotFoundException&)
		{
			if (item.type != Item::UNSUBSCRIBE) throw;
			// A client whose subscription was refused ends it later.
			if (_logger.debug())
			{
				_logger.debug("The event subscription of %s from %s that was to be ended does not exist."s, printable(item.subscriberURI), item.remoteAddress);
			}
		}
		return true;
	}

	Listener::Ptr _pListener;
	CredentialsStore::Ptr _pCredentialsStore;
	ConnectionSubscriptionOwner::Ptr _pOwner;
	Timer& _timer;
	Poco::Logger& _logger;
	std::deque<Item> _pending;
	bool _working = false;
	bool _closed = false;
	std::atomic<int> _refusals{0};
	Ptr _pSelf;
	Poco::FastMutex _mutex;
};


void SubscriptionChanges::findEventDispatcher(Item& item) const
{
	Poco::URI dispatcherURI(item.subscriberURI);
	dispatcherURI.setAuthority(_pListener->endPoint());
	dispatcherURI.setQuery("");
	dispatcherURI.setFragment("");
	// Look the object up by the decoded path, whatever percent-encoding the subscriber used.
	// setPath() decodes its argument, so a '%' of the decoded path is escaped.
	dispatcherURI.setPath(Poco::replace(dispatcherURI.getPath(), "%", "%25"));
	const std::string uri = dispatcherURI.toString();
	item.pEventDispatcher = Poco::RemotingNG::ORB::instance().findEventDispatcher(*_pListener, uri, Transport::PROTOCOL);
	// The Authorizer is asked about the object the ORB resolves, whatever the peer wrote in front of it,
	// with the decoded IDs that a method call gives it.
	Poco::RemotingNG::Identifiable::ObjectId objectId;
	Poco::RemotingNG::Identifiable::TypeId typeId;
	std::string protocol;
	Poco::RemotingNG::URIUtility::parseURIPath(dispatcherURI.getPath(), objectId, typeId, protocol);
	item.objectPath = protocol + "/" + typeId + "/" + objectId;
}


bool SubscriptionChanges::meetsRequirement(const Item& item, Connection::Ptr pConnection)
{
	const Poco::RemotingNG::EventDispatcher& eventDispatcher = *item.pEventDispatcher;
	if (!eventDispatcher.authenticationRequired()) return true;

	const std::size_t credentialsCount = _pCredentialsStore->countCredentials();
	if (credentialsCount == 0)
	{
		refuse(Poco::format("Event subscription of %s from %s refused: the events of this class need an authenticated subscriber, and the connection has not authenticated. The subscriber gets no events."s,
			printable(item.subscriberURI), item.remoteAddress));
		return false;
	}
	if (eventDispatcher.permission().empty()) return true;

	Authorizer::Ptr pAuthorizer = _pListener->getAuthorizer();
	if (pAuthorizer == nullptr)
	{
		refuse(Poco::format("Event subscription of %s from %s refused: the events of this class need the permission '%s', and the Listener has no Authorizer. The subscriber gets no events."s,
			printable(item.subscriberURI), item.remoteAddress, eventDispatcher.permission()));
		return false;
	}
	// The client decides how many credentials its connection holds, and each one costs a call of the Authorizer.
	if (credentialsCount > CredentialsStore::MAX_CHECKED_CREDENTIALS)
	{
		refuse(Poco::format("Event subscription of %s from %s refused: the events of this class need the permission '%s', and the connection has authenticated with more than %z different credentials, which is more than the server checks. The subscriber gets no events."s,
			printable(item.subscriberURI), item.remoteAddress, eventDispatcher.permission(), CredentialsStore::MAX_CHECKED_CREDENTIALS));
		return false;
	}
	for (const auto& creds: _pCredentialsStore->credentials())
	{
		Poco::RemotingNG::ScopedContext scopedContext;
		Context::Ptr pContext = scopedContext.context();
		setConnectionValues(*pContext, pConnection);
		pContext->setValue("uri"s, item.objectPath);
		pContext->setCredentials(creds);
		if (pAuthorizer->authorize(std::string(), eventDispatcher.permission())) return true;
	}
	refuse(Poco::format("Event subscription of %s from %s refused: the events of this class need the permission '%s', and no credentials of the connection have it. The subscriber gets no events."s,
		printable(item.subscriberURI), item.remoteAddress, eventDispatcher.permission()));
	return false;
}


void SubscriptionChanges::refuse(const std::string& message)
{
	// A client that renews a refused subscription must not fill the log.
	// One atomic step counts a warning, so that two threads cannot both pass the limit.
	int refusals = _refusals;
	while (refusals < MAX_REFUSAL_WARNINGS)
	{
		if (_refusals.compare_exchange_weak(refusals, refusals + 1)) break;
	}
	if (refusals < MAX_REFUSAL_WARNINGS)
	{
		if (refusals + 1 == MAX_REFUSAL_WARNINGS)
			_logger.warning(message + " Further refusals for this connection are logged at debug level."s);
		else
			_logger.warning(message);
	}
	else if (_logger.debug())
	{
		_logger.debug(message);
	}
}


class SubscriptionChangesCloser
	/// Tells the SubscriptionChanges that the connection is gone when it
	/// goes out of scope.
{
public:
	POCO_NODISCARD_CTOR explicit SubscriptionChangesCloser(SubscriptionChanges::Ptr pSubscriptionChanges);
	~SubscriptionChangesCloser();

	SubscriptionChangesCloser() = delete;
	SubscriptionChangesCloser(const SubscriptionChangesCloser&) = delete;
	SubscriptionChangesCloser& operator = (const SubscriptionChangesCloser&) = delete;

private:
	SubscriptionChanges::Ptr _pSubscriptionChanges;
};


SubscriptionChangesCloser::SubscriptionChangesCloser(SubscriptionChanges::Ptr pSubscriptionChanges):
	_pSubscriptionChanges(pSubscriptionChanges)
{
}


SubscriptionChangesCloser::~SubscriptionChangesCloser()
{
	try
	{
		_pSubscriptionChanges->closed();
	}
	catch (...)
	{
		poco_unexpected();
	}
}


class RequestFrameHandler: public FrameHandler
{
public:
	using Ptr = Poco::AutoPtr<RequestFrameHandler>;

	RequestFrameHandler(Listener::Ptr pListener, CredentialsStore::Ptr pCredentialsStore, SubscriptionChanges::Ptr pSubscriptionChanges):
		_pListener(pListener),
		_pCredentialsStore(pCredentialsStore),
		_pSubscriptionChanges(pSubscriptionChanges)
	{
	}

	bool handleFrame(Connection::Ptr pConnection, Frame::Ptr pFrame) override
	{
		if (pFrame->type() == Frame::FRAME_TYPE_REQU && (pFrame->flags() & Frame::FRAME_FLAG_CONT) == 0)
		{
			Poco::SharedPtr<ChannelInputStream> pRequestStream = new ChannelInputStream(pConnection, pFrame->type(), pFrame->channel(), _pListener->getTimeout());
			Poco::SharedPtr<ChannelOutputStream> pReplyStream;
			if ((pFrame->flags() & Frame::FRAME_FLAG_ONEWAY) == 0)
			{
				Poco::UInt16 flags(0);
				if (pFrame->flags() & Frame::FRAME_FLAG_DEFLATE)
					flags |= Frame::FRAME_FLAG_DEFLATE;
				pReplyStream = new ChannelOutputStream(pConnection, Frame::FRAME_TYPE_REPL, pFrame->channel(), flags);
			}
			ServerTransport::Ptr pServerTransport = new ServerTransport(
				*_pListener, _pCredentialsStore, pRequestStream, pReplyStream,
				(pFrame->flags() & Frame::FRAME_FLAG_DEFLATE) != 0,
				(pFrame->flags() & Frame::FRAME_FLAG_AUTH) != 0);
			// A request waits for the subscription changes that were asked
			// for before it and have not been made yet.
			if (!_pSubscriptionChanges->defer(pServerTransport))
			{
				SubscriptionChanges::begin(*_pListener, pServerTransport);
			}
			bool queued = pRequestStream->rdbuf()->queue()->handleFrame(pConnection, pFrame);
			poco_assert (queued);
			return true;
		}
		else return false;
	}

private:
	Listener::Ptr _pListener;
	CredentialsStore::Ptr _pCredentialsStore;
	SubscriptionChanges::Ptr _pSubscriptionChanges;
};


class EventSubscriptionFrameHandler: public FrameHandler
{
public:
	using Ptr = Poco::AutoPtr<EventSubscriptionFrameHandler>;

	explicit EventSubscriptionFrameHandler(SubscriptionChanges::Ptr pSubscriptionChanges):
		_pSubscriptionChanges(pSubscriptionChanges)
	{
	}

	bool handleFrame(Connection::Ptr pConnection, Frame::Ptr pFrame) override
	{
		if (pFrame->type() == Frame::FRAME_TYPE_EVSU || pFrame->type() == Frame::FRAME_TYPE_EVUN)
		{
			std::string suri(pFrame->payloadBegin(), pFrame->getPayloadSize());
			const bool subscribe = pFrame->type() == Frame::FRAME_TYPE_EVSU;
			_pSubscriptionChanges->change(pConnection, subscribe, suri, subscribe ? eventEndpoint(pConnection, suri) : std::string());
			pConnection->returnFrame(pFrame);
			return true;
		}
		return false;
	}

private:
	[[nodiscard]] static std::string eventEndpoint(Connection::Ptr pConnection, const std::string& subscriberURI)
		/// Returns the endpoint for the events of a subscriber. The
		/// subscriber URI is what the peer sent: a client on TCP gets its
		/// events over the connection it subscribed on. A client on a UNIX
		/// domain socket names the socket file of its event Listener.
	{
		if (!eventsOverConnection(*pConnection)) return subscriberURI;
		const Poco::Net::SocketAddress peerAddress = pConnection->remoteAddress();
		Poco::URI endpointURI(subscriberURI);
		// ConnectionManager decodes the authority: the scope of an IPv6
		// address is percent-encoded, like the path of a socket file.
		endpointURI.setAuthority(Poco::replace(peerAddress.toString(), "%", "%25"));
		return endpointURI.toString();
	}

	SubscriptionChanges::Ptr _pSubscriptionChanges;
};


ServerConnection::ServerConnection(Listener::Ptr pListener, const Poco::Net::StreamSocket& socket):
	Poco::Net::TCPServerConnection(socket),
	_pListener(pListener),
	_pCredentialsStore(new CredentialsStore),
	_logger(Poco::Logger::get("RemotingNG.TCP.ServerConnection"s))
{
}


ServerConnection::~ServerConnection() = default;


void ServerConnection::run()
{
	if (_logger.debug()) _logger.debug("ServerConnection started."s);
	Connection::Ptr pConnection = new Connection(socket(), Connection::MODE_SERVER);
	AuthFrameHandler::Ptr pAuthFrameHandler = new AuthFrameHandler(_pListener, _pCredentialsStore, _logger);
	SubscriptionChanges::Ptr pSubscriptionChanges = new SubscriptionChanges(_pListener, pConnection, _pCredentialsStore, _pListener->_timer, _logger);
	// The connection and the subscriptions hold each other until closed() is called, also if this function throws.
	SubscriptionChangesCloser subscriptionChangesCloser(pSubscriptionChanges);
	EventSubscriptionFrameHandler::Ptr pEventSubFrameHandler = new EventSubscriptionFrameHandler(pSubscriptionChanges);
	RequestFrameHandler::Ptr pRequestFrameHandler = new RequestFrameHandler(_pListener, _pCredentialsStore, pSubscriptionChanges);
	pConnection->setHandshakeTimeout(_pListener->getHandshakeTimeout());
	pConnection->pushFrameHandler(pAuthFrameHandler);
	pConnection->pushFrameHandler(pEventSubFrameHandler);
	pConnection->pushFrameHandler(pRequestFrameHandler);
	_pListener->connectionManager().registerConnection(pConnection);
	FrameHandler::Ptr pEventFrameHandler = _pListener->registerEventFrameHandler(pConnection);
	try
	{
		_pListener->connectionAccepted(pConnection);
	}
	catch (Poco::Exception& exc)
	{
		_logger.error("connectionAccepted event handler threw exception: %s"s, exc.displayText());
	}
	catch (...)
	{
		_logger.error("connectionAccepted event handler threw unknown exception"s);
	}
	try
	{
		pConnection->run();
	}
	catch (Poco::Exception& exc)
	{
		_logger.log(exc);
	}
	// Nobody waits for pending changes any more, and the subscriptions let go of the connection.
	pSubscriptionChanges->closed();
	_pListener->connectionManager().unregisterConnection(pConnection);
	// The handler holds the Listener, and a Transport of an event subscription can hold the connection.
	if (pEventFrameHandler != nullptr) pConnection->popFrameHandler(pEventFrameHandler);
	pConnection->popFrameHandler(pRequestFrameHandler);
	pConnection->popFrameHandler(pEventSubFrameHandler);
	pConnection->popFrameHandler(pAuthFrameHandler);
	if (_logger.debug()) _logger.debug("ServerConnection done."s);
}


} // namespace Poco::RemotingNG::TCP
