//
// CompressTest.h
//
// Definition of the CompressTest class.
//
// Copyright (c) 2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef CompressTest_INCLUDED
#define CompressTest_INCLUDED


#include "Poco/Zip/Zip.h"
#include "CppUnit/TestCase.h"


class CompressTest: public CppUnit::TestCase
{
public:
	explicit CompressTest(const std::string& name);
	~CompressTest() override;

	void testSingleFile();
	void testDirectory();
	void testDataEndsWithPartOfDataDescriptorSignature();
	void testManipulator();
	void testManipulatorDel();
	void testManipulatorReplace();
	void testManipulatorZip64DataDescriptor();
	void testManipulatorCopiesEntriesWithExtraField();
	void testManipulatorKeepsAttributesOfCopiedEntries();
	void testManipulatorCopiesEntriesWithZip64DataDescriptor();
	void testManipulatorPreservesEntryOrder();
	void testManipulatorCallbackAddsEntries();
	void testSetZipComment();
	void testCloseReportsFailedWrite();

	void testAddSymbolicLink();
	void testAddSymbolicLinkRejectsIllegalTargets();
	void testAddRecursivePreservesSymbolicLinks();
	void testAddRecursiveFollowsSymbolicLinksByDefault();
	void testAddFilePreservesSymbolicLink();

	void testAddFilePreservesUnixMode();
	void testAddRecursivePreservesUnixMode();
	void testDefaultAttributes();
	void testPreserveUnixModeSkipsEntriesWithoutFile();
	void testPreserveUnixModeOfSymbolicLinks();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // CompressTest_INCLUDED
