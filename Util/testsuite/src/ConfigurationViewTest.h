//
// ConfigurationViewTest.h
//
// Definition of the ConfigurationViewTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ConfigurationViewTest_INCLUDED
#define ConfigurationViewTest_INCLUDED


#include "AbstractConfigurationTest.h"
#include "Poco/Util/Util.h"


class ConfigurationViewTest: public AbstractConfigurationTest
{
public:
	explicit ConfigurationViewTest(const std::string& name);
	~ConfigurationViewTest() override;

	void testView();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	Poco::Util::AbstractConfiguration::Ptr allocConfiguration() const override;
};


#endif // ConfigurationViewTest_INCLUDED
