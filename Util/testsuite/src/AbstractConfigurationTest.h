//
// AbstractConfigurationTest.h
//
// Definition of the AbstractConfigurationTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AbstractConfigurationTest_INCLUDED
#define AbstractConfigurationTest_INCLUDED


#include "Poco/Util/Util.h"
#include "CppUnit/TestCase.h"
#include "Poco/AutoPtr.h"
#include "Poco/Util/AbstractConfiguration.h"


class AbstractConfigurationTest: public CppUnit::TestCase
{
public:
	explicit AbstractConfigurationTest(const std::string& name);
	~AbstractConfigurationTest() override;

	void testHasProperty();
	void testGetString();
	void testGetInt();
	void testGetInt16();
	void testGetInt64();
	void testGetDouble();
	void testGetBool();
	void testExpand();
	void testExpandReferenceLimit();
	void testExpandUnresolvedReferenceLimit();
	void testExpandReferencedTextLimit();
	void testSetString();
	void testSetInt();
	void testSetUInt();
	void testSetInt64();
	void testSetUInt64();
	void testSetDouble();
	void testSetBool();
	void testKeys();
	void testRemove();
	void testChangeEvents();
	void testRemoveEvents();

	void setUp() override;
	void tearDown() override;

	void onPropertyChanging(const void*, Poco::Util::AbstractConfiguration::KeyValue& kv);
	void onPropertyChanged(const void*, const Poco::Util::AbstractConfiguration::KeyValue& kv);
	void onPropertyRemoving(const void*, const std::string& key);
	void onPropertyRemoved(const void*, const std::string& key);

protected:
	static constexpr int MAX_REFERENCE_DEPTH = 10;
		/// The number of nested expansions that AbstractConfiguration allows.

	virtual Poco::Util::AbstractConfiguration::Ptr allocConfiguration() const = 0;
	virtual Poco::Util::AbstractConfiguration::Ptr createConfiguration() const;

	std::string _changingKey;
	std::string _changingValue;
	std::string _changedKey;
	std::string _changedValue;
	int _changingCount = 0;
	int _changedCount = 0;
	std::string _removingKey;
	std::string _removedKey;
};


#define AbstractConfigurationTest_addTests(suite, cls) \
	do { \
		CppUnit_addTest(suite, cls, testHasProperty); \
		CppUnit_addTest(suite, cls, testGetString); \
		CppUnit_addTest(suite, cls, testGetInt); \
		CppUnit_addTest(suite, cls, testGetInt64); \
		CppUnit_addTest(suite, cls, testGetDouble); \
		CppUnit_addTest(suite, cls, testGetBool); \
		CppUnit_addTest(suite, cls, testExpand); \
		CppUnit_addTest(suite, cls, testExpandReferenceLimit); \
		CppUnit_addTest(suite, cls, testExpandUnresolvedReferenceLimit); \
		CppUnit_addTest(suite, cls, testExpandReferencedTextLimit); \
		CppUnit_addTest(suite, cls, testSetString); \
		CppUnit_addTest(suite, cls, testSetInt); \
		CppUnit_addTest(suite, cls, testSetInt64); \
		CppUnit_addTest(suite, cls, testSetDouble); \
		CppUnit_addTest(suite, cls, testSetBool); \
		CppUnit_addTest(suite, cls, testKeys); \
		CppUnit_addTest(suite, cls, testRemove); \
		CppUnit_addTest(suite, cls, testChangeEvents); \
		CppUnit_addTest(suite, cls, testRemoveEvents); \
	} while (false)


#endif // AbstractConfigurationTest_INCLUDED
