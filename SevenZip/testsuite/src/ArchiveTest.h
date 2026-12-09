//
// ArchiveTest.h
//
// Library: SevenZip
// Package: SevenZip
// Module:  ArchiveTest
//
// Definition of the ArchiveTest class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ArchiveTest_INCLUDED
#define ArchiveTest_INCLUDED


#include "Poco/SevenZip/SevenZip.h"
#include "CppUnit/TestCase.h"
#include <string>


class ArchiveTest: public CppUnit::TestCase
{
public:
	ArchiveTest() = delete;
	explicit ArchiveTest(const std::string& name);
	~ArchiveTest() override;

	void testListLZMA2();
	void testExtractLZMA2();
	void testExtractPPMd();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

	[[nodiscard]] static std::string getTestFile(const std::string& file);
		/// Returns the path of the given file in the test data directory.

	[[nodiscard]] static std::string fileContent(const std::string& path);
		/// Returns the content of the file at path.
};


#endif // ArchiveTest_INCLUDED
