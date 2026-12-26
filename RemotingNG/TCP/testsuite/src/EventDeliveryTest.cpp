//
// EventDeliveryTest.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "EventDeliveryTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/RemotingNG/ORB.h"
#include "Poco/RemotingNG/EventDispatcher.h"
#include "Poco/RemotingNG/RemotingException.h"
#include "Poco/RemotingNG/SerializerBase.h"
#include "Poco/RemotingNG/TCP/Transport.h"
#include "Poco/RemotingNG/TCP/TransportFactory.h"
#include "Poco/RemotingNG/TCP/Listener.h"
#include "Poco/RemotingNG/TCP/ConnectionManager.h"
#include "Poco/RemotingNG/TCP/Connection.h"
#include "Poco/AutoPtr.h"
#include "Poco/Delegate.h"
#include "Poco/ThreadPool.h"
#include "Poco/Timespan.h"
#include "Poco/URI.h"
#include "Poco/Exception.h"
#include "Poco/Event.h"
#include "Poco/Mutex.h"
#if defined(POCO_OS_FAMILY_UNIX)
#include "Poco/TemporaryFile.h"
#include "Tester.h"
#include "TesterServerHelper.h"
#endif
#include "TesterProxy.h"
#include "DerivedTester.h"
#include "DerivedTesterServerHelper.h"
#include "DerivedTesterProxy.h"
#include "EventServer.h"
#include "EventCounter.h"
#include <chrono>
#include <thread>


namespace
{
	constexpr long EVENT_TIMEOUT = 5000; // milliseconds a test waits for an event it expects


	class AcceptWatcher
		/// Tells when a Listener has accepted a connection, and keeps the first one.
	{
	public:
		AcceptWatcher() = default;
		~AcceptWatcher() = default;

		void onAccepted(const void* /*pSender*/, Poco::RemotingNG::TCP::Connection::Ptr& pConnection);
			/// Records that a connection has been accepted.

		[[nodiscard]] bool accepted(std::chrono::milliseconds timeout);
			/// Waits up to the given time for a connection to be accepted, and
			/// returns true if one has been.

		[[nodiscard]] Poco::RemotingNG::TCP::Connection::Ptr firstConnection();
			/// Returns the first connection accepted, or a null pointer.

	private:
		Poco::Event _accepted;
		Poco::FastMutex _mutex;
		Poco::RemotingNG::TCP::Connection::Ptr _pFirstConnection;
	};


	void AcceptWatcher::onAccepted(const void* /*pSender*/, Poco::RemotingNG::TCP::Connection::Ptr& pConnection)
	{
		{
			Poco::FastMutex::ScopedLock lock(_mutex);

			if (_pFirstConnection == nullptr) _pFirstConnection = pConnection;
		}
		_accepted.set();
	}


	bool AcceptWatcher::accepted(std::chrono::milliseconds timeout)
	{
		return _accepted.tryWait(static_cast<long>(timeout.count()));
	}


	Poco::RemotingNG::TCP::Connection::Ptr AcceptWatcher::firstConnection()
	{
		Poco::FastMutex::ScopedLock lock(_mutex);

		return _pFirstConnection;
	}
}


EventDeliveryTest::EventDeliveryTest(const std::string& name): CppUnit::TestCase(name)
{
}


EventDeliveryTest::~EventDeliveryTest() = default;


void EventDeliveryTest::testEventOverSubscribingConnection()
{
	// The server's Listener has a ConnectionManager of its own: the connection
	// of the client is not in the one of the server's TransportFactory.
	EventServer server;
	Poco::AutoPtr<TesterProxy> pProxy = new TesterProxy("TheTester");
	pProxy->remoting__connect("tcp", server.objectURI());
	Poco::RemotingNG::TCP::Listener::Ptr pEventListener = new Poco::RemotingNG::TCP::Listener;
	pProxy->remoting__enableEvents(pEventListener);
	EventCounter counter;
	pProxy->testEvent += Poco::delegate(&counter, &EventCounter::onEvent);

	pProxy->fireTestEvent("s3cr3t");
	const bool received = counter.received(EVENT_TIMEOUT);

	pProxy->testEvent -= Poco::delegate(&counter, &EventCounter::onEvent);
	pProxy->remoting__enableEvents(pEventListener, false);

	assertTrue (received);
}


void EventDeliveryTest::testEventAfterReconnect()
{
	// The renewal of the subscription over a new connection moves the events
	// there, and the attributes stay with the subscription.
	constexpr auto RETRY_INTERVAL = std::chrono::milliseconds(200);
	constexpr auto RECONNECT_TIMEOUT = std::chrono::seconds(10);
	const Poco::Timespan SUBSCRIPTION_TIMEOUT(1, 0);

	EventServer server;
	Poco::RemotingNG::EventDispatcher::Ptr pEventDispatcher = Poco::RemotingNG::ORB::instance().findEventDispatcher(server.objectURI(), "tcp");
	AcceptWatcher watcher;
	server.listener()->connectionAccepted += Poco::delegate(&watcher, &AcceptWatcher::onAccepted);
	Poco::AutoPtr<TesterProxy> pProxy = new TesterProxy("TheTester");
	pProxy->remoting__connect("tcp", server.objectURI());
	Poco::RemotingNG::TCP::Listener::Ptr pEventListener = new Poco::RemotingNG::TCP::Listener;
	// The subscription is renewed every half second.
	pEventListener->setEventSubscriptionTimeout(SUBSCRIPTION_TIMEOUT);
	const std::string subscriberURI = pProxy->remoting__enableEvents(pEventListener);
	EventCounter counter;
	pProxy->testOneWayEvent += Poco::delegate(&counter, &EventCounter::onEvent);
	pProxy->fireTestOneWayEvent("s3cr3t");
	const bool received = counter.received(EVENT_TIMEOUT);
	pEventDispatcher->setAttribute(subscriberURI, "name", "value");

	Poco::RemotingNG::TCP::ConnectionManager::defaultManager().shutdown();
	const auto deadline = std::chrono::steady_clock::now() + RECONNECT_TIMEOUT;
	Poco::RemotingNG::TCP::Connection::Ptr pFirstConnection = watcher.firstConnection();
	bool closed = false;
	while (!closed && std::chrono::steady_clock::now() < deadline)
	{
		closed = pFirstConnection != nullptr &&
			(pFirstConnection->state() == Poco::RemotingNG::TCP::Connection::STATE_CLOSED || pFirstConnection->state() == Poco::RemotingNG::TCP::Connection::STATE_ABORTED);
		if (!closed) std::this_thread::sleep_for(RETRY_INTERVAL);
	}
	// The Transport of the subscription cannot send over the closed connection, so an event
	// that arrives from now on came over the new one, after the renewal.
	bool receivedAfterReconnect = false;
	while (closed && !receivedAfterReconnect && std::chrono::steady_clock::now() < deadline)
	{
		const int count = counter.count();
		pProxy->fireTestOneWayEvent("s3cr3t");
		receivedAfterReconnect = counter.received(static_cast<long>(RETRY_INTERVAL.count())) && counter.count() > count;
	}
	std::string attribute;
	if (receivedAfterReconnect) attribute = pEventDispatcher->getAttribute(subscriberURI, "name", "");

	pProxy->testOneWayEvent -= Poco::delegate(&counter, &EventCounter::onEvent);
	pProxy->remoting__enableEvents(pEventListener, false);
	server.listener()->connectionAccepted -= Poco::delegate(&watcher, &AcceptWatcher::onAccepted);

	assertTrue (received);
	assertTrue (closed);
	assertTrue (receivedAfterReconnect);
	assertEqual ("value", attribute);
}


void EventDeliveryTest::testBoundTransportFailsOnClosedConnection()
{
	// A Transport bound to a connection that is no longer established
	// refuses a request.
	EventServer server;
	Poco::ThreadPool pool("subscriber");
	Poco::RemotingNG::TCP::ConnectionManager manager(pool);
	Poco::RemotingNG::TCP::Connection::Ptr pConnection = manager.getConnection(Poco::URI(server.objectURI()));
	pConnection->close();
	Poco::AutoPtr<Poco::RemotingNG::TCP::Transport> pTransport = new Poco::RemotingNG::TCP::Transport(pConnection);
	pTransport->connect(server.objectURI());

	bool messageRefused = false;
	try
	{
		pTransport->beginMessage("TheTester", "Tester", "testOneWayEvent", Poco::RemotingNG::SerializerBase::MESSAGE_EVENT);
	}
	catch (Poco::RemotingNG::TransportException&)
	{
		messageRefused = true;
	}
	bool requestRefused = false;
	try
	{
		pTransport->beginRequest("TheTester", "Tester", "testEvent", Poco::RemotingNG::SerializerBase::MESSAGE_EVENT);
	}
	catch (Poco::RemotingNG::TransportException&)
	{
		requestRefused = true;
	}

	manager.shutdown();
	pool.joinAll();

	assertTrue (messageRefused);
	assertTrue (requestRefused);
}


void EventDeliveryTest::testListenerReleasedAfterSubscriberLeaves()
{
	// The Transport of a subscription keeps the connection it was made over
	// until the subscription ends: the connection must not keep the Listener
	// once it is closed.
	constexpr auto RELEASE_TIMEOUT = std::chrono::seconds(10);
	constexpr auto RETRY_INTERVAL = std::chrono::milliseconds(20);

	EventServer server;
	Poco::RemotingNG::EventDispatcher::Ptr pEventDispatcher = Poco::RemotingNG::ORB::instance().findEventDispatcher(server.objectURI(), "tcp");
	Poco::RemotingNG::TCP::Listener::Ptr pServerListener = server.listener();
	const int references = pServerListener->referenceCount();
	Poco::AutoPtr<TesterProxy> pProxy = new TesterProxy("TheTester");
	pProxy->remoting__connect("tcp", server.objectURI());
	Poco::RemotingNG::TCP::Listener::Ptr pEventListener = new Poco::RemotingNG::TCP::Listener;
	const std::string subscriberURI = pProxy->remoting__enableEvents(pEventListener);
	EventCounter counter;
	pProxy->testOneWayEvent += Poco::delegate(&counter, &EventCounter::onEvent);
	pProxy->fireTestOneWayEvent("s3cr3t");
	const bool received = counter.received(EVENT_TIMEOUT);

	Poco::RemotingNG::TCP::ConnectionManager::defaultManager().shutdown();
	bool released = false;
	const auto deadline = std::chrono::steady_clock::now() + RELEASE_TIMEOUT;
	while (!released && std::chrono::steady_clock::now() < deadline)
	{
		released = pServerListener->referenceCount() == references;
		if (!released) std::this_thread::sleep_for(RETRY_INTERVAL);
	}
	// The subscription is kept until it expires or another connection renews it.
	bool subscribed = true;
	try
	{
		pEventDispatcher->unsubscribe(subscriberURI);
	}
	catch (Poco::NotFoundException&)
	{
		subscribed = false;
	}

	pProxy->testOneWayEvent -= Poco::delegate(&counter, &EventCounter::onEvent);
	pProxy->remoting__enableEvents(pEventListener, false);

	assertTrue (received);
	assertTrue (released);
	assertTrue (subscribed);
}


void EventDeliveryTest::testProxyWithInheritedEventsUnsubscribes()
{
	// The Proxy of a class whose events are all inherited must unsubscribe
	// when it is destroyed: the client Listener must not keep its subscriber.
	EventServer server;
	const std::string derivedURI = DerivedTesterServerHelper::registerObject(new DerivedTester, "TheDerivedTester", server.listenerId());
	Poco::RemotingNG::TCP::Listener::Ptr pEventListener = new Poco::RemotingNG::TCP::Listener;
	bool registered = false;
	bool released = false;
	try
	{
		DerivedTesterServerHelper::enableEvents(derivedURI, "tcp");
		std::string path;
		Poco::RemotingNG::TCP::Connection::Ptr pConnection;
		{
			Poco::AutoPtr<DerivedTesterProxy> pProxy = new DerivedTesterProxy("TheDerivedTester");
			pProxy->remoting__connect("tcp", derivedURI);
			const std::string subscriberURI = pProxy->remoting__enableEvents(pEventListener);
			path = Poco::URI(subscriberURI).getPathEtc().substr(1);
			pConnection = Poco::RemotingNG::TCP::ConnectionManager::defaultManager().getConnection(Poco::URI(derivedURI));
			registered = pEventListener->findEventSubscriber(path, pConnection) != nullptr;
		}
		released = pEventListener->findEventSubscriber(path, pConnection) == nullptr;
	}
	catch (...)
	{
		// The ORB must not keep a DerivedTester that later tests could find.
		DerivedTesterServerHelper::unregisterObject(derivedURI);
		throw;
	}
	DerivedTesterServerHelper::unregisterObject(derivedURI);

	assertTrue (registered);
	assertTrue (released);
}


#if defined(POCO_OS_FAMILY_UNIX)
void EventDeliveryTest::testUnixDomainEventsAtListener()
{
	// A client on a UNIX domain socket gets its events at the socket file of
	// its event Listener, over a connection that the server opens.
	Poco::TemporaryFile serverSocketFile;
	Poco::TemporaryFile clientSocketFile;
	AcceptWatcher watcher;
	Poco::RemotingNG::TCP::Listener::Ptr pEventListener = new Poco::RemotingNG::TCP::Listener(clientSocketFile.path());
	pEventListener->connectionAccepted += Poco::delegate(&watcher, &AcceptWatcher::onAccepted);
	pEventListener->start();
	Poco::RemotingNG::TCP::Listener::Ptr pServerListener = new Poco::RemotingNG::TCP::Listener(serverSocketFile.path());
	const std::string listenerId = Poco::RemotingNG::ORB::instance().registerListener(pServerListener);
	std::string objectURI;
	bool received = false;
	bool accepted = false;
	try
	{
		objectURI = TesterServerHelper::registerObject(new Tester, "TheTester", listenerId);
		TesterServerHelper::enableEvents(objectURI, "tcp");
		Poco::AutoPtr<TesterProxy> pProxy = new TesterProxy("TheTester");
		pProxy->remoting__connect("tcp", objectURI);
		pProxy->remoting__enableEvents(pEventListener);
		EventCounter counter;
		pProxy->testEvent += Poco::delegate(&counter, &EventCounter::onEvent);

		pProxy->fireTestEvent("s3cr3t");
		received = counter.received(EVENT_TIMEOUT);
		accepted = watcher.accepted(std::chrono::milliseconds(EVENT_TIMEOUT));

		pProxy->testEvent -= Poco::delegate(&counter, &EventCounter::onEvent);
		pProxy->remoting__enableEvents(pEventListener, false);
	}
	catch (...)
	{
		// The ORB must not keep a Listener and a Tester that later tests could find.
		pEventListener->stop();
		Poco::RemotingNG::ORB::instance().unregisterListener(listenerId, true);
		throw;
	}
	pEventListener->stop();
	pEventListener->connectionAccepted -= Poco::delegate(&watcher, &AcceptWatcher::onAccepted);
	TesterServerHelper::unregisterObject(objectURI);
	Poco::RemotingNG::ORB::instance().unregisterListener(listenerId);

	assertTrue (received);
	assertTrue (accepted);
}
#endif


void EventDeliveryTest::setUp()
{
	Poco::RemotingNG::TCP::TransportFactory::registerFactory();
}


void EventDeliveryTest::tearDown()
{
	Poco::RemotingNG::TCP::TransportFactory::unregisterFactory();
	Poco::RemotingNG::TCP::ConnectionManager::defaultManager().shutdown();
	Poco::ThreadPool::defaultPool().joinAll();
}


CppUnit::Test* EventDeliveryTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("EventDeliveryTest");

	CppUnit_addTest(pSuite, EventDeliveryTest, testEventOverSubscribingConnection);
	CppUnit_addTest(pSuite, EventDeliveryTest, testEventAfterReconnect);
	CppUnit_addTest(pSuite, EventDeliveryTest, testBoundTransportFailsOnClosedConnection);
	CppUnit_addTest(pSuite, EventDeliveryTest, testListenerReleasedAfterSubscriberLeaves);
	CppUnit_addTest(pSuite, EventDeliveryTest, testProxyWithInheritedEventsUnsubscribes);
#if defined(POCO_OS_FAMILY_UNIX)
	CppUnit_addTest(pSuite, EventDeliveryTest, testUnixDomainEventsAtListener);
#endif

	return pSuite;
}
