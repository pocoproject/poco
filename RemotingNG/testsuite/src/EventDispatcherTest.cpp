//
// EventDispatcherTest.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "EventDispatcherTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/RemotingNG/EventDispatcher.h"
#include "Poco/RemotingNG/EventSubscriptionOwner.h"
#include "Poco/RemotingNG/Transport.h"
#include "Poco/RemotingNG/TransportFactory.h"
#include "Poco/RemotingNG/TransportFactoryManager.h"
#include "Poco/RemotingNG/RemotingException.h"
#include "Poco/AutoPtr.h"
#include "Poco/Clock.h"
#include "Poco/Timespan.h"
#include "Poco/Event.h"
#include "Poco/Exception.h"
#include "Poco/Mutex.h"
#include <cstddef>
#include <thread>


namespace
{
	const std::string TEST_PROTOCOL("test"); // no TransportFactory is registered for it, except by FactoryRegistration


	class Dispatcher: public Poco::RemotingNG::EventDispatcher
		/// An EventDispatcher that can be kept busy, as one is that
		/// delivers an event.
	{
	public:
		Dispatcher();

		void keepBusy(Poco::Event& busy, Poco::Event& done)
			/// Is busy until done is set.
		{
			Poco::FastMutex::ScopedLock lock(_mutex);

			busy.set();
			done.wait();
		}

		std::size_t subscribers()
		{
			Poco::FastMutex::ScopedLock lock(_mutex);

			return _subscribers.size();
		}

		[[nodiscard]] std::string endpoint(const std::string& subscriberURI);
			/// Returns the endpoint of the subscription, or an empty string
			/// if there is none.

		[[nodiscard]] const Poco::RemotingNG::Transport* transport(const std::string& subscriberURI);
			/// Returns the Transport for the events of the subscriber.
	};


	Dispatcher::Dispatcher(): Poco::RemotingNG::EventDispatcher(TEST_PROTOCOL)
	{
	}


	std::string Dispatcher::endpoint(const std::string& subscriberURI)
	{
		Poco::FastMutex::ScopedLock lock(_mutex);

		const auto it = _subscribers.find(subscriberURI);
		return it != _subscribers.end() ? it->second->endpoint : std::string();
	}


	const Poco::RemotingNG::Transport* Dispatcher::transport(const std::string& subscriberURI)
	{
		Poco::FastMutex::ScopedLock lock(_mutex);

		return &transportForSubscriber(subscriberURI);
	}


	class Owner: public Poco::RemotingNG::EventSubscriptionOwner
		/// An owner that yields to anyone once it is told to, and is gone
		/// once it has left.
	{
	public:
		using Ptr = Poco::AutoPtr<Owner>;

		Owner() = default;
		~Owner() override = default;

		[[nodiscard]] bool yieldsTo(const Poco::RemotingNG::EventSubscriptionOwner& /*other*/) const override;
		[[nodiscard]] bool gone() const override;

		void yield();
			/// Has the owner yield to anyone.

		void leave();
			/// Has the owner be gone.

	private:
		bool _yields = false;
		bool _gone = false;
	};


	bool Owner::yieldsTo(const Poco::RemotingNG::EventSubscriptionOwner& /*other*/) const
	{
		return _yields;
	}


	bool Owner::gone() const
	{
		return _gone;
	}


	void Owner::yield()
	{
		_yields = true;
	}


	void Owner::leave()
	{
		_gone = true;
	}


	class NullTransport: public Poco::RemotingNG::Transport
		/// A Transport that only knows its endpoint and sends nothing.
	{
	public:
		NullTransport() = default;
		~NullTransport() override = default;

		[[nodiscard]] const std::string& endPoint() const override;
		void connect(const std::string& endPoint) override;
		void disconnect() override;
		[[nodiscard]] bool connected() const override;
		Poco::RemotingNG::Serializer& beginMessage(const Poco::RemotingNG::Identifiable::ObjectId& oid, const Poco::RemotingNG::Identifiable::TypeId& tid, const std::string& messageName, Poco::RemotingNG::SerializerBase::MessageType messageType) override;
		void sendMessage(const Poco::RemotingNG::Identifiable::ObjectId& oid, const Poco::RemotingNG::Identifiable::TypeId& tid, const std::string& messageName, Poco::RemotingNG::SerializerBase::MessageType messageType) override;
		Poco::RemotingNG::Serializer& beginRequest(const Poco::RemotingNG::Identifiable::ObjectId& oid, const Poco::RemotingNG::Identifiable::TypeId& tid, const std::string& messageName, Poco::RemotingNG::SerializerBase::MessageType messageType) override;
		Poco::RemotingNG::Deserializer& sendRequest(const Poco::RemotingNG::Identifiable::ObjectId& oid, const Poco::RemotingNG::Identifiable::TypeId& tid, const std::string& messageName, Poco::RemotingNG::SerializerBase::MessageType messageType) override;
		void endRequest() override;

	private:
		std::string _endPoint;
	};


	const std::string& NullTransport::endPoint() const
	{
		return _endPoint;
	}


	void NullTransport::connect(const std::string& endPoint)
	{
		_endPoint = endPoint;
	}


	void NullTransport::disconnect()
	{
		_endPoint.clear();
	}


	bool NullTransport::connected() const
	{
		return !_endPoint.empty();
	}


	Poco::RemotingNG::Serializer& NullTransport::beginMessage(const Poco::RemotingNG::Identifiable::ObjectId& /*oid*/, const Poco::RemotingNG::Identifiable::TypeId& /*tid*/, const std::string& messageName, Poco::RemotingNG::SerializerBase::MessageType /*messageType*/)
	{
		throw Poco::NotImplementedException(messageName);
	}


	void NullTransport::sendMessage(const Poco::RemotingNG::Identifiable::ObjectId& /*oid*/, const Poco::RemotingNG::Identifiable::TypeId& /*tid*/, const std::string& messageName, Poco::RemotingNG::SerializerBase::MessageType /*messageType*/)
	{
		throw Poco::NotImplementedException(messageName);
	}


	Poco::RemotingNG::Serializer& NullTransport::beginRequest(const Poco::RemotingNG::Identifiable::ObjectId& /*oid*/, const Poco::RemotingNG::Identifiable::TypeId& /*tid*/, const std::string& messageName, Poco::RemotingNG::SerializerBase::MessageType /*messageType*/)
	{
		throw Poco::NotImplementedException(messageName);
	}


	Poco::RemotingNG::Deserializer& NullTransport::sendRequest(const Poco::RemotingNG::Identifiable::ObjectId& /*oid*/, const Poco::RemotingNG::Identifiable::TypeId& /*tid*/, const std::string& messageName, Poco::RemotingNG::SerializerBase::MessageType /*messageType*/)
	{
		throw Poco::NotImplementedException(messageName);
	}


	void NullTransport::endRequest()
	{
		throw Poco::NotImplementedException("endRequest");
	}


	class TransportOwner: public Owner
		/// An owner that creates the Transports of its subscriptions, and
		/// keeps the last one it has created.
	{
	public:
		using Ptr = Poco::AutoPtr<TransportOwner>;

		TransportOwner() = default;
		~TransportOwner() override = default;

		[[nodiscard]] Poco::AutoPtr<Poco::RemotingNG::Transport> createEventTransport(const std::string& endpointURI) const override;

		[[nodiscard]] Poco::RemotingNG::Transport* lastTransport() const;
			/// Returns the Transport created last, or a null pointer.

	private:
		mutable Poco::RemotingNG::Transport::Ptr _pLastTransport;
	};


	Poco::AutoPtr<Poco::RemotingNG::Transport> TransportOwner::createEventTransport(const std::string& endpointURI) const
	{
		_pLastTransport = new NullTransport;
		_pLastTransport->connect(endpointURI);
		return _pLastTransport;
	}


	Poco::RemotingNG::Transport* TransportOwner::lastTransport() const
	{
		return _pLastTransport.get();
	}


	class NullTransportFactory: public Poco::RemotingNG::TransportFactory
		/// Creates NullTransports.
	{
	public:
		NullTransportFactory() = default;
		~NullTransportFactory() override = default;

		[[nodiscard]] Poco::RemotingNG::Transport* createTransport() override;
	};


	Poco::RemotingNG::Transport* NullTransportFactory::createTransport()
	{
		return new NullTransport;
	}


	class FactoryRegistration
		/// Registers a NullTransportFactory for the protocol of the Dispatcher
		/// for as long as it exists.
	{
	public:
		FactoryRegistration();
		~FactoryRegistration();

		FactoryRegistration(const FactoryRegistration&) = delete;
		FactoryRegistration& operator = (const FactoryRegistration&) = delete;
	};


	FactoryRegistration::FactoryRegistration()
	{
		Poco::RemotingNG::TransportFactoryManager::instance().registerFactory(TEST_PROTOCOL, new NullTransportFactory);
	}


	FactoryRegistration::~FactoryRegistration()
	{
		Poco::RemotingNG::TransportFactoryManager::instance().unregisterFactory(TEST_PROTOCOL);
	}


	template <typename E = Poco::RemotingNG::NoPermissionException, typename F>
	[[nodiscard]] bool refused(F action)
		/// Returns true if the action throws an E, a NoPermissionException
		/// by default.
	{
		try
		{
			action();
		}
		catch (E&)
		{
			return true;
		}
		return false;
	}


	[[nodiscard]] Poco::Clock expired()
		/// Returns an expire time that has passed.
	{
		return Poco::Clock() - Poco::Timespan::SECONDS;
	}


	class Busy
		/// Keeps a Dispatcher busy on a thread of its own for as long
		/// as it exists.
	{
	public:
		explicit Busy(Dispatcher& dispatcher):
			_thread([this, &dispatcher]()
			{
				dispatcher.keepBusy(_busy, _done);
			})
		{
			_busy.wait();
		}

		~Busy()
		{
			_done.set();
			_thread.join();
		}

	private:
		Poco::Event _busy;
		Poco::Event _done;
		std::thread _thread;
	};
}


EventDispatcherTest::EventDispatcherTest(const std::string& name): CppUnit::TestCase(name)
{
}


EventDispatcherTest::~EventDispatcherTest() = default;


void EventDispatcherTest::setUp()
{
}


void EventDispatcherTest::tearDown()
{
}


void EventDispatcherTest::testTrySubscribe()
{
	Poco::AutoPtr<Dispatcher> pDispatcher = new Dispatcher;

	assert (pDispatcher->trySubscribe("subscriber1", "endpoint1"));
	assert (pDispatcher->subscribers() == 1);

	// A busy dispatcher is not waited for, and nothing is changed.
	{
		Busy busy(*pDispatcher);
		assert (!pDispatcher->trySubscribe("subscriber2", "endpoint2"));
	}
	assert (pDispatcher->subscribers() == 1);

	assert (pDispatcher->trySubscribe("subscriber2", "endpoint2"));
	assert (pDispatcher->subscribers() == 2);

	// A subscription that exists is renewed.
	assert (pDispatcher->trySubscribe("subscriber2", "endpoint2"));
	assert (pDispatcher->subscribers() == 2);
}


void EventDispatcherTest::testTryUnsubscribe()
{
	Poco::AutoPtr<Dispatcher> pDispatcher = new Dispatcher;
	pDispatcher->subscribe("subscriber1", "endpoint1");
	pDispatcher->subscribe("subscriber2", "endpoint2");

	// A busy dispatcher is not waited for, and nothing is changed.
	{
		Busy busy(*pDispatcher);
		assert (!pDispatcher->tryUnsubscribe("subscriber1"));
	}
	assert (pDispatcher->subscribers() == 2);

	assert (pDispatcher->tryUnsubscribe("subscriber1"));
	assert (pDispatcher->subscribers() == 1);

	try
	{
		(void) pDispatcher->tryUnsubscribe("subscriber1");
		fail("a subscription that does not exist must be reported");
	}
	catch (Poco::NotFoundException&)
	{
	}
	assert (pDispatcher->subscribers() == 1);
}


void EventDispatcherTest::testSubscriptionKeptFromOtherOwner()
{
	Poco::AutoPtr<Dispatcher> pDispatcher = new Dispatcher;
	Owner::Ptr pOwnerA = new Owner;
	Owner::Ptr pOwnerB = new Owner;
	pDispatcher->subscribe("subscriber1", "endpoint1", 0, pOwnerA);

	assert (refused([&]() { pDispatcher->subscribe("subscriber1", "endpoint2", 0, pOwnerB); }));
	assert (refused([&]() { pDispatcher->unsubscribe("subscriber1", pOwnerB); }));
	assert (refused([&]() { static_cast<void>(pDispatcher->trySubscribe("subscriber1", "endpoint2", 0, pOwnerB)); }));
	assert (refused([&]() { static_cast<void>(pDispatcher->tryUnsubscribe("subscriber1", pOwnerB)); }));

	assert (pDispatcher->subscribers() == 1);
	assert (pDispatcher->endpoint("subscriber1") == "endpoint1");
}


void EventDispatcherTest::testOwnerChangesSubscription()
{
	Poco::AutoPtr<Dispatcher> pDispatcher = new Dispatcher;
	Owner::Ptr pOwner = new Owner;
	pDispatcher->subscribe("subscriber1", "endpoint1", 0, pOwner);

	pDispatcher->subscribe("subscriber1", "endpoint2", 0, pOwner);
	assert (pDispatcher->endpoint("subscriber1") == "endpoint2");
	assert (pDispatcher->trySubscribe("subscriber1", "endpoint3", 0, pOwner));
	assert (pDispatcher->endpoint("subscriber1") == "endpoint3");

	pDispatcher->unsubscribe("subscriber1", pOwner);
	assert (pDispatcher->subscribers() == 0);

	pDispatcher->subscribe("subscriber1", "endpoint1", 0, pOwner);
	assert (pDispatcher->tryUnsubscribe("subscriber1", pOwner));
	assert (pDispatcher->subscribers() == 0);
}


void EventDispatcherTest::testSubscriptionTakenWhenOwnerYields()
{
	Poco::AutoPtr<Dispatcher> pDispatcher = new Dispatcher;
	Owner::Ptr pOwnerA = new Owner;
	Owner::Ptr pOwnerB = new Owner;
	pDispatcher->subscribe("subscriber1", "endpoint1", 0, pOwnerA);
	pDispatcher->subscribe("subscriber2", "endpoint1", 0, pOwnerA);
	pOwnerA->yield();

	pDispatcher->subscribe("subscriber1", "endpoint2", 0, pOwnerB);
	assert (pDispatcher->endpoint("subscriber1") == "endpoint2");
	pDispatcher->unsubscribe("subscriber2", pOwnerB);
	assert (pDispatcher->subscribers() == 1);

	// The subscription belongs to B now, which does not yield.
	assert (refused([&]() { pDispatcher->subscribe("subscriber1", "endpoint1", 0, pOwnerA); }));
	assert (pDispatcher->endpoint("subscriber1") == "endpoint2");
}


void EventDispatcherTest::testExpiredSubscriptionTaken()
{
	Poco::AutoPtr<Dispatcher> pDispatcher = new Dispatcher;
	Owner::Ptr pOwnerA = new Owner;
	Owner::Ptr pOwnerB = new Owner;
	pDispatcher->subscribe("subscriber1", "endpoint1", expired(), pOwnerA);
	pDispatcher->subscribe("subscriber2", "endpoint1", expired(), pOwnerA);

	pDispatcher->subscribe("subscriber1", "endpoint2", 0, pOwnerB);
	assert (pDispatcher->endpoint("subscriber1") == "endpoint2");
	pDispatcher->unsubscribe("subscriber2", pOwnerB);
	assert (pDispatcher->subscribers() == 1);

	assert (refused([&]() { pDispatcher->subscribe("subscriber1", "endpoint1", 0, pOwnerA); }));
}


void EventDispatcherTest::testSubscriptionWithoutOwnerTaken()
{
	Poco::AutoPtr<Dispatcher> pDispatcher = new Dispatcher;
	Owner::Ptr pOwnerA = new Owner;
	Owner::Ptr pOwnerB = new Owner;
	pDispatcher->subscribe("subscriber1", "endpoint1");
	pDispatcher->subscribe("subscriber2", "endpoint1");

	pDispatcher->subscribe("subscriber1", "endpoint2", 0, pOwnerB);
	assert (pDispatcher->endpoint("subscriber1") == "endpoint2");
	pDispatcher->unsubscribe("subscriber2", pOwnerA);
	assert (pDispatcher->subscribers() == 1);

	assert (refused([&]() { pDispatcher->subscribe("subscriber1", "endpoint1", 0, pOwnerA); }));
}


void EventDispatcherTest::testChangeWithoutOwnerUnchecked()
{
	Poco::AutoPtr<Dispatcher> pDispatcher = new Dispatcher;
	Owner::Ptr pOwnerA = new Owner;
	Owner::Ptr pOwnerB = new Owner;
	pDispatcher->subscribe("subscriber1", "endpoint1", 0, pOwnerA);
	pDispatcher->subscribe("subscriber2", "endpoint1", 0, pOwnerA);

	pDispatcher->subscribe("subscriber1", "endpoint2");
	assert (pDispatcher->endpoint("subscriber1") == "endpoint2");
	assert (pDispatcher->trySubscribe("subscriber1", "endpoint3"));
	assert (pDispatcher->endpoint("subscriber1") == "endpoint3");

	// The subscription keeps its owner.
	assert (refused([&]() { pDispatcher->subscribe("subscriber1", "endpoint2", 0, pOwnerB); }));

	pDispatcher->unsubscribe("subscriber1");
	assert (pDispatcher->tryUnsubscribe("subscriber2"));
	assert (pDispatcher->subscribers() == 0);
}


void EventDispatcherTest::testSubscriptionOfGoneOwnerGetsNoTransport()
{
	Poco::AutoPtr<Dispatcher> pDispatcher = new Dispatcher;
	Owner::Ptr pGoneOwner = new Owner;
	Owner::Ptr pOwner = new Owner;
	pDispatcher->subscribe("subscriber1", "endpoint1", 0, pGoneOwner);
	pDispatcher->subscribe("subscriber2", "endpoint1", 0, pOwner);
	pDispatcher->subscribe("subscriber3", "endpoint1");
	pGoneOwner->leave();

	assert (refused<Poco::NotFoundException>([&]() { static_cast<void>(pDispatcher->hasAttribute("subscriber1", std::string())); }));
	// The others get as far as the creation of their Transport, for which the protocol of the test has no factory.
	assert (refused<Poco::RemotingNG::UnknownTransportException>([&]() { static_cast<void>(pDispatcher->hasAttribute("subscriber2", std::string())); }));
	assert (refused<Poco::RemotingNG::UnknownTransportException>([&]() { static_cast<void>(pDispatcher->hasAttribute("subscriber3", std::string())); }));
}


void EventDispatcherTest::testOwnerCreatesEventTransport()
{
	Poco::AutoPtr<Dispatcher> pDispatcher = new Dispatcher;
	TransportOwner::Ptr pOwner = new TransportOwner;
	pDispatcher->subscribe("subscriber1", "endpoint1", 0, pOwner);

	const Poco::RemotingNG::Transport* pTransport = pDispatcher->transport("subscriber1");
	assert (pOwner->lastTransport() != nullptr);
	assert (pTransport == pOwner->lastTransport());
	assert (pOwner->lastTransport()->endPoint() == "endpoint1");
}


void EventDispatcherTest::testTransportOfPreviousOwnerReplaced()
{
	Poco::AutoPtr<Dispatcher> pDispatcher = new Dispatcher;
	TransportOwner::Ptr pOwnerA = new TransportOwner;
	TransportOwner::Ptr pOwnerB = new TransportOwner;
	pDispatcher->subscribe("subscriber1", "endpoint1", 0, pOwnerA);
	pDispatcher->setAttribute("subscriber1", "name", "value");
	pOwnerA->leave();
	pOwnerA->yield();

	pDispatcher->subscribe("subscriber1", "endpoint2", 0, pOwnerB);
	const Poco::RemotingNG::Transport* pTransport = pDispatcher->transport("subscriber1");
	const Poco::RemotingNG::Transport* pTransportB = pOwnerB->lastTransport();
	assert (pTransportB != nullptr);
	assert (pTransport == pTransportB);
	assert (pTransportB->endPoint() == "endpoint2");
	assert (pDispatcher->getAttribute("subscriber1", "name", "") == "value");

	// The owner does not change: its Transport is kept, at the new endpoint.
	pDispatcher->subscribe("subscriber1", "endpoint3", 0, pOwnerB);
	assert (pDispatcher->transport("subscriber1") == pTransportB);
	assert (pTransportB->endPoint() == "endpoint3");
}


void EventDispatcherTest::testChangeWithoutOwnerKeepsOwnersTransport()
{
	Poco::AutoPtr<Dispatcher> pDispatcher = new Dispatcher;
	TransportOwner::Ptr pOwner = new TransportOwner;
	pDispatcher->subscribe("subscriber1", "endpoint1", 0, pOwner);
	static_cast<void>(pDispatcher->transport("subscriber1"));
	const Poco::RemotingNG::Transport* pTransport = pOwner->lastTransport();
	assert (pTransport != nullptr);

	pDispatcher->subscribe("subscriber1", "endpoint2");
	assert (pDispatcher->transport("subscriber1") == pTransport);
	assert (pTransport->endPoint() == "endpoint2");
}


void EventDispatcherTest::testOwnerWithoutTransportGetsFactoryTransport()
{
	const FactoryRegistration registration;
	Poco::AutoPtr<Dispatcher> pDispatcher = new Dispatcher;
	TransportOwner::Ptr pOwnerA = new TransportOwner;
	Owner::Ptr pOwnerB = new Owner;
	pDispatcher->subscribe("subscriber1", "endpoint1", 0, pOwnerA);
	pDispatcher->setAttribute("subscriber1", "name", "value");
	const Poco::RemotingNG::Transport* pTransportA = pDispatcher->transport("subscriber1");
	pOwnerA->leave();
	pOwnerA->yield();

	pDispatcher->subscribe("subscriber1", "endpoint2", 0, pOwnerB);
	assert (pDispatcher->transport("subscriber1") != pTransportA);
	assert (pDispatcher->transport("subscriber1")->endPoint() == "endpoint2");
	assert (pDispatcher->getAttribute("subscriber1", "name", "") == "value");
}


void EventDispatcherTest::testOwnerTakesOverSubscriptionWithoutOwner()
{
	const FactoryRegistration registration;
	Poco::AutoPtr<Dispatcher> pDispatcher = new Dispatcher;
	TransportOwner::Ptr pOwner = new TransportOwner;
	pDispatcher->subscribe("subscriber1", "endpoint1");
	pDispatcher->setAttribute("subscriber1", "name", "value");

	pDispatcher->subscribe("subscriber1", "endpoint2", 0, pOwner);
	const Poco::RemotingNG::Transport* pTransport = pDispatcher->transport("subscriber1");
	assert (pOwner->lastTransport() != nullptr);
	assert (pTransport == pOwner->lastTransport());
	assert (pOwner->lastTransport()->endPoint() == "endpoint2");
	assert (pDispatcher->getAttribute("subscriber1", "name", "") == "value");
}


void EventDispatcherTest::testSubscriberAttributes()
{
	Poco::AutoPtr<Dispatcher> pDispatcher = new Dispatcher;
	TransportOwner::Ptr pOwnerA = new TransportOwner;
	TransportOwner::Ptr pOwnerB = new TransportOwner;
	pDispatcher->subscribe("subscriber1", "endpoint1", 0, pOwnerA);

	pDispatcher->setAttribute("subscriber1", "name", "value");
	assert (pDispatcher->getAttribute("subscriber1", "name", "") == "value");
	assert (pDispatcher->hasAttribute("subscriber1", "name"));
	assert (pDispatcher->getAttribute("subscriber1", "missing", "default") == "default");
	pDispatcher->setAttribute("subscriber1", "removed", "value");
	pDispatcher->removeAttribute("subscriber1", "removed");
	assert (!pDispatcher->hasAttribute("subscriber1", "removed"));

	assert (refused<Poco::NotFoundException>([&]() { pDispatcher->setAttribute("unknown", "name", "value"); }));
	assert (refused<Poco::NotFoundException>([&]() { static_cast<void>(pDispatcher->getAttribute("unknown", "name", "")); }));
	assert (refused<Poco::NotFoundException>([&]() { static_cast<void>(pDispatcher->hasAttribute("unknown", "name")); }));
	assert (refused<Poco::NotFoundException>([&]() { pDispatcher->removeAttribute("unknown", "name"); }));

	// An attribute set after a change of the owner, before any event, goes to the Transport of the new owner.
	pOwnerA->leave();
	pOwnerA->yield();
	pDispatcher->subscribe("subscriber1", "endpoint2", 0, pOwnerB);
	pDispatcher->setAttribute("subscriber1", "other", "x");
	assert (pOwnerB->lastTransport() != nullptr);
	assert (pOwnerB->lastTransport()->getAttribute("name", "") == "value");
	assert (pOwnerB->lastTransport()->getAttribute("other", "") == "x");
}


CppUnit::Test* EventDispatcherTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("EventDispatcherTest");

	CppUnit_addTest(pSuite, EventDispatcherTest, testTrySubscribe);
	CppUnit_addTest(pSuite, EventDispatcherTest, testTryUnsubscribe);
	CppUnit_addTest(pSuite, EventDispatcherTest, testSubscriptionKeptFromOtherOwner);
	CppUnit_addTest(pSuite, EventDispatcherTest, testOwnerChangesSubscription);
	CppUnit_addTest(pSuite, EventDispatcherTest, testSubscriptionTakenWhenOwnerYields);
	CppUnit_addTest(pSuite, EventDispatcherTest, testExpiredSubscriptionTaken);
	CppUnit_addTest(pSuite, EventDispatcherTest, testSubscriptionWithoutOwnerTaken);
	CppUnit_addTest(pSuite, EventDispatcherTest, testChangeWithoutOwnerUnchecked);
	CppUnit_addTest(pSuite, EventDispatcherTest, testSubscriptionOfGoneOwnerGetsNoTransport);
	CppUnit_addTest(pSuite, EventDispatcherTest, testOwnerCreatesEventTransport);
	CppUnit_addTest(pSuite, EventDispatcherTest, testTransportOfPreviousOwnerReplaced);
	CppUnit_addTest(pSuite, EventDispatcherTest, testChangeWithoutOwnerKeepsOwnersTransport);
	CppUnit_addTest(pSuite, EventDispatcherTest, testOwnerWithoutTransportGetsFactoryTransport);
	CppUnit_addTest(pSuite, EventDispatcherTest, testOwnerTakesOverSubscriptionWithoutOwner);
	CppUnit_addTest(pSuite, EventDispatcherTest, testSubscriberAttributes);

	return pSuite;
}
