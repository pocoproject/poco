//
// IniFileConfigurationTest.h
//
// Definition of the IniFileConfigurationTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef IniFileConfigurationTest_INCLUDED
#define IniFileConfigurationTest_INCLUDED


#include "AbstractConfigurationTest.h"
#include "Poco/Util/Util.h"


#ifndef POCO_UTIL_NO_INIFILECONFIGURATION


class IniFileConfigurationTest: public AbstractConfigurationTest
{
public:
	explicit IniFileConfigurationTest(const std::string& name);
	~IniFileConfigurationTest() override;

	void testLoad();
	void testCaseInsensitiveRemove();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	Poco::Util::AbstractConfiguration::Ptr allocConfiguration() const override;
};


#endif // POCO_UTIL_NO_INIFILECONFIGURATION


#endif // IniFileConfigurationTest_INCLUDED
