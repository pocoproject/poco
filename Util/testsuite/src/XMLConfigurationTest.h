//
// XMLConfigurationTest.h
//
// Definition of the XMLConfigurationTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef XMLConfigurationTest_INCLUDED
#define XMLConfigurationTest_INCLUDED


#include "AbstractConfigurationTest.h"
#include "Poco/Util/Util.h"


class XMLConfigurationTest: public AbstractConfigurationTest
{
public:
	explicit XMLConfigurationTest(const std::string& name);
	~XMLConfigurationTest() override;

	void testLoad();
	void testSave();
	void testLoadAppendSave();
	void testOtherDelimiter();
	void testSaveEmpty();
	void testFromScratch();
	void testLoadEmpty();
	void testManyKeys();
	void testDelimiterInElementName();
		/// Checks that element names containing the delimiter are enumerated
		/// with the delimiter escaped and can be read, written and removed
		/// with such keys, and that a backslash before another character
		/// is part of the name.
	void testManyKeyComponents();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	Poco::Util::AbstractConfiguration::Ptr allocConfiguration() const override;
};


#endif // XMLConfigurationTest_INCLUDED
