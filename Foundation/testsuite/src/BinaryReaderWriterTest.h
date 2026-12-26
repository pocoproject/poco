//
// BinaryReaderWriterTest.h
//
// Definition of the BinaryReaderWriterTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BinaryReaderWriterTest_INCLUDED
#define BinaryReaderWriterTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"
#include "Poco/BinaryReader.h"
#include "Poco/BinaryWriter.h"


class BinaryReaderWriterTest: public CppUnit::TestCase
{
public:
	explicit BinaryReaderWriterTest(const std::string& name);
	~BinaryReaderWriterTest() override;

	void testNative();
	void testBigEndian();
	void testLittleEndian();
	void testWrappers();
	void testCopyWithTextEncoding();
	void testReadRawString();
	void testReadRawStringWithExceptions();
	void testReadCString();
	void testReadCStringWithExceptions();
	void testReadCStringUnterminated();
	void testReadCStringDefaultLimit();
	void write(Poco::BinaryWriter& writer);
	void read(Poco::BinaryReader& reader);

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // BinaryReaderWriterTest_INCLUDED
