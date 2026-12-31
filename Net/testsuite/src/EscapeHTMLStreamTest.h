//
// EscapeHTMLStreamTest.h
//
// Definition of the EscapeHTMLStreamTest class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef EscapeHTMLStreamTest_INCLUDED
#define EscapeHTMLStreamTest_INCLUDED


#include "Poco/Net/Net.h"
#include "CppUnit/TestCase.h"
#include <string>


class EscapeHTMLStreamTest: public CppUnit::TestCase
{
public:
	EscapeHTMLStreamTest() = delete;
	explicit EscapeHTMLStreamTest(const std::string& name);
	~EscapeHTMLStreamTest() override;

	void testWriteSplitAtEveryPosition();
	void testSingleQuotedAttributeValue();
	void testHtmlizeEscapesTheSameCharacters();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	std::string writeBothWays(const std::string& data, std::size_t splitAt);
		/// Writes data to an EscapeHTMLOutputStream with two write() calls, split
		/// at splitAt, and to another one with put(), checks that they give the
		/// same output and states, and returns the output.
};


#endif // EscapeHTMLStreamTest_INCLUDED
