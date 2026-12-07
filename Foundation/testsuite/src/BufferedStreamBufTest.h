//
// BufferedStreamBufTest.h
//
// Definition of the BufferedStreamBufTest class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BufferedStreamBufTest_INCLUDED
#define BufferedStreamBufTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"
#include <optional>


class BufferedStreamBufTest: public CppUnit::TestCase
	/// Tests how BufferedStreamBuf and BufferedBidirectionalStreamBuf
	/// flush their buffer to a device that writes only part of it, and
	/// how BufferedBidirectionalStreamBuf passes large blocks directly
	/// between the caller and the device.
{
public:
	BufferedStreamBufTest() = delete;
	explicit BufferedStreamBufTest(const std::string& name);
	~BufferedStreamBufTest() override;

	void testShortWrites();
	void testBidirectionalShortWrites();
	void testFailureAfterPartialWrite();
	void testBidirectionalFailureAfterPartialWrite();
	void testExceptionAfterPartialWrite();
	void testBidirectionalExceptionAfterPartialWrite();
	void testUngetAfterEndOfInput();
	void testBidirectionalUngetAfterEndOfInput();
	void testFIFOBufferStreamDrainedAfterFull();
	void testDirectWriteKeepsData();
	void testDirectWriteCallLengths();
	void testDirectWriteFailureMatchesBuffered();
	void testDirectReadKeepsData();
	void testDirectReadCallLengths();
	void testDirectReadCallsReadBlockFromDevice();
	void testUngetAfterDirectRead();
	void testUngetAfterShortDirectRead();
	void testEndOfInputAtDirectReadKeepsPutback();
	void testDirectReadDeviceFailure();
	void testDirectReadException();
	void testFIFOBufferStreamDirectWriteFull();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	template <typename BufferBase>
	void checkShortWrites();
		/// Writes more than the buffer holds through a device that accepts
		/// only a few bytes per call; the device receives all of it.

	template <typename BufferBase>
	void checkFailureAfterPartialWrite();
		/// The device fails after a partial write, reporting the failure
		/// with 0 and with -1; the buffer does not call it again, and after
		/// it recovers, a retried flush writes the rest exactly once.

	template <typename BufferBase>
	void checkExceptionAfterPartialWrite();
		/// The device throws after a partial write; the exception reaches
		/// the caller, and after recovery a retried flush writes the rest
		/// exactly once.

	template <typename BufferBase>
	void checkUngetAfterEndOfInput();
		/// Reads to the end of the input, which the device reports with 0,
		/// with -1 and with an exception; the last four characters can be
		/// put back and read again.

	void checkDirectWriteFailure(const std::string& input, std::streamsize pending, std::streamsize maxWrite, std::streamsize budget, std::optional<std::streamsize> failure);
		/// Writes input to a failing device as writeToFailingDevice() does,
		/// with and without direct writes; the outcomes are the same.

	void checkDirectWriteFailures(const std::string& input, std::streamsize pending, std::streamsize maxWrite);
		/// Calls checkDirectWriteFailure() for each failure offset before
		/// the last chunk of the block and each kind of failure.
};


#endif // BufferedStreamBufTest_INCLUDED
