//
// HTTPStreamFactoryTest.h
//
// Definition of the HTTPStreamFactoryTest class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef HTTPStreamFactoryTest_INCLUDED
#define HTTPStreamFactoryTest_INCLUDED


#include "Poco/Net/Net.h"
#include "CppUnit/TestCase.h"
#include "RandomStreamReader.h"
#include <istream>


class HTTPStreamFactoryTest: public CppUnit::TestCase
{
public:
	explicit HTTPStreamFactoryTest(const std::string& name);
	~HTTPStreamFactoryTest() override;

	void testNoRedirect();
	void testEmptyPath();
	void testRedirect();
	void testRedirectCredentials();
	void testProxy();
	void testError();
	void testErrorWithoutUserInfo();
	void testResponseStreamReadBlocksAsCharacters();
	void testResponseStreamUngetAfterRead();
	void testResponseStreamSourceException();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	RandomStreamReader::Result readBothWays(std::istream& blockSource, std::istream& charSource, Poco::UInt32 seed, std::ios::iostate exceptions = std::ios::goodbit);
		/// Reads an HTTPResponseStream over each source with RandomStreamReader,
		/// with unget(), with read() over blockSource and with get() over
		/// charSource, checks that both give the same result and returns it. The
		/// response streams throw on the states in exceptions.
};


#endif // HTTPStreamFactoryTest_INCLUDED
