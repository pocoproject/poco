//
// LocalConfigurationViewTest.h
//
// Definition of the ConfigurationViewTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//

#ifndef LocalConfigurationViewTest_INCLUDED
#define LocalConfigurationViewTest_INCLUDED

#include "AbstractConfigurationTest.h"
#include "Poco/Util/Util.h"

class LocalConfigurationViewTest : public AbstractConfigurationTest {
   public:
	explicit LocalConfigurationViewTest(const std::string& name);
	~LocalConfigurationViewTest() override;

	void testLocalView();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

   private:
	Poco::Util::AbstractConfiguration::Ptr allocConfiguration() const override;
};

#endif  // LocalConfigurationViewTest_INCLUDED
