//
// JSONConfigurationTest.h
//
// Definition of the JSONConfigurationTest class.
//
// Copyright (c) 2004-2012, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef JSONConfigurationTest_INCLUDED
#define JSONConfigurationTest_INCLUDED


#include "AbstractConfigurationTest.h"
#include "Poco/Util/Util.h"


class JSONConfigurationTest: public AbstractConfigurationTest
{
public:
	explicit JSONConfigurationTest(const std::string& name);
	~JSONConfigurationTest() override;

	void testLoad();
	void testSetArrayElement();
	void testConfigurationView();
	void testWrapperEvents();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	Poco::Util::AbstractConfiguration::Ptr allocConfiguration() const override;
};


#endif // JSONConfigurationTest_INCLUDED
