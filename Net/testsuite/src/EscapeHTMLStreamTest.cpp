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
#include <sstream>


using Poco::Net::EscapeHTMLOutputStream;


EscapeHTMLStreamTest::EscapeHTMLStreamTest(const std::string& name): CppUnit::TestCase(name)
{
}


EscapeHTMLStreamTest::~EscapeHTMLStreamTest() = default;


void EscapeHTMLStreamTest::testWriteSplitAtEveryPosition()
{
	const std::string data("<a href=\"x?a=1&b=2\">Tom & 'Jerry' \x80\xff</a>");
	for (std::size_t pos = 0; pos <= data.size(); ++pos)
	{
		assertEqual ("&lt;a href=&quot;x?a=1&amp;b=2&quot;&gt;Tom &amp; 'Jerry' \x80\xff&lt;/a&gt;", writeBothWays(data, pos));
	}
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

	return pSuite;
}
