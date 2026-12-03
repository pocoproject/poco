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
#include "Poco/Path.h"
#include "CppUnit/TestCase.h"


class CompressTest: public CppUnit::TestCase
{
public:
	CompressTest(const std::string& name);
	~CompressTest();

	void testSingleFile();
	void testDirectory();
	void testManipulator();
	void testManipulatorDel();
	void testManipulatorReplace();
	void testManipulatorZip64DataDescriptor();
	void testManipulatorCopiesEntriesWithExtraField();
	void testManipulatorKeepsAttributesOfCopiedEntries();
	void testManipulatorCopiesEntriesWithZip64DataDescriptor();
	void testSetZipComment();

	static constexpr Poco::UInt64 KB = 1024;
	static constexpr Poco::UInt64 MB = 1024*KB;
	void createDataFile(const std::string& path, Poco::UInt64 size);
	static void createLinkTree(const Poco::Path& root);
		/// Creates below the existing directory root: file.txt ("file content"), dir/inner.txt
		/// ("inner content") and the symbolic links link-file -> file.txt, link-dir -> dir and
		/// dangling -> missing.txt (with Poco::File::linkTo()).
	void testZip64();
	void testAddSymbolicLink();
	void testAddSymbolicLinkRejectsIllegalTargets();
	void testAddRecursivePreservesSymbolicLinks();
	void testAddRecursiveFollowsSymbolicLinksByDefault();
	void testAddFilePreservesSymbolicLink();

	void setUp();
	void tearDown();

	static CppUnit::Test* suite();

private:
};


#endif // CompressTest_INCLUDED
