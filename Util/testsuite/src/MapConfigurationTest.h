//
// MapConfigurationTest.h
//
// Definition of the MapConfigurationTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MapConfigurationTest_INCLUDED
#define MapConfigurationTest_INCLUDED


#include "AbstractConfigurationTest.h"
#include "Poco/Util/Util.h"


class MapConfigurationTest: public AbstractConfigurationTest
{
public:
	explicit MapConfigurationTest(const std::string& name);
	~MapConfigurationTest() override;

	void testClear();
	void testReentrantGetRaw();
	void testExpandLooksUpPropertyOnce();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	Poco::Util::AbstractConfiguration::Ptr allocConfiguration() const override;
};


#endif // MapConfigurationTest_INCLUDED
