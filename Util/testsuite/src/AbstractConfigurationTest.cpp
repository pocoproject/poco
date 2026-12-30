//
// AbstractConfigurationTest.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "AbstractConfigurationTest.h"
#include "CppUnit/TestCaller.h"
#include "Poco/Util/MapConfiguration.h"
#include "Poco/AutoPtr.h"
#include "Poco/Exception.h"
#include "Poco/Delegate.h"
#include "Poco/NumberFormatter.h"
#include "Poco/Types.h"
#include <algorithm>
#include <limits>
#include <string>


using Poco::Util::AbstractConfiguration;
using Poco::Util::MapConfiguration;
using Poco::NumberFormatter;
using Poco::AutoPtr;
using Poco::Int16;
using Poco::Int64;
using Poco::UInt16;
using Poco::UInt64;


namespace
{
	std::string repeat(const std::string& text, int count)
	{
		std::string result;
		for (int i = 0; i < count; ++i) result += text;
		return result;
	}
}


AbstractConfigurationTest::AbstractConfigurationTest(const std::string& name): CppUnit::TestCase(name)
{
}


AbstractConfigurationTest::~AbstractConfigurationTest() = default;


void AbstractConfigurationTest::testHasProperty()
{
	AutoPtr<AbstractConfiguration> pConf = createConfiguration();

	assertTrue (pConf->hasProperty("prop1"));
	assertTrue (pConf->hasProperty("prop2"));
	assertTrue (pConf->hasProperty("prop3.string1"));
	assertTrue (!pConf->hasProperty("prop3.string3"));
	assertTrue (!pConf->hasProperty("foobar"));
}


void AbstractConfigurationTest::testGetString()
{
	AutoPtr<AbstractConfiguration> pConf = createConfiguration();

	assertTrue (pConf->getString("prop1") == "foo");
	assertTrue (pConf->getString("prop2") == "bar");
	assertTrue (pConf->getString("prop3.string1") == "foo");
	assertTrue (pConf->getString("prop3.string2") == "bar");
	assertTrue (pConf->getString("ref1") == "foobar");
	assertTrue (pConf->getRawString("ref1") == "${prop3.string1}${prop3.string2}");

	try
	{
		std::string res = pConf->getString("foo");
		fail("nonexistent property - must throw");
	}
	catch (Poco::NotFoundException&)
	{
	}

	assertTrue (pConf->getString("prop1", "FOO") == "foo");
	assertTrue (pConf->getString("prop2", "BAR") == "bar");
	assertTrue (pConf->getString("prop3.string1", "FOO") == "foo");
	assertTrue (pConf->getString("prop3.string2", "BAR") == "bar");
	assertTrue (pConf->getString("prop3.string3", "FOOBAR") == "FOOBAR");
}


void AbstractConfigurationTest::testGetInt()
{
	AutoPtr<AbstractConfiguration> pConf = createConfiguration();

	assertTrue (pConf->getInt("prop4.int1") == 42);
	assertTrue (pConf->getInt("prop4.int2") == -42);
	assertTrue (pConf->getInt("prop4.hex") == 0x1f);
	assertTrue (pConf->getUInt("prop4.hex") == 0x1f);
	assertTrue (pConf->getInt("ref2") == 42);

	try
	{
		static_cast<void>(pConf->getInt("prop1"));
		fail("not a number - must throw");
	}
	catch (Poco::SyntaxException&)
	{
	}

	assertTrue (pConf->getInt("prop4.int1", 100) == 42);
	assertTrue (pConf->getInt("prop4.int2", 100) == -42);
	assertTrue (pConf->getInt("prop4.int3", 100) == 100);
}


void AbstractConfigurationTest::testGetInt16()
{
	AutoPtr<AbstractConfiguration> pConf = createConfiguration();

	assertTrue (pConf->getInt16("prop4.int1") == 42);
	assertTrue (pConf->getInt16("prop4.int2") == -42);
	assertTrue (pConf->getInt16("prop4.hex") == 0x1f);
	assertTrue (pConf->getUInt16("prop4.hex") == 0x1f);
	assertTrue (pConf->getInt16("ref2") == 42);
	
	try
	{
		static_cast<void>(pConf->getInt16("prop1"));
		fail("not a number - must throw");
	}
	catch (Poco::SyntaxException&)
	{
	}

	try
	{
		static_cast<void>(pConf->getInt16("prop4.notint16"));
		fail("too big for UInt16 - must throw");
	}
	catch (Poco::RangeException&)
	{
	}

	try
	{
		static_cast<void>(pConf->getUInt16("prop4.notuint16"));
		fail("too big for UInt16 - must throw");
	}
	catch (Poco::RangeException&)
	{
	}

	assertTrue (pConf->getInt16("prop4.int1", 100) == 42);
	assertTrue (pConf->getInt16("prop4.int2", 100) == -42);
	assertTrue (pConf->getInt16("prop4.int3", 100) == 100);
}


void AbstractConfigurationTest::testGetInt64()
{
#if defined(POCO_HAVE_INT64)
	AutoPtr<AbstractConfiguration> pConf = createConfiguration();

	assertTrue (pConf->getInt64("prop4.bigint1") == std::numeric_limits<Int64>::max());
	assertTrue (pConf->getInt64("prop4.bigint2") == std::numeric_limits<Int64>::min());
	assertTrue (pConf->getUInt64("prop4.biguint") == std::numeric_limits<UInt64>::max());
	assertTrue (pConf->getInt64("prop4.hex") == 0x1f);
	assertTrue (pConf->getUInt64("prop4.hex") == 0x1f);
	assertTrue (pConf->getInt64("ref2") == 42);

	try
	{
		static_cast<void>(pConf->getInt64("prop1"));
		fail("not a number - must throw");
	}
	catch (Poco::SyntaxException&)
	{
	}

	assertTrue (pConf->getInt64("prop4.bigint1", 100) == std::numeric_limits<Int64>::max());
	assertTrue (pConf->getInt64("prop4.bigint2", 100) == std::numeric_limits<Int64>::min());
	assertTrue (pConf->getUInt64("prop4.biguint", 100) == std::numeric_limits<UInt64>::max());
#endif
}


void AbstractConfigurationTest::testGetDouble()
{
	AutoPtr<AbstractConfiguration> pConf = createConfiguration();

	assertTrue (pConf->getDouble("prop4.double1") == 1);
	assertTrue (pConf->getDouble("prop4.double2") == -1.5);

	try
	{
		static_cast<void>(pConf->getDouble("prop1"));
		fail("not a number - must throw");
	}
	catch (Poco::SyntaxException&)
	{
	}

	assertTrue (pConf->getDouble("prop4.double1", 123.5) == 1);
	assertTrue (pConf->getDouble("prop4.double2", 123.5) == -1.5);
	assertTrue (pConf->getDouble("prop4.double3", 123.5) == 123.5);
}


void AbstractConfigurationTest::testGetBool()
{
	AutoPtr<AbstractConfiguration> pConf = createConfiguration();

	assertTrue (pConf->getBool("prop4.bool1"));
	assertTrue (!pConf->getBool("prop4.bool2"));
	assertTrue (pConf->getBool("prop4.bool3"));
	assertTrue (!pConf->getBool("prop4.bool4"));
	assertTrue (pConf->getBool("prop4.bool5"));
	assertTrue (!pConf->getBool("prop4.bool6"));
	assertTrue (pConf->getBool("prop4.bool7"));
	assertTrue (!pConf->getBool("prop4.bool8"));

	try
	{
		static_cast<void>(pConf->getBool("prop1"));
		fail("not a boolean - must throw");
	}
	catch (Poco::SyntaxException&)
	{
	}

	assertTrue (pConf->getBool("prop4.bool1", false));
	assertTrue (!pConf->getBool("prop4.bool2", true));
	assertTrue (pConf->getBool("prop4.boolx", true));
	assertTrue (!pConf->getBool("prop4.booly", false));
}


void AbstractConfigurationTest::testExpand()
{
	AutoPtr<AbstractConfiguration> pConf = createConfiguration();

	assertTrue (pConf->getString("ref1") == "foobar");
	assertTrue (pConf->getInt("ref2") == 42);

	try
	{
		static_cast<void>(pConf->getString("ref3"));
		fail("circular reference - must throw");
	}
	catch (Poco::CircularReferenceException&)
	{
	}

	assertTrue (pConf->getString("ref5") == "${refx}");
	assertTrue (pConf->getString("ref6") == "${refx}");

	assertTrue (pConf->expand("answer=${prop4.int1}") == "answer=42");
	assertTrue (pConf->expand("bool5='${prop4.bool5}'") == "bool5='Yes'");
	assertTrue (pConf->expand("undef='${undef}'") == "undef='${undef}'");
	assertTrue (pConf->expand("deep='${ref1}'") == "deep='foobar'");
	assertTrue (pConf->expand("deep='${ref7}'") == "deep='foobar'");

	assertTrue (pConf->getString("dollar.atend") == "foo$");
	assertTrue (pConf->getString("dollar.middle") == "foo$bar");

	assertTrue (pConf->expand("default=${undefined:-default value}") == "default=default value");
	assertTrue (pConf->expand("default=${undefined:-}") == "default=");
	try
	{
		assertTrue (pConf->expand("default=${undefined:value}") == "default=${undefined:value}");
		assertTrue (pConf->expand("default:${undefined::value}") == "default:${undefined::value}");
	}
	catch (Poco::PathSyntaxException&)
	{
		// Note: This will result in an invalid path (on Windows), throwing an exception which can be safely ignored.
	}
}


void AbstractConfigurationTest::testExpandReferenceLimit()
{
	constexpr int MAX_RESOLVED_REFERENCES = 1000;
	constexpr std::size_t MAX_EXPANDED_SIZE = 1024*1024;
	constexpr int FAN_OUT = 10;
	constexpr int UNRESOLVED_REFERENCES = 2000;
	constexpr std::size_t LARGE_VALUE_SIZE = 600*1024;
	constexpr std::size_t RAW_VALUE_SIZE = 2*1024*1024;
	constexpr std::size_t UNIT_SIZE = 1000;
	constexpr int UNIT_COUNT = 600;

	AutoPtr<AbstractConfiguration> pConf = createConfiguration();

	// Each level references the level below FAN_OUT times; without the limit,
	// reading level 4 would resolve 10 + 100 + 1000 + 10000 references.
	pConf->setString("fanout.level0", "x");
	pConf->setString("fanout.level1", repeat("${fanout.level0}", FAN_OUT));
	pConf->setString("fanout.level2", repeat("${fanout.level1}", FAN_OUT));
	pConf->setString("fanout.level3", repeat("${fanout.level2}", FAN_OUT));
	pConf->setString("fanout.level4", repeat("${fanout.level3}", FAN_OUT));
	try
	{
		static_cast<void>(pConf->getString("fanout.level4"));
		fail("too many resolved references - must throw");
	}
	catch (Poco::CircularReferenceException&)
	{
	}
	try
	{
		static_cast<void>(pConf->expand("${fanout.level4}"));
		fail("too many resolved references - must throw");
	}
	catch (Poco::CircularReferenceException&)
	{
	}

	// One value with MAX_RESOLVED_REFERENCES references to a leaf resolves
	// exactly the limit; one more reference exceeds it.
	pConf->setString("limit.leaf", "x");
	pConf->setString("limit.max", repeat("${limit.leaf}", MAX_RESOLVED_REFERENCES));
	pConf->setString("limit.over", repeat("${limit.leaf}", MAX_RESOLVED_REFERENCES + 1));
	assertTrue (pConf->getString("limit.max") == std::string(MAX_RESOLVED_REFERENCES, 'x'));
	try
	{
		static_cast<void>(pConf->getString("limit.over"));
		fail("too many resolved references - must throw");
	}
	catch (Poco::CircularReferenceException&)
	{
	}

	// Unresolved references and defaults in the value itself are not counted.
	const std::string unresolved = repeat("${limit.missing}", UNRESOLVED_REFERENCES);
	assertTrue (pConf->expand(unresolved) == unresolved);
	assertTrue (pConf->expand(repeat("${limit.missing:-x}", UNRESOLVED_REFERENCES)) == std::string(UNRESOLVED_REFERENCES, 'x'));

	// The text that references add to a value is limited to 1 MiB. It is counted
	// once, however deep the references are nested, so a value that only refers to
	// another one expands like that one. The literal text of a value is not counted.
	const std::string large(LARGE_VALUE_SIZE, 'x');
	pConf->setString("size.leaf", large);
	pConf->setString("size.once", "${size.leaf}");
	pConf->setString("size.aliasonce", "${size.once}");
	pConf->setString("size.twice", "${size.leaf}${size.leaf}");
	pConf->setString("size.aliastwice", "${size.twice}");
	pConf->setString("size.unit", std::string(UNIT_SIZE, 'x'));
	pConf->setString("size.units", repeat("${size.unit}", UNIT_COUNT));
	pConf->setString("size.aliasunits", "${size.units}");
	pConf->setString("size.raw", std::string(RAW_VALUE_SIZE, 'x'));
	pConf->setString("size.aliasraw", "${size.raw}");
	pConf->setString("size.rest", std::string(MAX_EXPANDED_SIZE - LARGE_VALUE_SIZE, 'x'));
	pConf->setString("size.exact", "${size.leaf}${size.rest}");
	pConf->setString("size.aliasexact", "${size.exact}");
	pConf->setString("size.byte", "x");
	pConf->setString("size.overbyone", "${size.exact}${size.byte}");
	assertTrue (pConf->getString("size.once") == large);
	assertTrue (pConf->getString("size.aliasonce") == large);
	assertTrue (pConf->getString("size.units").size() == UNIT_SIZE*UNIT_COUNT);
	assertTrue (pConf->getString("size.aliasunits").size() == UNIT_SIZE*UNIT_COUNT);
	assertTrue (pConf->getString("size.raw").size() == RAW_VALUE_SIZE);
	assertTrue (pConf->getString("size.exact").size() == MAX_EXPANDED_SIZE);
	assertTrue (pConf->getString("size.aliasexact").size() == MAX_EXPANDED_SIZE);
	for (const char* key: {"size.twice", "size.aliastwice", "size.aliasraw", "size.overbyone"})
	{
		try
		{
			static_cast<void>(pConf->getString(key));
			fail("expanded value too long - must throw");
		}
		catch (Poco::CircularReferenceException&)
		{
			fail("the size limit is not a circular reference");
		}
		catch (Poco::DataException&)
		{
		}
	}

	// The configuration stays usable after the exception: reading depth.9
	// nests MAX_REFERENCE_DEPTH expansions, the most the depth limit allows.
	assertTrue (pConf->getString("prop1") == "foo");
	pConf->setString("depth.0", "x");
	for (int i = 0; i < MAX_REFERENCE_DEPTH - 1; ++i)
	{
		pConf->setString("depth." + std::to_string(i + 1), "${depth." + std::to_string(i) + "}");
	}
	assertTrue (pConf->getString("depth." + std::to_string(MAX_REFERENCE_DEPTH - 1)) == "x");
}


void AbstractConfigurationTest::testExpandUnresolvedReferenceLimit()
{
	constexpr int MAX_UNRESOLVED_REFERENCES = 10000;

	AutoPtr<AbstractConfiguration> pConf = createConfiguration();

	pConf->setString("unresolved.one", "${unresolved.missing}");
	pConf->setString("unresolved.half", repeat("${unresolved.missing}", MAX_UNRESOLVED_REFERENCES/2));
	pConf->setString("unresolved.max", "${unresolved.half}${unresolved.half}");
	pConf->setString("unresolved.over", "${unresolved.max}${unresolved.one}");
	pConf->setString("default.one", "${default.missing:-x}");
	pConf->setString("default.half", repeat("${default.missing:-x}", MAX_UNRESOLVED_REFERENCES/2));
	pConf->setString("default.max", "${default.half}${default.half}");
	pConf->setString("default.over", "${default.max}${default.one}");
	assertTrue (pConf->getString("unresolved.max") == repeat("${unresolved.missing}", MAX_UNRESOLVED_REFERENCES));
	assertTrue (pConf->getString("default.max") == std::string(MAX_UNRESOLVED_REFERENCES, 'x'));
	for (const char* key: {"unresolved.over", "default.over"})
	{
		try
		{
			static_cast<void>(pConf->getString(key));
			fail("too many unresolved references - must throw");
		}
		catch (Poco::CircularReferenceException&)
		{
		}
	}

	// References in the value itself are not limited.
	const std::string unresolved = repeat("${unresolved.missing}", MAX_UNRESOLVED_REFERENCES + 1);
	pConf->setString("unresolved.own", unresolved);
	assertTrue (pConf->getString("unresolved.own") == unresolved);
	assertTrue (pConf->expand(unresolved + "${unresolved.max}").size() == unresolved.size() + pConf->getString("unresolved.max").size());
}


void AbstractConfigurationTest::testExpandReferencedTextLimit()
{
	constexpr std::size_t MAX_PARSED_SIZE = 2*1024*1024;
	constexpr int REFERENCE_COUNT = 64;
	constexpr std::size_t VALUE_SIZE = MAX_PARSED_SIZE/REFERENCE_COUNT;

	AutoPtr<AbstractConfiguration> pConf = createConfiguration();

	// The text of a referenced value counts also where it is not part of the result.
	const std::string prefix("${text.empty:-");
	pConf->setString("text.empty", "");
	pConf->setString("text.unused", prefix + std::string(VALUE_SIZE - prefix.size() - 1, 'x') + "}");
	pConf->setString("text.byte", "x");
	pConf->setString("text.max", repeat("${text.unused}", REFERENCE_COUNT));
	pConf->setString("text.over", repeat("${text.unused}", REFERENCE_COUNT) + "${text.byte}");
	assertTrue (pConf->getString("text.max").empty());
	try
	{
		static_cast<void>(pConf->getString("text.over"));
		fail("referenced values too long - must throw");
	}
	catch (Poco::CircularReferenceException&)
	{
		fail("the text limit is not a circular reference");
	}
	catch (Poco::DataException&)
	{
	}
	assertTrue (pConf->getString("text.byte") == "x");

	// A cycle through a long value reaches the text limit before the depth limit.
	constexpr std::size_t LONG_VALUE_SIZE = 300*1024;
	pConf->setString("text.shortcycle", "${text.shortcycle}");
	pConf->setString("text.longcycle", std::string(LONG_VALUE_SIZE, 'x') + "${text.longcycle}");
	try
	{
		static_cast<void>(pConf->getString("text.shortcycle"));
		fail("circular reference - must throw");
	}
	catch (Poco::CircularReferenceException&)
	{
	}
	try
	{
		static_cast<void>(pConf->getString("text.longcycle"));
		fail("referenced values too long - must throw");
	}
	catch (Poco::CircularReferenceException&)
	{
		fail("the text limit is not a circular reference");
	}
	catch (Poco::DataException&)
	{
	}

	// A reference that is nested too deep is reported before the length of its value.
	pConf->setString("text.level0", std::string(MAX_PARSED_SIZE + 1, 'x'));
	for (int i = 0; i < MAX_REFERENCE_DEPTH; ++i)
	{
		pConf->setString("text.level" + std::to_string(i + 1), "${text.level" + std::to_string(i) + "}");
	}
	try
	{
		static_cast<void>(pConf->getString("text.level" + std::to_string(MAX_REFERENCE_DEPTH)));
		fail("too many nested references - must throw");
	}
	catch (Poco::CircularReferenceException&)
	{
	}
	try
	{
		static_cast<void>(pConf->getString("text.level" + std::to_string(MAX_REFERENCE_DEPTH - 1)));
		fail("referenced values too long - must throw");
	}
	catch (Poco::CircularReferenceException&)
	{
		fail("the text limit is not a circular reference");
	}
	catch (Poco::DataException&)
	{
	}
}


void AbstractConfigurationTest::testSetString()
{
	AutoPtr<AbstractConfiguration> pConf = createConfiguration();

	pConf->setString("set.string1", "foobar");
	pConf->setString("set.string2", "");
	assertTrue (pConf->getString("set.string1") == "foobar");
	assertTrue (pConf->getString("set.string2") == "");
}

void AbstractConfigurationTest::testSetInt()
{
	AutoPtr<AbstractConfiguration> pConf = createConfiguration();

	pConf->setInt("set.int1", 42);
	pConf->setInt("set.int2", -100);
	pConf->setInt("set.uint", 42U);
	assertTrue (pConf->getInt("set.int1") == 42);
	assertTrue (pConf->getInt("set.int2") == -100);
	assertTrue (pConf->getInt("set.uint") == 42U);
}


void AbstractConfigurationTest::testSetInt64()
{
#if defined(POCO_HAVE_INT64)
	AutoPtr<AbstractConfiguration> pConf = createConfiguration();

	pConf->setInt64("set.bigint1", std::numeric_limits<Int64>::max());
	pConf->setInt64("set.bigint2", std::numeric_limits<Int64>::min());
	pConf->setInt64("set.biguint", std::numeric_limits<UInt64>::max());

	assertTrue (pConf->getInt64("set.bigint1") == std::numeric_limits<Int64>::max());
	assertTrue (pConf->getInt64("set.bigint2") == std::numeric_limits<Int64>::min());
	assertTrue (pConf->getInt64("set.biguint") == std::numeric_limits<UInt64>::max());
#endif //defined(POCO_HAVE_INT64)
}


void AbstractConfigurationTest::testSetDouble()
{
	AutoPtr<AbstractConfiguration> pConf = createConfiguration();

	pConf->setDouble("set.double1", 1.5);
	pConf->setDouble("set.double2", -1.5);
	assertTrue (pConf->getDouble("set.double1") == 1.5);
	assertTrue (pConf->getDouble("set.double2") == -1.5);
}


void AbstractConfigurationTest::testSetBool()
{
	AutoPtr<AbstractConfiguration> pConf = createConfiguration();

	pConf->setBool("set.bool1", true);
	pConf->setBool("set.bool2", false);
	assertTrue (pConf->getBool("set.bool1"));
	assertTrue (!pConf->getBool("set.bool2"));
}


void AbstractConfigurationTest::testChangeEvents()
{
	AutoPtr<AbstractConfiguration> pConf = createConfiguration();

	pConf->propertyChanging += Poco::delegate(this, &AbstractConfigurationTest::onPropertyChanging);
	pConf->propertyChanged += Poco::delegate(this, &AbstractConfigurationTest::onPropertyChanged);

	pConf->setString("set.string1", "foobar");
	assertTrue (_changingKey == "set.string1");
	assertTrue (_changingValue == "foobar");
	assertTrue (_changedKey == "set.string1");
	assertTrue (_changedValue == "foobar");

	pConf->setInt("set.int1", 42);
	assertTrue (_changingKey == "set.int1");
	assertTrue (_changingValue == "42");
	assertTrue (_changedKey == "set.int1");
	assertTrue (_changedValue == "42");

	pConf->setDouble("set.double1", 1.5);
	assertTrue (_changingKey == "set.double1");
	assertTrue (_changingValue == "1.5");
	assertTrue (_changedKey == "set.double1");
	assertTrue (_changedValue == "1.5");

	pConf->setBool("set.bool1", true);
	assertTrue (_changingKey == "set.bool1");
	assertTrue (_changingValue == "true");
	assertTrue (_changedKey == "set.bool1");
	assertTrue (_changedValue == "true");

	_changingCount = 0;
	_changedCount = 0;
	pConf->setUInt("set.uint1", 42);
	assertEqual (1, _changingCount);
	assertEqual (1, _changedCount);
	assertTrue (_changedValue == "42");
}


void AbstractConfigurationTest::testRemoveEvents()
{
	AutoPtr<AbstractConfiguration> pConf = createConfiguration();

	pConf->propertyRemoving += Poco::delegate(this, &AbstractConfigurationTest::onPropertyRemoving);
	pConf->propertyRemoved += Poco::delegate(this, &AbstractConfigurationTest::onPropertyRemoved);

	pConf->remove("prop4.bool1");
	assertTrue (_removingKey == "prop4.bool1");
	assertTrue (_removedKey == "prop4.bool1");
}


void AbstractConfigurationTest::testKeys()
{
	AutoPtr<AbstractConfiguration> pConf = createConfiguration();

	AbstractConfiguration::Keys keys;
	pConf->keys(keys);
	assertTrue (keys.size() == 13);
	assertTrue (std::find(keys.begin(), keys.end(), "prop1") != keys.end());
	assertTrue (std::find(keys.begin(), keys.end(), "prop2") != keys.end());
	assertTrue (std::find(keys.begin(), keys.end(), "prop3") != keys.end());
	assertTrue (std::find(keys.begin(), keys.end(), "prop4") != keys.end());
	assertTrue (std::find(keys.begin(), keys.end(), "ref1") != keys.end());
	assertTrue (std::find(keys.begin(), keys.end(), "ref2") != keys.end());
	assertTrue (std::find(keys.begin(), keys.end(), "ref3") != keys.end());
	assertTrue (std::find(keys.begin(), keys.end(), "ref4") != keys.end());
	assertTrue (std::find(keys.begin(), keys.end(), "ref5") != keys.end());
	assertTrue (std::find(keys.begin(), keys.end(), "ref6") != keys.end());
	assertTrue (std::find(keys.begin(), keys.end(), "ref7") != keys.end());
	assertTrue (std::find(keys.begin(), keys.end(), "dollar") != keys.end());

	pConf->keys("prop1", keys);
	assertTrue (keys.empty());

	pConf->keys("prop3", keys);
	assertTrue (keys.size() == 2);
	assertTrue (std::find(keys.begin(), keys.end(), "string1") != keys.end());
	assertTrue (std::find(keys.begin(), keys.end(), "string2") != keys.end());

	assertTrue (!pConf->hasProperty("nonexistent.sub"));
	pConf->keys("nonexistent.sub", keys);
	assertTrue (keys.empty());
}


void AbstractConfigurationTest::testRemove()
{
	AutoPtr<AbstractConfiguration> pConf = createConfiguration();
	AbstractConfiguration::Keys keys;

	assertTrue (pConf->hasProperty("prop1"));
	assertTrue (pConf->hasProperty("prop4.bool1"));
	assertTrue (pConf->hasProperty("prop4.bool2"));
	assertTrue (pConf->hasProperty("prop4.bool3"));
	pConf->keys(keys);
	assertTrue (keys.size() == 13);
	pConf->keys("prop4", keys);
	assertTrue (keys.size() == 19);

	pConf->remove("prop4.bool1");
	assertTrue (!pConf->hasProperty("prop4.bool1"));
	assertTrue (pConf->hasProperty("prop4.bool2"));
	assertTrue (pConf->hasProperty("prop4.bool3"));
	pConf->keys(keys);
	assertTrue (keys.size() == 13);
	pConf->keys("prop4", keys);
	assertTrue (keys.size() == 18);

	pConf->remove("prop4");
	assertTrue (!pConf->hasProperty("prop4.bool1"));
	assertTrue (!pConf->hasProperty("prop4.bool2"));
	assertTrue (!pConf->hasProperty("prop4.bool3"));
	assertTrue (pConf->hasProperty("prop1"));
	pConf->keys(keys);
	assertTrue (keys.size() == 12);
	pConf->keys("prop4", keys);
	assertTrue (keys.size() == 0);

	assertTrue (!pConf->hasProperty("nonexistent.sub.value"));
	pConf->remove("nonexistent.sub.value");
	assertTrue (!pConf->hasProperty("nonexistent.sub.value"));
}


AbstractConfiguration::Ptr AbstractConfigurationTest::createConfiguration() const
{
	AbstractConfiguration::Ptr pConfig = allocConfiguration();

	pConfig->setString("prop1", "foo");
	pConfig->setString("prop2", "bar");
	pConfig->setString("prop3.string1", "foo");
	pConfig->setString("prop3.string2", "bar");
	pConfig->setString("prop4.int1", "42");
	pConfig->setString("prop4.int2", "-42");
	pConfig->setString("prop4.uint", NumberFormatter::format(std::numeric_limits<unsigned>::max()));
	pConfig->setString("prop4.notint16", "32768");
	pConfig->setString("prop4.notuint16", "65536");
#if defined(POCO_HAVE_INT64)
	pConfig->setString("prop4.bigint1", NumberFormatter::format(std::numeric_limits<Int64>::max()));
	pConfig->setString("prop4.bigint2", NumberFormatter::format(std::numeric_limits<Int64>::min()));
	pConfig->setString("prop4.biguint", NumberFormatter::format(std::numeric_limits<UInt64>::max()));
#else /// just to make sure property count is consistent
	pConfig->setString("prop4.bigint1", 0);
	pConfig->setString("prop4.bigint2", 0);
	pConfig->setString("prop4.biguint", 0);
#endif
	pConfig->setString("prop4.hex", "0x1f");
	pConfig->setString("prop4.double1", "1");
	pConfig->setString("prop4.double2", "-1.5");
	pConfig->setString("prop4.bool1", "1");
	pConfig->setString("prop4.bool2", "0");
	pConfig->setString("prop4.bool3", "True");
	pConfig->setString("prop4.bool4", "FALSE");
	pConfig->setString("prop4.bool5", "Yes");
	pConfig->setString("prop4.bool6", "no");
	pConfig->setString("prop4.bool7", "ON");
	pConfig->setString("prop4.bool8", "Off");
	pConfig->setString("prop5.string1", "foo");
	pConfig->setString("prop5.string2", "bar");
	pConfig->setString("prop5.sub1.string1", "FOO");
	pConfig->setString("prop5.sub1.string2", "BAR");
	pConfig->setString("prop5.sub2.string1", "Foo");
	pConfig->setString("prop5.sub2.string2", "Bar");
	pConfig->setString("ref1", "${prop3.string1}${prop3.string2}");
	pConfig->setString("ref2", "${prop4.int1}");
	pConfig->setString("ref3", "${ref4}");
	pConfig->setString("ref4", "${ref3}");
	pConfig->setString("ref5", "${refx}");
	pConfig->setString("ref6", "${refx");
	pConfig->setString("ref7", "${ref1}");
	pConfig->setString("dollar.atend", "foo$");
	pConfig->setString("dollar.middle", "foo$bar");

	return pConfig;
}


void AbstractConfigurationTest::setUp()
{
	_changingKey.clear();
	_changingValue.clear();
	_changedKey.clear();
	_changedValue.clear();
	_removingKey.clear();
	_removedKey.clear();
}


void AbstractConfigurationTest::tearDown()
{
}


void AbstractConfigurationTest::onPropertyChanging(const void*, AbstractConfiguration::KeyValue& kv)
{
	_changingKey   = kv.key();
	_changingValue = kv.value();
	++_changingCount;
}


void AbstractConfigurationTest::onPropertyChanged(const void*, const AbstractConfiguration::KeyValue& kv)
{
	_changedKey   = kv.key();
	_changedValue = kv.value();
	++_changedCount;
}


void AbstractConfigurationTest::onPropertyRemoving(const void*, const std::string& key)
{
	_removingKey = key;
}


void AbstractConfigurationTest::onPropertyRemoved(const void*, const std::string& key)
{
	_removedKey = key;
}

