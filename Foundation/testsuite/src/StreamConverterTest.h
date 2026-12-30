//
// StreamConverterTest.h
//
// Definition of the StreamConverterTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef StreamConverterTest_INCLUDED
#define StreamConverterTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"
#include <vector>


struct DecodingCase;


class StreamConverterTest: public CppUnit::TestCase
{
public:
	explicit StreamConverterTest(const std::string& name);
	~StreamConverterTest() override;

	void testIdentityASCIIIn();
	void testIdentityASCIIOut();
	void testIdentityUTF8In();
	void testIdentityUTF8Out();
	void testUTF8toASCIIIn();
	void testUTF8toASCIIOut();
	void testLatin1toUTF8In();
	void testLatin1toUTF8Out();
	void testErrorsIn();
	void testErrorsOut();
	void testTruncatedIn();
	void testErrorRecoveryOut();
	void testFaultyEncodingIn();
	void testThrowingEncodingOut();
	void testFaultyEncodingOut();
	void testInvalidSequencesIn();
	void testInvalidSequencesOut();
	void testTruncatedSequencesIn();
	void testTruncatedOut();
	void testDerivedOut();
	void testReadAheadIn();
	void testUserEncodingsIn();
	void testUserEncodingsOut();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	void checkDecodingIn(const std::vector<DecodingCase>& cases);
	void checkDecodingOut(const std::vector<DecodingCase>& cases);
};


#endif // StreamConverterTest_INCLUDED
