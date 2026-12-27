//
// ECTest.h
//
//
// Definition of the ECTest class.
//
// Copyright (c) 2008, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ECTest_INCLUDED
#define ECTest_INCLUDED


#include "Poco/Crypto/Crypto.h"
#include "CppUnit/TestCase.h"


class ECTest: public CppUnit::TestCase
{
public:
	explicit ECTest(const std::string& name);
	~ECTest() override;

#if defined(POCO_TEST_DEPRECATED)

	void testECNewKeys();
	void testECNewKeysNoPassphrase();
	void testECDSASignSha256();
	void testECDSASignManipulated();

#endif

	void testECDSASignatureEmptyRS();
	void testCurveNameUnknownNID();
	void testCurveNIDDefaultName();
	void testUnknownCurveName();
	void testNotECKey();
	void testMoveKeepsKey();
#ifndef OPENSSL_NO_SM2
	void testSM2Key();
#endif

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // ECTest_INCLUDED
