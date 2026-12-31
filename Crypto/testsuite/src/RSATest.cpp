//
// RSATest.cpp
//
// Copyright (c) 2008, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "RSATest.h"
#include "ErrorQueueCleaner.h"
#include "FilePermissions.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Crypto/RSADigestEngine.h"
#include "Poco/Crypto/CipherFactory.h"
#include "Poco/Crypto/Cipher.h"
#include "Poco/Crypto/X509Certificate.h"
#include "Poco/Crypto/EVPPKey.h"
#include "Poco/Crypto/KeyPair.h"
#include "Poco/Path.h"
#include "Poco/File.h"
#include "Poco/TemporaryFile.h"
#include <sstream>
#include <fstream>
#include <type_traits>
#include <utility>
#include <openssl/err.h>


using namespace Poco::Crypto;


static const std::string anyPem(
	"-----BEGIN CERTIFICATE-----\r\n"
	"MIICaDCCAdECCQCzfxSsk7yaLjANBgkqhkiG9w0BAQUFADBzMQswCQYDVQQGEwJB\r\n"
	"VDESMBAGA1UECBMJQ2FyaW50aGlhMRIwEAYDVQQHEwlTdC4gSmFrb2IxDzANBgNV\r\n"
	"BAoTBkFwcEluZjEPMA0GA1UEAxMGQXBwSW5mMRowGAYJKoZIhvcNAQkBFgthcHBA\r\n"
	"aW5mLmNvbTAeFw0wNjAzMDExMzA3MzFaFw0wNjAzMzExMzA3MzFaMH4xCzAJBgNV\r\n"
	"BAYTAkFUMRIwEAYDVQQIEwlDYXJpbnRoaWExETAPBgNVBAcTCFN0IEpha29iMRww\r\n"
	"GgYDVQQKExNBcHBsaWVkIEluZm9ybWF0aWNzMQowCAYDVQQDFAEqMR4wHAYJKoZI\r\n"
	"hvcNAQkBFg9pbmZvQGFwcGluZi5jb20wgZ8wDQYJKoZIhvcNAQEBBQADgY0AMIGJ\r\n"
	"AoGBAJHGyXDHyCYoWz+65ltNwwZbhwOGnxr9P1WMATuFJh0bPBZxKbZRdbTm9KhZ\r\n"
	"OlvsEIsfgiYdsxURYIqXfEgISYLZcZY0pQwGEOmB+0NeC/+ENSfOlNSthx6zSVlc\r\n"
	"zhJ7+dJOGwepHAiLr1fRuc5jogYLraE+lKTnqAAFfzwvti77AgMBAAEwDQYJKoZI\r\n"
	"hvcNAQEFBQADgYEAY/ZoeY1ukkEJX7259NeoVM0oahlulWV0rlCqyaeosOiDORPT\r\n"
	"m6X1w/5MTCf9VyaD1zukoSZ4QqNVjHFXcXidbB7Tgt3yRuZ5PC5LIFCDPv9mgPne\r\n"
	"mUA70yfctNfza2z3ZiQ6NDkW3mZX+1tmxYIrJQIrkVeYeqf1Gh2nyZrUMcE=\r\n"
	"-----END CERTIFICATE-----\r\n"
	"-----BEGIN RSA PRIVATE KEY-----\r\n"
	"Proc-Type: 4,ENCRYPTED\r\n"
	"DEK-Info: DES-EDE3-CBC,E7AE93C9E49184EA\r\n"
	"\r\n"
	"A2IqzNcWs+I5vzV+i+woDk56+yr58eU0Onw8eEvXkLjnSc58JU4327IF7yUbKWdW\r\n"
	"Q7BYGGOkVFiZ7ANOwviDg5SUhxRDWCcW8dS6/p1vfdQ1C3qj2OwJjkpg0aDBIzJn\r\n"
	"FzgguT3MF3ama77vxv0S3kOfmCj62MLqPGpj5pQ0/1hefRFbL8oAX8bXUN7/rmGM\r\n"
	"Zc0QyzFZv2iQ04dY/6TNclwKPB4H0On4K+8BMs3PRkWA0clCaQaFO2+iwnk3XZfe\r\n"
	"+MsKUEbLCpAQeYspYv1cw38dCdWq1KTP5aJk+oXgwjfX5cAaPTz74NTqTIsCcaTD\r\n"
	"3vy7ukJYFlDR9Kyo7z8rMazYrKJslhnuRH0BhK9st9McwL957j5tZmrKyraCcmCx\r\n"
	"dMAGcsis1va3ayYZpIpFqA4EhYrTM+6N8ZRfUap20+b5IQwHfTQDejUhL6rBwy7j\r\n"
	"Ti5yD83/itoOMyXq2sV/XWfVD5zk/P5iv22O1EAQMhhnPB9K/I/JhuSGQJfn3cNh\r\n"
	"ykOUYT0+vDeSeEVa+FVEP1W35G0alTbKbNs5Tb8KxJ3iDJUxokM//SvPXZy9hOVX\r\n"
	"Y05imB04J15DaGbAHlNzunhuJi7121WV/JRXZRW9diE6hwpD8rwqi3FMuRUmy7U9\r\n"
	"aFA5poKRAYlo9YtZ3YpFyjGKB6MfCQcB2opuSnQ/gbugV41m67uQ4CDwWLaNRkTb\r\n"
	"GlsMBNcHnidg15Bsat5HaB7l250ukrI13Uw1MYdDUzaS3gPfw9aC4F2w0p3U+DPH\r\n"
	"80/zePxtroR7T4/+rI136Rl+aMXDMOEGCX1TVP8rjuZzuRyUSUKC8Q==\r\n"
	"-----END RSA PRIVATE KEY-----\r\n"
	"-----BEGIN CERTIFICATE-----\r\n"
	"MIICXTCCAcYCCQC1Vk/N8qR4AjANBgkqhkiG9w0BAQUFADBzMQswCQYDVQQGEwJB\r\n"
	"VDESMBAGA1UECBMJQ2FyaW50aGlhMRIwEAYDVQQHEwlTdC4gSmFrb2IxDzANBgNV\r\n"
	"BAoTBkFwcEluZjEPMA0GA1UEAxMGQXBwSW5mMRowGAYJKoZIhvcNAQkBFgthcHBA\r\n"
	"aW5mLmNvbTAeFw0wNjAyMjcxMzI3MThaFw0wNjAzMjkxMzI3MThaMHMxCzAJBgNV\r\n"
	"BAYTAkFUMRIwEAYDVQQIEwlDYXJpbnRoaWExEjAQBgNVBAcTCVN0LiBKYWtvYjEP\r\n"
	"MA0GA1UEChMGQXBwSW5mMQ8wDQYDVQQDEwZBcHBJbmYxGjAYBgkqhkiG9w0BCQEW\r\n"
	"C2FwcEBpbmYuY29tMIGfMA0GCSqGSIb3DQEBAQUAA4GNADCBiQKBgQCsFXiPuicN\r\n"
	"Im4oJwF8NuaFN+lgYwcZ6dAO3ILIR3kLA2PxF8HSQLfF8J8a4odZhLhctIMAKTxm\r\n"
	"k0w8TW5qhL8QLdGzY9vzvkgdKOkan2t3sMeXJAfrM1AphTsmgntAQazGZjOj5p4W\r\n"
	"jDnxQ+VXAylqwjHh49eSBxM3wgoscF4iLQIDAQABMA0GCSqGSIb3DQEBBQUAA4GB\r\n"
	"AIpfLdXiKchPvFMhQS8xTtXvrw5dVL3yImUMYs4GQi8RrjGmfGB3yMAR7B/b8v4a\r\n"
	"+ztfusgWAWiUKuSGTk4S8YB0fsFlmOv0WDr+PyZ4Lui/a8opbyzGE7rqpnF/s0GO\r\n"
	"M7uLCNNwIN7WhmxcWV0KZU1wTppoSWPJda1yTbBzF9XP\r\n"
	"-----END CERTIFICATE-----\r\n"
);


RSATest::RSATest(const std::string& name): CppUnit::TestCase(name)
{
}


RSATest::~RSATest() = default;


void RSATest::testNewKeys()
{
	RSAKey key(RSAKey::KL_1024, RSAKey::EXP_SMALL);
	std::ostringstream strPub;
	std::ostringstream strPriv;
	key.save(&strPub, &strPriv, "testpwd");
	std::string pubKey = strPub.str();
	std::string privKey = strPriv.str();

	// now do the round trip
	std::istringstream iPub(pubKey);
	std::istringstream iPriv(privKey);
	RSAKey key2(&iPub, &iPriv, "testpwd");

	std::istringstream iPriv2(privKey);
	RSAKey key3(nullptr, &iPriv2,  "testpwd");
	std::ostringstream strPub3;
	key3.save(&strPub3);
	std::string pubFromPrivate = strPub3.str();
	assertTrue (pubFromPrivate == pubKey);
}


void RSATest::testNewKeysNoPassphrase()
{
	RSAKey key(RSAKey::KL_1024, RSAKey::EXP_SMALL);
	std::ostringstream strPub;
	std::ostringstream strPriv;
	key.save(&strPub, &strPriv);
	std::string pubKey = strPub.str();
	std::string privKey = strPriv.str();

	// now do the round trip
	std::istringstream iPub(pubKey);
	std::istringstream iPriv(privKey);
	RSAKey key2(&iPub, &iPriv);

	std::istringstream iPriv2(privKey);
	RSAKey key3(nullptr, &iPriv2);
	std::ostringstream strPub3;
	key3.save(&strPub3);
	std::string pubFromPrivate = strPub3.str();
	assertTrue (pubFromPrivate == pubKey);
}


void RSATest::testSign()
{
	std::string msg("Test this sign message");
	RSAKey key(RSAKey::KL_2048, RSAKey::EXP_LARGE);
	RSADigestEngine eng(key);
	eng.update(msg.c_str(), static_cast<unsigned>(msg.length()));
	const Poco::DigestEngine::Digest& sig = eng.signature();
	std::string hexDig = Poco::DigestEngine::digestToHex(sig);

	// verify
	std::ostringstream strPub;
	key.save(&strPub);
	std::string pubKey = strPub.str();
	std::istringstream iPub(pubKey);
	RSAKey keyPub(&iPub);
	RSADigestEngine eng2(keyPub);
	eng2.update(msg.c_str(), static_cast<unsigned>(msg.length()));
	assertTrue (eng2.verify(sig));
}


void RSATest::testSignSha256()
{
	std::string msg("Test this sign message");
	RSAKey key(RSAKey::KL_2048, RSAKey::EXP_LARGE);
	RSADigestEngine eng(key, "SHA256");
	eng.update(msg.c_str(), static_cast<unsigned>(msg.length()));
	const Poco::DigestEngine::Digest& sig = eng.signature();
	std::string hexDig = Poco::DigestEngine::digestToHex(sig);

	// verify
	std::ostringstream strPub;
	key.save(&strPub);
	std::string pubKey = strPub.str();
	std::istringstream iPub(pubKey);
	RSAKey keyPub(&iPub);
	RSADigestEngine eng2(keyPub, "SHA256");
	eng2.update(msg.c_str(), static_cast<unsigned>(msg.length()));
	assertTrue (eng2.verify(sig));
}


void RSATest::testSignManipulated()
{
	std::string msg("Test this sign message");
	std::string msgManip("Test that sign message");
	RSAKey key(RSAKey::KL_2048, RSAKey::EXP_LARGE);
	RSADigestEngine eng(key);
	eng.update(msg.c_str(), static_cast<unsigned>(msg.length()));
	const Poco::DigestEngine::Digest& sig = eng.signature();
	std::string hexDig = Poco::DigestEngine::digestToHex(sig);

	// verify
	std::ostringstream strPub;
	key.save(&strPub);
	std::string pubKey = strPub.str();
	std::istringstream iPub(pubKey);
	RSAKey keyPub(&iPub);
	RSADigestEngine eng2(keyPub);
	eng2.update(msgManip.c_str(), static_cast<unsigned>(msgManip.length()));
	assertTrue (!eng2.verify(sig));
}


void RSATest::testRSACipher()
{
	Cipher::Ptr pCipher = CipherFactory::defaultFactory().createCipher(RSAKey(RSAKey::KL_1024, RSAKey::EXP_SMALL));
	for (std::size_t n = 1; n <= 1200; n++)
	{
		std::string val(n, 'x');
		std::string enc = pCipher->encryptString(val);
		std::string dec = pCipher->decryptString(enc);
		assertTrue (dec == val);
	}

	RSAKey key(RSAKey::KL_1024, RSAKey::EXP_SMALL);
	std::string pubKeyFile = Poco::Path::temp() + "poco.key.pub";
	std::string privKeyFile = Poco::Path::temp() + "poco.key.priv";

	if (Poco::File(pubKeyFile).exists()) Poco::File(pubKeyFile).remove();
	if (Poco::File(privKeyFile).exists()) Poco::File(privKeyFile).remove();
	std::ofstream strPub(pubKeyFile);
	std::ofstream strPriv(privKeyFile);
	key.save(&strPub, &strPriv);
	strPub.close();
	strPriv.close();

	Poco::Crypto::RSAKey encryptKey(pubKeyFile);
	Poco::Crypto::RSAKey decryptKey(pubKeyFile, privKeyFile);

	Poco::Crypto::CipherFactory factory;
	auto iengine = factory.createCipher(encryptKey);
	auto oengine = factory.createCipher(decryptKey);

	std::string ss = "test_str";
	auto enc = iengine->encryptString(ss);
	auto dec = oengine->decryptString(enc);
	assertEqual (ss, dec);

	delete iengine;
	delete oengine;
}


void RSATest::testRSACipherLarge()
{
	std::vector<std::size_t> sizes;
	sizes.push_back (2047);
	sizes.push_back (2048);
	sizes.push_back (2049);
	sizes.push_back (4095);
	sizes.push_back (4096);
	sizes.push_back (4097);
	sizes.push_back (8191);
	sizes.push_back (8192);
	sizes.push_back (8193);
	sizes.push_back (16383);
	sizes.push_back (16384);
	sizes.push_back (16385);

	Cipher::Ptr pCipher = CipherFactory::defaultFactory().createCipher(RSAKey(RSAKey::KL_1024, RSAKey::EXP_SMALL));
	for (const auto size: sizes)
	{
		std::string val(size, 'x');
		std::string enc = pCipher->encryptString(val);
		std::string dec = pCipher->decryptString(enc);
		assertTrue (dec == val);
	}
}


void RSATest::testRSACipherLargeOAEP()
{
	const RSAKey key(RSAKey::KL_2048, RSAKey::EXP_LARGE);
	Cipher::Ptr pCipher = CipherFactory::defaultFactory().createCipher(key, RSA_PADDING_PKCS1_OAEP);
	for (const std::size_t size: {214, 215, 8192, 20000})
	{
		const std::string val(size, 'x');
		assertTrue (pCipher->decryptString(pCipher->encryptString(val)) == val);
	}
}


void RSATest::testCertificate()
{
	std::istringstream str(anyPem);
	X509Certificate cert(str);
	RSAKey publicKey(cert);
	std::istringstream str2(anyPem);
	RSAKey privateKey(nullptr, &str2, "test");
	Cipher::Ptr pCipher = CipherFactory::defaultFactory().createCipher(publicKey);
	Cipher::Ptr pCipher2 = CipherFactory::defaultFactory().createCipher(privateKey);
	std::string val("lets do some encryption");

	std::string enc = pCipher->encryptString(val);
	std::string dec = pCipher2->decryptString(enc);
	assertTrue (dec == val);
}


void RSATest::testPublicKeyDecryptionExponent()
{
	std::istringstream str(anyPem);
	X509Certificate cert(str);
	RSAKey pub(cert);
	assertTrue (pub.decryptionExponent().empty());
	assertTrue (!pub.modulus().empty());

	std::istringstream str2(anyPem);
	RSAKey priv(nullptr, &str2, "test");
	assertTrue (!priv.decryptionExponent().empty());
}


void RSATest::testGenerateInvalidKeyLength()
{
	ErrorQueueCleaner cleaner;

	ERR_clear_error();
	try
	{
		RSAKey key(static_cast<RSAKey::KeyLength>(100), RSAKey::EXP_LARGE);
		fail("Generating a key of an invalid length must throw");
	}
	catch (const Poco::Exception&) {}
	assertTrue (ERR_peek_error() == 0);
}


void RSATest::testLoadSubjectPublicKeyInfo()
{
	ErrorQueueCleaner cleaner;

	EVPPKey evp(EVP_PKEY_RSA, 2048);
	std::ostringstream pub;
	evp.save(&pub);

	ERR_clear_error();
	std::istringstream in(pub.str());
	RSAKey key(&in);
	assertTrue (key.size() == 256);
	assertTrue (ERR_peek_error() == 0);

	Poco::TemporaryFile file;
	evp.save(file.path());

	ERR_clear_error();
	RSAKey key2(file.path());
	assertTrue (key2.size() == 256);
	assertTrue (ERR_peek_error() == 0);
}


void RSATest::testLoadMissingFile()
{
	ErrorQueueCleaner cleaner;

	ERR_clear_error();
	try
	{
		Poco::TemporaryFile tmp;
		RSAKey key(tmp.path() + "/key.pem");
		fail("Loading a public key from a non-existent file must throw");
	}
	catch (const Poco::IOException&) {}
	assertTrue (ERR_peek_error() == 0);
}


void RSATest::testSaveCannotCreateFile()
{
	ErrorQueueCleaner cleaner;

	RSAKey key(RSAKey::KL_2048, RSAKey::EXP_LARGE);
	Poco::TemporaryFile tmp;
	const std::string path = tmp.path() + "/key.pem";

	ERR_clear_error();
	try
	{
		key.save(path);
		fail("Saving the public key into a non-existent directory must throw");
	}
	catch (const Poco::CreateFileException&) {}
	assertTrue (ERR_peek_error() == 0);

	ERR_clear_error();
	try
	{
		key.save("", path);
		fail("Saving the private key into a non-existent directory must throw");
	}
	catch (const Poco::CreateFileException&) {}
	assertTrue (ERR_peek_error() == 0);
}


void RSATest::testSaveFlushFailure()
{
	// /dev/full accepts the write and fails the flush; it exists on Linux only.
	if (!Poco::File("/dev/full").exists()) return;

	ErrorQueueCleaner cleaner;

	RSAKey key(RSAKey::KL_2048, RSAKey::EXP_LARGE);

	ERR_clear_error();
	try
	{
		key.save("/dev/full");
		fail("Saving the public key to a full device must throw");
	}
	catch (const Poco::FileException&) {}
	assertTrue (ERR_peek_error() == 0);

	ERR_clear_error();
	try
	{
		key.save("", "/dev/full");
		fail("Saving the private key to a full device must throw");
	}
	catch (const Poco::FileException&) {}
	assertTrue (ERR_peek_error() == 0);
}


void RSATest::testSavePrivateKeyFilePermissions()
{
#if defined(POCO_OS_FAMILY_UNIX)
	const UmaskGuard umaskGuard(S_IWGRP | S_IWOTH);
	RSAKey key(RSAKey::KL_2048, RSAKey::EXP_LARGE);

	Poco::TemporaryFile filePub;
	Poco::TemporaryFile filePriv;
	key.save(filePub.path(), filePriv.path(), "testpwd");
	assertEqual (S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH, permissions(filePub.path()));
	assertEqual (S_IRUSR | S_IWUSR, permissions(filePriv.path()));
	RSAKey loaded(filePub.path(), filePriv.path(), "testpwd");
	assertTrue (loaded.modulus() == key.modulus());
#endif
}


void RSATest::testLoadInvalidKey()
{
	ErrorQueueCleaner cleaner;

	const std::string garbage("not a key\n");

	// The exception type differs between the two implementations: Poco::FileException
	// on OpenSSL 1.1.1, Poco::Crypto::OpenSSLException on OpenSSL 3.0 and later.
	ERR_clear_error();
	try
	{
		std::istringstream str(garbage);
		RSAKey key(&str);
		fail("Loading a public key from garbage must throw");
	}
	catch (const Poco::Exception&) {}
	assertTrue (ERR_peek_error() == 0);

	ERR_clear_error();
	try
	{
		std::istringstream str(garbage);
		RSAKey key(nullptr, &str);
		fail("Loading a private key from garbage must throw");
	}
	catch (const Poco::Exception&) {}
	assertTrue (ERR_peek_error() == 0);

	Poco::TemporaryFile file;
	{
		std::ofstream ostr(file.path().c_str());
		ostr << garbage;
	}

	ERR_clear_error();
	try
	{
		RSAKey key(file.path());
		fail("Loading a public key from a file with garbage must throw");
	}
	catch (const Poco::Exception&) {}
	assertTrue (ERR_peek_error() == 0);

	ERR_clear_error();
	try
	{
		RSAKey key("", file.path());
		fail("Loading a private key from a file with garbage must throw");
	}
	catch (const Poco::Exception&) {}
	assertTrue (ERR_peek_error() == 0);
}


void RSATest::testMoveKeepsKey()
{
	static_assert(std::is_nothrow_copy_constructible_v<KeyPair> && std::is_nothrow_move_constructible_v<KeyPair>,
		"a KeyPair is copied without an exception, also when it is moved");
	static_assert(std::is_nothrow_copy_constructible_v<RSAKey> && std::is_nothrow_move_constructible_v<RSAKey>,
		"an RSAKey is copied without an exception, also when it is moved");

	ErrorQueueCleaner cleaner;

	RSAKey key(RSAKey::KL_1024, RSAKey::EXP_SMALL);
	const RSAKeyImpl::Ptr pImpl = key.impl();
	const int size = key.size();
	const RSAKeyImpl::ByteVec modulus = key.modulus();
	RSAKey moved(std::move(key)); // NOLINT(performance-move-const-arg)
	const RSAKey& movedFrom = key; // NOLINT(bugprone-use-after-move)
	assertTrue (movedFrom.impl() == pImpl);
	assertEqual (size, movedFrom.size());
	assertTrue (movedFrom.modulus() == modulus);
	assertTrue (moved.impl() == pImpl);

	RSAKey assigned(RSAKey::KL_1024, RSAKey::EXP_SMALL);
	assigned = std::move(moved); // NOLINT(performance-move-const-arg)
	const RSAKey& assignedFrom = moved; // NOLINT(bugprone-use-after-move)
	assertTrue (assignedFrom.impl() == pImpl);
	assertTrue (assigned.impl() == pImpl);

	// a self-move keeps the key
	RSAKey& self = assigned;
	assigned = std::move(self); // NOLINT(performance-move-const-arg)
	assertTrue (assigned.impl() == pImpl);
	assertEqual (size, assigned.size());
	assertTrue (assigned.modulus() == modulus);
}


void RSATest::setUp()
{
}


void RSATest::tearDown()
{
}


CppUnit::Test* RSATest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("RSATest");

	CppUnit_addTest(pSuite, RSATest, testNewKeys);
	CppUnit_addTest(pSuite, RSATest, testNewKeysNoPassphrase);
	CppUnit_addTest(pSuite, RSATest, testSign);
	CppUnit_addTest(pSuite, RSATest, testSignSha256);
	CppUnit_addTest(pSuite, RSATest, testSignManipulated);
	CppUnit_addTest(pSuite, RSATest, testRSACipher);
	CppUnit_addTest(pSuite, RSATest, testRSACipherLarge);
	CppUnit_addTest(pSuite, RSATest, testRSACipherLargeOAEP);
	CppUnit_addTest(pSuite, RSATest, testCertificate);
	CppUnit_addTest(pSuite, RSATest, testPublicKeyDecryptionExponent);
	CppUnit_addTest(pSuite, RSATest, testGenerateInvalidKeyLength);
	CppUnit_addTest(pSuite, RSATest, testLoadSubjectPublicKeyInfo);
	CppUnit_addTest(pSuite, RSATest, testLoadMissingFile);
	CppUnit_addTest(pSuite, RSATest, testSaveCannotCreateFile);
	CppUnit_addTest(pSuite, RSATest, testSaveFlushFailure);
	CppUnit_addTest(pSuite, RSATest, testSavePrivateKeyFilePermissions);
	CppUnit_addTest(pSuite, RSATest, testLoadInvalidKey);
	CppUnit_addTest(pSuite, RSATest, testMoveKeepsKey);

	return pSuite;
}
