//
// PropertyFileConfigurationTest.h
//
// Definition of the PropertyFileConfigurationTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef PropertyFileConfigurationTest_INCLUDED
#define PropertyFileConfigurationTest_INCLUDED


#include "AbstractConfigurationTest.h"
#include "Poco/Util/Util.h"


class PropertyFileConfigurationTest: public AbstractConfigurationTest
{
public:
	explicit PropertyFileConfigurationTest(const std::string& name);
	~PropertyFileConfigurationTest() override;

	void testLoad();
	void testSave();
	void testInclude();
	void testOptionalInclude();
	void testOptionalIncludeCompat();
	void testOptionalIncludeSavePreserving();
	void testSavePreserving();
	void testSaveRemovesLastIncludedKey();
	void testSaveRemovesRootKey();
	void testSaveRemovedFilesRetryAfterFailure();
	void testSavePreservingMultiLine();
	void testSavePreservingEscapedBackslash();
	void testClearResetsProvenance();
	void testGetSourceFilesCoversAllKeys();
	void testIncludeManagement();
	void testIncludeManagementContinuationLines();
	void testNoCircularReference();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	Poco::Util::AbstractConfiguration::Ptr allocConfiguration() const override;
};


#endif // PropertyFileConfigurationTest_INCLUDED
