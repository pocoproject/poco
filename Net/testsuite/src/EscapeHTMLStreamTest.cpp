//
// EscapeHTMLStreamTest.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "EscapeHTMLStreamTest.h"
#include "RandomStreamReader.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Net/EscapeHTMLStream.h"
#include "Poco/Net/Net.h"
#include <sstream>


using Poco::Net::EscapeHTMLOutputStream;
using Poco::Net::htmlize;


EscapeHTMLStreamTest::EscapeHTMLStreamTest(const std::string& name): CppUnit::TestCase(name)
{
}


EscapeHTMLStreamTest::~EscapeHTMLStreamTest() = default;


void EscapeHTMLStreamTest::testWriteSplitAtEveryPosition()
{
	const std::string data("<a href=\"x?a=1&b=2\">Tom & 'Jerry' \x80\xff</a>");
	for (std::size_t pos = 0; pos <= data.size(); ++pos)
	{
		assertEqual ("&lt;a href=&quot;x?a=1&amp;b=2&quot;&gt;Tom &amp; &#39;Jerry&#39; \x80\xff&lt;/a&gt;", writeBothWays(data, pos));
	}
}


void EscapeHTMLStreamTest::testSingleQuotedAttributeValue()
{
	// A value that closes a single-quoted attribute and adds an event handler.
	const std::string data("' onmouseover='alert(1)");
	for (std::size_t pos = 0; pos <= data.size(); ++pos)
	{
		assertEqual ("&#39; onmouseover=&#39;alert(1)", writeBothWays(data, pos));
	}
	assertEqual ("&#39; onmouseover=&#39;alert(1)", htmlize(data));
}


void EscapeHTMLStreamTest::testHtmlizeEscapesTheSameCharacters()
{
	const std::string data("<a href=\"x?a=1&b=2\">Tom & 'Jerry' \x80\xff</a>");
	assertEqual (writeBothWays(data, 0), htmlize(data));
}


std::string EscapeHTMLStreamTest::writeBothWays(const std::string& data, std::size_t splitAt)
{
	std::ostringstream blockOut;
	EscapeHTMLOutputStream blockStr(blockOut);
	blockStr.write(data.data(), static_cast<std::streamsize>(splitAt));
	blockStr.write(data.data() + splitAt, static_cast<std::streamsize>(data.size() - splitAt));

	std::ostringstream charOut;
	EscapeHTMLOutputStream charStr(charOut);
	for (const char c: data) charStr.put(c);

	assertEqual (charOut.str(), blockOut.str());
	assertEqual (RandomStreamReader::state(charStr), RandomStreamReader::state(blockStr));
	assertEqual (RandomStreamReader::state(charOut), RandomStreamReader::state(blockOut));
	return blockOut.str();
}


void EscapeHTMLStreamTest::setUp()
{
}


void EscapeHTMLStreamTest::tearDown()
{
}


CppUnit::Test* EscapeHTMLStreamTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("EscapeHTMLStreamTest");

	CppUnit_addTest(pSuite, EscapeHTMLStreamTest, testWriteSplitAtEveryPosition);
	CppUnit_addTest(pSuite, EscapeHTMLStreamTest, testSingleQuotedAttributeValue);
	CppUnit_addTest(pSuite, EscapeHTMLStreamTest, testHtmlizeEscapesTheSameCharacters);

	return pSuite;
}
