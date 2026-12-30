//
// ConfigurationMapperTest.h
//
// Definition of the ConfigurationMapperTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ConfigurationMapperTest_INCLUDED
#define ConfigurationMapperTest_INCLUDED


#include "AbstractConfigurationTest.h"
#include "Poco/Util/Util.h"


class ConfigurationMapperTest: public AbstractConfigurationTest
{
public:
	explicit ConfigurationMapperTest(const std::string& name);
	~ConfigurationMapperTest() override;

	void testMapper1();
	void testMapper2();
	void testMapper3();
	void testMapper4();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	Poco::Util::AbstractConfiguration::Ptr allocConfiguration() const override;
};


#endif // ConfigurationMapperTest_INCLUDED
