//
// DynamicFactoryTest.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "DynamicFactoryTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/DynamicFactory.h"
#include "Poco/Exception.h"
#include <memory>


using Poco::DynamicFactory;
using Poco::Instantiator;


namespace
{
	class Base
	{
	public:
		Base() = default;

		virtual ~Base() = default;
	};

	class A: public Base
	{
	};

	class B: public Base
	{
	};

	class Unrelated
	{
	};

	class PrivateClass: public Base
		/// Only its Instantiator creates it. The class is incomplete where it
		/// names and instantiates the Instantiator.
	{
		friend class Instantiator<PrivateClass, Base>;

	public:
		static inline const Instantiator<PrivateClass, Base> instantiator;

	private:
		PrivateClass() = default;
	};

	template <typename T>
	concept IsRegistrableClass = requires (DynamicFactory<Base>& factory) { factory.registerClass<T>("T"); };

	static_assert(IsRegistrableClass<A>);
	static_assert(!IsRegistrableClass<Unrelated>);
}


DynamicFactoryTest::DynamicFactoryTest(const std::string& name): CppUnit::TestCase(name)
{
}


DynamicFactoryTest::~DynamicFactoryTest() = default;


void DynamicFactoryTest::testInstantiatorInClass()
{
	std::unique_ptr<Base> pObject(PrivateClass::instantiator.createInstance());
	assertTrue (dynamic_cast<PrivateClass*>(pObject.get()) != nullptr);
}


void DynamicFactoryTest::testDynamicFactory()
{
	DynamicFactory<Base> dynFactory;

	dynFactory.registerClass<A>("A");
	dynFactory.registerClass<B>("B");

	assertTrue (dynFactory.isClass("A"));
	assertTrue (dynFactory.isClass("B"));

	assertTrue (!dynFactory.isClass("C"));

	std::unique_ptr<A> a(dynamic_cast<A*>(dynFactory.createInstance("A")));
	std::unique_ptr<B> b(dynamic_cast<B*>(dynFactory.createInstance("B")));

	assertNotNull(a.get());
	assertNotNull(b.get());

	try
	{
		dynFactory.registerClass<A>("A");
		fail("already registered - must throw");
	}
	catch (Poco::ExistsException&)
	{
	}

	dynFactory.unregisterClass("B");
	assertTrue (dynFactory.isClass("A"));
	assertTrue (!dynFactory.isClass("B"));

	try
	{
		std::unique_ptr<B> b(dynamic_cast<B*>(dynFactory.createInstance("B")));
		fail("unregistered - must throw");
	}
	catch (Poco::NotFoundException&)
	{
	}
}


void DynamicFactoryTest::setUp()
{
}


void DynamicFactoryTest::tearDown()
{
}


CppUnit::Test* DynamicFactoryTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("DynamicFactoryTest");

	CppUnit_addTest(pSuite, DynamicFactoryTest, testInstantiatorInClass);
	CppUnit_addTest(pSuite, DynamicFactoryTest, testDynamicFactory);

	return pSuite;
}
