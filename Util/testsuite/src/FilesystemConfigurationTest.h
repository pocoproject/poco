//
// FilesystemConfigurationTest.h
//
// Definition of the FilesystemConfigurationTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef FilesystemConfigurationTest_INCLUDED
#define FilesystemConfigurationTest_INCLUDED


#include "AbstractConfigurationTest.h"
#include "Poco/Util/Util.h"
#include "Poco/Path.h"


class FilesystemConfigurationTest: public AbstractConfigurationTest
{
public:
	explicit FilesystemConfigurationTest(const std::string& name);
	~FilesystemConfigurationTest() override;

	void testFilesystemConfiguration();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	Poco::Util::AbstractConfiguration::Ptr allocConfiguration() const override;

	Poco::Path const _path;
};


#endif // FilesystemConfigurationTest_INCLUDED
