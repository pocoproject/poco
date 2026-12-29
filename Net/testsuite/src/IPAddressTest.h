//
// IPAddressTest.h
//
// Definition of the IPAddressTest class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef IPAddressTest_INCLUDED
#define IPAddressTest_INCLUDED


#include "Poco/Net/Net.h"
#include "CppUnit/TestCase.h"


class IPAddressTest: public CppUnit::TestCase
{
public:
	explicit IPAddressTest(const std::string& name);
	~IPAddressTest() override;

	void testStringConv();
	void testStringConv6();
	void testStringConv6IPv4();
	void testParse();
	void testParseWithFamily();
	void testParseEmbeddedNul();
	void testClassification();
	void testMCClassification();
	void testClassification6();
	void testMCClassification6();
	void testIPv4MappedClassification();
	void testRelationals();
	void testRelationals6();
	void testWildcard();
	void testBroadcast();
	void testPrefixCons();
	void testPrefixLen();
	void testOperators();
	void testByteOrderMacros();
	void testScoped();
	void testMoveNoexcept();
	void testTryParseIntoScopedAddress();
	void testMask();
	void testBinarySerialization();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // IPAddressTest_INCLUDED
