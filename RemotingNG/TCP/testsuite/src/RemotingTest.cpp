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
#include "Poco/RemotingNG/Context.h"
#include "Poco/RemotingNG/RemotingException.h"
#include "Poco/Net/HTTPServerRequest.h"
#include "Poco/Net/HTTPServerResponse.h"
#include "Poco/Net/HTTPRequestHandlerFactory.h"
#include "Poco/Net/HTTPBasicCredentials.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/TCPServerParams.h"
#include "Poco/URI.h"
#include "Poco/AtomicCounter.h"
#include "Poco/MD5Engine.h"
#include "Poco/SHA1Engine.h"
#include "Poco/HMACEngine.h"
#include "Poco/PBKDF2Engine.h"
#include "Poco/NumberFormatter.h"
#include "Poco/NumberParser.h"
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
#include <atomic>
#include <chrono>
#include <cstddef>
#include <sstream>
#include <thread>


namespace
{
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


namespace
{
	void sendEventFrame(Poco::RemotingNG::TCP::Connection::Ptr pConnection, Poco::UInt32 type, const std::string& subscriberURI)
		/// Subscribes or unsubscribes the subscriber, as a Listener does.
	{
		Poco::RemotingNG::TCP::Frame::Ptr pFrame = new Poco::RemotingNG::TCP::Frame(type, 0, Poco::RemotingNG::TCP::Frame::FRAME_FLAG_EOM,
			static_cast<Poco::UInt16>(Poco::RemotingNG::TCP::Frame::FRAME_HEADER_SIZE + subscriberURI.size()));
		subscriberURI.copy(pFrame->payloadBegin(), subscriberURI.size());
		pFrame->setPayloadSize(static_cast<Poco::UInt16>(subscriberURI.size()));
		pConnection->sendFrame(pFrame);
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


	class TransportErrorWatcher: public Poco::ErrorHandler
		/// Replaces the ErrorHandler while it exists. Tells when a
		/// TransportException is reported, and passes every other
		/// exception on to the ErrorHandler it replaced.
	{
	public:
		TransportErrorWatcher();
			/// Registers the TransportErrorWatcher as the ErrorHandler.

		~TransportErrorWatcher() override;
			/// Registers the ErrorHandler it replaced again.

		TransportErrorWatcher(const TransportErrorWatcher&) = delete;
		TransportErrorWatcher& operator = (const TransportErrorWatcher&) = delete;

		void exception(const Poco::Exception& exc) override;
			/// Tells about a TransportException, passes on other exceptions.

		void exception(const std::exception& exc) override;
			/// Passes the exception on.

		void exception() override;
			/// Passes the unknown exception on.

		[[nodiscard]] bool reported(long milliseconds);
			/// Returns true if a TransportException is reported within the
			/// given time.

	private:
		Poco::Event _reported;
		Poco::ErrorHandler* _pPrevious;
	};


	TransportErrorWatcher::TransportErrorWatcher():
		_pPrevious(Poco::ErrorHandler::set(this))
	{
	}


	TransportErrorWatcher::~TransportErrorWatcher()
	{
		try
		{
			Poco::ErrorHandler::set(_pPrevious);
		}
		catch (...)
		{
			poco_unexpected();
		}
	}


	void TransportErrorWatcher::exception(const Poco::Exception& exc)
	{
		if (dynamic_cast<const Poco::RemotingNG::TransportException*>(&exc) != nullptr)
		{
			_reported.set();
		}
		else _pPrevious->exception(exc);
	}


	void TransportErrorWatcher::exception(const std::exception& exc)
	{
		_pPrevious->exception(exc);
	}


	void TransportErrorWatcher::exception()
	{
		_pPrevious->exception();
	}


	bool TransportErrorWatcher::reported(long milliseconds)
	{
		return _reported.tryWait(milliseconds);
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
			iterations = 1000;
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
	if (s1.ptr && s2.ptr && !(*s1.ptr == *s2.ptr)) return false;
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
	(void) _proceed.tryWait(20000);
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
	sendEventFrame(pNewConnection, Poco::RemotingNG::TCP::Frame::FRAME_TYPE_EVSU, uri);
	assert (pTester->testInt1(42) == 42);
	pTester->fireTestOneWayEvent("s3cr3t");

	const bool received = pCatcher->received(5000);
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
	// and the subscriber id counts the subscriptions of the process, so the
	// length of the rest is taken from a subscription made first.
	constexpr long EVENT_TIMEOUT = 5000;
	constexpr std::size_t PAYLOAD_LIMIT = Poco::RemotingNG::TCP::Frame::FRAME_MAX_PAYLOAD_SIZE;
	const auto nextSubscriberId = [](const std::string& subscriberURI)
	{
		return Poco::NumberParser::parseUnsigned(subscriberURI.substr(subscriberURI.rfind('#') + 1)) + 1;
	};

	const std::string shortId("TheShortTester");
	TesterRegistration shortTester(shortId, _listener);
	TesterServerHelper::enableEvents(shortTester.uri(), "tcp");
	Poco::AutoPtr<TesterProxy> pShortProxy = new TesterProxy(shortId);
	pShortProxy->remoting__connect("tcp", shortTester.uri());
	Poco::RemotingNG::TCP::Listener::Ptr pEventListener = new Poco::RemotingNG::TCP::Listener;
	const std::string shortURI = pShortProxy->remoting__enableEvents(pEventListener);
	pShortProxy->remoting__enableEvents(pEventListener, false);
	const std::size_t idPos = shortURI.rfind('#');
	assertTrue (idPos != std::string::npos);
	const std::size_t otherLength = idPos + 1 - shortId.size();
	const auto objectIdFor = [otherLength](std::size_t subscriberURILength, unsigned subscriberId)
	{
		return std::string(subscriberURILength - otherLength - Poco::NumberFormatter::format(subscriberId).size(), 'x');
	};

	const std::string limitId = objectIdFor(PAYLOAD_LIMIT, nextSubscriberId(shortURI));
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

	const std::string longerId = objectIdFor(PAYLOAD_LIMIT + 1, nextSubscriberId(limitURI));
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

	TransportErrorWatcher watcher;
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
	CppUnit_addTest(pSuite, RemotingTest, testAuthenticatedUpdatedCredentials);
	CppUnit_addTest(pSuite, RemotingTest, testAuthenticatedGoodSCRAMCredentials);
	CppUnit_addTest(pSuite, RemotingTest, testAuthenticatedBadSCRAMCredentials);
	CppUnit_addTest(pSuite, RemotingTest, testAuthenticatedNoSCRAMCredentials);
	CppUnit_addTest(pSuite, RemotingTest, testAuthenticatedUpdatedSCRAMCredentials);
	CppUnit_addTest(pSuite, RemotingTest, testAuthenticatedMultipleSCRAMCredentials);
	CppUnit_addTest(pSuite, RemotingTest, testSCRAMConversationOtherConnection);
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

