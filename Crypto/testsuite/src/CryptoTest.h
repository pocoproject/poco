//
// CryptoTest.h
//
// Definition of the CryptoTest class.
//
// Copyright (c) 2008, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef CryptoTest_INCLUDED
#define CryptoTest_INCLUDED


#include "Poco/Crypto/Crypto.h"
#include "CppUnit/TestCase.h"


class CryptoTest: public CppUnit::TestCase
{
public:
	static constexpr int MAX_DATA_SIZE = 10000;

	explicit CryptoTest(const std::string& name);
	~CryptoTest() override;

	void testEncryptDecrypt();
	void testEncryptDecryptWithSalt();
	void testEncryptDecryptWithSaltSha1();
	void testEncryptDecryptDESECB();
	void testEncryptDecryptGCM();
	void testEncryptDecryptGCMIVLength();
	void testEncryptDecryptXTS();
	void testEncryptDecryptErrors();
	void testEncryptDecryptStreamErrors();
	void testLegacyProviderErrorQueue();
	void testStreams();
	void testStreamBufferTooSmall();
	void testPassword();
	void testPasswordSha1();
	void testEncryptInterop();
	void testDecryptInterop();
	void testCertificateSubjectAltName();
	void testCertificateDuplicate();
	void testCertificateSelfAssignment();
	void testCertificateMovedFrom();
	void testCertificateSaveCannotCreateFile();
	void testCertificateLoadNotPEM();
	void testCertificate();
	void testCertificateUTF8();
	void testCertificateNameEntries();
	void testCertificateInitFailure();
	void testCertificateVersionOverflow();
	void testOpenSSLException();
	void testRandomKey();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // CryptoTest_INCLUDED
