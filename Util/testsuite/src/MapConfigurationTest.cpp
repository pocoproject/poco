//
// MapConfigurationTest.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "MapConfigurationTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Util/MapConfiguration.h"
#include "Poco/AutoPtr.h"
#include "Poco/Exception.h"
#include <string>


using Poco::Util::AbstractConfiguration;
using Poco::Util::MapConfiguration;
using Poco::AutoPtr;
using Poco::CircularReferenceException;


namespace
{
	const std::string REENTRANT_PREFIX("reentrant.");

	class ReentrantConfiguration: public MapConfiguration
		/// getRaw() of a key "reentrant.<key>" returns getString("<key>")
		/// of the same configuration.
	{
	protected:
		~ReentrantConfiguration() override = default;

		[[nodiscard]] bool getRaw(const std::string& key, std::string& value) const override
		{
			if (key.starts_with(REENTRANT_PREFIX))
			{
				value = getString(key.substr(REENTRANT_PREFIX.size()));
				return true;
			}
			return MapConfiguration::getRaw(key, value);
		}
	};

	class CountingConfiguration: public MapConfiguration
		/// Counts the getRaw() calls. getRaw() of the key "lookups"
		/// returns the count.
	{
	public:
		[[nodiscard]] int lookups() const
		{
			return _lookups;
		}

	protected:
		~CountingConfiguration() override = default;

		[[nodiscard]] bool getRaw(const std::string& key, std::string& value) const override
		{
			++_lookups;
			if (key == "lookups")
			{
				value = std::to_string(_lookups);
				return true;
			}
			return MapConfiguration::getRaw(key, value);
		}

	private:
		mutable int _lookups = 0;
	};
}


MapConfigurationTest::MapConfigurationTest(const std::string& name): AbstractConfigurationTest(name)
{
}


MapConfigurationTest::~MapConfigurationTest() = default;


void MapConfigurationTest::testClear()
{
	AutoPtr<MapConfiguration> pConf = new MapConfiguration;

	pConf->setString("foo", "bar");
	assertTrue (pConf->hasProperty("foo"));

	pConf->clear();
	assertTrue (!pConf->hasProperty("foo"));
}


void MapConfigurationTest::testReentrantGetRaw()
{
	AutoPtr<ReentrantConfiguration> pConf = new ReentrantConfiguration;

	pConf->setString("loop", "${reentrant.loop}");
	try
	{
		static_cast<void>(pConf->getString("loop"));
		fail("circular reference - must throw");
	}
	catch (CircularReferenceException&)
	{
	}

	// Each nested getString() call counts toward the depth limit: reading
	// chain9 nests ten getString() calls (chain9 to chain0) and works,
	// reading chain10 nests eleven and throws.
	pConf->setString("chain0", "x");
	for (int i = 0; i < MAX_REFERENCE_DEPTH; ++i)
	{
		pConf->setString("chain" + std::to_string(i + 1), "${reentrant.chain" + std::to_string(i) + "}");
	}
	assertTrue (pConf->getString("chain" + std::to_string(MAX_REFERENCE_DEPTH - 1)) == "x");
	try
	{
		static_cast<void>(pConf->getString("chain" + std::to_string(MAX_REFERENCE_DEPTH)));
		fail("too many nested references - must throw");
	}
	catch (CircularReferenceException&)
	{
	}

	// A nested getString() call has its own limit for unresolved references,
	// which does not count the references in the value that it reads.
	constexpr int UNRESOLVED_REFERENCES = 10001;
	std::string many;
	for (int i = 0; i < UNRESOLVED_REFERENCES; ++i) many += "${missing:-x}";
	pConf->setString("many", many);
	assertTrue (pConf->expand("${reentrant.many}") == std::string(UNRESOLVED_REFERENCES, 'x'));
}


void MapConfigurationTest::testExpandLooksUpPropertyOnce()
{
	AutoPtr<CountingConfiguration> pConf = new CountingConfiguration;

	pConf->setString("name", "x");
	pConf->setString("alias", "${name}${missing:-y}");
	const int lookups = pConf->lookups();
	assertTrue (pConf->expand("${name}${name}${missing}${missing:-z}${alias}${alias}") == "xx${missing}zxyxy");
	assertEqual (3, pConf->lookups() - lookups);

	// All occurrences get the same value; the next expansion reads it again.
	const std::string first = pConf->expand("${lookups}");
	const std::string second = pConf->expand("${lookups}");
	assertTrue (first != second);
	pConf->setString("nested", "${lookups}");
	const std::string next = std::to_string(pConf->lookups() + 1);
	assertEqual (next + next + next, pConf->expand("${lookups}${lookups}${nested}"));
}


AbstractConfiguration::Ptr MapConfigurationTest::allocConfiguration() const
{
	return new MapConfiguration;
}


void MapConfigurationTest::setUp()
{
}


void MapConfigurationTest::tearDown()
{
}


CppUnit::Test* MapConfigurationTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("MapConfigurationTest");

	AbstractConfigurationTest_addTests(pSuite, MapConfigurationTest);
	CppUnit_addTest(pSuite, MapConfigurationTest, testClear);
	CppUnit_addTest(pSuite, MapConfigurationTest, testReentrantGetRaw);
	CppUnit_addTest(pSuite, MapConfigurationTest, testExpandLooksUpPropertyOnce);

	return pSuite;
}
