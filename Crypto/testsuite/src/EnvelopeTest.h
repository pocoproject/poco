//
// EnvelopeTest.h
//
// Definition of the EnvelopeTest class.
//
// Copyright (c) 2012, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef EnvelopeTest_INCLUDED
#define EnvelopeTest_INCLUDED


#include "Poco/Crypto/Crypto.h"
#include "CppUnit/TestCase.h"


class EnvelopeTest: public CppUnit::TestCase
{
public:
	explicit EnvelopeTest(const std::string& name);
	~EnvelopeTest() override;

	void testOneKeyRSA();
	void testMultiKeyRSA();
	void testRSATransfer();
	void testRSAMultiTransfer();
	void testSealWithoutKey();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // EnvelopeTest_INCLUDED
