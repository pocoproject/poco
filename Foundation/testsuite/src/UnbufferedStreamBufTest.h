//
// UnbufferedStreamBufTest.h
//
// Definition of the UnbufferedStreamBufTest class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef UnbufferedStreamBufTest_INCLUDED
#define UnbufferedStreamBufTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"
#include <functional>
#include <ios>
#include <istream>
#include <ostream>
#include <string>
#include <vector>


class UnbufferedStreamBufTest: public CppUnit::TestCase
	/// Tests unget() on stream buffers derived from UnbufferedStreamBuf, and
	/// that read() and write() through the stream buffers with block paths
	/// give the same bytes, counters and stream states as get() and put().
{
public:
	UnbufferedStreamBufTest() = delete;
	explicit UnbufferedStreamBufTest(const std::string& name);
	~UnbufferedStreamBufTest() override;

	void testUngetPerCharacter();
	void testUngetCountingInputStream();
	void testUngetTeeInputStream();
	void testUngetInputLineEndingConverter();
	void testWriteFailureStopsAtSameCharacter();
	void testCountingOutputStreamWrite();
	void testCountingOutputStreamFormatted();
	void testTeeOutputStreamWrite();
	void testNullOutputStreamWrite();
	void testOutputLineEndingConverterWrite();
	void testLogStreamWrite();
	void testCountingInputStreamRead();
	void testTeeInputStreamRead();
	void testInputLineEndingConverterRead();
	void testInputLineEndingConverterHighByteNewLine();
	void testReadTakesNoMoreFromSource();
	void testCountingInputStreamSourceException();
	void testTeeInputStreamSourceException();
	void testInputLineEndingConverterSourceException();
	void testCountingInputStreamOverstatedSource();
	void testTeeInputStreamOverstatedSource();
	void testInputLineEndingConverterOverstatedSource();
	void testPerCharacterRead();
	void testCountingNegativePosition();
	void testReadFlushesTiedStream();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

	struct StreamResult
		/// What a sequence of operations on a filter stream leaves behind.
	{
		std::string bytes;
			/// The bytes read from the filter stream.
		std::vector<std::string> outputs;
			/// The bytes in each connected output stream.
		std::vector<std::streamsize> counters;
			/// The counters of the filter stream.
		std::vector<std::ios::iostate> states;
			/// The state of the filter stream, then of the connected streams.
		bool threw = false;
			/// The operations ended with a Poco::IOException.
	};

	using ReadOperation = std::function<void(std::istream& istr, std::string& bytes)>;
		/// Reads from istr and appends the bytes read to bytes.
	using FilterUse = std::function<void(std::istream& filter)>;
		/// Reads from a filter stream.
	using InputFilter = std::function<StreamResult(std::istream& source, const FilterUse& read)>;
		/// Creates a filter stream over source, calls read with it and
		/// returns its counters, connected outputs and states.
	using Hook = std::function<void(std::streamsize value)>;
		/// Changes the counters of a filter stream at a point of the output.
	using WriteOperation = std::function<void(std::ostream& ostr, const Hook& hook)>;
		/// Writes to ostr and calls hook at the points where the counters change.
	using OutputFilter = std::function<StreamResult(const WriteOperation& write)>;
		/// Creates a filter stream and its connected outputs, calls write
		/// with it and returns its counters, connected outputs and states.

private:
	void checkUnget(const InputFilter& filter, const std::function<void(const StreamResult&)>& checkAfterUnget);
		/// Checks unget(), putback() and peek() through the filter stream.
		/// checkAfterUnget receives the result of read(), unget() and get().

	void checkWrite(const OutputFilter& filter, const std::string& name);
		/// Writes random data with write() in random blocks and with put()
		/// per character; both give the same result.

	void checkRead(const InputFilter& filter, const std::string& name);
		/// Reads random data from each kind of source with read(), get() and
		/// peek(), and with get() per character; both give the same result.

	void checkReadAhead(const InputFilter& filter, const std::string& name);
		/// After k characters through read(), the source has handed out no
		/// more characters than after k characters through get().

	void checkSourceException(const InputFilter& filter, const std::string& name, const std::function<void(const StreamResult&, const std::string&)>& checkPassed);
		/// A source that throws after k characters: both paths give the same
		/// result, and checkPassed receives each result with the k characters.

	void checkOverstatedSource(const InputFilter& filter, const std::string& name, const std::function<void(const StreamResult&, const StreamResult&)>& compare);
		/// A source whose showmanyc() counts the data beyond the point where its
		/// underflow() throws: both paths leave the source bad, an exception
		/// reaches the caller only if the source and the filter stream throw on
		/// badbit, and compare receives the per-character and the block result.

	void assertSameResult(const StreamResult& perCharacter, const StreamResult& block, const std::string& context);
};


#endif // UnbufferedStreamBufTest_INCLUDED
