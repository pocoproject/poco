//
// ZLibTest.h
//
// Definition of the ZLibTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ZLibTest_INCLUDED
#define ZLibTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class ZLibTest: public CppUnit::TestCase
{
public:
	explicit ZLibTest(const std::string& name);
	~ZLibTest() override;

	void testDeflate1();
	void testDeflate2();
	void testDeflate3();
	void testDeflate4();
	void testInflatePreservesTrailingData();
	void testInflateResetOnNonSeekableSource();
	void testInflateFromPipeFileStream();
	void testInflateResetReusesBufferedInput();
	void testInflateCloseBeforeNormalEnd();
	void testGzipPreservesTrailingFileData();
	void testGzip1();
	void testGzip2();
	void testGzip3();
	void testInflateResetAfterError();
	void testInflateResetAfterTrailerError();
	void testInflateResetAfterPartialRead();
	void testInflateCloseAfterReset();
	void testInflateResetUnreadData();
	void testInflateResetBeforeRead();
	void testInflateResetDamagedRest();
	void testInflateResetSkipFailure();
	void testInflateResetTruncatedChecksum();
	void testInflateResetAtEndOfInput();
	void testInflateOutputReset();
	void testInflateOutputResetAfterError();
	void testInflateOutputIncomplete();
	void testInflateOutputFlushFailure();
	void testInflateOutputWriteAfterError();
	void testInflateOutputPendingOutput();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // ZLibTest_INCLUDED
