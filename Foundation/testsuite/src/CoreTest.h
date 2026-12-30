//
// CoreTest.h
//
// Definition of the CoreTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef CoreTest_INCLUDED
#define CoreTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class CoreTest: public CppUnit::TestCase
{
public:
	explicit CoreTest(const std::string& name);
	~CoreTest() override;

	void testPlatform();
	void testFixedLength();
	void testBugcheck();
	void testFPE();
	void testEnvironment();
	void testEnvironmentMultiThread();
	void testBuffer();
	void testBufferEmpty();
	void testBufferOfStruct();
	void testFIFOBufferChar();
	void testFIFOBufferInt();
	void testFIFOBufferEOFAndError();
	void testFIFOBufferNextWrite();
	void testFIFOBufferAdvanceAfterDrain();
	void testAtomicCounter();
	void testAtomicFlag();
	void testNullable();
	void testNullableConversions();
	void testAscii();
	void testSrcLoc();
	void testDemangle();
	void testDemangleDot();
	void testWarnMsg();
	void testExceptionConversionsAreExplicit();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

protected:
	void onReadable(bool& b);
	void onWritable(bool& b);

private:
	int _readableToNot;
	int _notToReadable;
	int _writableToNot;
	int _notToWritable;
};


#endif // CoreTest_INCLUDED
