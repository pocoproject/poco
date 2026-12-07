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
#include <string>
#include <vector>


class UnbufferedStreamBufTest: public CppUnit::TestCase
	/// Tests unget() on stream buffers derived from UnbufferedStreamBuf.
{
public:
	UnbufferedStreamBufTest() = delete;
	explicit UnbufferedStreamBufTest(const std::string& name);
	~UnbufferedStreamBufTest() override;

	void testUngetPerCharacter();
	void testUngetCountingInputStream();
	void testUngetTeeInputStream();
	void testUngetInputLineEndingConverter();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

	struct StreamResult
		/// What a sequence of operations on a filter stream leaves behind.
	{
		std::vector<std::string> outputs;
			/// The bytes in each connected output stream.
		std::vector<std::streamsize> counters;
			/// The counters of the filter stream.
		std::vector<std::ios::iostate> states;
			/// The state of the filter stream, then of the connected streams.
	};

	using FilterUse = std::function<void(std::istream& filter)>;
		/// Reads from a filter stream.
	using InputFilter = std::function<StreamResult(std::istream& source, const FilterUse& read)>;
		/// Creates a filter stream over source, calls read with it and
		/// returns its counters, connected outputs and states.

private:
	void checkUnget(const InputFilter& filter, const std::function<void(const StreamResult&)>& checkAfterUnget);
		/// Checks unget(), putback() and peek() through the filter stream.
		/// checkAfterUnget receives the result of read(), unget() and get().
};


#endif // UnbufferedStreamBufTest_INCLUDED
