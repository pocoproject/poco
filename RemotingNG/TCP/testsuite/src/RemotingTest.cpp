//
// RemotingTest.cpp
//
// Copyright (c) 2006-2012, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "RemotingTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/RemotingNG/Transport.h"
#include "Poco/RemotingNG/TransportFactory.h"
#include "Poco/RemotingNG/TransportFactoryManager.h"
#include "Poco/RemotingNG/Skeleton.h"
#include "Poco/RemotingNG/ORB.h"
#include "Poco/RemotingNG/EventDispatcher.h"
#include "Poco/RemotingNG/TCP/Transport.h"
#include "Poco/RemotingNG/TCP/TransportFactory.h"
#include "Poco/RemotingNG/TCP/Listener.h"
#include "Poco/RemotingNG/TCP/ConnectionManager.h"
#include "Poco/RemotingNG/TCP/Connection.h"
#include "Poco/RemotingNG/TCP/Frame.h"
#include "Poco/RemotingNG/TCP/FrameHandler.h"
#include "Poco/RemotingNG/TCP/PlainClientAuthenticator.h"
#include "Poco/RemotingNG/TCP/SCRAMClientAuthenticator.h"
#include "Poco/RemotingNG/TCP/SCRAMAuthenticator.h"
#include "Poco/RemotingNG/TCP/CredentialsStore.h"
#include "Poco/RemotingNG/Context.h"
#include "Poco/RemotingNG/RemotingException.h"
#include "Poco/Net/HTTPServerRequest.h"
#include "Poco/Net/HTTPServerResponse.h"
#include "Poco/Net/HTTPRequestHandlerFactory.h"
#include "Poco/Net/HTTPBasicCredentials.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/TCPServerParams.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/URI.h"
#include "Poco/UUID.h"
#include "Poco/AtomicCounter.h"
#include "Poco/BinaryWriter.h"
#include "Poco/MD5Engine.h"
#include "Poco/SHA1Engine.h"
#include "Poco/HMACEngine.h"
#include "Poco/PBKDF2Engine.h"
#include "Poco/NumberFormatter.h"
#include "Poco/Format.h"
#include "Poco/DateTimeFormatter.h"
#include "Poco/NullStream.h"
#include "Poco/StreamCopier.h"
#include "Poco/String.h"
#include "Poco/Delegate.h"
#include "Poco/Stopwatch.h"
#include "Poco/Exception.h"
#include "Poco/ErrorHandler.h"
#include "Poco/Runnable.h"
#include "Poco/ThreadPool.h"
#include "Poco/Event.h"
#include "Poco/Logger.h"
#include "Poco/Channel.h"
#include "Poco/Message.h"
#include "Poco/Mutex.h"
#include "Tester.h"
#include "TesterServerHelper.h"
#include "TesterClientHelper.h"
#include "TesterRemoteObject.h"
#include "TesterProxy.h"
#include "TesterEventSubscriber.h"
#include "LocalEventTester.h"
#include "LocalEventTesterServerHelper.h"
#include "LocalEventTesterProxy.h"
#include "DerivedLocalEventTesterServerHelper.h"
#include "DerivedLocalEventTesterProxy.h"
#include "TesterEventDispatcher.h"
#include "GuardedTester.h"
#include "GuardedTesterServerHelper.h"
#include "GuardedTesterProxy.h"
#include "DerivedTester.h"
#include "DerivedTesterServerHelper.h"
#include "DerivedTesterRemoteObject.h"
#include "DerivedTesterProxy.h"
#include <atomic>
#include <chrono>
#include <cstddef>
#include <sstream>
#include <thread>
#include <concepts>
#include <type_traits>
#include <vector>


namespace
{
	constexpr long EXPECT_TIMEOUT = 5000; // milliseconds a test waits for what it expects to happen

	class ThreadKeeper: public Poco::Runnable
		/// Keeps threads of a thread pool busy until it is told to let
		/// them go.
	{
	public:
		ThreadKeeper():
			_letGo(Poco::Event::EVENT_MANUALRESET)
		{
		}

		void run() override
		{
			_letGo.wait();
		}

		int takeAll(Poco::ThreadPool& pool)
			/// Takes every thread the pool still has to give.
			/// Returns their number.
		{
			_letGo.reset();
			int taken = 0;
			try
			{
				for (;;)
				{
					pool.start(*this);
					++taken;
				}
			}
			catch (Poco::NoThreadAvailableException&)
			{
			}
			return taken;
		}

		void letGo()
		{
			_letGo.set();
		}

	private:
		Poco::Event _letGo;
	};

	// Of static storage duration: a thread may still be on its way out of
	// run() when the test that let it go is over.
	ThreadKeeper threadKeeper;
}


class EventFrameCatcher: public Poco::RemotingNG::TCP::FrameHandler
	/// Tells when an event arrives on the connection it is pushed on.
{
public:
	using Ptr = Poco::AutoPtr<EventFrameCatcher>;

	bool handleFrame(Poco::RemotingNG::TCP::Connection::Ptr pConnection, Poco::RemotingNG::TCP::Frame::Ptr pFrame) override
	{
		if (pFrame->type() != Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVNT) return false;
		pConnection->returnFrame(pFrame);
		_received.set();
		return true;
	}

	[[nodiscard]] bool received(long milliseconds)
	{
		return _received.tryWait(milliseconds);
	}

private:
	Poco::Event _received;
};


class AuthenticationReplyCatcher: public Poco::RemotingNG::TCP::FrameHandler
	/// Keeps the byte that states the result in the reply to an authentication request.
{
public:
	using Ptr = Poco::AutoPtr<AuthenticationReplyCatcher>;

	[[nodiscard]] bool handleFrame(Poco::RemotingNG::TCP::Connection::Ptr pConnection, Poco::RemotingNG::TCP::Frame::Ptr pFrame) override
	{
		if (pFrame->type() != Poco::RemotingNG::TCP::Frame::FRAME_TYPE_AUTR) return false;
		_state = static_cast<unsigned char>(*pFrame->payloadBegin());
		pConnection->returnFrame(pFrame);
		_received.set();
		return true;
	}

	[[nodiscard]] int state(long milliseconds)
		/// Waits up to the given time for the reply, and returns its state byte, or -1 if there is none.
	{
		return _received.tryWait(milliseconds) ? _state : -1;
	}

private:
	Poco::Event _received;
	int _state = -1;
};


class EventCounter
	/// Tells when and how often an event arrives at its subscriber.
{
public:
	void onEvent(const void* /*pSender*/, std::string& /*arg*/)
	{
		++_count;
		_received.set();
	}

	[[nodiscard]] bool received(long milliseconds)
	{
		return _received.tryWait(milliseconds);
	}

	[[nodiscard]] int count() const
	{
		return _count;
	}

private:
	Poco::Event _received;
	Poco::AtomicCounter _count;
};


template <typename E>
class ExceptionCounter: public Poco::ErrorHandler
	/// Is the error handler for as long as it exists, counts the exceptions
	/// of type E that are reported to it, and passes every other exception
	/// on to the error handler it replaced.
{
public:
	POCO_NODISCARD_CTOR ExceptionCounter():
		_pPreviousHandler(Poco::ErrorHandler::set(this))
		/// Makes this object the error handler, until it is destroyed.
	{
	}

	~ExceptionCounter() override
	{
		try
		{
			Poco::ErrorHandler::set(_pPreviousHandler);
		}
		catch (...)
		{
			poco_unexpected();
		}
	}

	ExceptionCounter(const ExceptionCounter&) = delete;
	ExceptionCounter(ExceptionCounter&&) = delete;
	ExceptionCounter& operator = (const ExceptionCounter&) = delete;
	ExceptionCounter& operator = (ExceptionCounter&&) = delete;

	void exception(const Poco::Exception& exc) override
		/// Counts an exception of type E, and passes every other one on.
	{
		if (dynamic_cast<const E*>(&exc) != nullptr)
		{
			++_count;
			_reported.set();
		}
		else _pPreviousHandler->exception(exc);
	}

	void exception(const std::exception& exc) override
		/// Passes the exception on.
	{
		_pPreviousHandler->exception(exc);
	}

	void exception() override
		/// Passes the unknown exception on.
	{
		_pPreviousHandler->exception();
	}

	[[nodiscard]] int count() const
		/// Returns the number of exceptions of type E reported so far.
	{
		return _count;
	}

	[[nodiscard]] bool reported(long milliseconds)
		/// Waits up to the given time for the first report, and returns
		/// true if there has been one.
	{
		return _reported.tryWait(milliseconds);
	}

private:
	Poco::ErrorHandler* _pPreviousHandler;
	std::atomic<int> _count{0};
	Poco::Event _reported{Poco::Event::EVENT_MANUALRESET};
};


class CloseWatcher
	/// Tells when a connection has been closed.
{
public:
	CloseWatcher() = default;
	~CloseWatcher() = default;

	void onClosed(const void* /*pSender*/, Poco::RemotingNG::TCP::Connection::Ptr& /*pConnection*/);
		/// Records that the connection has been closed.

	[[nodiscard]] bool closed(long milliseconds);
		/// Waits up to the given time for the connection to be closed, and
		/// returns true if it has been.

private:
	Poco::Event _closed;
};


void CloseWatcher::onClosed(const void* /*pSender*/, Poco::RemotingNG::TCP::Connection::Ptr& /*pConnection*/)
{
	_closed.set();
}


bool CloseWatcher::closed(long milliseconds)
{
	return _closed.tryWait(milliseconds);
}


class ClosingSubscriberChecker
	/// Watches the server side of the first connection the Listener accepts
	/// and, when that connection is closing, tells whether the EventDispatcher
	/// refuses the Transport of the subscriber.
{
public:
	ClosingSubscriberChecker() = delete;
	ClosingSubscriberChecker(Poco::RemotingNG::EventDispatcher::Ptr pDispatcher, const std::string& subscriberURI);
		/// Creates a checker for the subscriber of the EventDispatcher.

	~ClosingSubscriberChecker() = default;

	void onAccepted(const void* /*pSender*/, Poco::RemotingNG::TCP::Connection::Ptr& pConnection);
		/// Starts to watch the connection, if it is the first one accepted.

	void onClosing(const void* /*pSender*/, Poco::RemotingNG::TCP::Connection::Ptr& /*pConnection*/);
		/// Checks whether the EventDispatcher still has a Transport for the subscriber.

	[[nodiscard]] bool checked(long milliseconds);
		/// Waits up to the given time for the check, and returns true if it has been made.

	[[nodiscard]] bool refused() const;
		/// Returns true if the EventDispatcher refused the Transport of the subscriber.

	void stop();
		/// Stops watching the connection.

private:
	Poco::RemotingNG::EventDispatcher::Ptr _pDispatcher;
	std::string _subscriberURI;
	Poco::RemotingNG::TCP::Connection::Ptr _pConnection;
	std::atomic<bool> _refused{false};
	Poco::Event _checked{Poco::Event::EVENT_MANUALRESET};
	Poco::FastMutex _mutex;
};


ClosingSubscriberChecker::ClosingSubscriberChecker(Poco::RemotingNG::EventDispatcher::Ptr pDispatcher, const std::string& subscriberURI):
	_pDispatcher(pDispatcher),
	_subscriberURI(subscriberURI)
{
}


void ClosingSubscriberChecker::onAccepted(const void* /*pSender*/, Poco::RemotingNG::TCP::Connection::Ptr& pConnection)
{
	Poco::FastMutex::ScopedLock lock(_mutex);

	if (_pConnection != nullptr) return;
	_pConnection = pConnection;
	_pConnection->connectionClosing += Poco::delegate(this, &ClosingSubscriberChecker::onClosing);
}


void ClosingSubscriberChecker::onClosing(const void* /*pSender*/, Poco::RemotingNG::TCP::Connection::Ptr& /*pConnection*/)
{
	try
	{
		static_cast<void>(_pDispatcher->attributes(_subscriberURI));
	}
	catch (Poco::NotFoundException&)
	{
		_refused = true;
	}
	_checked.set();
}


bool ClosingSubscriberChecker::checked(long milliseconds)
{
	return _checked.tryWait(milliseconds);
}


bool ClosingSubscriberChecker::refused() const
{
	return _refused;
}


void ClosingSubscriberChecker::stop()
{
	Poco::FastMutex::ScopedLock lock(_mutex);

	if (_pConnection != nullptr)
	{
		_pConnection->connectionClosing -= Poco::delegate(this, &ClosingSubscriberChecker::onClosing);
		_pConnection.reset();
	}
}


class WarningCounter
	/// Is the channel of the logger, at level debug, for as long as it
	/// exists, and counts the warnings logged to it.
{
public:
	WarningCounter() = delete;
	POCO_NODISCARD_CTOR explicit WarningCounter(Poco::Logger& logger);
		/// Replaces the channel and the level of the logger until it is destroyed.

	~WarningCounter();

	WarningCounter(const WarningCounter&) = delete;
	WarningCounter& operator = (const WarningCounter&) = delete;

	[[nodiscard]] int count() const;
		/// Returns the number of warnings logged so far.

	[[nodiscard]] std::string lastWarning() const;
		/// Returns the text of the last warning, or an empty string.

private:
	class Channel: public Poco::Channel
	{
	public:
		Channel() = default;
		~Channel() override = default;

		using Poco::Channel::log;

		void log(const Poco::Message& msg) override;

		[[nodiscard]] int count() const;
			/// Returns the number of warnings logged so far.

		[[nodiscard]] std::string lastWarning() const;
			/// Returns the text of the last warning, or an empty string.

	private:
		int _count = 0;
		std::string _lastWarning;
		mutable Poco::FastMutex _mutex;
	};

	Poco::Logger& _logger;
	Poco::Channel::Ptr _pPreviousChannel;
	int _previousLevel;
	Poco::AutoPtr<Channel> _pChannel = new Channel;
};


WarningCounter::WarningCounter(Poco::Logger& logger):
	_logger(logger),
	_pPreviousChannel(logger.getChannel()),
	_previousLevel(logger.getLevel())
{
	_logger.setChannel(_pChannel);
	_logger.setLevel(Poco::Message::PRIO_DEBUG);
}


WarningCounter::~WarningCounter()
{
	_logger.setChannel(_pPreviousChannel);
	_logger.setLevel(_previousLevel);
}


int WarningCounter::count() const
{
	return _pChannel->count();
}


std::string WarningCounter::lastWarning() const
{
	return _pChannel->lastWarning();
}


void WarningCounter::Channel::log(const Poco::Message& msg)
{
	if (msg.getPriority() != Poco::Message::PRIO_WARNING) return;

	Poco::FastMutex::ScopedLock lock(_mutex);
	++_count;
	_lastWarning = msg.getText();
}


int WarningCounter::Channel::count() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	return _count;
}


std::string WarningCounter::Channel::lastWarning() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	return _lastWarning;
}


namespace
{
	[[nodiscard]] Poco::RemotingNG::TCP::Frame::Ptr createFrame(Poco::UInt32 type, const std::string& payload)
		/// Returns a single frame of the given type that carries the payload.
	{
		Poco::RemotingNG::TCP::Frame::Ptr pFrame = new Poco::RemotingNG::TCP::Frame(type, 0, Poco::RemotingNG::TCP::Frame::FRAME_FLAG_EOM,
			static_cast<Poco::UInt16>(Poco::RemotingNG::TCP::Frame::FRAME_HEADER_SIZE + payload.size()));
		payload.copy(pFrame->payloadBegin(), payload.size());
		pFrame->setPayloadSize(static_cast<Poco::UInt16>(payload.size()));
		return pFrame;
	}


	void sendEventFrame(Poco::RemotingNG::TCP::Connection::Ptr pConnection, Poco::UInt32 type, const std::string& subscriberURI)
		/// Subscribes or unsubscribes the subscriber, as a Listener does.
	{
		pConnection->sendFrame(createFrame(type, subscriberURI));
	}


	void sendRawFrame(Poco::Net::StreamSocket& socket, Poco::UInt32 type, const std::string& payload)
		/// Sends a frame over a socket that has no Connection.
	{
		Poco::RemotingNG::TCP::Frame::Ptr pFrame = createFrame(type, payload);
		socket.sendBytes(pFrame->bufferBegin(), pFrame->frameSize());
	}


	[[nodiscard]] int authenticationReplyState(const std::string& objectURI, const std::string& mechanism, const Poco::RemotingNG::Credentials& creds)
		/// Authenticates on a connection of its own, and returns the state byte of the first reply.
	{
		std::ostringstream payload;
		Poco::BinaryWriter writer(payload, Poco::BinaryWriter::NETWORK_BYTE_ORDER);
		writer << mechanism << static_cast<Poco::UInt8>(creds.countAttributes());
		for (const auto& name: creds.enumerateAttributes())
		{
			writer << name << creds.getAttribute(name);
		}
		writer.flush();

		Poco::RemotingNG::TCP::ConnectionManager connectionManager;
		Poco::RemotingNG::TCP::Connection::Ptr pConnection = connectionManager.getConnection(Poco::URI(objectURI));
		AuthenticationReplyCatcher::Ptr pCatcher = new AuthenticationReplyCatcher;
		pConnection->pushFrameHandler(pCatcher);
		pConnection->sendFrame(createFrame(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_AUTH, payload.str()));
		const int state = pCatcher->state(EXPECT_TIMEOUT);
		pConnection->popFrameHandler(pCatcher);
		return state;
	}
}


namespace
{
	// The event subscriber URI of an object with an id of this length does not fit in a frame.
	constexpr std::size_t LONG_OBJECT_ID_LENGTH = 2*static_cast<std::size_t>(Poco::RemotingNG::TCP::Frame::FRAME_MAX_PAYLOAD_SIZE);


	class TesterRegistration
		/// Registers a Tester with the ORB and unregisters it when it
		/// goes out of scope.
	{
	public:
		TesterRegistration() = delete;

		TesterRegistration(const Poco::RemotingNG::Identifiable::ObjectId& objectId, const std::string& listenerId);
			/// Registers a Tester with the given object id on the given Listener.

		~TesterRegistration();
			/// Unregisters the Tester.

		TesterRegistration(const TesterRegistration&) = delete;
		TesterRegistration& operator = (const TesterRegistration&) = delete;

		[[nodiscard]] const std::string& uri() const;
			/// Returns the URI of the Tester.

	private:
		std::string _uri;
	};


	TesterRegistration::TesterRegistration(const Poco::RemotingNG::Identifiable::ObjectId& objectId, const std::string& listenerId):
		_uri(TesterServerHelper::registerObject(new Tester, objectId, listenerId))
	{
	}


	TesterRegistration::~TesterRegistration()
	{
		try
		{
			TesterServerHelper::unregisterObject(_uri);
		}
		catch (...)
		{
			poco_unexpected();
		}
	}


	const std::string& TesterRegistration::uri() const
	{
		return _uri;
	}


	class EventServer
		/// A server Listener on a port of the loopback address, with a
		/// ConnectionManager and a thread pool of its own, registered with
		/// the ORB together with a Tester that has events enabled.
		/// Everything is unregistered and shut down when it goes out of scope.
	{
	public:
		EventServer();
			/// Starts the Listener and registers it and the Tester.

		~EventServer();
			/// Unregisters the Tester and the Listener, shuts down the
			/// ConnectionManager and joins the threads of its pool.

		EventServer(const EventServer&) = delete;
		EventServer& operator = (const EventServer&) = delete;

		[[nodiscard]] const std::string& objectURI() const;
			/// Returns the URI of the Tester.

		void stop();
			/// Stops the Listener and closes its socket, so that no
			/// connection to it can be made any more.

	private:
		Poco::ThreadPool _pool;
		Poco::RemotingNG::TCP::ConnectionManager _manager;
		Poco::Net::ServerSocket _socket;
		Poco::RemotingNG::TCP::Listener::Ptr _pListener;
		std::string _listenerId;
		std::string _objectURI;
	};


	EventServer::EventServer():
		_pool("eventserver"),
		_manager(_pool),
		_socket(Poco::Net::SocketAddress("127.0.0.1", 0)),
		_pListener(new Poco::RemotingNG::TCP::Listener(_socket.address().toString(), _socket, new Poco::Net::TCPServerParams, _manager))
	{
		_listenerId = Poco::RemotingNG::ORB::instance().registerListener(_pListener);
		try
		{
			_objectURI = TesterServerHelper::registerObject(new Tester, "TheTester", _listenerId);
			TesterServerHelper::enableEvents(_objectURI, "tcp");
		}
		catch (...)
		{
			// The ORB must not keep a Listener that refers to the members.
			Poco::RemotingNG::ORB::instance().unregisterListener(_listenerId, true);
			throw;
		}
	}


	EventServer::~EventServer()
	{
		try
		{
			TesterServerHelper::unregisterObject(_objectURI);
			Poco::RemotingNG::ORB::instance().unregisterListener(_listenerId);
			_manager.shutdown();
			_pool.joinAll();
		}
		catch (...)
		{
			poco_unexpected();
		}
	}


	const std::string& EventServer::objectURI() const
	{
		return _objectURI;
	}


	void EventServer::stop()
	{
		_pListener->stop();
		_socket.close();
	}


	class ListenerRegistration
		/// A server Listener on a port of the loopback address, registered
		/// with the ORB until it goes out of scope.
	{
	public:
		ListenerRegistration();
			/// Starts the Listener and registers it.

		~ListenerRegistration();
			/// Unregisters the Listener.

		ListenerRegistration(const ListenerRegistration&) = delete;
		ListenerRegistration& operator = (const ListenerRegistration&) = delete;

		[[nodiscard]] const std::string& endPoint() const;
			/// Returns the end point of the Listener.

	private:
		Poco::Net::ServerSocket _socket;
		Poco::RemotingNG::TCP::Listener::Ptr _pListener;
		std::string _listenerId;
	};


	ListenerRegistration::ListenerRegistration():
		_socket(Poco::Net::SocketAddress("127.0.0.1", 0)),
		_pListener(new Poco::RemotingNG::TCP::Listener(_socket.address().toString(), _socket, new Poco::Net::TCPServerParams)),
		_listenerId(Poco::RemotingNG::ORB::instance().registerListener(_pListener))
	{
	}


	ListenerRegistration::~ListenerRegistration()
	{
		try
		{
			Poco::RemotingNG::ORB::instance().unregisterListener(_listenerId);
		}
		catch (...)
		{
			poco_unexpected();
		}
	}


	const std::string& ListenerRegistration::endPoint() const
	{
		return _pListener->endPoint();
	}
}


class MockAuthenticator: public Poco::RemotingNG::Authenticator
{
public:
	using Ptr = Poco::AutoPtr<MockAuthenticator>;

	Poco::RemotingNG::AuthenticateResult authenticate(const Poco::RemotingNG::Credentials& creds, Poco::UInt32 /*conversationID*/) override
	{
		std::string username = creds.getAttribute(Poco::RemotingNG::Credentials::ATTR_USERNAME, "");
		std::string password = creds.getAttribute(Poco::RemotingNG::Credentials::ATTR_PASSWORD, "");

		_lastUsername = username;

		if ((username == "user" && password == "pass") || (username == "admin" && password == "s3cr3t"))
			return Poco::RemotingNG::AuthenticateResult(Poco::RemotingNG::AuthenticateResult::AUTH_DONE, creds);
		else
			return Poco::RemotingNG::AuthenticateResult(Poco::RemotingNG::AuthenticateResult::AUTH_FAILED);
	}

	[[nodiscard]] const std::string& lastUsername() const
	{
		return _lastUsername;
	}

private:
	std::string _lastUsername;
};


class CountingAuthenticator: public MockAuthenticator
	/// Counts the authentications it is asked for.
{
public:
	using Ptr = Poco::AutoPtr<CountingAuthenticator>;

	CountingAuthenticator() = default;
	~CountingAuthenticator() override = default;

	[[nodiscard]] Poco::RemotingNG::AuthenticateResult authenticate(const Poco::RemotingNG::Credentials& creds, Poco::UInt32 conversationID) override;

	[[nodiscard]] int count() const;
		/// Returns the number of authentications asked for so far.

private:
	std::atomic<int> _count{0};
};


Poco::RemotingNG::AuthenticateResult CountingAuthenticator::authenticate(const Poco::RemotingNG::Credentials& creds, Poco::UInt32 conversationID)
{
	++_count;
	return MockAuthenticator::authenticate(creds, conversationID);
}


int CountingAuthenticator::count() const
{
	return _count;
}


class MockSCRAMAuthenticator: public Poco::RemotingNG::TCP::SCRAMAuthenticator
{
public:
	using Ptr = Poco::AutoPtr<MockSCRAMAuthenticator>;

	[[nodiscard]] const std::string& lastUsername() const
	{
		return _lastUsername;
	}

	// SCRAMAuthenticator
	std::string saltForUser(const std::string& username, int& iterations) override
	{
		if (username == "user" || username == "admin")
		{
			_lastUsername = username;
			iterations = Poco::RemotingNG::TCP::SCRAMClientAuthenticator::MIN_ITERATIONS;
			return "salt";
		}
		else return "";
	}

	std::string hashForUser(const std::string& username) override
	{
		std::string password;
		if (username == "user")
		{
			password = "pass";
		}
		else if (username == "admin")
		{
			password = "s3cr3t";
		}
		else return "";

		Poco::MD5Engine md5;
		md5.update(username);
		md5.update(std::string(":poco:"));
		md5.update(password);
		std::string hashedPassword = digestToHexString(md5);

		int iterations;
		std::string salt = saltForUser(username, iterations);
		Poco::PBKDF2Engine<Poco::HMACEngine<Poco::SHA1Engine> > pbkdf2(salt, iterations, 20);
		pbkdf2.update(hashedPassword);
		return digestToBinaryString(pbkdf2);
	}

private:
	std::string _lastUsername;
};


class LowIterationSCRAMAuthenticator: public MockSCRAMAuthenticator
	/// Announces one PBKDF2 iteration less than the default minimum of the client.
{
public:
	// SCRAMAuthenticator
	std::string saltForUser(const std::string& username, int& iterations) override
	{
		const std::string salt = MockSCRAMAuthenticator::saltForUser(username, iterations);
		iterations = Poco::RemotingNG::TCP::SCRAMClientAuthenticator::MIN_ITERATIONS - 1;
		return salt;
	}
};


class HoldingSCRAMAuthenticator: public MockSCRAMAuthenticator
	/// Once armed, holds the first step of the next conversation on the
	/// thread of the server connection, and tells when it has begun to hold it.
{
public:
	using Ptr = Poco::AutoPtr<HoldingSCRAMAuthenticator>;

	static constexpr long HOLD = 300; // milliseconds

	HoldingSCRAMAuthenticator() = default;
	~HoldingSCRAMAuthenticator() override = default;

	void arm();
		/// Has the next conversation held at its first step.

	[[nodiscard]] bool entered(long milliseconds);
		/// Waits up to the given time for the hold to begin, and returns true if it has.

	void releaseHold();
		/// Lets the held conversation step go on.

	// SCRAMAuthenticator
	[[nodiscard]] Poco::RemotingNG::AuthenticateResult authenticate(const Poco::RemotingNG::Credentials& credentials, Poco::UInt32 conversationID) override;

private:
	std::atomic<bool> _armed{false};
	Poco::Event _entered;
	Poco::Event _release;
};


void HoldingSCRAMAuthenticator::arm()
{
	_armed = true;
}


bool HoldingSCRAMAuthenticator::entered(long milliseconds)
{
	return _entered.tryWait(milliseconds);
}


void HoldingSCRAMAuthenticator::releaseHold()
{
	_release.set();
}


Poco::RemotingNG::AuthenticateResult HoldingSCRAMAuthenticator::authenticate(const Poco::RemotingNG::Credentials& credentials, Poco::UInt32 conversationID)
{
	if (conversationID == 0 && _armed.exchange(false))
	{
		_entered.set();
		_release.tryWait(HOLD);
	}
	return MockSCRAMAuthenticator::authenticate(credentials, conversationID);
}


class AnonymousAuthenticator: public Poco::RemotingNG::Authenticator
	/// Accepts everyone, with credentials that have no attributes.
{
public:
	AnonymousAuthenticator() = default;
	~AnonymousAuthenticator() override = default;

	[[nodiscard]] Poco::RemotingNG::AuthenticateResult authenticate(const Poco::RemotingNG::Credentials& /*creds*/, Poco::UInt32 /*conversationID*/) override;
};


Poco::RemotingNG::AuthenticateResult AnonymousAuthenticator::authenticate(const Poco::RemotingNG::Credentials& /*creds*/, Poco::UInt32 /*conversationID*/)
{
	return Poco::RemotingNG::AuthenticateResult(Poco::RemotingNG::AuthenticateResult::AUTH_DONE, Poco::RemotingNG::Credentials());
}


class AnyUserAuthenticator: public Poco::RemotingNG::Authenticator
	/// Accepts every user name with the password "pass".
{
public:
	AnyUserAuthenticator() = default;
	~AnyUserAuthenticator() override = default;

	[[nodiscard]] Poco::RemotingNG::AuthenticateResult authenticate(const Poco::RemotingNG::Credentials& creds, Poco::UInt32 /*conversationID*/) override;
};


Poco::RemotingNG::AuthenticateResult AnyUserAuthenticator::authenticate(const Poco::RemotingNG::Credentials& creds, Poco::UInt32 /*conversationID*/)
{
	if (creds.getAttribute(Poco::RemotingNG::Credentials::ATTR_PASSWORD, "") == "pass")
		return Poco::RemotingNG::AuthenticateResult(Poco::RemotingNG::AuthenticateResult::AUTH_DONE, creds);
	else
		return Poco::RemotingNG::AuthenticateResult(Poco::RemotingNG::AuthenticateResult::AUTH_FAILED);
}


class MockAuthorizer: public Poco::RemotingNG::Authorizer
{
public:
	bool authorize(const std::string& /*method*/, const std::string& /*permission*/) override
	{
		Poco::RemotingNG::Context::Ptr pContext = Poco::RemotingNG::Context::get();

		const Poco::RemotingNG::Credentials& creds = pContext->getCredentials();

		std::string username = creds.getAttribute(Poco::RemotingNG::Credentials::ATTR_USERNAME, "");
		std::string password = creds.getAttribute(Poco::RemotingNG::Credentials::ATTR_PASSWORD, "");

		return username == "admin";
	}
};


class RecordingAuthorizer: public Poco::RemotingNG::Authorizer
	/// Records what it is asked, with the object and the user name of the
	/// Context, and accepts "admin" only and, if an object path is given,
	/// only for that object.
{
public:
	using Ptr = Poco::AutoPtr<RecordingAuthorizer>;

	struct Call
	{
		std::string method;
		std::string permission;
		std::string uri;
		std::string username;
	};

	explicit RecordingAuthorizer(const std::string& objectPath = std::string());
		/// Creates an Authorizer that accepts "admin" for the given object, or for every object if objectPath is empty.

	~RecordingAuthorizer() override = default;

	[[nodiscard]] bool authorize(const std::string& method, const std::string& permission) override;

	[[nodiscard]] std::vector<Call> calls() const;
		/// Returns what the Authorizer has been asked so far.

private:
	std::string _objectPath;
	std::vector<Call> _calls;
	mutable Poco::FastMutex _mutex;
};


RecordingAuthorizer::RecordingAuthorizer(const std::string& objectPath):
	_objectPath(objectPath)
{
}


bool RecordingAuthorizer::authorize(const std::string& method, const std::string& permission)
{
	Poco::RemotingNG::Context::Ptr pContext = Poco::RemotingNG::Context::get();
	Call call;
	call.method = method;
	call.permission = permission;
	call.uri = pContext->getValue<std::string>("uri");
	call.username = pContext->getCredentials().getAttribute(Poco::RemotingNG::Credentials::ATTR_USERNAME, "");

	Poco::FastMutex::ScopedLock lock(_mutex);
	_calls.push_back(call);
	return call.username == "admin" && (_objectPath.empty() || call.uri == _objectPath);
}


std::vector<RecordingAuthorizer::Call> RecordingAuthorizer::calls() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	return _calls;
}


namespace
{
	[[nodiscard]] Poco::RemotingNG::Credentials userCredentials(const std::string& username, const std::string& password)
		/// Returns credentials with the given user name and password.
	{
		Poco::RemotingNG::Credentials creds;
		creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_USERNAME, username);
		creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_PASSWORD, password);
		return creds;
	}


	void setCredentials(Poco::RemotingNG::Proxy& proxy, const std::string& username, const std::string& password)
		/// Has the proxy authenticate with the given credentials.
	{
		Poco::RemotingNG::TCP::Transport& trans = static_cast<Poco::RemotingNG::TCP::Transport&>(proxy.remoting__transport());

		trans.setCredentials(userCredentials(username, password));
		trans.setAuthenticator(new Poco::RemotingNG::TCP::PlainClientAuthenticator);
	}


	[[nodiscard]] Poco::AutoPtr<TesterRemoteObject> serverObject(const std::string& uri)
		/// Returns the remote object of the server, whose events go to the
		/// subscribers without a request of a client.
	{
		Poco::AutoPtr<TesterRemoteObject> pRemoteObject = Poco::RemotingNG::ORB::instance().findObject(uri).cast<TesterRemoteObject>();
		poco_check_ptr (pRemoteObject);
		return pRemoteObject;
	}
}


class SubscriberConnection
	/// A connection to the server from a ConnectionManager of its own. It
	/// subscribes with frames, as a Listener does, and tells when an event
	/// arrives on it.
	///
	/// A request to the object it was created for is the point of
	/// synchronization: the server takes the frames of a connection in order.
{
public:
	SubscriberConnection() = delete;
	explicit SubscriberConnection(const std::string& objectURI);
		/// Connects to the server of the object.

	~SubscriberConnection();

	void authenticate(const std::string& username, const std::string& password);
		/// Authenticates the connection with the given credentials, in
		/// addition to those it has authenticated with before.

	void send(Poco::UInt32 type, const std::string& subscriberURI);
		/// Sends the frame, and returns when the server has taken it.

	void sync();
		/// Returns when the server has taken the frames sent before, and
		/// the events it sent before have arrived.

	[[nodiscard]] bool received(long milliseconds);
		/// Waits up to the given time for an event, and returns true if one has arrived.

	[[nodiscard]] bool close(long milliseconds);
		/// Closes the connection, and returns true if it has been closed
		/// within the given time.

private:
	[[nodiscard]] Poco::AutoPtr<TesterProxy> createProxy();
		/// Creates a proxy whose requests go over this connection.

	Poco::RemotingNG::TCP::ConnectionManager _connectionManager;
	std::string _objectURI;
	Poco::AutoPtr<TesterProxy> _pProxy;
	Poco::RemotingNG::TCP::Connection::Ptr _pConnection;
	EventFrameCatcher::Ptr _pCatcher = new EventFrameCatcher;
};


SubscriberConnection::SubscriberConnection(const std::string& objectURI):
	_objectURI(objectURI),
	_pProxy(createProxy()),
	_pConnection(_connectionManager.getConnection(Poco::URI(objectURI)))
{
	_pConnection->pushFrameHandler(_pCatcher);
}


SubscriberConnection::~SubscriberConnection()
{
	_pConnection->popFrameHandler(_pCatcher);
}


void SubscriberConnection::authenticate(const std::string& username, const std::string& password)
{
	Poco::AutoPtr<TesterProxy> pProxy = createProxy();
	setCredentials(*pProxy, username, password);
	poco_assert (pProxy->testInt1(42) == 42);
}


void SubscriberConnection::send(Poco::UInt32 type, const std::string& subscriberURI)
{
	sendEventFrame(_pConnection, type, subscriberURI);
	sync();
}


void SubscriberConnection::sync()
{
	poco_assert (_pProxy->testInt1(42) == 42);
}


bool SubscriberConnection::received(long milliseconds)
{
	return _pCatcher->received(milliseconds);
}


bool SubscriberConnection::close(long milliseconds)
{
	CloseWatcher watcher;
	_pConnection->connectionClosed += Poco::delegate(&watcher, &CloseWatcher::onClosed);
	_pConnection->close();
	const bool closed = watcher.closed(milliseconds);
	_pConnection->connectionClosed -= Poco::delegate(&watcher, &CloseWatcher::onClosed);
	return closed;
}


Poco::AutoPtr<TesterProxy> SubscriberConnection::createProxy()
{
	// A protocol name of its own leaves the factory for "tcp" alone.
	const std::string protocol("tcp.subscriber");
	Poco::RemotingNG::TransportFactoryManager::instance().registerFactory(protocol, new Poco::RemotingNG::TCP::TransportFactory(_connectionManager));
	Poco::AutoPtr<TesterProxy> pProxy = new TesterProxy("TheTester");
	pProxy->remoting__connect(protocol, _objectURI);
	Poco::RemotingNG::TransportFactoryManager::instance().unregisterFactory(protocol);
	return pProxy;
}


namespace
{
	void authenticateUsers(SubscriberConnection& connection, std::size_t count)
		/// Authenticates the connection with the given number of credentials
		/// of different users, which an AnyUserAuthenticator accepts.
	{
		for (std::size_t i = 0; i < count; ++i)
		{
			connection.authenticate("user" + Poco::NumberFormatter::format(i), "pass");
		}
	}
}


class RestrictedTesterEventDispatcher: public TesterEventDispatcher
	/// Sends its events only to an authenticated subscriber or, if a
	/// permission is given, only to a subscriber with that permission.
{
public:
	RestrictedTesterEventDispatcher() = delete;
	RestrictedTesterEventDispatcher(ITester* pInterface, const Poco::RemotingNG::Identifiable::ObjectId& objectId, const std::string& permission);
		/// Creates the EventDispatcher for the TCP Transport.

	~RestrictedTesterEventDispatcher() override = default;
};


RestrictedTesterEventDispatcher::RestrictedTesterEventDispatcher(ITester* pInterface, const Poco::RemotingNG::Identifiable::ObjectId& objectId, const std::string& permission):
	TesterEventDispatcher(pInterface, objectId, "tcp")
{
	if (permission.empty())
		setAuthenticationRequired(true);
	else
		setPermission(permission);
}


bool operator == (const Struct1& s1, const Struct1& s2)
{
	return s1.aString == s2.aString
	    && s1.anInt   == s2.anInt
	    && s1.aDouble == s2.aDouble
	    && s1.anEnum  == s2.anEnum
	    && s1.anEnum2 == s2.anEnum2;
}


bool operator == (const Struct1::Ptr s1, const Struct1::Ptr s2)
{
	return *s1 == *s2;
}


bool operator == (const Struct2& s1, const Struct2& s2)
{
	bool equal = s1.anURI == s2.anURI
	    && s1.aDateTime == s2.aDateTime
	    && s1.aLocalDateTime == s2.aLocalDateTime
	    && s1.aTimestamp == s2.aTimestamp
	    && s1.anUUID == s2.anUUID;

	if (!equal) return false;
	if (s1.aVector.size() != s2.aVector.size()) return false;
	for (std::size_t i = 0; i < s1.aVector.size(); i++)
	{
		if (!(s1.aVector[i] == s2.aVector[i])) return false;
	}
	if (s1.anotherVector.size() != s2.anotherVector.size()) return false;
	for (std::size_t i = 0; i < s1.anotherVector.size(); i++)
	{
		if (!s1.anotherVector[i].isNull() && !s2.anotherVector[i].isNull())
		{
			if (!(*s1.anotherVector[i] == *s2.anotherVector[i])) return false;
		}
	}
	return true;
}


bool operator == (const Struct3& s1, const Struct3& s2)
{
	bool equal = s1.aCharVector == s2.aCharVector
	          && s1.aSet == s2.aSet
	          && s1.aMultiSet == s2.aMultiSet;
	if (!equal) return false;
	if (s1.aComplexVector.size() != s2.aComplexVector.size()) return false;
	for (std::size_t i = 0; i < s1.aComplexVector.size(); i++)
	{
		if (!(s1.aComplexVector[i] == s2.aComplexVector[i])) return false;
	}
	return true;
}


bool operator == (const Struct4& s1, const Struct4& s2)
{
	bool equal = s1.value == s2.value;
	if (!equal) return false;
	if (s1.vec.size() != s2.vec.size()) return false;
	for (std::size_t i = 0; i < s1.vec.size(); i++)
	{
		if (!(s1.vec[i] == s2.vec[i])) return false;
	}
	if (s1.ptr.isNull() != s2.ptr.isNull()) return false;
	if (s1.ptr != nullptr && s2.ptr != nullptr && !(*s1.ptr == *s2.ptr)) return false;
	return true;
}


RemotingTest::RemotingTest(const std::string& name): CppUnit::TestCase(name)
{
}


RemotingTest::~RemotingTest() = default;


void RemotingTest::setUp()
{
	_pListener = new Poco::RemotingNG::TCP::Listener("localhost:2345");
	_listener = Poco::RemotingNG::ORB::instance().registerListener(_pListener);
	Poco::RemotingNG::TCP::TransportFactory::registerFactory();
	_objectURI = TesterServerHelper::registerObject(new Tester, "TheTester", _listener);
}


void RemotingTest::tearDown()
{
	if (!_restrictedURI.empty())
	{
		TesterServerHelper::unregisterObject(_restrictedURI);
		_restrictedURI.clear();
	}
	if (!_guardedURI.empty())
	{
		GuardedTesterServerHelper::unregisterObject(_guardedURI);
		_guardedURI.clear();
	}
	if (!_derivedURI.empty())
	{
		DerivedTesterServerHelper::unregisterObject(_derivedURI);
		_derivedURI.clear();
	}
	TesterServerHelper::unregisterObject(_objectURI);
	Poco::RemotingNG::TCP::TransportFactory::unregisterFactory();
	Poco::RemotingNG::ORB::instance().unregisterListener(_listener);
	if (_pListener != nullptr)
	{
		_pListener->connectionManager().shutdown();
	}
	_pListener = nullptr;
	Poco::ThreadPool::defaultPool().joinAll();
}


void RemotingTest::testRegistration()
{
	assert (_objectURI == "remoting.tcp://localhost:2345/tcp/Tester/TheTester");
}


void RemotingTest::testInt()
{
	ITester::Ptr pTester = createProxy(_objectURI);
	testInt(pTester);
}


void RemotingTest::testEnum1()
{
	ITester::Ptr pTester = createProxy(_objectURI);
	testEnum1(pTester);
}


void RemotingTest::testEnum2()
{
	ITester::Ptr pTester = createProxy(_objectURI);
	testEnum2(pTester);
}


void RemotingTest::testNested()
{
	ITester::Ptr pTester = createProxy(_objectURI);
	testNested(pTester);
}


void RemotingTest::testStruct1()
{
	ITester::Ptr pTester = createProxy(_objectURI);
	testStruct1(pTester);
}


void RemotingTest::testStruct2()
{
	ITester::Ptr pTester = createProxy(_objectURI);
	testStruct2(pTester);
}


void RemotingTest::testStruct3()
{
	ITester::Ptr pTester = createProxy(_objectURI);
	testStruct3(pTester);
}


void RemotingTest::testStruct4()
{
	ITester::Ptr pTester = createProxy(_objectURI);
	testStruct4(pTester);
}


void RemotingTest::testStruct5()
{
	ITester::Ptr pTester = createProxy(_objectURI);
	testStruct4(pTester);
}


void RemotingTest::testClass1()
{
	ITester::Ptr pTester = createProxy(_objectURI);
	testClass1(pTester);
}


void RemotingTest::testPtr()
{
	ITester::Ptr pTester = createProxy(_objectURI);
	testPtr(pTester);
}


void RemotingTest::testStruct1Vec()
{
	ITester::Ptr pTester = createProxy(_objectURI);
	testStruct1Vec(pTester);
}


void RemotingTest::testOneWay()
{
	ITester::Ptr pTester = createProxy(_objectURI);
	pTester->testOneWay("s3cr3t");

	Poco::Thread::sleep(200);

	std::string result = pTester->testOneWayResult();
	assert (result == "s3cr3t");
}


void RemotingTest::testFault()
{
	ITester::Ptr pTester = createProxy(_objectURI);
	try
	{
		pTester->testFault();
		fail("must throw");
	}
	catch (Poco::RemotingNG::RemoteException& exc)
	{
		assertMessageEqual ("Application exception: Something went wrong", exc.message());
	}
}


void RemotingTest::testAuthenticatedGoodCredentials()
{
	ITester::Ptr pTester = createProxy(_objectURI);

	Poco::AutoPtr<TesterProxy> pProxy = pTester.cast<TesterProxy>();
	Poco::RemotingNG::TCP::Transport& trans = static_cast<Poco::RemotingNG::TCP::Transport&>(pProxy->remoting__transport());

	Poco::RemotingNG::Credentials creds;
	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_USERNAME, "user");
	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_PASSWORD, "pass");
	trans.setCredentials(creds);
	trans.setAuthenticator(new Poco::RemotingNG::TCP::PlainClientAuthenticator);

	_pListener->setAuthenticator(new MockAuthenticator);

	pTester->testAuthenticated();
}


void RemotingTest::testAuthenticatedBadCredentials()
{
	ITester::Ptr pTester = createProxy(_objectURI);

	Poco::AutoPtr<TesterProxy> pProxy = pTester.cast<TesterProxy>();
	Poco::RemotingNG::TCP::Transport& trans = static_cast<Poco::RemotingNG::TCP::Transport&>(pProxy->remoting__transport());

	Poco::RemotingNG::Credentials creds;
	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_USERNAME, "user");
	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_PASSWORD, "bad");
	trans.setCredentials(creds);
	trans.setAuthenticator(new Poco::RemotingNG::TCP::PlainClientAuthenticator);

	_pListener->setAuthenticator(new MockAuthenticator);

	try
	{
		pTester->testAuthenticated();
		fail("bad credentials - must throw");
	}
	catch (Poco::RemotingNG::AuthenticationFailedException& exc)
	{
		assertMessageEqual ("The server refused the provided credentials", exc.message());
	}
}


void RemotingTest::testAuthenticatedNoCredentials()
{
	ITester::Ptr pTester = createProxy(_objectURI);

	_pListener->setAuthenticator(new MockAuthenticator);

	try
	{
		pTester->testAuthenticated();
		fail("no credentials - must throw");
	}
	catch (Poco::RemotingNG::RemoteException& exc)
	{
		assertMessageEqual ("Authentication failed", exc.message());
	}
}


void RemotingTest::testAuthenticationReplyState()
{
	using State = Poco::RemotingNG::AuthenticateResult::State;
	static_assert(std::same_as<std::underlying_type_t<State>, Poco::UInt8>);
	static_assert(!std::convertible_to<State, int>);

	Poco::RemotingNG::Credentials creds;
	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_USERNAME, "user");
	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_PASSWORD, "pass");
	Poco::RemotingNG::Credentials badCreds(creds);
	badCreds.setAttribute(Poco::RemotingNG::Credentials::ATTR_PASSWORD, "bad");
	_pListener->setAuthenticator(new MockAuthenticator);
	assertEqual (0x01, authenticationReplyState(_objectURI, "", creds));
	assertEqual (0x80, authenticationReplyState(_objectURI, "", badCreds));

	Poco::RemotingNG::TCP::SCRAMClientAuthenticator clientAuth;
	const std::string mechanism = clientAuth.startAuthentication(creds);
	_pListener->setAuthenticator(new MockSCRAMAuthenticator);
	assertEqual (0x02, authenticationReplyState(_objectURI, mechanism, creds));
}


void RemotingTest::testAuthenticatedUpdatedCredentials()
{
	ITester::Ptr pTester = createProxy(_objectURI);

	Poco::AutoPtr<TesterProxy> pProxy = pTester.cast<TesterProxy>();
	Poco::RemotingNG::TCP::Transport& trans = static_cast<Poco::RemotingNG::TCP::Transport&>(pProxy->remoting__transport());

	Poco::RemotingNG::Credentials creds;
	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_USERNAME, "user");
	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_PASSWORD, "pass");
	trans.setCredentials(creds);
	trans.setAuthenticator(new Poco::RemotingNG::TCP::PlainClientAuthenticator);

	MockAuthenticator::Ptr pAuth = new MockAuthenticator;
	_pListener->setAuthenticator(pAuth);

	pTester->testAuthenticated();

	assert (pAuth->lastUsername() == "user");

	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_USERNAME, "admin");
	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_PASSWORD, "s3cr3t");
	trans.setCredentials(creds);

	pTester->testAuthenticated();

	assert (pAuth->lastUsername() == "admin");

	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_USERNAME, "h@ck3r");
	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_PASSWORD, "dummy");
	trans.setCredentials(creds);

	try
	{
		pTester->testAuthenticated();
		fail("bad credentials - must throw");
	}
	catch (Poco::RemotingNG::AuthenticationFailedException& exc)
	{
		assertMessageEqual ("The server refused the provided credentials", exc.message());
	}
}


void RemotingTest::testAuthenticatedGoodSCRAMCredentials()
{
	ITester::Ptr pTester = createProxy(_objectURI);

	Poco::AutoPtr<TesterProxy> pProxy = pTester.cast<TesterProxy>();
	Poco::RemotingNG::TCP::Transport& trans = static_cast<Poco::RemotingNG::TCP::Transport&>(pProxy->remoting__transport());

	Poco::RemotingNG::Credentials creds;
	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_USERNAME, "user");
	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_PASSWORD, "pass");
	trans.setCredentials(creds);
	trans.setAuthenticator(new Poco::RemotingNG::TCP::SCRAMClientAuthenticator);

	_pListener->setAuthenticator(new MockSCRAMAuthenticator);

	pTester->testAuthenticated();
}


void RemotingTest::testAuthenticatedBadSCRAMCredentials()
{
	ITester::Ptr pTester = createProxy(_objectURI);

	Poco::AutoPtr<TesterProxy> pProxy = pTester.cast<TesterProxy>();
	Poco::RemotingNG::TCP::Transport& trans = static_cast<Poco::RemotingNG::TCP::Transport&>(pProxy->remoting__transport());

	Poco::RemotingNG::Credentials creds;
	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_USERNAME, "user");
	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_PASSWORD, "bad");
	trans.setCredentials(creds);
	trans.setAuthenticator(new Poco::RemotingNG::TCP::SCRAMClientAuthenticator);

	_pListener->setAuthenticator(new MockSCRAMAuthenticator);

	try
	{
		pTester->testAuthenticated();
		fail("bad credentials - must throw");
	}
	catch (Poco::RemotingNG::AuthenticationFailedException& exc)
	{
		assertMessageEqual ("The server refused the provided credentials", exc.message());
	}
}


void RemotingTest::testAuthenticatedNoSCRAMCredentials()
{
	ITester::Ptr pTester = createProxy(_objectURI);

	_pListener->setAuthenticator(new MockSCRAMAuthenticator);

	try
	{
		pTester->testAuthenticated();
		fail("no credentials - must throw");
	}
	catch (Poco::RemotingNG::RemoteException& exc)
	{
		assertMessageEqual ("Authentication failed", exc.message());
	}
}


void RemotingTest::testAuthenticatedUpdatedSCRAMCredentials()
{
	ITester::Ptr pTester = createProxy(_objectURI);

	Poco::AutoPtr<TesterProxy> pProxy = pTester.cast<TesterProxy>();
	Poco::RemotingNG::TCP::Transport& trans = static_cast<Poco::RemotingNG::TCP::Transport&>(pProxy->remoting__transport());

	Poco::RemotingNG::Credentials creds;
	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_USERNAME, "user");
	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_PASSWORD, "pass");
	trans.setCredentials(creds);
	trans.setAuthenticator(new Poco::RemotingNG::TCP::SCRAMClientAuthenticator);

	MockSCRAMAuthenticator::Ptr pAuth = new MockSCRAMAuthenticator;
	_pListener->setAuthenticator(pAuth);

	pTester->testAuthenticated();

	assert (pAuth->lastUsername() == "user");

	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_USERNAME, "admin");
	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_PASSWORD, "s3cr3t");
	trans.setCredentials(creds);

	pTester->testAuthenticated();

	assert (pAuth->lastUsername() == "admin");

	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_USERNAME, "h@ck3r");
	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_PASSWORD, "dummy");
	trans.setCredentials(creds);

	try
	{
		pTester->testAuthenticated();
		fail("bad credentials - must throw");
	}
	catch (Poco::RemotingNG::AuthenticationFailedException& exc)
	{
		assertMessageEqual ("The server refused the provided credentials", exc.message());
	}
}


void RemotingTest::testAuthenticatedMultipleSCRAMCredentials()
{
	ITester::Ptr pTester1 = createProxy(_objectURI);

	Poco::AutoPtr<TesterProxy> pProxy1 = pTester1.cast<TesterProxy>();
	Poco::RemotingNG::TCP::Transport& trans1 = static_cast<Poco::RemotingNG::TCP::Transport&>(pProxy1->remoting__transport());

	Poco::RemotingNG::Credentials creds1;
	creds1.setAttribute(Poco::RemotingNG::Credentials::ATTR_USERNAME, "user");
	creds1.setAttribute(Poco::RemotingNG::Credentials::ATTR_PASSWORD, "pass");
	trans1.setCredentials(creds1);
	trans1.setAuthenticator(new Poco::RemotingNG::TCP::SCRAMClientAuthenticator);

	ITester::Ptr pTester2 = createProxy(_objectURI);

	Poco::AutoPtr<TesterProxy> pProxy2 = pTester2.cast<TesterProxy>();
	Poco::RemotingNG::TCP::Transport& trans2 = static_cast<Poco::RemotingNG::TCP::Transport&>(pProxy2->remoting__transport());

	Poco::RemotingNG::Credentials creds2;
	creds2.setAttribute(Poco::RemotingNG::Credentials::ATTR_USERNAME, "admin");
	creds2.setAttribute(Poco::RemotingNG::Credentials::ATTR_PASSWORD, "s3cr3t");
	trans2.setCredentials(creds2);
	trans2.setAuthenticator(new Poco::RemotingNG::TCP::SCRAMClientAuthenticator);

	ITester::Ptr pTester3 = createProxy(_objectURI);

	Poco::AutoPtr<TesterProxy> pProxy3 = pTester3.cast<TesterProxy>();
	Poco::RemotingNG::TCP::Transport& trans3 = static_cast<Poco::RemotingNG::TCP::Transport&>(pProxy3->remoting__transport());

	Poco::RemotingNG::Credentials creds3;
	creds3.setAttribute(Poco::RemotingNG::Credentials::ATTR_USERNAME, "h@ck3r");
	creds3.setAttribute(Poco::RemotingNG::Credentials::ATTR_PASSWORD, "dummy");
	trans3.setCredentials(creds3);
	trans3.setAuthenticator(new Poco::RemotingNG::TCP::SCRAMClientAuthenticator);

	MockSCRAMAuthenticator::Ptr pAuth = new MockSCRAMAuthenticator;
	_pListener->setAuthenticator(pAuth);

	pTester1->testAuthenticated();

	assert (pAuth->lastUsername() == "user");

	pTester2->testAuthenticated();

	assert (pAuth->lastUsername() == "admin");

	try
	{
		pTester3->testAuthenticated();
		fail("bad credentials - must throw");
	}
	catch (Poco::RemotingNG::AuthenticationFailedException& exc)
	{
		assertMessageEqual ("The server refused the provided credentials", exc.message());
	}

	pTester1->testAuthenticated();
	pTester2->testAuthenticated();
}


void RemotingTest::testSCRAMConversationOtherConnection()
{
	MockSCRAMAuthenticator::Ptr pAuth = new MockSCRAMAuthenticator;
	Poco::RemotingNG::TCP::SCRAMClientAuthenticator clientAuth;

	Poco::RemotingNG::Credentials creds;
	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_USERNAME, "admin");
	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_PASSWORD, "s3cr3t");
	std::string mechanism = clientAuth.startAuthentication(creds);
	assert (mechanism == Poco::RemotingNG::TCP::SCRAMClientAuthenticator::SCRAM_SHA1);
	assertFalse (clientAuth.isComplete());

	Poco::RemotingNG::AuthenticateResult result;
	{
		Poco::RemotingNG::ScopedContext scopedContext;
		scopedContext.context()->setValue("id", static_cast<Poco::UInt32>(1));
		result = pAuth->authenticate(creds, 0);
	}
	assert (result.cont());
	const Poco::UInt32 conversationID = result.conversationID();

	Poco::RemotingNG::Credentials clientCreds;
	assert (clientAuth.continueAuthentication(result.credentials(), clientCreds));
	assertFalse (clientAuth.isComplete());

	// A wrong proof sent on another connection does not end the conversation.
	Poco::RemotingNG::Credentials wrongCreds(clientCreds);
	wrongCreds.setAttribute(Poco::RemotingNG::Credentials::ATTR_PASSWORD, "wrong proof");
	{
		Poco::RemotingNG::ScopedContext scopedContext;
		scopedContext.context()->setValue("id", static_cast<Poco::UInt32>(2));
		result = pAuth->authenticate(wrongCreds, conversationID);
	}
	assert (result.failed());

	{
		Poco::RemotingNG::ScopedContext scopedContext;
		scopedContext.context()->setValue("id", static_cast<Poco::UInt32>(1));
		result = pAuth->authenticate(clientCreds, conversationID);
	}
	assert (result.cont());
	clientCreds.clearAttributes();
	assertTrue (clientAuth.continueAuthentication(result.credentials(), clientCreds));
	assertTrue (clientAuth.isComplete());
	mechanism = clientAuth.startAuthentication(creds);
	assertFalse (clientAuth.isComplete());

	// A conversation can only be completed on the connection that started it.
	{
		Poco::RemotingNG::ScopedContext scopedContext;
		scopedContext.context()->setValue("id", static_cast<Poco::UInt32>(2));
		result = pAuth->authenticate(Poco::RemotingNG::Credentials(), conversationID);
	}
	assert (result.failed());

	{
		Poco::RemotingNG::ScopedContext scopedContext;
		scopedContext.context()->setValue("id", static_cast<Poco::UInt32>(1));
		result = pAuth->authenticate(Poco::RemotingNG::Credentials(), conversationID);
	}
	assert (result.done());
	assert (result.credentials().getAttribute(Poco::RemotingNG::Credentials::ATTR_USERNAME) == "admin");
}


void RemotingTest::testSCRAMClientRefusesLowIterationCount()
{
	ITester::Ptr pTester = createProxy(_objectURI);

	Poco::AutoPtr<TesterProxy> pProxy = pTester.cast<TesterProxy>();
	Poco::RemotingNG::TCP::Transport& trans = static_cast<Poco::RemotingNG::TCP::Transport&>(pProxy->remoting__transport());

	Poco::RemotingNG::Credentials creds;
	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_USERNAME, "user");
	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_PASSWORD, "pass");
	trans.setCredentials(creds);
	trans.setAuthenticator(new Poco::RemotingNG::TCP::SCRAMClientAuthenticator);

	_pListener->setAuthenticator(new LowIterationSCRAMAuthenticator);

	try
	{
		pTester->testAuthenticated();
		fail("too few iterations - must throw");
	}
	catch (Poco::RemotingNG::AuthenticationFailedException& exc)
	{
		assertMessageEqual ("The server announced 4095 PBKDF2 iterations, fewer than the minimum of 4096", exc.message());
	}

	// The refusal leaves no state behind: the same Transport authenticates once the
	// server announces enough iterations.
	_pListener->setAuthenticator(new MockSCRAMAuthenticator);

	pTester->testAuthenticated();
}


void RemotingTest::testSCRAMClientLowerMinimumIterationCount()
{
	ITester::Ptr pTester = createProxy(_objectURI);

	Poco::AutoPtr<TesterProxy> pProxy = pTester.cast<TesterProxy>();
	Poco::RemotingNG::TCP::Transport& trans = static_cast<Poco::RemotingNG::TCP::Transport&>(pProxy->remoting__transport());

	Poco::RemotingNG::Credentials creds;
	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_USERNAME, "user");
	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_PASSWORD, "pass");
	trans.setCredentials(creds);
	trans.setAuthenticator(new Poco::RemotingNG::TCP::SCRAMClientAuthenticator(
		Poco::RemotingNG::TCP::SCRAMClientAuthenticator::MIN_ITERATIONS - 1));

	_pListener->setAuthenticator(new LowIterationSCRAMAuthenticator);

	pTester->testAuthenticated();
}


void RemotingTest::testSCRAMClientAuthenticatesAgainAfterBadCredentials()
{
	ITester::Ptr pTester = createProxy(_objectURI);

	Poco::AutoPtr<TesterProxy> pProxy = pTester.cast<TesterProxy>();
	Poco::RemotingNG::TCP::Transport& trans = static_cast<Poco::RemotingNG::TCP::Transport&>(pProxy->remoting__transport());

	Poco::RemotingNG::Credentials creds;
	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_USERNAME, "user");
	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_PASSWORD, "bad");
	trans.setCredentials(creds);
	trans.setAuthenticator(new Poco::RemotingNG::TCP::SCRAMClientAuthenticator);

	_pListener->setAuthenticator(new MockSCRAMAuthenticator);

	try
	{
		pTester->testAuthenticated();
		fail("bad credentials - must throw");
	}
	catch (Poco::RemotingNG::AuthenticationFailedException& exc)
	{
		assertMessageEqual ("The server refused the provided credentials", exc.message());
	}

	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_PASSWORD, "pass");
	trans.setCredentials(creds);

	pTester->testAuthenticated();
}


void RemotingTest::testPermission()
{
	ITester::Ptr pTester = createProxy(_objectURI);

	Poco::AutoPtr<TesterProxy> pProxy = pTester.cast<TesterProxy>();
	Poco::RemotingNG::TCP::Transport& trans = static_cast<Poco::RemotingNG::TCP::Transport&>(pProxy->remoting__transport());

	Poco::RemotingNG::Credentials creds;
	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_USERNAME, "admin");
	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_PASSWORD, "s3cr3t");
	trans.setCredentials(creds);
	trans.setAuthenticator(new Poco::RemotingNG::TCP::PlainClientAuthenticator);

	_pListener->setAuthenticator(new MockAuthenticator);
	_pListener->setAuthorizer(new MockAuthorizer);

	pTester->testPermission();
}


void RemotingTest::testNoPermission()
{
	ITester::Ptr pTester = createProxy(_objectURI);

	Poco::AutoPtr<TesterProxy> pProxy = pTester.cast<TesterProxy>();
	Poco::RemotingNG::TCP::Transport& trans = static_cast<Poco::RemotingNG::TCP::Transport&>(pProxy->remoting__transport());

	Poco::RemotingNG::Credentials creds;
	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_USERNAME, "user");
	creds.setAttribute(Poco::RemotingNG::Credentials::ATTR_PASSWORD, "pass");
	trans.setCredentials(creds);
	trans.setAuthenticator(new Poco::RemotingNG::TCP::PlainClientAuthenticator);

	_pListener->setAuthenticator(new MockAuthenticator);
	_pListener->setAuthorizer(new MockAuthorizer);

	try
	{
		pTester->testPermission();
		fail("no permission - must throw");
	}
	catch (Poco::RemotingNG::RemoteException& exc)
	{
		assertMessageEqual ("No permission: perm1", exc.message());
	}
}


void RemotingTest::testTimeout()
{
	ITester::Ptr pTester = createProxy(_objectURI);

	Poco::AutoPtr<TesterProxy> pProxy = pTester.cast<TesterProxy>();
	Poco::RemotingNG::TCP::Transport& trans = static_cast<Poco::RemotingNG::TCP::Transport&>(pProxy->remoting__transport());

	trans.setTimeout(Poco::Timespan(1, 0));

	try
	{
		pTester->testTimeout();
		fail("timeout - must throw");
	}
	catch (Poco::TimeoutException&)
	{
	}
}


void RemotingTest::testEvent()
{
	checkEvent(_objectURI);
}


void RemotingTest::testOneWayEvent()
{
	Poco::RemotingNG::TCP::Listener::Ptr pEventListener = new Poco::RemotingNG::TCP::Listener;
	TesterServerHelper::enableEvents(_objectURI, "tcp");

	ITester::Ptr pTester = createProxy(_objectURI);

	Poco::AutoPtr<TesterProxy> pProxy = pTester.cast<TesterProxy>();
	pProxy->remoting__enableEvents(pEventListener);

	pTester->testOneWayEvent += Poco::delegate(this, &RemotingTest::onEvent);
	_eventArg.clear();
	pTester->fireTestOneWayEvent("s3cr3t");
	_eventReceived.wait(2000);
	assert (_eventArg == "s3cr3t");

	pTester->testOneWayEvent -= Poco::delegate(this, &RemotingTest::onEvent);
	pProxy->remoting__enableEvents(pEventListener, false);
	pTester = nullptr;
	pProxy = nullptr;
	Poco::Thread::sleep(1000); // wait for unsubscribe message
}


void RemotingTest::testVoidEvent()
{
	Poco::RemotingNG::TCP::Listener::Ptr pEventListener = new Poco::RemotingNG::TCP::Listener;
	TesterServerHelper::enableEvents(_objectURI, "tcp");

	ITester::Ptr pTester = createProxy(_objectURI);

	Poco::AutoPtr<TesterProxy> pProxy = pTester.cast<TesterProxy>();
	pProxy->remoting__enableEvents(pEventListener);

	pTester->testVoidEvent += Poco::delegate(this, &RemotingTest::onVoidEvent);
	_eventArg.clear();
	pTester->fireTestVoidEvent();
	_eventReceived.wait(2000);
	assert (_eventArg == "FIRED");

	pTester->testVoidEvent -= Poco::delegate(this, &RemotingTest::onVoidEvent);
	pProxy->remoting__enableEvents(pEventListener, false);
	pTester = nullptr;
	pProxy = nullptr;
	Poco::Thread::sleep(1000); // wait for unsubscribe message
}


void RemotingTest::testEventPercentEncodedObjectPath()
{
	// "%54" is the percent-encoded 'T' of "TheTester".
	checkEvent(Poco::replace(_objectURI, "TheTester", "%54heTester"));
}


void RemotingTest::checkEvent(const std::string& proxyURI)
{
	constexpr long EVENT_TIMEOUT = 2000;
	constexpr long UNSUBSCRIBE_WAIT = 1000;

	Poco::RemotingNG::TCP::Listener::Ptr pEventListener = new Poco::RemotingNG::TCP::Listener;
	TesterServerHelper::enableEvents(_objectURI, "tcp");

	ITester::Ptr pTester = createProxy(proxyURI);

	Poco::AutoPtr<TesterProxy> pProxy = pTester.cast<TesterProxy>();
	pProxy->remoting__enableEvents(pEventListener);

	pTester->testEvent += Poco::delegate(this, &RemotingTest::onEvent);
	_eventArg.clear();
	pTester->fireTestEvent("s3cr3t");
	_eventReceived.wait(EVENT_TIMEOUT);
	assert (_eventArg == "s3cr3t");

	pTester->testEvent -= Poco::delegate(this, &RemotingTest::onEvent);
	pProxy->remoting__enableEvents(pEventListener, false);
	pTester = nullptr;
	pProxy = nullptr;
	Poco::Thread::sleep(UNSUBSCRIBE_WAIT);
}


void RemotingTest::onEvent(const void* /*pSender*/, std::string& arg)
{
	_eventArg = arg;
	_eventReceived.set();
}


void RemotingTest::onEventHeld(const void* /*pSender*/, std::string& arg)
{
	_eventArg = arg;
	_eventReceived.set();
	_proceed.tryWait(20000);
}


void RemotingTest::testEventUnsubscribeBeforeReply()
{
	// The unsubscribe of a subscriber reaches the server before its reply
	// to a two-way event. The server takes both and goes on serving the
	// connection: the reply is not kept waiting behind the unsubscribe
	// until the event times out.
	Poco::RemotingNG::TCP::Listener::Ptr pEventListener = new Poco::RemotingNG::TCP::Listener;
	TesterServerHelper::enableEvents(_objectURI, "tcp");

	ITester::Ptr pTester = createProxy(_objectURI);

	Poco::AutoPtr<TesterProxy> pProxy = pTester.cast<TesterProxy>();
	pProxy->remoting__enableEvents(pEventListener);

	pTester->testEvent += Poco::delegate(this, &RemotingTest::onEventHeld);
	_eventArg.clear();
	pTester->fireTestEvent("s3cr3t");
	const bool received = _eventReceived.tryWait(10000);
	pProxy->remoting__enableEvents(pEventListener, false);
	_proceed.set();

	Poco::Stopwatch stopwatch;
	stopwatch.start();
	int i = 0;
	try
	{
		i = pTester->testInt1(42);
	}
	catch (Poco::Exception&)
	{
	}
	const int seconds = static_cast<int>(stopwatch.elapsedSeconds());

	pTester->testEvent -= Poco::delegate(this, &RemotingTest::onEventHeld);
	pTester = nullptr;
	pProxy = nullptr;

	assert (received);
	assert (_eventArg == "s3cr3t");
	assert (i == 42);
	assert (seconds < 10);
}


void RemotingTest::testEventUnsubscribeOrder()
{
	// A request that follows an unsubscribe on the same connection is served
	// after it, also when the unsubscribe has to wait for a two-way event
	// to be answered.
	Poco::RemotingNG::TCP::Listener::Ptr pEventListener = new Poco::RemotingNG::TCP::Listener;
	TesterServerHelper::enableEvents(_objectURI, "tcp");

	ITester::Ptr pTester = createProxy(_objectURI);

	Poco::AutoPtr<TesterProxy> pProxy = pTester.cast<TesterProxy>();
	pProxy->remoting__enableEvents(pEventListener);

	pTester->testEvent += Poco::delegate(this, &RemotingTest::onEventHeld);
	_eventArg.clear();
	pTester->fireTestEvent("s3cr3t");
	const bool received = _eventReceived.tryWait(10000);
	pProxy->remoting__enableEvents(pEventListener, false);

	// The event is not answered yet, so the unsubscribe is not made yet,
	// and neither is the request served.
	std::atomic<int> answer(0);
	Poco::Event answered;
	std::thread caller([&pTester, &answer, &answered]()
	{
		try
		{
			answer = pTester->testInt1(42);
		}
		catch (...)
		{
			answer = -1;
		}
		answered.set();
	});
	const bool overtook = answered.tryWait(500);
	_proceed.set();
	const bool served = overtook || answered.tryWait(20000);
	caller.join();

	pTester->testEvent -= Poco::delegate(this, &RemotingTest::onEventHeld);
	pTester = nullptr;
	pProxy = nullptr;

	assert (received);
	assert (!overtook);
	assert (served);
	assert (answer == 42);
}


void RemotingTest::testEventUnsubscribeNoThread()
{
	// As testEventUnsubscribeOrder(), with a thread pool that has no thread
	// left when the unsubscribe arrives. The thread of the connection does
	// not wait for the event in the place of the thread it did not get:
	// the unsubscribe is made when there is a thread again.
	Poco::RemotingNG::TCP::Listener::Ptr pEventListener = new Poco::RemotingNG::TCP::Listener;
	TesterServerHelper::enableEvents(_objectURI, "tcp");

	ITester::Ptr pTester = createProxy(_objectURI);

	Poco::AutoPtr<TesterProxy> pProxy = pTester.cast<TesterProxy>();
	pProxy->remoting__enableEvents(pEventListener);

	pTester->testEvent += Poco::delegate(this, &RemotingTest::onEventHeld);
	_eventArg.clear();
	pTester->fireTestEvent("s3cr3t");
	const bool received = _eventReceived.tryWait(10000);
	const int taken = threadKeeper.takeAll(Poco::ThreadPool::defaultPool());
	pProxy->remoting__enableEvents(pEventListener, false);

	std::atomic<int> answer(0);
	Poco::Event answered;
	std::thread caller([&pTester, &answer, &answered]()
	{
		try
		{
			answer = pTester->testInt1(42);
		}
		catch (...)
		{
			answer = -1;
		}
		answered.set();
	});
	const bool overtook = answered.tryWait(500);
	_proceed.set();
	const bool served = overtook || answered.tryWait(20000);
	threadKeeper.letGo();
	caller.join();

	pTester->testEvent -= Poco::delegate(this, &RemotingTest::onEventHeld);
	pTester = nullptr;
	pProxy = nullptr;

	assert (received);
	assert (taken > 0);
	assert (!overtook);
	assert (served);
	assert (answer == 42);
}


void RemotingTest::testEventSubscriptionOtherEndpoint()
{
	// The server sends a TCP client its events over the connection it
	// subscribed on. It connects to no other address, whatever the
	// subscriber URI names.
	TesterServerHelper::enableEvents(_objectURI, "tcp");
	Poco::Net::ServerSocket otherEndpoint(Poco::Net::SocketAddress("127.0.0.1", 0));

	ITester::Ptr pTester = createProxy(_objectURI);
	Poco::RemotingNG::TCP::Connection::Ptr pConnection = Poco::RemotingNG::TCP::ConnectionManager::defaultManager().getConnection(Poco::URI(_objectURI));
	EventFrameCatcher::Ptr pCatcher = new EventFrameCatcher;
	pConnection->pushFrameHandler(pCatcher);

	Poco::URI subscriberURI(_objectURI);
	subscriberURI.setAuthority(otherEndpoint.address().toString());
	subscriberURI.setFragment("1");
	const std::string uri = subscriberURI.toString();
	sendEventFrame(pConnection, Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, uri);

	// Frames of a connection are taken in order: the subscription is there
	// when the reply comes.
	assert (pTester->testInt1(42) == 42);
	pTester->fireTestOneWayEvent("s3cr3t");

	const bool received = pCatcher->received(5000);
	const bool connected = otherEndpoint.poll(Poco::Timespan(0), Poco::Net::Socket::SELECT_READ);
	pConnection->popFrameHandler(pCatcher);

	assert (!connected);
	assert (received);
}


void RemotingTest::testEventSubscriptionRenewedOnNewConnection()
{
	// A client that renews its subscription after a reconnect gets
	// its events over the new connection.
	constexpr long RETRY_INTERVAL = 200;
	constexpr auto RENEWAL_TIMEOUT = std::chrono::seconds(10);

	TesterServerHelper::enableEvents(_objectURI, "tcp");
	Poco::Net::ServerSocket otherEndpoint(Poco::Net::SocketAddress("127.0.0.1", 0));

	ITester::Ptr pTester = createProxy(_objectURI);
	Poco::URI subscriberURI(_objectURI);
	subscriberURI.setAuthority(otherEndpoint.address().toString());
	subscriberURI.setFragment("1");
	const std::string uri = subscriberURI.toString();

	Poco::RemotingNG::TCP::Connection::Ptr pConnection = Poco::RemotingNG::TCP::ConnectionManager::defaultManager().getConnection(Poco::URI(_objectURI));
	sendEventFrame(pConnection, Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, uri);
	assert (pTester->testInt1(42) == 42);
	pConnection->close();

	Poco::RemotingNG::TCP::Connection::Ptr pNewConnection = Poco::RemotingNG::TCP::ConnectionManager::defaultManager().getConnection(Poco::URI(_objectURI));
	assert (pNewConnection != pConnection);
	EventFrameCatcher::Ptr pCatcher = new EventFrameCatcher;
	pNewConnection->pushFrameHandler(pCatcher);
	// The subscription stays with the old connection until the server has
	// seen that connection closed, which close() does not wait for.
	bool received = false;
	const auto deadline = std::chrono::steady_clock::now() + RENEWAL_TIMEOUT;
	while (!received && std::chrono::steady_clock::now() < deadline)
	{
		sendEventFrame(pNewConnection, Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, uri);
		assert (pTester->testInt1(42) == 42);
		pTester->fireTestOneWayEvent("s3cr3t");
		received = pCatcher->received(RETRY_INTERVAL);
	}
	pNewConnection->popFrameHandler(pCatcher);
	sendEventFrame(pNewConnection, Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVUN, uri);
	assert (pTester->testInt1(42) == 42);

	assert (received);
}


void RemotingTest::testEventListenersSharingConnection()
{
	// Two Listeners with the same ConnectionManager subscribe over the
	// same connection, and each gets the events of its subscriber.
	Poco::RemotingNG::TCP::Listener::Ptr pEventListener1 = new Poco::RemotingNG::TCP::Listener;
	Poco::RemotingNG::TCP::Listener::Ptr pEventListener2 = new Poco::RemotingNG::TCP::Listener;
	TesterServerHelper::enableEvents(_objectURI, "tcp");

	ITester::Ptr pTester1 = createProxy(_objectURI);
	ITester::Ptr pTester2 = createProxy(_objectURI);
	Poco::AutoPtr<TesterProxy> pProxy1 = pTester1.cast<TesterProxy>();
	Poco::AutoPtr<TesterProxy> pProxy2 = pTester2.cast<TesterProxy>();
	pProxy1->remoting__enableEvents(pEventListener1);
	pProxy2->remoting__enableEvents(pEventListener2);

	EventCounter counter1;
	EventCounter counter2;
	pTester1->testOneWayEvent += Poco::delegate(&counter1, &EventCounter::onEvent);
	pTester2->testOneWayEvent += Poco::delegate(&counter2, &EventCounter::onEvent);
	pTester1->fireTestOneWayEvent("s3cr3t");

	const bool received1 = counter1.received(5000);
	const bool received2 = counter2.received(5000);

	pTester1->testOneWayEvent -= Poco::delegate(&counter1, &EventCounter::onEvent);
	pTester2->testOneWayEvent -= Poco::delegate(&counter2, &EventCounter::onEvent);
	pProxy1->remoting__enableEvents(pEventListener1, false);
	pProxy2->remoting__enableEvents(pEventListener2, false);
	assert (pTester1->testInt1(42) == 42);

	assert (received1);
	assert (received2);
}


void RemotingTest::testEventToServerListener()
{
	// An event that comes in over a connection the server Listener
	// accepted does not reach the subscribers of the client's Listener,
	// although both Listeners have the same ConnectionManager.
	Poco::RemotingNG::TCP::Listener::Ptr pEventListener = new Poco::RemotingNG::TCP::Listener;
	TesterServerHelper::enableEvents(_objectURI, "tcp");

	ITester::Ptr pTester = createProxy(_objectURI);
	Poco::AutoPtr<TesterProxy> pProxy = pTester.cast<TesterProxy>();
	const std::string subscriberURI = pProxy->remoting__enableEvents(pEventListener);
	EventCounter counter;
	pTester->testEvent += Poco::delegate(&counter, &EventCounter::onEvent);

	// A second subscription sends the event for the client's subscriber
	// to the server Listener. It sorts after the first one, so the event
	// is delivered to the client's subscriber first.
	Poco::URI probeEndpoint(subscriberURI);
	probeEndpoint.setAuthority(_pListener->endPoint());
	Poco::RemotingNG::EventDispatcher::Ptr pEventDispatcher = Poco::RemotingNG::ORB::instance().findEventDispatcher(_objectURI, "tcp");
	pEventDispatcher->subscribe("~probe", probeEndpoint.toString());
	pTester->fireTestEvent("s3cr3t");
	const bool received = counter.received(5000);
	// The EventDispatcher is busy until the event has been delivered
	// to both subscriptions.
	pEventDispatcher->unsubscribe("~probe");

	pTester->testEvent -= Poco::delegate(&counter, &EventCounter::onEvent);
	pProxy->remoting__enableEvents(pEventListener, false);
	assert (pTester->testInt1(42) == 42);

	assert (received);
	assertEqual (1, counter.count());
}


void RemotingTest::testEventSubscriberURIAtFrameLimit()
{
	// A subscriber URI as long as the payload of a frame is subscribed and
	// gets events, one byte more is refused. The subscriber URI is
	// remoting.tcp://<local address>/tcp/Tester/<object id>#<subscriber id>,
	// and the subscriber id is a random UUID of fixed length, so the length
	// of everything but the object id is taken from a subscription made first.
	constexpr long EVENT_TIMEOUT = 5000;
	constexpr std::size_t PAYLOAD_LIMIT = Poco::RemotingNG::TCP::Frame::FRAME_MAX_PAYLOAD_SIZE;

	const std::string shortId("TheShortTester");
	TesterRegistration shortTester(shortId, _listener);
	TesterServerHelper::enableEvents(shortTester.uri(), "tcp");
	Poco::AutoPtr<TesterProxy> pShortProxy = new TesterProxy(shortId);
	pShortProxy->remoting__connect("tcp", shortTester.uri());
	Poco::RemotingNG::TCP::Listener::Ptr pEventListener = new Poco::RemotingNG::TCP::Listener;
	const std::string shortURI = pShortProxy->remoting__enableEvents(pEventListener);
	pShortProxy->remoting__enableEvents(pEventListener, false);
	assertTrue (shortURI.find(shortId) != std::string::npos);
	const std::size_t otherLength = shortURI.size() - shortId.size();
	const auto objectIdFor = [otherLength](std::size_t subscriberURILength)
	{
		return std::string(subscriberURILength - otherLength, 'x');
	};

	const std::string limitId = objectIdFor(PAYLOAD_LIMIT);
	TesterRegistration limitTester(limitId, _listener);
	TesterServerHelper::enableEvents(limitTester.uri(), "tcp");
	EventCounter counter;
	Poco::AutoPtr<TesterProxy> pLimitProxy = new TesterProxy(limitId);
	pLimitProxy->remoting__connect("tcp", limitTester.uri());
	pLimitProxy->testEvent += Poco::delegate(&counter, &EventCounter::onEvent);
	const std::string limitURI = pLimitProxy->remoting__enableEvents(pEventListener);
	pLimitProxy->fireTestEvent("s3cr3t");
	const bool received = counter.received(EVENT_TIMEOUT);
	pLimitProxy->remoting__enableEvents(pEventListener, false);
	pLimitProxy->testEvent -= Poco::delegate(&counter, &EventCounter::onEvent);
	assertEqual (PAYLOAD_LIMIT, limitURI.size());
	assertTrue (received);

	const std::string longerId = objectIdFor(PAYLOAD_LIMIT + 1);
	TesterRegistration longerTester(longerId, _listener);
	Poco::AutoPtr<TesterProxy> pLongerProxy = new TesterProxy(longerId);
	pLongerProxy->remoting__connect("tcp", longerTester.uri());
	try
	{
		pLongerProxy->remoting__enableEvents(pEventListener);
		fail("a subscriber URI one byte longer than the payload of a frame must be refused");
	}
	catch (Poco::RemotingNG::TransportException& exc)
	{
		assertMessageEqual (Poco::format("Event subscriber URI of %z bytes exceeds the frame payload limit of %z bytes", PAYLOAD_LIMIT + 1, PAYLOAD_LIMIT), exc.message());
	}
}


void RemotingTest::testEventSubscriberURITooLong()
{
	// An event subscriber URI that does not fit in a frame is refused, and
	// requests to an object with such a long id work.
	const std::string objectId(LONG_OBJECT_ID_LENGTH, 'x');
	TesterRegistration tester(objectId, _listener);
	Poco::AutoPtr<TesterProxy> pProxy = new TesterProxy(objectId);
	pProxy->remoting__connect("tcp", tester.uri());
	assertEqual (42, pProxy->testInt1(42));

	Poco::RemotingNG::TCP::Listener::Ptr pEventListener = new Poco::RemotingNG::TCP::Listener;
	try
	{
		pProxy->remoting__enableEvents(pEventListener);
		fail("an event subscriber URI that does not fit in a frame must be refused");
	}
	catch (Poco::RemotingNG::TransportException&)
	{
	}
	assertEqual (42, pProxy->testInt1(42));
}


void RemotingTest::testEventSubscriptionFailureLeavesNoSubscription()
{
	// A subscribe that fails leaves no reference to the subscriber
	// with the Listener.
	const std::string objectId(LONG_OBJECT_ID_LENGTH, 'x');
	TesterRegistration tester(objectId, _listener);
	Poco::AutoPtr<TesterProxy> pProxy = new TesterProxy(objectId);
	Poco::RemotingNG::EventSubscriber::Ptr pSubscriber = new TesterEventSubscriber(tester.uri(), pProxy.get());

	Poco::RemotingNG::TCP::Listener::Ptr pEventListener = new Poco::RemotingNG::TCP::Listener;
	try
	{
		static_cast<void>(pEventListener->subscribeToEvents(pSubscriber));
		fail("an event subscriber URI that does not fit in a frame must be refused");
	}
	catch (Poco::RemotingNG::TransportException&)
	{
	}
	assertEqual (1, pSubscriber->referenceCount());
}


void RemotingTest::testEventSubscriptionFailureNotRenewed()
{
	// A subscription whose first subscribe fails is not renewed later.
	constexpr std::chrono::milliseconds SUBSCRIPTION_TIMEOUT(100);
	// The Listener renews a subscription after half its timeout.
	constexpr std::chrono::milliseconds RENEWAL_INTERVAL = SUBSCRIPTION_TIMEOUT/2;
	constexpr int RENEWALS_WAITED_FOR = 10;

	ExceptionCounter<Poco::RemotingNG::TransportException> watcher;
	const std::string objectId(LONG_OBJECT_ID_LENGTH, 'x');
	TesterRegistration tester(objectId, _listener);
	Poco::AutoPtr<TesterProxy> pProxy = new TesterProxy(objectId);
	Poco::RemotingNG::EventSubscriber::Ptr pSubscriber = new TesterEventSubscriber(tester.uri(), pProxy.get());

	Poco::RemotingNG::TCP::Listener::Ptr pEventListener = new Poco::RemotingNG::TCP::Listener;
	pEventListener->setEventSubscriptionTimeout(Poco::Timespan(SUBSCRIPTION_TIMEOUT));
	try
	{
		static_cast<void>(pEventListener->subscribeToEvents(pSubscriber));
		fail("an event subscriber URI that does not fit in a frame must be refused");
	}
	catch (Poco::RemotingNG::TransportException&)
	{
	}
	assertFalse (watcher.reported(static_cast<long>((RENEWALS_WAITED_FOR*RENEWAL_INTERVAL).count())));
}


void RemotingTest::testEventUnsubscribeFailureLeavesNoSubscription()
{
	// An unsubscribe that cannot reach the server fails and leaves no
	// reference to the subscriber with the Listener.
	EventServer server;
	Poco::AutoPtr<TesterProxy> pProxy = new TesterProxy("TheTester");
	pProxy->remoting__connect("tcp", server.objectURI());
	Poco::RemotingNG::EventSubscriber::Ptr pSubscriber = new TesterEventSubscriber(server.objectURI(), pProxy.get());

	Poco::RemotingNG::TCP::Listener::Ptr pEventListener = new Poco::RemotingNG::TCP::Listener;
	static_cast<void>(pEventListener->subscribeToEvents(pSubscriber));
	assertEqual (42, pProxy->testInt1(42));

	// With the server gone and the connection closing, the unsubscribe has
	// to connect again, and fails.
	server.stop();
	Poco::RemotingNG::TCP::ConnectionManager::defaultManager().getConnection(Poco::URI(server.objectURI()))->close();

	try
	{
		pEventListener->unsubscribeFromEvents(pSubscriber);
		fail("an unsubscribe that cannot reach the server must fail");
	}
	catch (Poco::Exception&)
	{
	}
	assertEqual (1, pSubscriber->referenceCount());
}


void RemotingTest::testServiceWithoutRemoteEvents()
{
	// A service whose only event is marked remote=false is served without
	// event support.
	const std::string uri = LocalEventTesterServerHelper::registerObject(new LocalEventTester, "TheLocalEventTester", _listener);
	Poco::AutoPtr<LocalEventTesterProxy> pProxy = new LocalEventTesterProxy("TheLocalEventTester");
	pProxy->remoting__connect("tcp", uri);

	const int result = pProxy->echo(42);
	pProxy = nullptr;
	LocalEventTesterServerHelper::unregisterObject(uri);

	assertEqual (42, result);
}


void RemotingTest::testEventOfServiceWithLocalBase()
{
	// The event of a base class that is not remote does not count as an
	// event of the service; the service's own remote event is delivered.
	constexpr long EVENT_TIMEOUT = 2000;

	Poco::SharedPtr<DerivedLocalEventTester> pService = new DerivedLocalEventTester;
	const std::string uri = DerivedLocalEventTesterServerHelper::registerObject(pService, "TheDerivedLocalEventTester", _listener);
	DerivedLocalEventTesterServerHelper::enableEvents(uri, "tcp");

	Poco::RemotingNG::TCP::Listener::Ptr pEventListener = new Poco::RemotingNG::TCP::Listener;
	Poco::AutoPtr<DerivedLocalEventTesterProxy> pProxy = new DerivedLocalEventTesterProxy("TheDerivedLocalEventTester");
	pProxy->remoting__connect("tcp", uri);
	pProxy->remoting__enableEvents(pEventListener);
	pProxy->derivedEvent += Poco::delegate(this, &RemotingTest::onEvent);

	const int result = pProxy->echo(42);
	_eventArg.clear();
	std::string arg("s3cr3t");
	pService->derivedEvent(this, arg);
	const bool received = _eventReceived.tryWait(EVENT_TIMEOUT);

	pProxy->derivedEvent -= Poco::delegate(this, &RemotingTest::onEvent);
	pProxy->remoting__enableEvents(pEventListener, false);
	// Served after the unsubscribe, so the object is unregistered after it.
	const int resultAfterUnsubscribe = pProxy->echo(43);
	pProxy = nullptr;
	DerivedLocalEventTesterServerHelper::unregisterObject(uri);

	assertEqual (42, result);
	assert (received);
	assert (_eventArg == "s3cr3t");
	assertEqual (43, resultAfterUnsubscribe);
}


void RemotingTest::testEventSubscriptionNeedsAuthentication()
{
	registerRestrictedTester(std::string());
	SubscriberConnection connection(_objectURI);

	connection.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, _restrictedURI + "#1");
	serverObject(_restrictedURI)->fireTestOneWayEvent("s3cr3t");
	connection.sync();

	assert (!connection.received(0));
}


void RemotingTest::testEventSubscriptionAuthenticated()
{
	registerRestrictedTester(std::string());
	_pListener->setAuthenticator(new MockAuthenticator);
	SubscriberConnection connection(_objectURI);
	connection.authenticate("user", "pass");

	connection.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, _restrictedURI + "#1");
	serverObject(_restrictedURI)->fireTestOneWayEvent("s3cr3t");

	assert (connection.received(EXPECT_TIMEOUT));
}


void RemotingTest::testEventSubscriptionNeedsPermission()
{
	registerRestrictedTester("perm1");
	_pListener->setAuthenticator(new MockAuthenticator);
	_pListener->setAuthorizer(new MockAuthorizer);
	SubscriberConnection anonymous(_objectURI);
	SubscriberConnection user(_objectURI);
	user.authenticate("user", "pass");
	SubscriberConnection admin(_objectURI);
	admin.authenticate("admin", "s3cr3t");

	anonymous.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, _restrictedURI + "#1");
	user.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, _restrictedURI + "#2");
	admin.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, _restrictedURI + "#3");
	serverObject(_restrictedURI)->fireTestOneWayEvent("s3cr3t");
	anonymous.sync();
	user.sync();

	assert (admin.received(EXPECT_TIMEOUT));
	assert (!anonymous.received(0));
	assert (!user.received(0));
}


void RemotingTest::testEventSubscriptionPermissionWithoutAuthorizer()
{
	registerRestrictedTester("perm1");
	_pListener->setAuthenticator(new MockAuthenticator);
	SubscriberConnection admin(_objectURI);
	admin.authenticate("admin", "s3cr3t");

	admin.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, _restrictedURI + "#1");
	serverObject(_restrictedURI)->fireTestOneWayEvent("s3cr3t");
	admin.sync();

	assert (!admin.received(0));
}


void RemotingTest::testEventSubscriptionOtherListener()
{
	// A client of a Listener cannot subscribe to the events of an object
	// that is registered only with another Listener.
	TesterServerHelper::enableEvents(_objectURI, "tcp");
	bool served = true;
	bool received = true;
	{
		const ListenerRegistration otherListener;
		Poco::URI otherURI(_objectURI);
		otherURI.setAuthority(otherListener.endPoint());
		ITester::Ptr pOtherTester = createProxy(otherURI.toString());
		Poco::RemotingNG::TCP::Connection::Ptr pConnection = Poco::RemotingNG::TCP::ConnectionManager::defaultManager().getConnection(otherURI);
		EventFrameCatcher::Ptr pCatcher = new EventFrameCatcher;
		pConnection->pushFrameHandler(pCatcher);
		// The server takes the frames of a connection in order: when a request
		// has been answered, served or not, the frames sent before it have been
		// taken, and the events sent before the reply have arrived.
		const auto requestServed = [&pOtherTester]()
		{
			try
			{
				return pOtherTester->testInt1(42) == 42;
			}
			catch (Poco::RemotingNG::RemoteException&)
			{
				return false;
			}
		};

		otherURI.setFragment("1");
		const std::string subscriberURI = otherURI.toString();
		sendEventFrame(pConnection, Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, subscriberURI);
		served = requestServed();
		serverObject(_objectURI)->fireTestOneWayEvent("s3cr3t");
		requestServed();
		received = pCatcher->received(0);

		pConnection->popFrameHandler(pCatcher);
		sendEventFrame(pConnection, Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVUN, subscriberURI);
		requestServed();
	}

	assert (!served);
	assert (!received);
}


void RemotingTest::testEventSubscriptionPermissionOfAnyCredentials()
{
	registerRestrictedTester("perm1");
	_pListener->setAuthenticator(new MockAuthenticator);
	_pListener->setAuthorizer(new MockAuthorizer);
	SubscriberConnection connection(_objectURI);
	connection.authenticate("user", "pass");
	connection.authenticate("admin", "s3cr3t");

	connection.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, _restrictedURI + "#1");
	serverObject(_restrictedURI)->fireTestOneWayEvent("s3cr3t");

	assert (connection.received(EXPECT_TIMEOUT));
}


void RemotingTest::testEventUnsubscribeFromOtherConnectionRefused()
{
	TesterServerHelper::enableEvents(_objectURI, "tcp");
	SubscriberConnection owner(_objectURI);
	SubscriberConnection other(_objectURI);
	const std::string subscriberURI = _objectURI + "#1";
	owner.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, subscriberURI);
	serverObject(_objectURI)->fireTestOneWayEvent("s3cr3t");
	assert (owner.received(EXPECT_TIMEOUT));

	other.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVUN, subscriberURI);
	serverObject(_objectURI)->fireTestOneWayEvent("s3cr3t");

	assert (owner.received(EXPECT_TIMEOUT));
}


void RemotingTest::testEventSubscribeFromOtherConnectionRefused()
{
	TesterServerHelper::enableEvents(_objectURI, "tcp");
	SubscriberConnection owner(_objectURI);
	SubscriberConnection other(_objectURI);
	const std::string subscriberURI = _objectURI + "#1";
	owner.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, subscriberURI);
	serverObject(_objectURI)->fireTestOneWayEvent("s3cr3t");
	assert (owner.received(EXPECT_TIMEOUT));

	other.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, subscriberURI);
	serverObject(_objectURI)->fireTestOneWayEvent("s3cr3t");
	other.sync();

	assert (owner.received(EXPECT_TIMEOUT));
	assert (!other.received(0));
}


void RemotingTest::testEventSubscriptionTakenWithEqualCredentials()
{
	TesterServerHelper::enableEvents(_objectURI, "tcp");
	_pListener->setAuthenticator(new MockAuthenticator);
	SubscriberConnection owner(_objectURI);
	owner.authenticate("user", "pass");
	SubscriberConnection other(_objectURI);
	other.authenticate("user", "pass");
	const std::string subscriberURI = _objectURI + "#1";
	owner.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, subscriberURI);
	serverObject(_objectURI)->fireTestOneWayEvent("s3cr3t");
	assert (owner.received(EXPECT_TIMEOUT));

	other.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, subscriberURI);
	serverObject(_objectURI)->fireTestOneWayEvent("s3cr3t");
	owner.sync();

	assert (other.received(EXPECT_TIMEOUT));
	assert (!owner.received(0));
}


void RemotingTest::testEventSubscriptionKeptFromOtherCredentials()
{
	TesterServerHelper::enableEvents(_objectURI, "tcp");
	_pListener->setAuthenticator(new MockAuthenticator);
	SubscriberConnection owner(_objectURI);
	owner.authenticate("user", "pass");
	SubscriberConnection other(_objectURI);
	other.authenticate("admin", "s3cr3t");
	const std::string subscriberURI = _objectURI + "#1";
	owner.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, subscriberURI);
	serverObject(_objectURI)->fireTestOneWayEvent("s3cr3t");
	assert (owner.received(EXPECT_TIMEOUT));

	other.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, subscriberURI);
	serverObject(_objectURI)->fireTestOneWayEvent("s3cr3t");
	other.sync();

	assert (owner.received(EXPECT_TIMEOUT));
	assert (!other.received(0));
}


void RemotingTest::testEventSubscriptionKeptFromEmptyCredentials()
{
	TesterServerHelper::enableEvents(_objectURI, "tcp");
	_pListener->setAuthenticator(new AnonymousAuthenticator);
	SubscriberConnection owner(_objectURI);
	owner.authenticate("user", "pass");
	SubscriberConnection other(_objectURI);
	other.authenticate("user", "pass");
	const std::string subscriberURI = _objectURI + "#1";
	owner.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, subscriberURI);
	serverObject(_objectURI)->fireTestOneWayEvent("s3cr3t");
	assert (owner.received(EXPECT_TIMEOUT));

	other.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, subscriberURI);
	serverObject(_objectURI)->fireTestOneWayEvent("s3cr3t");
	other.sync();

	assert (owner.received(EXPECT_TIMEOUT));
	assert (!other.received(0));
}


void RemotingTest::testEventListenerAuthenticatesSubscription()
{
	registerRestrictedTester(std::string());
	_pListener->setAuthenticator(new MockAuthenticator);
	Poco::RemotingNG::TCP::Listener::Ptr pEventListener = new Poco::RemotingNG::TCP::Listener;
	Poco::AutoPtr<TesterProxy> pProxy = new TesterProxy("RestrictedTester");
	pProxy->remoting__connect("tcp", _restrictedURI);
	setCredentials(*pProxy, "user", "pass");
	pProxy->remoting__enableEvents(pEventListener);
	// Frames of a connection are taken in order: the subscription is there
	// when the reply comes.
	assert (pProxy->testInt1(42) == 42);
	EventCounter counter;
	pProxy->testEvent += Poco::delegate(&counter, &EventCounter::onEvent);

	serverObject(_restrictedURI)->fireTestEvent("s3cr3t");
	const bool received = counter.received(EXPECT_TIMEOUT);

	pProxy->testEvent -= Poco::delegate(&counter, &EventCounter::onEvent);
	pProxy->remoting__enableEvents(pEventListener, false);
	assert (pProxy->testInt1(42) == 42);

	assert (received);
}


void RemotingTest::testEventListenerAuthenticationRefused()
{
	constexpr long RENEWAL_TIMEOUT = 500;
	constexpr Poco::Timespan::TimeDiff SUBSCRIPTION_TIMEOUT = 100000; // microseconds

	registerRestrictedTester(std::string());
	_pListener->setAuthenticator(new MockAuthenticator);
	Poco::RemotingNG::TCP::Listener::Ptr pEventListener = new Poco::RemotingNG::TCP::Listener;
	// A subscription is renewed every 50 milliseconds.
	pEventListener->setEventSubscriptionTimeout(Poco::Timespan(SUBSCRIPTION_TIMEOUT));
	Poco::AutoPtr<TesterProxy> pProxy = new TesterProxy("RestrictedTester");
	pProxy->remoting__connect("tcp", _restrictedURI);
	setCredentials(*pProxy, "user", "bad");

	bool refused = false;
	bool renewed = false;
	{
		// A renewal on the timer thread reports the refused authentication to the error handler.
		ExceptionCounter<Poco::RemotingNG::AuthenticationFailedException> watcher;
		try
		{
			pProxy->remoting__enableEvents(pEventListener);
		}
		catch (Poco::RemotingNG::AuthenticationFailedException&)
		{
			refused = true;
		}
		renewed = watcher.reported(RENEWAL_TIMEOUT);
	}

	assert (refused);
	assert (!renewed);
}


void RemotingTest::testEventListenerAuthenticatesAfterReconnect()
{
	constexpr long RETRY_INTERVAL = 200;
	constexpr auto RECONNECT_TIMEOUT = std::chrono::seconds(10);
	constexpr Poco::Timespan::TimeDiff SUBSCRIPTION_TIMEOUT = 1000000; // microseconds

	registerRestrictedTester(std::string());
	_pListener->setAuthenticator(new MockAuthenticator);
	Poco::RemotingNG::TCP::Listener::Ptr pEventListener = new Poco::RemotingNG::TCP::Listener;
	// The subscription is renewed every half second.
	pEventListener->setEventSubscriptionTimeout(Poco::Timespan(SUBSCRIPTION_TIMEOUT));
	Poco::AutoPtr<TesterProxy> pProxy = new TesterProxy("RestrictedTester");
	pProxy->remoting__connect("tcp", _restrictedURI);
	setCredentials(*pProxy, "user", "pass");
	pProxy->remoting__enableEvents(pEventListener);
	assert (pProxy->testInt1(42) == 42);
	EventCounter counter;
	pProxy->testOneWayEvent += Poco::delegate(&counter, &EventCounter::onEvent);
	serverObject(_restrictedURI)->fireTestOneWayEvent("s3cr3t");
	const bool received = counter.received(EXPECT_TIMEOUT);

	// Once the connection is closed, the events come only after the renewal
	// of the subscription has authenticated the new connection.
	Poco::RemotingNG::TCP::Connection::Ptr pConnection = Poco::RemotingNG::TCP::ConnectionManager::defaultManager().getConnection(Poco::URI(_restrictedURI));
	CloseWatcher watcher;
	pConnection->connectionClosed += Poco::delegate(&watcher, &CloseWatcher::onClosed);
	pConnection->close();
	const bool closed = watcher.closed(EXPECT_TIMEOUT);
	pConnection->connectionClosed -= Poco::delegate(&watcher, &CloseWatcher::onClosed);
	bool receivedAfterReconnect = false;
	const auto deadline = std::chrono::steady_clock::now() + RECONNECT_TIMEOUT;
	while (!receivedAfterReconnect && std::chrono::steady_clock::now() < deadline)
	{
		serverObject(_restrictedURI)->fireTestOneWayEvent("s3cr3t");
		receivedAfterReconnect = counter.received(RETRY_INTERVAL);
	}

	pProxy->testOneWayEvent -= Poco::delegate(&counter, &EventCounter::onEvent);
	pProxy->remoting__enableEvents(pEventListener, false);
	assert (pProxy->testInt1(42) == 42);

	assert (received);
	assert (closed);
	assert (receivedAfterReconnect);
}


void RemotingTest::testEventRenewalAuthenticatesBesideRequests()
{
	// The renewal of the subscription and the requests of the proxy
	// authenticate with the same SCRAM conversation state, from two threads.
	constexpr long RETRY_INTERVAL = 200;
	constexpr auto RECONNECT_TIMEOUT = std::chrono::seconds(10);
	constexpr Poco::Timespan::TimeDiff SUBSCRIPTION_TIMEOUT = 100000; // microseconds

	registerRestrictedTester(std::string());
	HoldingSCRAMAuthenticator::Ptr pAuthenticator = new HoldingSCRAMAuthenticator;
	_pListener->setAuthenticator(pAuthenticator);
	Poco::RemotingNG::TCP::Listener::Ptr pEventListener = new Poco::RemotingNG::TCP::Listener;
	// The subscription is renewed every 50 milliseconds.
	pEventListener->setEventSubscriptionTimeout(Poco::Timespan(SUBSCRIPTION_TIMEOUT));
	EventCounter counter;
	Poco::AutoPtr<TesterProxy> pProxy = new TesterProxy("RestrictedTester");
	pProxy->remoting__connect("tcp", _restrictedURI);
	Poco::RemotingNG::TCP::Transport& trans = static_cast<Poco::RemotingNG::TCP::Transport&>(pProxy->remoting__transport());
	trans.setCredentials(userCredentials("user", "pass"));
	trans.setAuthenticator(new Poco::RemotingNG::TCP::SCRAMClientAuthenticator);
	// A renewal on the timer thread reports its failure to the error handler.
	ExceptionCounter<Poco::AssertionViolationException> assertionCounter;
	pProxy->remoting__enableEvents(pEventListener);
	assert (pProxy->testInt1(42) == 42);
	pProxy->testOneWayEvent += Poco::delegate(&counter, &EventCounter::onEvent);
	serverObject(_restrictedURI)->fireTestOneWayEvent("s3cr3t");
	const bool received = counter.received(EXPECT_TIMEOUT);

	// The first renewal on the new connection is held in the server while
	// it authenticates, and the proxy makes a request in the meantime.
	pAuthenticator->arm();
	Poco::RemotingNG::TCP::Connection::Ptr pConnection = Poco::RemotingNG::TCP::ConnectionManager::defaultManager().getConnection(Poco::URI(_restrictedURI));
	CloseWatcher watcher;
	pConnection->connectionClosed += Poco::delegate(&watcher, &CloseWatcher::onClosed);
	pConnection->close();
	const bool closed = watcher.closed(EXPECT_TIMEOUT);
	pConnection->connectionClosed -= Poco::delegate(&watcher, &CloseWatcher::onClosed);
	const bool entered = pAuthenticator->entered(EXPECT_TIMEOUT);
	const int answer = pProxy->testInt1(42);
	pAuthenticator->releaseHold();
	bool receivedAfterReconnect = false;
	const auto deadline = std::chrono::steady_clock::now() + RECONNECT_TIMEOUT;
	while (!receivedAfterReconnect && std::chrono::steady_clock::now() < deadline)
	{
		serverObject(_restrictedURI)->fireTestOneWayEvent("s3cr3t");
		receivedAfterReconnect = counter.received(RETRY_INTERVAL);
	}

	pProxy->testOneWayEvent -= Poco::delegate(&counter, &EventCounter::onEvent);
	pProxy->remoting__enableEvents(pEventListener, false);
	assert (pProxy->testInt1(42) == 42);

	assert (received);
	assert (closed);
	assert (entered);
	assertEqual (42, answer);
	assert (receivedAfterReconnect);
	assertEqual (0, assertionCounter.count());
}


void RemotingTest::testEventSubscriptionAuthorizationContext()
{
	registerRestrictedTester("perm1");
	_pListener->setAuthenticator(new MockAuthenticator);
	RecordingAuthorizer::Ptr pAuthorizer = new RecordingAuthorizer;
	_pListener->setAuthorizer(pAuthorizer);
	SubscriberConnection connection(_objectURI);
	connection.authenticate("user", "pass");
	connection.authenticate("admin", "s3cr3t");

	connection.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, _restrictedURI + "#1");
	serverObject(_restrictedURI)->fireTestOneWayEvent("s3cr3t");
	const bool received = connection.received(EXPECT_TIMEOUT);

	// The path of the object, as a request to it gives it to the Authorizer.
	const std::string objectPath = Poco::URI(_restrictedURI).getPath().substr(1);
	// The order of the credentials of a connection is not defined.
	bool askedForAdmin = false;
	for (const auto& call: pAuthorizer->calls())
	{
		assert (call.method.empty());
		assertEqual ("perm1", call.permission);
		assertEqual (objectPath, call.uri);
		assert (call.username == "user" || call.username == "admin");
		if (call.username == "admin") askedForAdmin = true;
	}
	assert (askedForAdmin);
	assert (received);
}


void RemotingTest::testEventSubscriptionAuthorizesResolvedObject()
{
	registerRestrictedTester("perm1");
	TesterServerHelper::enableEvents(_objectURI, "tcp");
	_pListener->setAuthenticator(new MockAuthenticator);
	const std::string restrictedPath = Poco::URI(_restrictedURI).getPath();
	// The Authorizer gives the permission for the unguarded object only.
	RecordingAuthorizer::Ptr pAuthorizer = new RecordingAuthorizer(Poco::URI(_objectURI).getPath().substr(1));
	_pListener->setAuthorizer(pAuthorizer);
	SubscriberConnection connection(_objectURI);
	connection.authenticate("admin", "s3cr3t");
	Poco::URI prefixedURI(_restrictedURI);
	prefixedURI.setPath("/x/y" + restrictedPath);
	Poco::URI otherProtocolURI(_restrictedURI);
	otherProtocolURI.setPath("/x" + restrictedPath.substr(restrictedPath.find('/', 1)));

	connection.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, prefixedURI.toString() + "#1");
	connection.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, _objectURI + "?" + restrictedPath + "#2");
	connection.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, otherProtocolURI.toString() + "#3");
	serverObject(_restrictedURI)->fireTestOneWayEvent("s3cr3t");
	connection.sync();

	const std::vector<RecordingAuthorizer::Call> calls = pAuthorizer->calls();
	assert (!calls.empty());
	for (const auto& call: calls)
	{
		assertEqual (restrictedPath.substr(1), call.uri);
	}
	assert (!connection.received(0));
}


void RemotingTest::testEventSubscriptionAuthorizesDecodedObjectId()
{
	// The Authorizer is asked about the object with its decoded object ID,
	// as for a method call, also when the subscriber URI percent-encodes it.
	const std::string objectId("Restricted Tester");
	const std::string objectPath("tcp/Tester/" + objectId);
	registerRestrictedTester("perm1", objectId);
	_pListener->setAuthenticator(new MockAuthenticator);
	RecordingAuthorizer::Ptr pAuthorizer = new RecordingAuthorizer(objectPath);
	_pListener->setAuthorizer(pAuthorizer);
	SubscriberConnection connection(_objectURI);
	connection.authenticate("admin", "s3cr3t");
	Poco::URI subscriberURI(_objectURI);
	subscriberURI.setPath("/" + objectPath);
	subscriberURI.setFragment("1");

	connection.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, subscriberURI.toString());
	serverObject(_restrictedURI)->fireTestOneWayEvent("s3cr3t");
	const bool received = connection.received(EXPECT_TIMEOUT);

	const std::vector<RecordingAuthorizer::Call> calls = pAuthorizer->calls();
	assert (!calls.empty());
	for (const auto& call: calls)
	{
		assertEqual (objectPath, call.uri);
	}
	assert (received);
}


void RemotingTest::testEventSubscriptionOfClosedConnectionGetsNoEvents()
{
	constexpr auto RETRY_INTERVAL = std::chrono::milliseconds(20);
	constexpr auto CLOSE_TIMEOUT = std::chrono::seconds(10);

	TesterServerHelper::enableEvents(_objectURI, "tcp");
	const std::string subscriberURI = _objectURI + "#1";
	SubscriberConnection connection(_objectURI);
	connection.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, subscriberURI);
	serverObject(_objectURI)->fireTestOneWayEvent("s3cr3t");
	const bool received = connection.received(EXPECT_TIMEOUT);
	const bool closed = connection.close(EXPECT_TIMEOUT);

	// An event goes to the address of its subscriber, which someone else can have once the
	// connection is closed: the EventDispatcher then has no Transport for the subscriber.
	Poco::RemotingNG::EventDispatcher::Ptr pDispatcher = Poco::RemotingNG::ORB::instance().findEventDispatcher(_objectURI, "tcp");
	bool ownerGone = false;
	const auto deadline = std::chrono::steady_clock::now() + CLOSE_TIMEOUT;
	while (!ownerGone && std::chrono::steady_clock::now() < deadline)
	{
		try
		{
			static_cast<void>(pDispatcher->attributes(subscriberURI));
			std::this_thread::sleep_for(RETRY_INTERVAL);
		}
		catch (Poco::NotFoundException&)
		{
			ownerGone = true;
		}
	}

	assert (received);
	assert (closed);
	assert (ownerGone);
}


void RemotingTest::testEventSubscriptionOfClosingConnectionGetsNoEvents()
{
	constexpr auto SUBSCRIBE_TIMEOUT = std::chrono::seconds(10);
	constexpr long CLOSING_TIMEOUT = 10000;
	constexpr auto RETRY_INTERVAL = std::chrono::milliseconds(20);

	TesterServerHelper::enableEvents(_objectURI, "tcp");
	const std::string subscriberURI = _objectURI + "#1";
	Poco::RemotingNG::EventDispatcher::Ptr pDispatcher = Poco::RemotingNG::ORB::instance().findEventDispatcher(_objectURI, "tcp");
	// The check is made while the server's connection is closing: after its BYE frame, before it waits for the peer.
	ClosingSubscriberChecker checker(pDispatcher, subscriberURI);
	_pListener->connectionAccepted += Poco::delegate(&checker, &ClosingSubscriberChecker::onAccepted);
	// A peer that never answers the BYE frame of the server, which then waits before it closes the connection.
	Poco::Net::StreamSocket socket(Poco::Net::SocketAddress(Poco::URI(_objectURI).getAuthority()));
	// The protocol version, no flags and no capabilities.
	const std::string hello{static_cast<char>(Poco::RemotingNG::TCP::Frame::PROTO_MAJOR_VERSION), static_cast<char>(Poco::RemotingNG::TCP::Frame::PROTO_MINOR_VERSION), '\0', '\0'};
	sendRawFrame(socket, Poco::RemotingNG::TCP::Frame::FRAME_TYPE_HELO, hello);
	sendRawFrame(socket, Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, subscriberURI);

	bool subscribed = false;
	const auto subscribeDeadline = std::chrono::steady_clock::now() + SUBSCRIBE_TIMEOUT;
	while (!subscribed && std::chrono::steady_clock::now() < subscribeDeadline)
	{
		try
		{
			static_cast<void>(pDispatcher->attributes(subscriberURI));
			subscribed = true;
		}
		catch (Poco::NotFoundException&)
		{
			std::this_thread::sleep_for(RETRY_INTERVAL);
		}
	}
	sendRawFrame(socket, Poco::RemotingNG::TCP::Frame::FRAME_TYPE_BYE, std::string());
	const bool checked = checker.checked(CLOSING_TIMEOUT);
	_pListener->connectionAccepted -= Poco::delegate(&checker, &ClosingSubscriberChecker::onAccepted);
	checker.stop();
	socket.close();

	assert (subscribed);
	assert (checked);
	assert (checker.refused());
}


void RemotingTest::testEventUnsubscribeAfterRefusalNotWarned()
{
	registerRestrictedTester(std::string());
	WarningCounter serverWarnings(Poco::Logger::get("RemotingNG.TCP.ServerConnection"));
	WarningCounter connectionWarnings(Poco::Logger::get("RemotingNG.TCP.Connection"));
	SubscriberConnection connection(_objectURI);
	connection.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, _restrictedURI + "#1");
	const int serverCount = serverWarnings.count();
	const int connectionCount = connectionWarnings.count();

	connection.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVUN, _restrictedURI + "#1");

	assertEqual (serverCount, serverWarnings.count());
	assertEqual (connectionCount, connectionWarnings.count());
}


void RemotingTest::testEventSubscriptionRefusalWarningsLimited()
{
	constexpr int SUBSCRIPTIONS = 20;

	registerRestrictedTester(std::string());
	WarningCounter warnings(Poco::Logger::get("RemotingNG.TCP.ServerConnection"));
	SubscriberConnection connection(_objectURI);

	for (int i = 0; i < SUBSCRIPTIONS; ++i)
	{
		connection.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, _restrictedURI + "#1");
	}
	const int count = warnings.count();
	for (int i = 0; i < SUBSCRIPTIONS; ++i)
	{
		connection.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, _restrictedURI + "#1");
	}

	assertEqual (count, warnings.count());
	assert (count > 0);
	assert (count < SUBSCRIPTIONS);
	assert (Poco::endsWith(warnings.lastWarning(), std::string("Further refusals for this connection are logged at debug level.")));
}


void RemotingTest::testEventUnsubscribeAuthenticationFailureLeavesNoSubscriber()
{
	registerRestrictedTester(std::string());
	_pListener->setAuthenticator(new MockAuthenticator);
	Poco::RemotingNG::TCP::Listener::Ptr pEventListener = new Poco::RemotingNG::TCP::Listener;
	Poco::AutoPtr<TesterProxy> pProxy = new TesterProxy("RestrictedTester");
	pProxy->remoting__connect("tcp", _restrictedURI);
	setCredentials(*pProxy, "user", "pass");
	const std::string subscriberURI = pProxy->remoting__enableEvents(pEventListener);
	assert (pProxy->testInt1(42) == 42);

	// The unsubscribe has to authenticate a new connection, and its credentials are refused.
	Poco::RemotingNG::TCP::Connection::Ptr pConnection = Poco::RemotingNG::TCP::ConnectionManager::defaultManager().getConnection(Poco::URI(_restrictedURI));
	CloseWatcher watcher;
	pConnection->connectionClosed += Poco::delegate(&watcher, &CloseWatcher::onClosed);
	pConnection->close();
	const bool closed = watcher.closed(EXPECT_TIMEOUT);
	pConnection->connectionClosed -= Poco::delegate(&watcher, &CloseWatcher::onClosed);
	setCredentials(*pProxy, "user", "bad");
	bool refused = false;
	try
	{
		pProxy->remoting__enableEvents(pEventListener, false);
	}
	catch (Poco::RemotingNG::AuthenticationFailedException&)
	{
		refused = true;
	}

	// The path of the subscriber, as an event message names it.
	const std::string path = Poco::URI(subscriberURI).getPathEtc().substr(1);
	assert (closed);
	assert (refused);
	assert (pEventListener->findEventSubscriber(path, pConnection) == nullptr);
}


void RemotingTest::testEventUnsubscribeWithEqualCredentialsAccepted()
{
	TesterServerHelper::enableEvents(_objectURI, "tcp");
	_pListener->setAuthenticator(new MockAuthenticator);
	SubscriberConnection owner(_objectURI);
	owner.authenticate("user", "pass");
	SubscriberConnection other(_objectURI);
	other.authenticate("user", "pass");
	const std::string subscriberURI = _objectURI + "#1";
	owner.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, subscriberURI);
	serverObject(_objectURI)->fireTestOneWayEvent("s3cr3t");
	assert (owner.received(EXPECT_TIMEOUT));

	other.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVUN, subscriberURI);
	serverObject(_objectURI)->fireTestOneWayEvent("s3cr3t");
	owner.sync();

	assert (!owner.received(0));
}


void RemotingTest::testEventListenerUsesCredentialsSetLater()
{
	constexpr long RETRY_INTERVAL = 200;
	constexpr auto RENEWAL_TIMEOUT = std::chrono::seconds(10);
	constexpr Poco::Timespan::TimeDiff SUBSCRIPTION_TIMEOUT = 500000; // microseconds

	registerRestrictedTester(std::string());
	_pListener->setAuthenticator(new MockAuthenticator);
	Poco::RemotingNG::TCP::Listener::Ptr pEventListener = new Poco::RemotingNG::TCP::Listener;
	// The subscription is renewed every 250 milliseconds.
	pEventListener->setEventSubscriptionTimeout(Poco::Timespan(SUBSCRIPTION_TIMEOUT));
	Poco::AutoPtr<TesterProxy> pProxy = new TesterProxy("RestrictedTester");
	pProxy->remoting__connect("tcp", _restrictedURI);
	EventCounter counter;
	pProxy->testOneWayEvent += Poco::delegate(&counter, &EventCounter::onEvent);
	pProxy->remoting__enableEvents(pEventListener);

	// No request follows: only a renewal of the subscription takes the credentials to the server.
	setCredentials(*pProxy, "user", "pass");
	bool received = false;
	const auto deadline = std::chrono::steady_clock::now() + RENEWAL_TIMEOUT;
	while (!received && std::chrono::steady_clock::now() < deadline)
	{
		serverObject(_restrictedURI)->fireTestOneWayEvent("s3cr3t");
		received = counter.received(RETRY_INTERVAL);
	}

	pProxy->testOneWayEvent -= Poco::delegate(&counter, &EventCounter::onEvent);
	pProxy->remoting__enableEvents(pEventListener, false);
	assert (pProxy->testInt1(42) == 42);

	assert (received);
}


void RemotingTest::testEventListenerUsesReplacedCredentials()
{
	constexpr long RETRY_INTERVAL = 200;
	constexpr auto RENEWAL_TIMEOUT = std::chrono::seconds(10);
	constexpr Poco::Timespan::TimeDiff SUBSCRIPTION_TIMEOUT = 500000; // microseconds

	registerRestrictedTester("perm1");
	_pListener->setAuthenticator(new MockAuthenticator);
	_pListener->setAuthorizer(new MockAuthorizer);
	Poco::RemotingNG::TCP::Listener::Ptr pEventListener = new Poco::RemotingNG::TCP::Listener;
	// The subscription is renewed every 250 milliseconds.
	pEventListener->setEventSubscriptionTimeout(Poco::Timespan(SUBSCRIPTION_TIMEOUT));
	Poco::AutoPtr<TesterProxy> pProxy = new TesterProxy("RestrictedTester");
	pProxy->remoting__connect("tcp", _restrictedURI);
	// These credentials authenticate, but do not have the permission.
	setCredentials(*pProxy, "user", "pass");
	EventCounter counter;
	pProxy->testOneWayEvent += Poco::delegate(&counter, &EventCounter::onEvent);
	pProxy->remoting__enableEvents(pEventListener);

	// No request follows: only a renewal of the subscription takes the credentials to the server.
	setCredentials(*pProxy, "admin", "s3cr3t");
	bool received = false;
	const auto deadline = std::chrono::steady_clock::now() + RENEWAL_TIMEOUT;
	while (!received && std::chrono::steady_clock::now() < deadline)
	{
		serverObject(_restrictedURI)->fireTestOneWayEvent("s3cr3t");
		received = counter.received(RETRY_INTERVAL);
	}

	pProxy->testOneWayEvent -= Poco::delegate(&counter, &EventCounter::onEvent);
	pProxy->remoting__enableEvents(pEventListener, false);
	assert (pProxy->testInt1(42) == 42);

	assert (received);
}


void RemotingTest::testEventListenerAuthenticatesBeforeUnsubscribe()
{
	registerRestrictedTester(std::string());
	CountingAuthenticator::Ptr pAuthenticator = new CountingAuthenticator;
	_pListener->setAuthenticator(pAuthenticator);
	Poco::RemotingNG::TCP::Listener::Ptr pEventListener = new Poco::RemotingNG::TCP::Listener;
	Poco::AutoPtr<TesterProxy> pProxy = new TesterProxy("RestrictedTester");
	pProxy->remoting__connect("tcp", _restrictedURI);
	setCredentials(*pProxy, "user", "pass");
	pProxy->remoting__enableEvents(pEventListener);
	assert (pProxy->testInt1(42) == 42);

	// The unsubscribe goes over a new connection, which has to be authenticated first.
	Poco::RemotingNG::TCP::Connection::Ptr pConnection = Poco::RemotingNG::TCP::ConnectionManager::defaultManager().getConnection(Poco::URI(_restrictedURI));
	CloseWatcher watcher;
	pConnection->connectionClosed += Poco::delegate(&watcher, &CloseWatcher::onClosed);
	pConnection->close();
	const bool closed = watcher.closed(EXPECT_TIMEOUT);
	pConnection->connectionClosed -= Poco::delegate(&watcher, &CloseWatcher::onClosed);
	const int countBefore = pAuthenticator->count();
	bool failed = false;
	try
	{
		pProxy->remoting__enableEvents(pEventListener, false);
	}
	catch (Poco::Exception&)
	{
		failed = true;
	}
	const int countAfter = pAuthenticator->count();
	assert (pProxy->testInt1(42) == 42);

	assert (closed);
	assert (!failed);
	assertEqual (countBefore + 1, countAfter);
}


void RemotingTest::testEventSubscriptionPermissionCheckedUpToLimit()
{
	registerRestrictedTester("perm1");
	_pListener->setAuthenticator(new AnyUserAuthenticator);
	_pListener->setAuthorizer(new MockAuthorizer);
	SubscriberConnection connection(_objectURI);
	authenticateUsers(connection, Poco::RemotingNG::TCP::CredentialsStore::MAX_CHECKED_CREDENTIALS - 1);
	connection.authenticate("admin", "pass");

	connection.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, _restrictedURI + "#1");
	serverObject(_restrictedURI)->fireTestOneWayEvent("s3cr3t");

	assert (connection.received(EXPECT_TIMEOUT));
}


void RemotingTest::testEventSubscriptionPermissionRefusedAboveLimit()
{
	registerRestrictedTester("perm1");
	_pListener->setAuthenticator(new AnyUserAuthenticator);
	RecordingAuthorizer::Ptr pAuthorizer = new RecordingAuthorizer;
	_pListener->setAuthorizer(pAuthorizer);
	SubscriberConnection connection(_objectURI);
	authenticateUsers(connection, Poco::RemotingNG::TCP::CredentialsStore::MAX_CHECKED_CREDENTIALS);
	connection.authenticate("admin", "pass");

	connection.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, _restrictedURI + "#1");
	serverObject(_restrictedURI)->fireTestOneWayEvent("s3cr3t");
	connection.sync();

	assert (!connection.received(0));
	assert (pAuthorizer->calls().empty());
}


void RemotingTest::testEventSubscriptionAuthenticatedAboveLimit()
{
	registerRestrictedTester(std::string());
	_pListener->setAuthenticator(new AnyUserAuthenticator);
	SubscriberConnection connection(_objectURI);
	authenticateUsers(connection, Poco::RemotingNG::TCP::CredentialsStore::MAX_CHECKED_CREDENTIALS + 1);

	connection.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, _restrictedURI + "#1");
	serverObject(_restrictedURI)->fireTestOneWayEvent("s3cr3t");

	assert (connection.received(EXPECT_TIMEOUT));
}


void RemotingTest::testEventSubscriptionRefusalLogsNoControlCharacters()
{
	registerRestrictedTester(std::string());
	WarningCounter warnings(Poco::Logger::get("RemotingNG.TCP.ServerConnection"));
	SubscriberConnection connection(_objectURI);
	// Poco::URI accepts a line feed in the path, and the object is found by the last segments of the path.
	std::string subscriberURI = _restrictedURI;
	subscriberURI.insert(subscriberURI.find('/', subscriberURI.find("://") + 3), "/x\nforged line");
	subscriberURI += "#1";
	const int count = warnings.count();

	connection.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, subscriberURI);

	const std::string warning = warnings.lastWarning();
	assertEqual (count + 1, warnings.count());
	assert (warning.find('\n') == std::string::npos);
	assert (warning.find('\r') == std::string::npos);
	assert (warning.find("x%0Aforged line") != std::string::npos);
}


void RemotingTest::testCredentialsStoreAddsEqualCredentialsOnce()
{
	Poco::RemotingNG::TCP::CredentialsStore::Ptr pStore = new Poco::RemotingNG::TCP::CredentialsStore;

	const Poco::UInt64 userToken = pStore->addCredentials(userCredentials("user", "pass"));
	const Poco::UInt64 sameUserToken = pStore->addCredentials(userCredentials("user", "pass"));
	const Poco::UInt64 adminToken = pStore->addCredentials(userCredentials("admin", "s3cr3t"));

	assertEqual (userToken, sameUserToken);
	assert (adminToken != userToken);
	assert (pStore->credentials().size() == 2);
}


void RemotingTest::testCredentialsStoreSharesCredentials()
{
	Poco::RemotingNG::TCP::CredentialsStore::Ptr pUserStore = new Poco::RemotingNG::TCP::CredentialsStore;
	static_cast<void>(pUserStore->addCredentials(userCredentials("user", "pass")));
	Poco::RemotingNG::TCP::CredentialsStore::Ptr pUserAndAdminStore = new Poco::RemotingNG::TCP::CredentialsStore;
	static_cast<void>(pUserAndAdminStore->addCredentials(userCredentials("admin", "s3cr3t")));
	static_cast<void>(pUserAndAdminStore->addCredentials(userCredentials("user", "pass")));
	Poco::RemotingNG::TCP::CredentialsStore::Ptr pAdminStore = new Poco::RemotingNG::TCP::CredentialsStore;
	static_cast<void>(pAdminStore->addCredentials(userCredentials("admin", "s3cr3t")));
	Poco::RemotingNG::TCP::CredentialsStore::Ptr pEmptyStore = new Poco::RemotingNG::TCP::CredentialsStore;
	static_cast<void>(pEmptyStore->addCredentials(Poco::RemotingNG::Credentials()));
	Poco::RemotingNG::TCP::CredentialsStore::Ptr pOtherEmptyStore = new Poco::RemotingNG::TCP::CredentialsStore;
	static_cast<void>(pOtherEmptyStore->addCredentials(Poco::RemotingNG::Credentials()));
	Poco::RemotingNG::TCP::CredentialsStore::Ptr pLargeStore = new Poco::RemotingNG::TCP::CredentialsStore;
	static_cast<void>(pLargeStore->addCredentials(userCredentials("user", "pass")));
	for (std::size_t i = 0; i < Poco::RemotingNG::TCP::CredentialsStore::MAX_CHECKED_CREDENTIALS; ++i)
	{
		static_cast<void>(pLargeStore->addCredentials(userCredentials("user" + Poco::NumberFormatter::format(i), "pass")));
	}

	assert (pUserStore->sharesCredentialsWith(*pUserAndAdminStore));
	assert (pUserAndAdminStore->sharesCredentialsWith(*pUserStore));
	assert (!pUserStore->sharesCredentialsWith(*pAdminStore));
	assert (!pEmptyStore->sharesCredentialsWith(*pOtherEmptyStore));
	assert (!pUserStore->sharesCredentialsWith(*pLargeStore));
	assert (!pLargeStore->sharesCredentialsWith(*pUserStore));
}


void RemotingTest::testCredentialsStoreLooksUpEqualCredentialsUpToLimit()
{
	Poco::RemotingNG::TCP::CredentialsStore::Ptr pStore = new Poco::RemotingNG::TCP::CredentialsStore;
	const Poco::UInt64 userToken = pStore->addCredentials(userCredentials("user", "pass"));
	for (std::size_t i = 1; i < Poco::RemotingNG::TCP::CredentialsStore::MAX_CHECKED_CREDENTIALS; ++i)
	{
		static_cast<void>(pStore->addCredentials(userCredentials("user" + Poco::NumberFormatter::format(i), "pass")));
	}

	const Poco::UInt64 sameUserToken = pStore->addCredentials(userCredentials("user", "pass"));
	const std::size_t fullCount = pStore->countCredentials();
	static_cast<void>(pStore->addCredentials(userCredentials("other", "pass")));
	const Poco::UInt64 largeStoreUserToken = pStore->addCredentials(userCredentials("user", "pass"));

	assertEqual (userToken, sameUserToken);
	assert (fullCount == Poco::RemotingNG::TCP::CredentialsStore::MAX_CHECKED_CREDENTIALS);
	assert (largeStoreUserToken != userToken);
	assert (pStore->countCredentials() == Poco::RemotingNG::TCP::CredentialsStore::MAX_CHECKED_CREDENTIALS + 2);
}


void RemotingTest::testEventSubscriberURIUnguessable()
{
	TesterServerHelper::enableEvents(_objectURI, "tcp");
	Poco::RemotingNG::TCP::Listener::Ptr pEventListener = new Poco::RemotingNG::TCP::Listener;
	ITester::Ptr pTester1 = createProxy(_objectURI);
	ITester::Ptr pTester2 = createProxy(_objectURI);
	Poco::AutoPtr<TesterProxy> pProxy1 = pTester1.cast<TesterProxy>();
	Poco::AutoPtr<TesterProxy> pProxy2 = pTester2.cast<TesterProxy>();

	const std::string subscriberURI1 = pProxy1->remoting__enableEvents(pEventListener);
	const std::string subscriberURI2 = pProxy2->remoting__enableEvents(pEventListener);
	pProxy1->remoting__enableEvents(pEventListener, false);
	pProxy2->remoting__enableEvents(pEventListener, false);
	assert (pTester1->testInt1(42) == 42);

	Poco::UUID uuid1;
	Poco::UUID uuid2;
	assert (uuid1.tryParse(Poco::URI(subscriberURI1).getFragment()));
	assert (uuid2.tryParse(Poco::URI(subscriberURI2).getFragment()));
	assert (uuid1.version() == Poco::UUID::UUID_RANDOM);
	assert (uuid2.version() == Poco::UUID::UUID_RANDOM);
	assert (uuid1 != uuid2);
}


void RemotingTest::testGeneratedEventDispatcherNeedsPermission()
{
	_pListener->setAuthenticator(new MockAuthenticator);
	_pListener->setAuthorizer(new MockAuthorizer);
	Poco::SharedPtr<GuardedTester> pGuardedTester = registerGuardedTester();
	SubscriberConnection anonymous(_objectURI);
	SubscriberConnection user(_objectURI);
	user.authenticate("user", "pass");
	SubscriberConnection admin(_objectURI);
	admin.authenticate("admin", "s3cr3t");

	anonymous.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, _guardedURI + "#1");
	user.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, _guardedURI + "#2");
	admin.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, _guardedURI + "#3");
	pGuardedTester->fireTestOneWayEvent("s3cr3t");
	anonymous.sync();
	user.sync();

	assert (admin.received(EXPECT_TIMEOUT));
	assert (!anonymous.received(0));
	assert (!user.received(0));
}


void RemotingTest::testGeneratedEventSubscriberAuthenticatesSubscription()
{
	_pListener->setAuthenticator(new MockAuthenticator);
	_pListener->setAuthorizer(new MockAuthorizer);
	Poco::SharedPtr<GuardedTester> pGuardedTester = registerGuardedTester();
	Poco::RemotingNG::TCP::Listener::Ptr pEventListener = new Poco::RemotingNG::TCP::Listener;
	Poco::AutoPtr<GuardedTesterProxy> pProxy = new GuardedTesterProxy("TheGuardedTester");
	pProxy->remoting__connect("tcp", _guardedURI);
	setCredentials(*pProxy, "admin", "s3cr3t");
	// No request before: the subscription itself has to authenticate the connection.
	pProxy->remoting__enableEvents(pEventListener);
	// Frames of a connection are taken in order: the subscription is there
	// when the reply comes.
	assert (pProxy->testInt1(42) == 42);
	EventCounter counter;
	pProxy->testOneWayEvent += Poco::delegate(&counter, &EventCounter::onEvent);

	pGuardedTester->fireTestOneWayEvent("s3cr3t");
	const bool received = counter.received(EXPECT_TIMEOUT);

	pProxy->testOneWayEvent -= Poco::delegate(&counter, &EventCounter::onEvent);
	pProxy->remoting__enableEvents(pEventListener, false);
	assert (pProxy->testInt1(42) == 42);

	assert (received);
}


void RemotingTest::testInheritedEventNeedsAuthentication()
{
	_pListener->setAuthenticator(new MockAuthenticator);
	Poco::SharedPtr<DerivedTester> pDerivedTester = registerDerivedTester();
	SubscriberConnection anonymous(_objectURI);
	SubscriberConnection user(_objectURI);
	user.authenticate("user", "pass");

	anonymous.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, _derivedURI + "#1");
	user.send(Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, _derivedURI + "#2");
	pDerivedTester->fireBaseEvent("s3cr3t");
	anonymous.sync();

	assert (user.received(EXPECT_TIMEOUT));
	assert (!anonymous.received(0));
}


void RemotingTest::testInheritedMethodNeedsAuthentication()
{
	_pListener->setAuthenticator(new MockAuthenticator);
	registerDerivedTester();
	Poco::AutoPtr<DerivedTesterProxy> pProxy = new DerivedTesterProxy("TheDerivedTester");
	pProxy->remoting__connect("tcp", _derivedURI);

	assertEqual (42, pProxy->testInt1(42));
	try
	{
		pProxy->baseInt(42);
		fail("no credentials - must throw");
	}
	catch (Poco::RemotingNG::RemoteException& exc)
	{
		assertMessageEqual ("Authentication failed", exc.message());
	}

	setCredentials(*pProxy, "user", "pass");
	assertEqual (42, pProxy->baseInt(42));
}


void RemotingTest::registerRestrictedTester(const std::string& permission, const std::string& objectId)
{
	Poco::AutoPtr<TesterRemoteObject> pRemoteObject = TesterServerHelper::createRemoteObject(new Tester, objectId);
	_restrictedURI = TesterServerHelper::registerRemoteObject(pRemoteObject, _listener);
	Poco::RemotingNG::ORB::instance().registerEventDispatcher(_restrictedURI, new RestrictedTesterEventDispatcher(pRemoteObject.get(), objectId, permission));
}


Poco::SharedPtr<GuardedTester> RemotingTest::registerGuardedTester()
{
	Poco::SharedPtr<GuardedTester> pGuardedTester = new GuardedTester;
	_guardedURI = GuardedTesterServerHelper::registerObject(pGuardedTester, "TheGuardedTester", _listener);
	GuardedTesterServerHelper::enableEvents(_guardedURI, "tcp");
	return pGuardedTester;
}


Poco::SharedPtr<DerivedTester> RemotingTest::registerDerivedTester()
{
	Poco::SharedPtr<DerivedTester> pDerivedTester = new DerivedTester;
	Poco::AutoPtr<DerivedTesterRemoteObject> pRemoteObject = DerivedTesterServerHelper::createRemoteObject(pDerivedTester, "TheDerivedTester");
	_derivedURI = DerivedTesterServerHelper::registerRemoteObject(pRemoteObject, _listener);
	// The generated helper has no enableEvents() for a class whose events are all inherited.
	pRemoteObject->remoting__enableRemoteEvents("tcp");
	return pDerivedTester;
}


void RemotingTest::onVoidEvent(const void* /*pSender*/)
{
	_eventArg = "FIRED";
	_eventReceived.set();
}


void RemotingTest::testInt(ITester::Ptr pTester)
{
	int i = pTester->testInt1(42);
	assert (i == 42);

	pTester->testInt2(i);
	assert (i == 2112);

	int i2(0);
	pTester->testInt3(55, i2);
	assert (i2 == 55);
}


void RemotingTest::testEnum1(ITester::Ptr pTester)
{
	Enum1 e = pTester->testEnum11(VALUE_1);
	assert (e == VALUE_1);

	pTester->testEnum12(e);
	assert (e == VALUE_2);

	pTester->testEnum13(VALUE_3, e);
	assert (e == VALUE_3);
}


void RemotingTest::testEnum2(ITester::Ptr pTester)
{
	Struct1::Enum2 e = pTester->testEnum21(Struct1::VALUE_1);
	assert (e == Struct1::VALUE_1);

	pTester->testEnum22(e);
	assert (e == Struct1::VALUE_2);

	pTester->testEnum23(Struct1::VALUE_3, e);
	assert (e == Struct1::VALUE_3);
}


void RemotingTest::testNested(ITester::Ptr pTester)
{
	Poco::Timestamp::TimeVal tv1 = 12345678;
	Poco::Timestamp::TimeVal tv2 = pTester->testNestedType(tv1);
	assert (tv1 == tv2);
}


void RemotingTest::testStruct1(ITester::Ptr pTester)
{
	Struct1 s1;
	s1.aString = "foobar";
	s1.anInt = 2112;
	s1.aDouble = 0.5;
	s1.anEnum = VALUE_1;
	s1.anEnum2 = Struct1::VALUE_2;

	Struct1 s2 = pTester->testStruct11(s1);
	assert (s2 == s1);

	pTester->testStruct12(s2);
	assert (s2 == s1);

	Struct1 s3;
	pTester->testStruct13(s1, s3);
	assert (s3 == s1);
}


void RemotingTest::testStruct2(ITester::Ptr pTester)
{
	Struct2 s21;
	for (int i = 0; i < 10; i++)
	{
		Struct1 s1;
		s1.aString = "foobar" + Poco::NumberFormatter::format(i);
		s1.anInt = i;
		s1.aDouble = i + 0.5;
		s1.anEnum = VALUE_1;
		s1.anEnum2 = Struct1::VALUE_2;
		s21.aVector.push_back(s1);
	}

	for (int i = 0; i < 9; i++)
	{
		Struct1::Ptr p1 = new Struct1;
		p1->aString = "foobar" + Poco::NumberFormatter::format(i);
		p1->anInt = i;
		p1->aDouble = i + 0.5;
		p1->anEnum = VALUE_1;
		p1->anEnum2 = Struct1::VALUE_2;
		s21.anotherVector.push_back(p1);
	}

	s21.anotherVector.push_back(Struct1::Ptr());
	s21.anURI = "http://www.appinf.com";
	s21.anUUID.parse("01234567-ABCD-EF00-1234-0123456789AB");
	s21.aDateTime.assign(2009, 11, 9, 13, 23, 23, 200);
	s21.aLocalDateTime.assign(7200, 2009, 11, 9, 13, 23, 23, 200, 0);
	s21.aTimestamp = s21.aDateTime.timestamp();

	Struct2 s22 = pTester->testStruct21(s21);
	assert (s22 == s21);

	pTester->testStruct22(s22);
	assert (s22 == s21);

	Struct2 s23;
	assert (!(s23 == s21));
	pTester->testStruct23(s21, s23);
	assert (s23 == s21);
}


void RemotingTest::testStruct3(ITester::Ptr pTester)
{
	Struct3 s31;
	Struct2 s21;
	for (int i = 0; i < 10; i++)
	{
		Struct1 s1;
		s1.aString = "foobar" + Poco::NumberFormatter::format(i);
		s1.anInt = i;
		s1.aDouble = i + 0.5;
		s1.anEnum = VALUE_1;
		s1.anEnum2 = Struct1::VALUE_2;
		s21.aVector.push_back(s1);
	}

	for (int i = 0; i < 9; i++)
	{
		Struct1::Ptr p1 = new Struct1;
		p1->aString = "foobar" + Poco::NumberFormatter::format(i);
		p1->anInt = i;
		p1->aDouble = i + 0.5;
		p1->anEnum = VALUE_1;
		p1->anEnum2 = Struct1::VALUE_2;
		s21.anotherVector.push_back(p1);
	}

	s21.anotherVector.push_back(Struct1::Ptr());
	s21.anURI = "http://www.appinf.com";
	s21.anUUID.parse("01234567-ABCD-EF00-1234-0123456789AB");
	s21.aDateTime.assign(2009, 11, 9, 13, 23, 23, 200);
	s21.aLocalDateTime.assign(7200, 2009, 11, 9, 13, 23, 23, 200, 0);
	s21.aTimestamp = s21.aDateTime.timestamp();

	for (int i = 0; i < 10; i++)
	{
		for (char c = 'A'; c <= 'Z'; c++)
			s31.aCharVector.push_back(c);
	}
	s31.aComplexVector.push_back(s21);
	s31.aComplexVector.push_back(s21);
	s31.aSet.insert(1);
	s31.aSet.insert(2);
	s31.aSet.insert(3);
	s31.aMultiSet.insert(1);
	s31.aMultiSet.insert(2);
	s31.aMultiSet.insert(3);

	Struct3 s32 = pTester->testStruct31(s31);
	assert (s32 == s31);

	pTester->testStruct32(s32);
	assert (s32 == s31);

	Struct3 s33;
	assert (!(s33 == s31));
	pTester->testStruct33(s31, s33);
	assert (s33 == s31);
}


void RemotingTest::testStruct4(ITester::Ptr pTester)
{
	Struct4 s41;
	s41.value = "baz";
	Struct4 s42;
	s42.value = "foo";
	Struct4 s43;
	s43.value = "bar";
	s41.vec.push_back(s42);
	s41.vec.push_back(s43);

	Struct4 s44 = pTester->testStruct41(s41);
	assert (s44 == s41);

	pTester->testStruct42(s44);
	assert (s44 == s41);

	Struct4 s45;
	assert (!(s45 == s41));
	pTester->testStruct43(s41, s45);
	assert (s41 == s45);

	s41.ptr = new Struct4;

	s44 = pTester->testStruct41(s41);
	assert (s44 == s41);

	pTester->testStruct42(s44);
	assert (s44 == s41);

	Struct4 s46;
	assert (!(s46 == s41));
	pTester->testStruct43(s41, s46);
	assert (s41 == s46);
}


void RemotingTest::testStruct5(ITester::Ptr pTester)
{
	Struct5 s51;
	s51.tv = 12345678;

	Struct5 s52 = pTester->testStruct51(s51);
	assert (s52.tv == s51.tv);

	pTester->testStruct52(s52);
	assert (s52.tv == s51.tv);

	Struct5 s53;
	pTester->testStruct53(s51, s53);
	assert (s51.tv == s53.tv);
}


void RemotingTest::testClass1(ITester::Ptr pTester)
{
	Class1 c1;
	c1.setAString("foobar");
	c1.setAnInt(42);
	c1.setAnEnum(VALUE_2);

	Class1 c2 = pTester->testClass11(c1);
	assert (c2 == c1);

	pTester->testClass12(c2);
	assert (c2 == c1);

	Class1 c3;
	pTester->testClass13(c1, c3);
	assert (c3 == c1);
}


void RemotingTest::testPtr(ITester::Ptr pTester)
{
	Struct1::Ptr p1 = new Struct1;
	p1->aString = "foobar";
	p1->anInt = 2112;
	p1->aDouble = 0.5;
	p1->anEnum = VALUE_1;
	p1->anEnum2 = Struct1::VALUE_2;

	Struct1::Ptr p2 = pTester->testPtr(p1);
	assert (*p2 == *p1);
}


void RemotingTest::testStruct1Vec(ITester::Ptr pTester)
{
	Struct1Vec vec1;
	for (int i = 0; i < 10; i++)
	{
		Struct1 s1;
		s1.aString = "foobar" + Poco::NumberFormatter::format(i);
		s1.anInt = i;
		s1.aDouble = i + 0.5;
		s1.anEnum = VALUE_1;
		s1.anEnum2 = Struct1::VALUE_2;
		vec1.push_back(s1);
	}

	Struct1Vec vec2 = pTester->testStruct1Vec1(vec1);
	assert (vec2.size() == vec1.size());
	for (std::size_t i = 0; i < vec1.size(); i++)
	{
		assert (vec2[i] == vec1[i]);
	}

	pTester->testStruct1Vec2(vec2);
	assert (vec2.size() == vec1.size());
	for (std::size_t i = 0; i < vec1.size(); i++)
	{
		assert (vec2[i] == vec1[i]);
	}

	Struct1Vec vec3;
	pTester->testStruct1Vec3(vec1, vec3);
	assert (vec2.size() == vec1.size());
	for (std::size_t i = 0; i < vec1.size(); i++)
	{
		assert (vec2[i] == vec1[i]);
	}
}


ITester::Ptr RemotingTest::createProxy(const std::string& uri)
{
	Poco::AutoPtr<TesterProxy> pProxy = new TesterProxy("TheTester");
	pProxy->remoting__connect("tcp", uri);
	static_cast<Poco::RemotingNG::TCP::Transport&>(pProxy->remoting__transport()).enableCompression(false);
	return pProxy;
}


CppUnit::Test* RemotingTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("RemotingTest");

	CppUnit_addTest(pSuite, RemotingTest, testRegistration);
	CppUnit_addTest(pSuite, RemotingTest, testInt);
	CppUnit_addTest(pSuite, RemotingTest, testEnum1);
	CppUnit_addTest(pSuite, RemotingTest, testEnum2);
	CppUnit_addTest(pSuite, RemotingTest, testNested);
	CppUnit_addTest(pSuite, RemotingTest, testStruct1);
	CppUnit_addTest(pSuite, RemotingTest, testStruct2);
	CppUnit_addTest(pSuite, RemotingTest, testStruct3);
	CppUnit_addTest(pSuite, RemotingTest, testStruct4);
	CppUnit_addTest(pSuite, RemotingTest, testStruct5);
	CppUnit_addTest(pSuite, RemotingTest, testClass1);
	CppUnit_addTest(pSuite, RemotingTest, testPtr);
	CppUnit_addTest(pSuite, RemotingTest, testStruct1Vec);
	CppUnit_addTest(pSuite, RemotingTest, testOneWay);
	CppUnit_addTest(pSuite, RemotingTest, testFault);
	CppUnit_addTest(pSuite, RemotingTest, testAuthenticatedGoodCredentials);
	CppUnit_addTest(pSuite, RemotingTest, testAuthenticatedBadCredentials);
	CppUnit_addTest(pSuite, RemotingTest, testAuthenticatedNoCredentials);
	CppUnit_addTest(pSuite, RemotingTest, testAuthenticationReplyState);
	CppUnit_addTest(pSuite, RemotingTest, testAuthenticatedUpdatedCredentials);
	CppUnit_addTest(pSuite, RemotingTest, testAuthenticatedGoodSCRAMCredentials);
	CppUnit_addTest(pSuite, RemotingTest, testAuthenticatedBadSCRAMCredentials);
	CppUnit_addTest(pSuite, RemotingTest, testAuthenticatedNoSCRAMCredentials);
	CppUnit_addTest(pSuite, RemotingTest, testAuthenticatedUpdatedSCRAMCredentials);
	CppUnit_addTest(pSuite, RemotingTest, testAuthenticatedMultipleSCRAMCredentials);
	CppUnit_addTest(pSuite, RemotingTest, testSCRAMConversationOtherConnection);
	CppUnit_addTest(pSuite, RemotingTest, testSCRAMClientRefusesLowIterationCount);
	CppUnit_addTest(pSuite, RemotingTest, testSCRAMClientLowerMinimumIterationCount);
	CppUnit_addTest(pSuite, RemotingTest, testSCRAMClientAuthenticatesAgainAfterBadCredentials);
	CppUnit_addTest(pSuite, RemotingTest, testPermission);
	CppUnit_addTest(pSuite, RemotingTest, testNoPermission);
	CppUnit_addTest(pSuite, RemotingTest, testTimeout);
	CppUnit_addTest(pSuite, RemotingTest, testEvent);
	CppUnit_addTest(pSuite, RemotingTest, testOneWayEvent);
	CppUnit_addTest(pSuite, RemotingTest, testEventPercentEncodedObjectPath);
	CppUnit_addTest(pSuite, RemotingTest, testEventUnsubscribeBeforeReply);
	CppUnit_addTest(pSuite, RemotingTest, testEventUnsubscribeOrder);
	CppUnit_addTest(pSuite, RemotingTest, testEventUnsubscribeNoThread);
	CppUnit_addTest(pSuite, RemotingTest, testEventSubscriptionOtherEndpoint);
	CppUnit_addTest(pSuite, RemotingTest, testEventSubscriptionRenewedOnNewConnection);
	CppUnit_addTest(pSuite, RemotingTest, testEventListenersSharingConnection);
	CppUnit_addTest(pSuite, RemotingTest, testEventToServerListener);
	CppUnit_addTest(pSuite, RemotingTest, testEventSubscriberURIAtFrameLimit);
	CppUnit_addTest(pSuite, RemotingTest, testEventSubscriberURITooLong);
	CppUnit_addTest(pSuite, RemotingTest, testEventSubscriptionFailureLeavesNoSubscription);
	CppUnit_addTest(pSuite, RemotingTest, testEventSubscriptionFailureNotRenewed);
	CppUnit_addTest(pSuite, RemotingTest, testEventUnsubscribeFailureLeavesNoSubscription);
	CppUnit_addTest(pSuite, RemotingTest, testServiceWithoutRemoteEvents);
	CppUnit_addTest(pSuite, RemotingTest, testEventOfServiceWithLocalBase);
	CppUnit_addTest(pSuite, RemotingTest, testEventSubscriptionNeedsAuthentication);
	CppUnit_addTest(pSuite, RemotingTest, testEventSubscriptionAuthenticated);
	CppUnit_addTest(pSuite, RemotingTest, testEventSubscriptionNeedsPermission);
	CppUnit_addTest(pSuite, RemotingTest, testEventSubscriptionPermissionWithoutAuthorizer);
	CppUnit_addTest(pSuite, RemotingTest, testEventSubscriptionOtherListener);
	CppUnit_addTest(pSuite, RemotingTest, testEventSubscriptionPermissionOfAnyCredentials);
	CppUnit_addTest(pSuite, RemotingTest, testEventUnsubscribeFromOtherConnectionRefused);
	CppUnit_addTest(pSuite, RemotingTest, testEventSubscribeFromOtherConnectionRefused);
	CppUnit_addTest(pSuite, RemotingTest, testEventSubscriptionTakenWithEqualCredentials);
	CppUnit_addTest(pSuite, RemotingTest, testEventSubscriptionKeptFromOtherCredentials);
	CppUnit_addTest(pSuite, RemotingTest, testEventSubscriptionKeptFromEmptyCredentials);
	CppUnit_addTest(pSuite, RemotingTest, testEventListenerAuthenticatesSubscription);
	CppUnit_addTest(pSuite, RemotingTest, testEventListenerAuthenticationRefused);
	CppUnit_addTest(pSuite, RemotingTest, testEventListenerAuthenticatesAfterReconnect);
	CppUnit_addTest(pSuite, RemotingTest, testEventRenewalAuthenticatesBesideRequests);
	CppUnit_addTest(pSuite, RemotingTest, testEventSubscriptionAuthorizationContext);
	CppUnit_addTest(pSuite, RemotingTest, testEventSubscriptionAuthorizesResolvedObject);
	CppUnit_addTest(pSuite, RemotingTest, testEventSubscriptionAuthorizesDecodedObjectId);
	CppUnit_addTest(pSuite, RemotingTest, testEventSubscriptionOfClosedConnectionGetsNoEvents);
	CppUnit_addTest(pSuite, RemotingTest, testEventSubscriptionOfClosingConnectionGetsNoEvents);
	CppUnit_addTest(pSuite, RemotingTest, testEventUnsubscribeAfterRefusalNotWarned);
	CppUnit_addTest(pSuite, RemotingTest, testEventSubscriptionRefusalWarningsLimited);
	CppUnit_addTest(pSuite, RemotingTest, testEventUnsubscribeAuthenticationFailureLeavesNoSubscriber);
	CppUnit_addTest(pSuite, RemotingTest, testEventUnsubscribeWithEqualCredentialsAccepted);
	CppUnit_addTest(pSuite, RemotingTest, testEventListenerUsesCredentialsSetLater);
	CppUnit_addTest(pSuite, RemotingTest, testEventListenerUsesReplacedCredentials);
	CppUnit_addTest(pSuite, RemotingTest, testEventListenerAuthenticatesBeforeUnsubscribe);
	CppUnit_addTest(pSuite, RemotingTest, testEventSubscriptionPermissionCheckedUpToLimit);
	CppUnit_addTest(pSuite, RemotingTest, testEventSubscriptionPermissionRefusedAboveLimit);
	CppUnit_addTest(pSuite, RemotingTest, testEventSubscriptionAuthenticatedAboveLimit);
	CppUnit_addTest(pSuite, RemotingTest, testEventSubscriptionRefusalLogsNoControlCharacters);
	CppUnit_addTest(pSuite, RemotingTest, testEventSubscriberURIUnguessable);
	CppUnit_addTest(pSuite, RemotingTest, testGeneratedEventDispatcherNeedsPermission);
	CppUnit_addTest(pSuite, RemotingTest, testGeneratedEventSubscriberAuthenticatesSubscription);
	CppUnit_addTest(pSuite, RemotingTest, testCredentialsStoreAddsEqualCredentialsOnce);
	CppUnit_addTest(pSuite, RemotingTest, testCredentialsStoreSharesCredentials);
	CppUnit_addTest(pSuite, RemotingTest, testCredentialsStoreLooksUpEqualCredentialsUpToLimit);
	CppUnit_addTest(pSuite, RemotingTest, testInheritedEventNeedsAuthentication);
	CppUnit_addTest(pSuite, RemotingTest, testInheritedMethodNeedsAuthentication);

	return pSuite;
}



RemotingTestCompressed::RemotingTestCompressed(const std::string& name): RemotingTest(name)
{
}


RemotingTestCompressed::~RemotingTestCompressed() = default;


ITester::Ptr RemotingTestCompressed::createProxy(const std::string& uri)
{
	Poco::AutoPtr<TesterProxy> pProxy = new TesterProxy("TheTester");
	pProxy->remoting__connect("tcp", uri);
	static_cast<Poco::RemotingNG::TCP::Transport&>(pProxy->remoting__transport()).enableCompression(true);
	return pProxy;
}


CppUnit::Test* RemotingTestCompressed::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("RemotingTestCompressed");

	CppUnit_addTest(pSuite, RemotingTestCompressed, testRegistration);
	CppUnit_addTest(pSuite, RemotingTestCompressed, testInt);
	CppUnit_addTest(pSuite, RemotingTestCompressed, testEnum1);
	CppUnit_addTest(pSuite, RemotingTestCompressed, testEnum2);
	CppUnit_addTest(pSuite, RemotingTestCompressed, testNested);
	CppUnit_addTest(pSuite, RemotingTestCompressed, testStruct1);
	CppUnit_addTest(pSuite, RemotingTestCompressed, testStruct2);
	CppUnit_addTest(pSuite, RemotingTestCompressed, testStruct3);
	CppUnit_addTest(pSuite, RemotingTestCompressed, testStruct4);
	CppUnit_addTest(pSuite, RemotingTestCompressed, testStruct5);
	CppUnit_addTest(pSuite, RemotingTestCompressed, testClass1);
	CppUnit_addTest(pSuite, RemotingTestCompressed, testPtr);
	CppUnit_addTest(pSuite, RemotingTestCompressed, testStruct1Vec);
	CppUnit_addTest(pSuite, RemotingTestCompressed, testOneWay);
	CppUnit_addTest(pSuite, RemotingTestCompressed, testFault);
	CppUnit_addTest(pSuite, RemotingTestCompressed, testAuthenticatedGoodCredentials);
	CppUnit_addTest(pSuite, RemotingTestCompressed, testAuthenticatedBadCredentials);
	CppUnit_addTest(pSuite, RemotingTestCompressed, testAuthenticatedNoCredentials);
	CppUnit_addTest(pSuite, RemotingTestCompressed, testAuthenticatedUpdatedCredentials);
	CppUnit_addTest(pSuite, RemotingTestCompressed, testAuthenticatedGoodSCRAMCredentials);
	CppUnit_addTest(pSuite, RemotingTestCompressed, testAuthenticatedBadSCRAMCredentials);
	CppUnit_addTest(pSuite, RemotingTestCompressed, testAuthenticatedNoSCRAMCredentials);
	CppUnit_addTest(pSuite, RemotingTestCompressed, testAuthenticatedUpdatedSCRAMCredentials);
	CppUnit_addTest(pSuite, RemotingTestCompressed, testAuthenticatedMultipleSCRAMCredentials);
	CppUnit_addTest(pSuite, RemotingTestCompressed, testPermission);
	CppUnit_addTest(pSuite, RemotingTestCompressed, testNoPermission);
	CppUnit_addTest(pSuite, RemotingTest, testTimeout);
	CppUnit_addTest(pSuite, RemotingTestCompressed, testEvent);
	CppUnit_addTest(pSuite, RemotingTestCompressed, testOneWayEvent);
	CppUnit_addTest(pSuite, RemotingTestCompressed, testVoidEvent);

	return pSuite;
}

