//
// FileStreamTest.h
//
// Definition of the FileStreamTest class.
//
// Copyright (c) 2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef FileStreamTest_INCLUDED
#define FileStreamTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class FileStreamTest: public CppUnit::TestCase
{
public:
	explicit FileStreamTest(const std::string& name);
	~FileStreamTest() override;

	void testRead();
	void testWriteReadNativeHandle();
	void testWrite();
	void testReadWrite();
	void testOpen();
	void testOpenModeIn();
	void testOpenModeOut();
	void testOpenModeTrunc();
	void testOpenModeAte();
	void testOpenModeApp();
	void testSeek();
	void testMultiOpen();
	void testBufferSize();
	void testBufferSizePerformance();
	void testLargeBlocks();
	void testUngetAfterLargeRead();
	void testReadWriteLargeBlocks();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // FileStreamTest_INCLUDED
