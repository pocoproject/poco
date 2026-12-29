//
// RSATest.h
//
// Definition of the RSATest class.
//
// Copyright (c) 2008, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef RSATest_INCLUDED
#define RSATest_INCLUDED


#include "Poco/Crypto/Crypto.h"
#include "CppUnit/TestCase.h"


class RSATest: public CppUnit::TestCase
{
public:
	explicit RSATest(const std::string& name);
	~RSATest() override;

	void testNewKeys();
	void testNewKeysNoPassphrase();
	void testSign();
	void testSignSha256();
	void testSignManipulated();
	void testRSACipher();
	void testRSACipherLarge();
	void testRSACipherLargeOAEP();
	void testCertificate();

	void testPublicKeyDecryptionExponent();
	void testGenerateInvalidKeyLength();
	void testLoadSubjectPublicKeyInfo();
	void testLoadMissingFile();
	void testSaveCannotCreateFile();
	void testSaveFlushFailure();
	void testSavePrivateKeyFilePermissions();
	void testLoadInvalidKey();
	void testMoveKeepsKey();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // RSATest_INCLUDED
