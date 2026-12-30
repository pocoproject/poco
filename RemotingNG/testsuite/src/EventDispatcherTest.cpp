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
	class Dispatcher: public Poco::RemotingNG::EventDispatcher
		/// An EventDispatcher that can be kept busy, as one is that
		/// delivers an event.
	{
	public:
		Dispatcher(): Poco::RemotingNG::EventDispatcher("test")
		{
		}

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
	};


	std::string Dispatcher::endpoint(const std::string& subscriberURI)
	{
		Poco::FastMutex::ScopedLock lock(_mutex);

		const auto it = _subscribers.find(subscriberURI);
		return it != _subscribers.end() ? it->second->endpoint : std::string();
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
		static_cast<void>(pDispatcher->tryUnsubscribe("subscriber1"));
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
	pDispatcher->subscribe("subscriber1", "endpoint1", Poco::Clock(0), pOwnerA);

	assert (refused([&]() { pDispatcher->subscribe("subscriber1", "endpoint2", Poco::Clock(0), pOwnerB); }));
	assert (refused([&]() { pDispatcher->unsubscribe("subscriber1", pOwnerB); }));
	assert (refused([&]() { static_cast<void>(pDispatcher->trySubscribe("subscriber1", "endpoint2", Poco::Clock(0), pOwnerB)); }));
	assert (refused([&]() { static_cast<void>(pDispatcher->tryUnsubscribe("subscriber1", pOwnerB)); }));

	assert (pDispatcher->subscribers() == 1);
	assert (pDispatcher->endpoint("subscriber1") == "endpoint1");
}


void EventDispatcherTest::testOwnerChangesSubscription()
{
	Poco::AutoPtr<Dispatcher> pDispatcher = new Dispatcher;
	Owner::Ptr pOwner = new Owner;
	pDispatcher->subscribe("subscriber1", "endpoint1", Poco::Clock(0), pOwner);

	pDispatcher->subscribe("subscriber1", "endpoint2", Poco::Clock(0), pOwner);
	assert (pDispatcher->endpoint("subscriber1") == "endpoint2");
	assert (pDispatcher->trySubscribe("subscriber1", "endpoint3", Poco::Clock(0), pOwner));
	assert (pDispatcher->endpoint("subscriber1") == "endpoint3");

	pDispatcher->unsubscribe("subscriber1", pOwner);
	assert (pDispatcher->subscribers() == 0);

	pDispatcher->subscribe("subscriber1", "endpoint1", Poco::Clock(0), pOwner);
	assert (pDispatcher->tryUnsubscribe("subscriber1", pOwner));
	assert (pDispatcher->subscribers() == 0);
}


void EventDispatcherTest::testSubscriptionTakenWhenOwnerYields()
{
	Poco::AutoPtr<Dispatcher> pDispatcher = new Dispatcher;
	Owner::Ptr pOwnerA = new Owner;
	Owner::Ptr pOwnerB = new Owner;
	pDispatcher->subscribe("subscriber1", "endpoint1", Poco::Clock(0), pOwnerA);
	pDispatcher->subscribe("subscriber2", "endpoint1", Poco::Clock(0), pOwnerA);
	pOwnerA->yield();

	pDispatcher->subscribe("subscriber1", "endpoint2", Poco::Clock(0), pOwnerB);
	assert (pDispatcher->endpoint("subscriber1") == "endpoint2");
	pDispatcher->unsubscribe("subscriber2", pOwnerB);
	assert (pDispatcher->subscribers() == 1);

	// The subscription belongs to B now, which does not yield.
	assert (refused([&]() { pDispatcher->subscribe("subscriber1", "endpoint1", Poco::Clock(0), pOwnerA); }));
	assert (pDispatcher->endpoint("subscriber1") == "endpoint2");
}


void EventDispatcherTest::testExpiredSubscriptionTaken()
{
	Poco::AutoPtr<Dispatcher> pDispatcher = new Dispatcher;
	Owner::Ptr pOwnerA = new Owner;
	Owner::Ptr pOwnerB = new Owner;
	pDispatcher->subscribe("subscriber1", "endpoint1", expired(), pOwnerA);
	pDispatcher->subscribe("subscriber2", "endpoint1", expired(), pOwnerA);

	pDispatcher->subscribe("subscriber1", "endpoint2", Poco::Clock(0), pOwnerB);
	assert (pDispatcher->endpoint("subscriber1") == "endpoint2");
	pDispatcher->unsubscribe("subscriber2", pOwnerB);
	assert (pDispatcher->subscribers() == 1);

	assert (refused([&]() { pDispatcher->subscribe("subscriber1", "endpoint1", Poco::Clock(0), pOwnerA); }));
}


void EventDispatcherTest::testSubscriptionWithoutOwnerTaken()
{
	Poco::AutoPtr<Dispatcher> pDispatcher = new Dispatcher;
	Owner::Ptr pOwnerA = new Owner;
	Owner::Ptr pOwnerB = new Owner;
	pDispatcher->subscribe("subscriber1", "endpoint1");
	pDispatcher->subscribe("subscriber2", "endpoint1");

	pDispatcher->subscribe("subscriber1", "endpoint2", Poco::Clock(0), pOwnerB);
	assert (pDispatcher->endpoint("subscriber1") == "endpoint2");
	pDispatcher->unsubscribe("subscriber2", pOwnerA);
	assert (pDispatcher->subscribers() == 1);

	assert (refused([&]() { pDispatcher->subscribe("subscriber1", "endpoint1", Poco::Clock(0), pOwnerA); }));
}


void EventDispatcherTest::testChangeWithoutOwnerUnchecked()
{
	Poco::AutoPtr<Dispatcher> pDispatcher = new Dispatcher;
	Owner::Ptr pOwnerA = new Owner;
	Owner::Ptr pOwnerB = new Owner;
	pDispatcher->subscribe("subscriber1", "endpoint1", Poco::Clock(0), pOwnerA);
	pDispatcher->subscribe("subscriber2", "endpoint1", Poco::Clock(0), pOwnerA);

	pDispatcher->subscribe("subscriber1", "endpoint2");
	assert (pDispatcher->endpoint("subscriber1") == "endpoint2");
	assert (pDispatcher->trySubscribe("subscriber1", "endpoint3"));
	assert (pDispatcher->endpoint("subscriber1") == "endpoint3");

	// The subscription keeps its owner.
	assert (refused([&]() { pDispatcher->subscribe("subscriber1", "endpoint2", Poco::Clock(0), pOwnerB); }));

	pDispatcher->unsubscribe("subscriber1");
	assert (pDispatcher->tryUnsubscribe("subscriber2"));
	assert (pDispatcher->subscribers() == 0);
}


void EventDispatcherTest::testSubscriptionOfGoneOwnerGetsNoTransport()
{
	Poco::AutoPtr<Dispatcher> pDispatcher = new Dispatcher;
	Owner::Ptr pGoneOwner = new Owner;
	Owner::Ptr pOwner = new Owner;
	pDispatcher->subscribe("subscriber1", "endpoint1", Poco::Clock(0), pGoneOwner);
	pDispatcher->subscribe("subscriber2", "endpoint1", Poco::Clock(0), pOwner);
	pDispatcher->subscribe("subscriber3", "endpoint1");
	pGoneOwner->leave();

	assert (refused<Poco::NotFoundException>([&]() { static_cast<void>(pDispatcher->attributes("subscriber1")); }));
	// The others get as far as the creation of their Transport, for which the protocol of the test has no factory.
	assert (refused<Poco::RemotingNG::UnknownTransportException>([&]() { static_cast<void>(pDispatcher->attributes("subscriber2")); }));
	assert (refused<Poco::RemotingNG::UnknownTransportException>([&]() { static_cast<void>(pDispatcher->attributes("subscriber3")); }));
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

	return pSuite;
}
