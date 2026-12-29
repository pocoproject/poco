//
// EVPTest.cpp
//
// Copyright (c) 2008, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "EVPTest.h"
#include "PKCS12ContainerTest.h"
#include "ErrorQueueCleaner.h"
#include "FilePermissions.h"
#include "Poco/Crypto/RSAKey.h"
#include "Poco/Crypto/ECKey.h"
#include "Poco/Crypto/EVPPKey.h"
#include "Poco/Crypto/CipherFactory.h"
#include "Poco/Crypto/Cipher.h"
#include "Poco/Crypto/X509Certificate.h"
#include "Poco/Crypto/PKCS12Container.h"
#include "Poco/Crypto/CryptoException.h"
#include "Poco/TemporaryFile.h"
#include "Poco/File.h"
#include "Poco/Base64Decoder.h"
#include "Poco/Base64Encoder.h"
#include "Poco/MemoryStream.h"
#include "Poco/StreamCopier.h"
#include "Poco/Exception.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include <concepts>
#include <memory>
#include <sstream>
#include <fstream>
#include <iostream>
#include <cstring>
#include <utility>
#include <openssl/err.h>
#include <openssl/bio.h>


namespace {

// Helper to construct EVPPKey from RSAKey or ECKey.
// On OpenSSL 3.0+, uses getEVPPKey() to avoid deprecated template constructor.
#if POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)
inline Poco::Crypto::EVPPKey evpPKeyFromKey(const Poco::Crypto::RSAKey& key)
{
	return Poco::Crypto::EVPPKey(key.impl()->getEVPPKey());
}

inline Poco::Crypto::EVPPKey evpPKeyFromKey(const Poco::Crypto::ECKey& key)
{
	return Poco::Crypto::EVPPKey(key.impl()->getEVPPKey());
}
#else
inline Poco::Crypto::EVPPKey evpPKeyFromKey(Poco::Crypto::RSAKey& key)
{
	return Poco::Crypto::EVPPKey(&key);
}

inline Poco::Crypto::EVPPKey evpPKeyFromKey(Poco::Crypto::ECKey& key)
{
	return Poco::Crypto::EVPPKey(&key);
}
#endif


static_assert(!std::constructible_from<EVP_PKEY*, Poco::Crypto::EVPPKey&>);
static_assert(!std::constructible_from<const EVP_PKEY*, const Poco::Crypto::EVPPKey&>);
static_assert(std::same_as<decltype(std::declval<const Poco::Crypto::EVPPKey&>().handle()), const EVP_PKEY*>);

} // namespace


using namespace Poco::Crypto;
using Poco::TemporaryFile;
using Poco::StreamCopier;


static const std::string anyPemRSA(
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


static const std::string ecKeyPem(
	"-----BEGIN PRIVATE KEY-----\n"
	"MIGHAgEAMBMGByqGSM49AgEGCCqGSM49AwEHBG0wawIBAQQg5CvDo2repnprlgOd\n"
	"IgfpJvJxhOtTN52gxVgGjMWb4EahRANCAARjbG62l9X71ypzvbNCmzZnEuQyh2E4\n"
	"YeRrBplNWmqG8iwnnZj1t8HodYfV4aOj0ujWBVlxzhTF9X9A5e3hYWyJ\n"
	"-----END PRIVATE KEY-----\n"
);


static const std::string ecCertPem(
	"-----BEGIN CERTIFICATE-----\n"
	"MIIBhjCCASugAwIBAgIUJpL1rpVCYk3IpNxp0F3zbMadYGYwCgYIKoZIzj0EAwIw\n"
	"FzEVMBMGA1UEAwwMcG9jby1lYy10ZXN0MCAXDTI2MDkyMTExMzcxNVoYDzIxMjYw\n"
	"ODI4MTEzNzE1WjAXMRUwEwYDVQQDDAxwb2NvLWVjLXRlc3QwWTATBgcqhkjOPQIB\n"
	"BggqhkjOPQMBBwNCAARjbG62l9X71ypzvbNCmzZnEuQyh2E4YeRrBplNWmqG8iwn\n"
	"nZj1t8HodYfV4aOj0ujWBVlxzhTF9X9A5e3hYWyJo1MwUTAdBgNVHQ4EFgQUpiUG\n"
	"fVoHGsCTyrTKF7ITNAx1c70wHwYDVR0jBBgwFoAUpiUGfVoHGsCTyrTKF7ITNAx1\n"
	"c70wDwYDVR0TAQH/BAUwAwEB/zAKBggqhkjOPQQDAgNJADBGAiEAwm3XNpSxHnIq\n"
	"FApUJd61qx0b1waJGBT42tmG46dKJaECIQCTVtHffgGO1kbFiZOKVRAWi0iqc4AJ\n"
	"3bbrr05RmDfyBg==\n"
	"-----END CERTIFICATE-----\n"
);


// ecCertPem with the SubjectPublicKeyInfo algorithm OID changed to the unassigned 1.2.840.10045.2.99.
static const std::string ecCertUnknownAlgPem(
	"-----BEGIN CERTIFICATE-----\n"
	"MIIBhjCCASugAwIBAgIUJpL1rpVCYk3IpNxp0F3zbMadYGYwCgYIKoZIzj0EAwIw\n"
	"FzEVMBMGA1UEAwwMcG9jby1lYy10ZXN0MCAXDTI2MDkyMTExMzcxNVoYDzIxMjYw\n"
	"ODI4MTEzNzE1WjAXMRUwEwYDVQQDDAxwb2NvLWVjLXRlc3QwWTATBgcqhkjOPQJj\n"
	"BggqhkjOPQMBBwNCAARjbG62l9X71ypzvbNCmzZnEuQyh2E4YeRrBplNWmqG8iwn\n"
	"nZj1t8HodYfV4aOj0ujWBVlxzhTF9X9A5e3hYWyJo1MwUTAdBgNVHQ4EFgQUpiUG\n"
	"fVoHGsCTyrTKF7ITNAx1c70wHwYDVR0jBBgwFoAUpiUGfVoHGsCTyrTKF7ITNAx1\n"
	"c70wDwYDVR0TAQH/BAUwAwEB/zAKBggqhkjOPQQDAgNJADBGAiEAwm3XNpSxHnIq\n"
	"FApUJd61qx0b1waJGBT42tmG46dKJaECIQCTVtHffgGO1kbFiZOKVRAWi0iqc4AJ\n"
	"3bbrr05RmDfyBg==\n"
	"-----END CERTIFICATE-----\n"
);


static const std::string ED25519_PUBLIC_KEY_PEM(
	"-----BEGIN PUBLIC KEY-----\n"
	"MCowBQYDK2VwAyEAzHYjEj9q3Zv3Cbn+Yllid1rL5bMrUHeJoIX+AThpDQA=\n"
	"-----END PUBLIC KEY-----\n"
);


static const std::string ED25519_PRIVATE_KEY_PEM(
	"-----BEGIN PRIVATE KEY-----\n"
	"MC4CAQAwBQYDK2VwBCIEIJJt7jGK6CFIqDm61SaDeGyjXDwqEC37/lGhaunRl6HG\n"
	"-----END PRIVATE KEY-----\n"
);


static const std::string ED25519_CERT_PEM(
	"-----BEGIN CERTIFICATE-----\n"
	"MIIBTzCCAQGgAwIBAgIUf8BlOMyWWsfh9z70uG8N9pGHHcQwBQYDK2VwMBwxGjAY\n"
	"BgNVBAMMEXBvY28tZWQyNTUxOS10ZXN0MCAXDTI2MTEyNjA5NTYwMloYDzIxMjYx\n"
	"MTAyMDk1NjAyWjAcMRowGAYDVQQDDBFwb2NvLWVkMjU1MTktdGVzdDAqMAUGAytl\n"
	"cAMhAMx2IxI/at2b9wm5/mJZYnday+WzK1B3iaCF/gE4aQ0Ao1MwUTAdBgNVHQ4E\n"
	"FgQUdUO1v2Ju2nWwZXZKjMCHk8aXYGwwHwYDVR0jBBgwFoAUdUO1v2Ju2nWwZXZK\n"
	"jMCHk8aXYGwwDwYDVR0TAQH/BAUwAwEB/zAFBgMrZXADQQCFOCxfb7kv0OttdIhH\n"
	"20W+FOoTRlo1KQcCxKJXr5/siic/yq+3IY7BlAI3uEfay2/OnYpTeNQAWdn9RDo7\n"
	"Q6wH\n"
	"-----END CERTIFICATE-----\n"
);


EVPTest::EVPTest(const std::string& name): CppUnit::TestCase(name)
{
}


EVPTest::~EVPTest() = default;


void EVPTest::testRSAEVPPKey()
{
	try
	{
		auto key = std::make_unique<RSAKey>(RSAKey::KL_1024, RSAKey::EXP_SMALL);
		assertTrue(key->type() == Poco::Crypto::KeyPair::KT_RSA);
		// construct EVPPKey from RSAKey
		EVPPKey* pKey = new EVPPKey(evpPKeyFromKey(*key));
		// EVPPKey increments reference count, so freeing the original must be ok
		key.reset();

		assertTrue (!pKey->isSupported(0));
		assertTrue (!pKey->isSupported(-1));
		assertTrue (pKey->isSupported(pKey->type()));
		assertTrue (pKey->type() == EVP_PKEY_RSA);

		// construct RSAKey from const EVPPKey&
		key = std::make_unique<RSAKey>(*pKey);
		delete pKey;
		assertTrue(key->type() == Poco::Crypto::KeyPair::KT_RSA);
		// construct EVPPKey from RSAKey
		pKey = new EVPPKey(evpPKeyFromKey(*key));
		assertTrue (pKey->type() == EVP_PKEY_RSA);

		BIO* bioPriv1 = BIO_new(BIO_s_mem());
		BIO* bioPub1 = BIO_new(BIO_s_mem());
		assertTrue (0 != PEM_write_bio_PrivateKey(bioPriv1, pKey->handle(), nullptr, nullptr, 0, nullptr, nullptr));
		assertTrue (0 != PEM_write_bio_PUBKEY(bioPub1, pKey->handle()));
		char* pPrivData1;
		long sizePriv1 = BIO_get_mem_data(bioPriv1, &pPrivData1);
		char* pPubData1;
		long sizePub1 = BIO_get_mem_data(bioPub1, &pPubData1);

		// construct EVPPKey from EVP_PKEY*
		EVPPKey evpPKey(pKey->handle());
		// EVPPKey makes duplicate, so freeing the original must be ok
		delete pKey;
		assertTrue (evpPKey.type() == EVP_PKEY_RSA);

		BIO* bioPriv2 = BIO_new(BIO_s_mem());
		BIO* bioPub2 = BIO_new(BIO_s_mem());
		assertTrue ( 0 != PEM_write_bio_PrivateKey(bioPriv2, evpPKey.handle(), nullptr, nullptr, 0, nullptr, nullptr));
		assertTrue (0 != PEM_write_bio_PUBKEY(bioPub2, evpPKey.handle()));
		char* pPrivData2;
		long sizePriv2 = BIO_get_mem_data(bioPriv2, &pPrivData2);
		char* pPubData2;
		long sizePub2 = BIO_get_mem_data(bioPub2, &pPubData2);

		assertTrue (sizePriv1 && (sizePriv1 == sizePriv2));
		assertTrue (0 == memcmp(pPrivData1, pPrivData2, sizePriv1));
		assertTrue (sizePub1 && (sizePub1 == sizePub2));
		assertTrue (0 == memcmp(pPubData1, pPubData2, sizePub1));

		BIO_free(bioPub2);
		BIO_free(bioPriv2);

		// copy
		EVPPKey evpPKey2(evpPKey);
		assertTrue (evpPKey2.type() == EVP_PKEY_RSA);
		bioPriv2 = BIO_new(BIO_s_mem());
		bioPub2 = BIO_new(BIO_s_mem());
		assertTrue (0 != PEM_write_bio_PrivateKey(bioPriv2, evpPKey2.handle(), nullptr, nullptr, 0, nullptr, nullptr));
		assertTrue (0 != PEM_write_bio_PUBKEY(bioPub2, evpPKey2.handle()));
		sizePriv2 = BIO_get_mem_data(bioPriv2, &pPrivData2);
		sizePub2 = BIO_get_mem_data(bioPub2, &pPubData2);

		assertTrue (sizePriv1 && (sizePriv1 == sizePriv2));
		assertTrue (0 == memcmp(pPrivData1, pPrivData2, sizePriv1));
		assertTrue (sizePub1 && (sizePub1 == sizePub2));
		assertTrue (0 == memcmp(pPubData1, pPubData2, sizePub1));

		BIO_free(bioPub2);
		BIO_free(bioPriv2);

		// move
		EVPPKey evpPKey3(std::move(evpPKey2));
		assertTrue (evpPKey3.type() == EVP_PKEY_RSA);
		bioPriv2 = BIO_new(BIO_s_mem());
		bioPub2 = BIO_new(BIO_s_mem());
		assertTrue (0 != PEM_write_bio_PrivateKey(bioPriv2, evpPKey3.handle(), nullptr, nullptr, 0, nullptr, nullptr));
		assertTrue (0 != PEM_write_bio_PUBKEY(bioPub2, evpPKey3.handle()));
		sizePriv2 = BIO_get_mem_data(bioPriv2, &pPrivData2);
		sizePub2 = BIO_get_mem_data(bioPub2, &pPubData2);

		assertTrue (sizePriv1 && (sizePriv1 == sizePriv2));
		assertTrue (0 == memcmp(pPrivData1, pPrivData2, sizePriv1));
		assertTrue (sizePub1 && (sizePub1 == sizePub2));
		assertTrue (0 == memcmp(pPubData1, pPubData2, sizePub1));

		BIO_free(bioPub2);
		BIO_free(bioPriv2);
		BIO_free(bioPub1);
		BIO_free(bioPriv1);
	}
	catch (Poco::Exception& ex)
	{
		std::cerr << ex.displayText() << std::endl;
		throw;
	}
}


void EVPTest::testRSAEVPSaveLoadStream()
{
	RSAKey rsaKey(RSAKey::KL_1024, RSAKey::EXP_SMALL);
	EVPPKey key(evpPKeyFromKey(rsaKey));
	std::ostringstream strPub;
	std::ostringstream strPriv;
	key.save(&strPub, &strPriv, "testpwd");
	std::string pubKey = strPub.str();
	std::string privKey = strPriv.str();

	// now do the round trip
	std::istringstream iPub(pubKey);
	std::istringstream iPriv(privKey);
	EVPPKey key2(&iPub, &iPriv, "testpwd");

	assertTrue (key == key2);
	assertTrue (!(key != key2));
	RSAKey rsaKeyNE(RSAKey::KL_1024, RSAKey::EXP_LARGE);
	EVPPKey keyNE(evpPKeyFromKey(rsaKeyNE));
	assertTrue (key != keyNE);
	assertTrue (!(key == keyNE));
	assertTrue (key2 != keyNE);;
	assertTrue (!(key2 == keyNE));

	std::ostringstream strPub2;
	std::ostringstream strPriv2;
	key2.save(&strPub2, &strPriv2, "testpwd");
	assertTrue (strPub2.str() == pubKey);

	std::istringstream iPriv2(strPriv2.str());
	EVPPKey key3(nullptr, &iPriv2, "testpwd");
	std::ostringstream strPub3;
	key3.save(&strPub3);
	assertTrue (strPub3.str() == pubKey);
}


void EVPTest::testRSAEVPSaveLoadStreamNoPass()
{
	RSAKey rsaKey(RSAKey::KL_1024, RSAKey::EXP_SMALL);
	EVPPKey key(evpPKeyFromKey(rsaKey));
	std::ostringstream strPub;
	std::ostringstream strPriv;
	key.save(&strPub, &strPriv);
	std::string pubKey = strPub.str();
	std::string privKey = strPriv.str();

	// now do the round trip
	std::istringstream iPub(pubKey);
	std::istringstream iPriv(privKey);
	EVPPKey key2(&iPub, &iPriv);

	assertTrue (key == key2);
	assertTrue (!(key != key2));
	RSAKey rsaKeyNE(RSAKey::KL_1024, RSAKey::EXP_LARGE);
	EVPPKey keyNE(evpPKeyFromKey(rsaKeyNE));
	assertTrue (key != keyNE);
	assertTrue (!(key == keyNE));
	assertTrue (key2 != keyNE);;
	assertTrue (!(key2 == keyNE));

	std::istringstream iPriv2(privKey);
	EVPPKey key3(nullptr, &iPriv2);
	std::ostringstream strPub3;
	key3.save(&strPub3);
	std::string pubFromPrivate = strPub3.str();
	assertTrue (pubFromPrivate == pubKey);
}


void EVPTest::testECEVPPKey()
{
	try
	{
		std::string curveName = ECKey::getCurveName();
		if (!curveName.empty())
		{
			EVPPKey* pKey = new EVPPKey(curveName);
			assertTrue(pKey != nullptr);
			assertTrue (!pKey->isSupported(0));
			assertTrue (!pKey->isSupported(-1));
			assertTrue (pKey->isSupported(pKey->type()));
			assertTrue (pKey->type() == EVP_PKEY_EC);

			BIO* bioPriv1 = BIO_new(BIO_s_mem());
			BIO* bioPub1 = BIO_new(BIO_s_mem());
			assertTrue (0 != PEM_write_bio_PrivateKey(bioPriv1, pKey->handle(), nullptr, nullptr, 0, nullptr, nullptr));
			assertTrue (0 != PEM_write_bio_PUBKEY(bioPub1, pKey->handle()));
			char* pPrivData1;
			long sizePriv1 = BIO_get_mem_data(bioPriv1, &pPrivData1);
			char* pPubData1;
			long sizePub1 = BIO_get_mem_data(bioPub1, &pPubData1);

			// construct EVPPKey from EVP_PKEY*
			EVPPKey evpPKey(pKey->handle());
			assertTrue (evpPKey.type() == EVP_PKEY_EC);
			// EVPPKey makes duplicate, so freeing the original must be ok
			delete pKey;

			BIO* bioPriv2 = BIO_new(BIO_s_mem());
			BIO* bioPub2 = BIO_new(BIO_s_mem());
			assertTrue (0 != PEM_write_bio_PrivateKey(bioPriv2, evpPKey.handle(), nullptr, nullptr, 0, nullptr, nullptr));
			assertTrue (0 != PEM_write_bio_PUBKEY(bioPub2, evpPKey.handle()));
			char* pPrivData2;
			long sizePriv2 = BIO_get_mem_data(bioPriv2, &pPrivData2);
			char* pPubData2;
			long sizePub2 = BIO_get_mem_data(bioPub2, &pPubData2);

			assertTrue (sizePriv1 && (sizePriv1 == sizePriv2));
			assertTrue (0 == memcmp(pPrivData1, pPrivData2, sizePriv1));
			assertTrue (sizePub1 && (sizePub1 == sizePub2));
			assertTrue (0 == memcmp(pPubData1, pPubData2, sizePub1));

			BIO_free(bioPub2);
			BIO_free(bioPriv2);

			// copy
			EVPPKey evpPKey2(evpPKey);
			assertTrue (evpPKey2.type() == EVP_PKEY_EC);
			bioPriv2 = BIO_new(BIO_s_mem());
			bioPub2 = BIO_new(BIO_s_mem());
			assertTrue (0 != PEM_write_bio_PrivateKey( bioPriv2, evpPKey2.handle(), nullptr, nullptr, 0, nullptr, nullptr));
			assertTrue (0 != PEM_write_bio_PUBKEY(bioPub2, evpPKey2.handle()));
			sizePriv2 = BIO_get_mem_data(bioPriv2, &pPrivData2);
			sizePub2 = BIO_get_mem_data(bioPub2, &pPubData2);

			assertTrue (sizePriv1 && (sizePriv1 == sizePriv2));
			assertTrue (0 == memcmp(pPrivData1, pPrivData2, sizePriv1));
			assertTrue (sizePub1 && (sizePub1 == sizePub2));
			assertTrue (0 == memcmp(pPubData1, pPubData2, sizePub1));

			BIO_free(bioPub2);
			BIO_free(bioPriv2);

			// move
			EVPPKey evpPKey3(std::move(evpPKey2));
			assertTrue (evpPKey3.type() == EVP_PKEY_EC);
			bioPriv2 = BIO_new(BIO_s_mem());
			bioPub2 = BIO_new(BIO_s_mem());
			assertTrue(0 != PEM_write_bio_PrivateKey( bioPriv2, evpPKey3.handle(), nullptr, nullptr, 0, nullptr, nullptr));
			assertTrue (0 != PEM_write_bio_PUBKEY(bioPub2, evpPKey3.handle()));
			sizePriv2 = BIO_get_mem_data(bioPriv2, &pPrivData2);
			sizePub2 = BIO_get_mem_data(bioPub2, &pPubData2);

			assertTrue (sizePriv1 && (sizePriv1 == sizePriv2));
			assertTrue (0 == memcmp(pPrivData1, pPrivData2, sizePriv1));
			assertTrue (sizePub1 && (sizePub1 == sizePub2));
			assertTrue (0 == memcmp(pPubData1, pPubData2, sizePub1));

			BIO_free(bioPub2);
			BIO_free(bioPriv2);
			BIO_free(bioPub1);
			BIO_free(bioPriv1);
		}
		else
			std::cerr << "No elliptic curves found!" << std::endl;
	}
	catch (Poco::Exception& ex)
	{
		std::cerr << ex.displayText() << std::endl;
		throw;
	}
}


void EVPTest::testECEVPSaveLoadStream()
{
	try
	{
		std::string curveName = ECKey::getCurveName();
		if (!curveName.empty())
		{
			EVPPKey key(curveName);
			std::ostringstream strPub;
			std::ostringstream strPriv;
			key.save(&strPub, &strPriv, "testpwd");
			std::string pubKey = strPub.str();
			std::string privKey = strPriv.str();

			// now do the round trip
			std::istringstream iPub(pubKey);
			std::istringstream iPriv(privKey);
			EVPPKey key2(&iPub, &iPriv, "testpwd");

			std::ostringstream strPubE;
			std::ostringstream strPrivE;
			key2.save(&strPubE, &strPrivE, "testpwd");
			assertTrue (strPubE.str() == pubKey);
			assertTrue (key == key2);
			assertTrue (!(key != key2));
			ECKey ecKeyNE(curveName);
			EVPPKey keyNE(evpPKeyFromKey(ecKeyNE));
			assertTrue (key != keyNE);
			assertTrue (!(key == keyNE));
			assertTrue (key2 != keyNE);
			assertTrue (!(key2 == keyNE));

			std::ostringstream strPub2;
			std::ostringstream strPriv2;
			key2.save(&strPub2, &strPriv2, "testpwd");
			assertTrue (strPub2.str() == pubKey);

			std::istringstream iPriv2(strPriv2.str());
			EVPPKey key3(nullptr, &iPriv2, "testpwd");
			std::ostringstream strPub3;
			key3.save(&strPub3);
			std::string pubFromPrivate = strPub3.str();
			assertTrue (pubFromPrivate == pubKey);
		}
		else
			std::cerr << "No elliptic curves found!" << std::endl;
	}
	catch (Poco::Exception& ex)
	{
		std::cerr << ex.displayText() << std::endl;
		throw;
	}
}


void EVPTest::testECEVPSaveLoadStreamNoPass()
{
	try
	{
		std::string curveName = ECKey::getCurveName();
		if (!curveName.empty())
		{
			EVPPKey key(curveName);
			std::ostringstream strPub;
			std::ostringstream strPriv;
			key.save(&strPub, &strPriv);
			std::string pubKey = strPub.str();
			std::string privKey = strPriv.str();

			// now do the round trip
			std::istringstream iPub(pubKey);
			std::istringstream iPriv(privKey);
			EVPPKey key2(&iPub, &iPriv);

			std::ostringstream strPubE;
			std::ostringstream strPrivE;
			key2.save(&strPubE, &strPrivE);
			assertTrue (strPubE.str() == pubKey);
			assertTrue (key == key2);
			assertTrue (!(key != key2));
			ECKey ecKeyNE(curveName);
			EVPPKey keyNE(evpPKeyFromKey(ecKeyNE));
			assertTrue (key != keyNE);
			assertTrue (!(key == keyNE));
			assertTrue (key2 != keyNE);
			assertTrue (!(key2 == keyNE));

			std::ostringstream strPub2;
			std::ostringstream strPriv2;
			key2.save(&strPub2, &strPriv2);
			assertTrue (strPub2.str() == pubKey);
			assertTrue (strPriv2.str() == privKey);

			std::istringstream iPriv2(privKey);
			EVPPKey key3(nullptr, &iPriv2);
			std::ostringstream strPub3;
			key3.save(&strPub3);
			std::string pubFromPrivate = strPub3.str();
			assertTrue (pubFromPrivate == pubKey);
		}
		else
			std::cerr << "No elliptic curves found!" << std::endl;
	}
	catch (Poco::Exception& ex)
	{
		std::cerr << ex.displayText() << std::endl;
		throw;
	}
}


void EVPTest::testECEVPSaveLoadFile()
{
	try
	{
		std::string curveName = ECKey::getCurveName();
		if (!curveName.empty())
		{
			EVPPKey key(curveName);
			TemporaryFile filePub;
			TemporaryFile filePriv;
			key.save(filePub.path(), filePriv.path(), "testpwd");
			std::ifstream ifPub(filePub.path().c_str());
			std::ifstream ifPriv(filePriv.path().c_str());
			std::string pubKey;
			std::string privKey;
			StreamCopier::copyToString(ifPub, pubKey);
			StreamCopier::copyToString(ifPriv, privKey);

			EVPPKey key2(filePub.path(), filePriv.path(), "testpwd");

			std::ostringstream strPubE;
			std::ostringstream strPrivE;
			key2.save(&strPubE, &strPrivE, "testpwd");
			assertTrue (strPubE.str() == pubKey);
			assertTrue (key == key2);
			assertTrue (!(key != key2));
			ECKey ecKeyNE(curveName);
			EVPPKey keyNE(evpPKeyFromKey(ecKeyNE));
			assertTrue (key != keyNE);
			assertTrue (!(key == keyNE));
			assertTrue (key2 != keyNE);
			assertTrue (!(key2 == keyNE));

			std::ostringstream strPub2;
			std::ostringstream strPriv2;
			key2.save(&strPub2, &strPriv2, "testpwd");
			assertTrue (strPub2.str() == pubKey);

			EVPPKey key3("", filePriv.path(),  "testpwd");
			std::ostringstream strPub3;
			key3.save(&strPub3);
			std::string pubFromPrivate = strPub3.str();
			assertTrue (pubFromPrivate == pubKey);
		}
		else
			std::cerr << "No elliptic curves found!" << std::endl;
	}
	catch (Poco::Exception& ex)
	{
		std::cerr << ex.displayText() << std::endl;
		throw;
	}
}


void EVPTest::testECEVPSaveLoadFileNoPass()
{
	try
	{
		std::string curveName = ECKey::getCurveName();
		if (!curveName.empty())
		{
			EVPPKey key(curveName);
			TemporaryFile filePub;
			TemporaryFile filePriv;
			key.save(filePub.path(), filePriv.path());
			std::ifstream ifPub(filePub.path().c_str());
			std::ifstream ifPriv(filePriv.path().c_str());
			std::string pubKey;
			std::string privKey;
			StreamCopier::copyToString(ifPub, pubKey);
			StreamCopier::copyToString(ifPriv, privKey);

			EVPPKey key2(filePub.path(), filePriv.path());
			std::ostringstream strPub2;
			std::ostringstream strPriv2;
			key2.save(&strPub2, &strPriv2);
			assertTrue (strPub2.str() == pubKey);

			EVPPKey key3("", filePriv.path());
			std::ostringstream strPub3;
			key3.save(&strPub3);
			std::string pubFromPrivate = strPub3.str();
			assertTrue (pubFromPrivate == pubKey);
		}
		else
			std::cerr << "No elliptic curves found!" << std::endl;
	}
	catch (Poco::Exception& ex)
	{
		std::cerr << ex.displayText() << std::endl;
		throw;
	}
}


void EVPTest::testECEVPLoadKeyWrongPassword()
{
	// Test for issue #4627: Loading a password-protected key with empty password
	// should throw an exception, not prompt stdin.
	try
	{
		std::string curveName = ECKey::getCurveName();
		if (!curveName.empty())
		{
			EVPPKey key(curveName);
			TemporaryFile filePub;
			TemporaryFile filePriv;
			key.save(filePub.path(), filePriv.path(), "testpwd");

			// Try to load with empty password - should throw, not prompt stdin
			try
			{
				EVPPKey keyBadPass("", filePriv.path(), "");
				fail("Loading password-protected key with empty password should throw");
			}
			catch (const Poco::Exception&)
			{
				// Expected - key requires password but none provided
			}

			// Try to load with wrong password - should also throw
			try
			{
				EVPPKey keyBadPass("", filePriv.path(), "wrongpwd");
				fail("Loading password-protected key with wrong password should throw");
			}
			catch (const Poco::Exception&)
			{
				// Expected - wrong password
			}
		}
		else
			std::cerr << "No elliptic curves found!" << std::endl;
	}
	catch (Poco::Exception& ex)
	{
		std::cerr << ex.displayText() << std::endl;
		throw;
	}
}


void EVPTest::testRSAEVPKeyFromX509()
{
	std::istringstream str(anyPemRSA);
	X509Certificate cert(str);
	EVPPKey publicKey(cert);
	std::istringstream str2(anyPemRSA);
	EVPPKey privateKey(nullptr, &str2, "test");
	Cipher::Ptr pCipher = CipherFactory::defaultFactory().createCipher(publicKey);
	Cipher::Ptr pCipher2 = CipherFactory::defaultFactory().createCipher(privateKey);
	std::string val("lets do some encryption");
	std::string enc = pCipher->encryptString(val);
	std::string dec = pCipher2->decryptString(enc);
	assertTrue (dec == val);
}


void EVPTest::testRSAEVPKeyFromPKCS12()
{
	std::string file = PKCS12ContainerTest::getTestFilesPath("full");
	PKCS12Container pkcs12(file.c_str(), "crypto");
	assertTrue (pkcs12.hasKey());
	EVPPKey pKey(pkcs12);
	assertTrue (EVP_PKEY_RSA == pKey.type());
	Cipher::Ptr pCipher = CipherFactory::defaultFactory().createCipher(pKey);
	Cipher::Ptr pCipher2 = CipherFactory::defaultFactory().createCipher(pKey);
	std::string val("lets do some encryption");
	std::string enc = pCipher->encryptString(val);
	std::string dec = pCipher2->decryptString(enc);
	assertTrue (dec == val);
}


void EVPTest::testRSAEVPKeyByLength()
{
	try
	{
		EVPPKey key(EVP_PKEY_RSA, 1024);
		std::ostringstream strPub;
		std::ostringstream strPriv;
		key.save(&strPub, &strPriv);
		std::string pubKey = strPub.str();
		std::string privKey = strPriv.str();

		// now do the round trip
		std::istringstream iPub(pubKey);
		std::istringstream iPriv(privKey);
		EVPPKey key2(&iPub, &iPriv);

		assertTrue (key == key2);
		assertTrue (!(key != key2));

		EVPPKey keyNE(EVP_PKEY_RSA, 2048);
		assertTrue (key != keyNE);
		assertTrue (!(key == keyNE));
		assertTrue (key2 != keyNE);;
		assertTrue (!(key2 == keyNE));

		std::istringstream iPriv2(privKey);
		EVPPKey key3(nullptr, &iPriv2);
		std::ostringstream strPub3;
		key3.save(&strPub3);
		std::string pubFromPrivate = strPub3.str();
		assertTrue (pubFromPrivate == pubKey);
	}
	catch(Poco::Exception& ex)
	{
		std::cerr << ex.displayText() << std::endl;
		throw;
	}
}

#if POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)

void EVPTest::testECEVPKeyByLength()
{
	try
	{
		EVPPKey key(EVP_PKEY_EC, NID_X9_62_prime256v1);
		std::ostringstream strPub;
		std::ostringstream strPriv;
		key.save(&strPub, &strPriv);
		std::string pubKey = strPub.str();
		std::string privKey = strPriv.str();

		// now do the round trip
		std::istringstream iPub(pubKey);
		std::istringstream iPriv(privKey);
		EVPPKey key2(&iPub, &iPriv);

		assertTrue (key == key2);
		assertTrue (!(key != key2));

		EVPPKey keyNE(EVP_PKEY_EC, NID_X9_62_prime256v1);
		assertTrue (key != keyNE);
		assertTrue (!(key == keyNE));
		assertTrue (key2 != keyNE);;
		assertTrue (!(key2 == keyNE));

		std::istringstream iPriv2(privKey);
		EVPPKey key3(nullptr, &iPriv2);
		std::ostringstream strPub3;
		key3.save(&strPub3);
		std::string pubFromPrivate = strPub3.str();
		assertTrue (pubFromPrivate == pubKey);
	}
	catch(Poco::Exception& ex)
	{
		std::cerr << ex.displayText() << std::endl;
		throw;
	}
}

void EVPTest::testEVPKeyByModulus()
{
	std::string e = "AQAB";
	std::string n = "ylJgMkU_bDwCLzMlo47igdZ-AC8oUbtGJUOUHnuJdjflpim7FOxw0zXYf9m0tzND0Bt1y7MPyVtf-3rwInvdgi65CZEJ3kt5PE0g6trPbvyW6hJcVeOsQvSErj33mY6RsjndLhNE-RY36G8o603au64lTOYSb9HjzzRFo4F_faEgQ02jpEYkLIWwf7PboExDbd6NGMV0uume8YA6eB3z5BwfMMHyRZA0FcIzj6F0V-hDqBaJkWegpJsukgpfO7JDKaU5rlor7j6CdbfLaWorYTCUH3F-bXZ1ojBe0wHRGEgEZBNa46A3clgNohQuuNzf4K12NFGnEl_TIFRcLm6M0Q";
	try
	{
		unsigned long exponent = 0;
		if ((e == "AQAB") || (e == "AAEAAQ"))
		{
			exponent = RSA_F4; //Poco::Crypto::RSAKey::Exponent::EXP_LARGE
		}
		else
		{
			std::cerr << "invalid exponent" << std::endl;
			throw;
		}
		std::string nBinary;
		std::ostringstream ofs;
		Poco::MemoryInputStream cIn(n.data(), n.length());
		Poco::Base64Decoder decoder(cIn, Poco::Base64EncodingOptions::BASE64_URL_ENCODING | Poco::Base64EncodingOptions::BASE64_NO_PADDING);
		Poco::StreamCopier::copyStream(decoder, ofs);
		nBinary=ofs.str();
		std::vector<unsigned char> public_key(nBinary.begin(), nBinary.end());
		Poco::Crypto::EVPPKey cKey(&public_key, nullptr, exponent, EVP_PKEY_RSA);
		Poco::SharedPtr<Poco::Crypto::RSAKey> pKey = new Poco::Crypto::RSAKey(cKey);
	}
	catch(Poco::Exception& ex)
	{
		std::cerr << ex.displayText() << std::endl;
		throw;
	}
}

#endif // POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)


void EVPTest::testCompareDifferentKeyTypes()
{
	ErrorQueueCleaner cleaner;

	EVPPKey rsa(EVP_PKEY_RSA, 2048);
	EVPPKey ec(EVP_PKEY_EC, NID_X9_62_prime256v1);

	ERR_clear_error();
	assertTrue (!(rsa == ec));
	assertTrue (rsa != ec);
	assertTrue (ERR_peek_error() == 0);

	// An error queued before the comparison belongs to the caller and must survive it.
	const unsigned char junk[] = { 0xFF };
	const unsigned char* p = junk;
	assertTrue (d2i_X509(nullptr, &p, 1) == nullptr);
	const unsigned long pending = ERR_peek_last_error();
	assertTrue (pending != 0);
	assertTrue (!(rsa == ec));
	assertTrue (ERR_peek_last_error() == pending);
}


void EVPTest::testKeyFromCertificateUnknownAlgorithm()
{
	ErrorQueueCleaner cleaner;

	std::istringstream str(ecCertUnknownAlgPem);
	X509Certificate cert(str);

	ERR_clear_error();
	try
	{
		EVPPKey key(cert);
		fail("EVPPKey from a certificate with an unknown key algorithm must throw");
	}
	catch (const OpenSSLException&) {}
	assertTrue (ERR_peek_error() == 0);

	ERR_clear_error();
	try
	{
		RSAKey key(cert);
		fail("RSAKey from a certificate with an unknown key algorithm must throw");
	}
	catch (const OpenSSLException&) {}
	assertTrue (ERR_peek_error() == 0);

	ERR_clear_error();
	try
	{
		ECKey key(cert);
		fail("ECKey from a certificate with an unknown key algorithm must throw");
	}
	catch (const OpenSSLException&) {}
	assertTrue (ERR_peek_error() == 0);
}


void EVPTest::testSaveCannotCreateFile()
{
	ErrorQueueCleaner cleaner;

	EVPPKey key(EVP_PKEY_EC, NID_X9_62_prime256v1);
	TemporaryFile tmp;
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


void EVPTest::testSaveFlushFailure()
{
	// /dev/full accepts the write and fails the flush; it exists on Linux only.
	if (!Poco::File("/dev/full").exists()) return;

	ErrorQueueCleaner cleaner;

	EVPPKey key(EVP_PKEY_EC, NID_X9_62_prime256v1);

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


void EVPTest::testSavePrivateKeyFilePermissions()
{
#if defined(POCO_OS_FAMILY_UNIX)
	const UmaskGuard umaskGuard(S_IWGRP | S_IWOTH);
	EVPPKey key(EVP_PKEY_EC, NID_X9_62_prime256v1);

	TemporaryFile filePub;
	TemporaryFile filePriv;
	key.save(filePub.path(), filePriv.path());
	assertEqual (S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH, permissions(filePub.path()));
	assertEqual (S_IRUSR | S_IWUSR, permissions(filePriv.path()));

	// The permissions of an existing file are kept, its content is replaced.
	TemporaryFile existing;
	std::ofstream(existing.path()) << std::string(10000, 'x');
	assertTrue (::chmod(existing.path().c_str(), S_IRUSR | S_IWUSR | S_IRGRP) == 0);
	key.save("", existing.path(), "testpwd");
	assertEqual (S_IRUSR | S_IWUSR | S_IRGRP, permissions(existing.path()));
	assertTrue (key == EVPPKey("", existing.path(), "testpwd"));
	assertTrue (existing.getSize() < 10000);
#endif
}


void EVPTest::testSaveErrorWithoutPassphrase()
{
#if POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)
	ErrorQueueCleaner cleaner;

	// Curve parameters without a key: OpenSSL has no public key to write.
	// Older versions do not check this and crash.
	const std::unique_ptr<EVP_PKEY_CTX, decltype(&EVP_PKEY_CTX_free)> pCtx(EVP_PKEY_CTX_new_id(EVP_PKEY_EC, nullptr), EVP_PKEY_CTX_free);
	assertTrue (EVP_PKEY_paramgen_init(pCtx.get()) == 1);
	assertTrue (EVP_PKEY_CTX_set_ec_paramgen_curve_nid(pCtx.get(), NID_X9_62_prime256v1) == 1);
	EVP_PKEY* pParams = nullptr;
	assertTrue (EVP_PKEY_paramgen(pCtx.get(), &pParams) == 1);
	const std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> pParamsHolder(pParams, EVP_PKEY_free);
	EVPPKey key(pParams);

	TemporaryFile filePub;
	TemporaryFile filePriv;
	try
	{
		key.save(filePub.path(), filePriv.path(), "testpwd");
		fail("Saving a key without a public key must throw");
	}
	catch (const Poco::WriteFileException& exc)
	{
		assertTrue (exc.message().find(filePub.path()) != std::string::npos);
		assertTrue (exc.message().find("testpwd") == std::string::npos);
	}
#endif
}


void EVPTest::testECKeyFromCertificate()
{
	ErrorQueueCleaner cleaner;

	std::istringstream str(ecCertPem);
	X509Certificate cert(str);

	ERR_clear_error();
	ECKey key(cert);
	assertTrue (key.size() == 256);
	assertTrue (ERR_peek_error() == 0);
}


void EVPTest::testRSAKeyFromECCertificate()
{
	ErrorQueueCleaner cleaner;

	std::istringstream str(ecCertPem);
	X509Certificate cert(str);

	ERR_clear_error();
	try
	{
		RSAKey key(cert);
		fail("RSAKey from an EC certificate must throw");
	}
	catch (const OpenSSLException&) {}
	assertTrue (ERR_peek_error() == 0);
}


void EVPTest::testRSAKeyFromECPKCS12()
{
	ErrorQueueCleaner cleaner;

	std::istringstream keyStream(ecKeyPem);
	EVPPKey ecKey(nullptr, &keyStream);
	std::istringstream certStream(ecCertPem);
	X509Certificate ecCert(certStream);

	const PKCS12Container cont = PKCS12ContainerTest::createContainer(ecKey.handle(),
		const_cast<X509*>(ecCert.certificate()), "pass");
	assertTrue (cont.hasKey());

	ERR_clear_error();
	try
	{
		RSAKey key(cont);
		fail("RSAKey from a container with an EC key must throw");
	}
	catch (const OpenSSLException&) {}
	assertTrue (ERR_peek_error() == 0);
}


void EVPTest::testUnsupportedKeyType()
{
	ErrorQueueCleaner cleaner;

	std::istringstream keyStream(ED25519_PUBLIC_KEY_PEM);
	try
	{
		EVPPKey key(&keyStream, nullptr);
		fail("EVPPKey from an Ed25519 public key must throw");
	}
	catch (const Poco::NotImplementedException&) {}

	std::istringstream certStream(ED25519_CERT_PEM);
	X509Certificate cert(certStream);
	try
	{
		EVPPKey key(cert);
		fail("EVPPKey from an Ed25519 certificate must throw");
	}
	catch (const Poco::NotImplementedException&) {}
}


void EVPTest::testKeyAssignment()
{
	ErrorQueueCleaner cleaner;

	EVPPKey source(EVP_PKEY_EC, NID_X9_62_prime256v1);
	EVPPKey target(EVP_PKEY_EC, NID_X9_62_prime256v1);
	assertTrue (target != source);

	target = source;
	assertTrue (target == source);

	// Through a reference: a direct self-assignment draws a compiler warning.
	EVPPKey& self = target;
	target = self;
	assertTrue (target == source);

	target = std::move(self);
	assertTrue (target.type() == EVP_PKEY_EC);
	assertTrue (target == source);

	EVPPKey moveTarget(EVP_PKEY_EC, NID_X9_62_prime256v1);
	EVPPKey moveSource(source);
	moveTarget = std::move(moveSource);
	assertTrue (moveTarget == source);

	// A private key is loaded without the type check, so the assignment is the first to check the type.
	std::istringstream keyStream(ED25519_PRIVATE_KEY_PEM);
	const EVPPKey otherTypeKey(nullptr, &keyStream);
	const EVPPKey previous(target);
	try
	{
		target = otherTypeKey;
		fail("assigning a key of an unsupported type must throw");
	}
	catch (const Poco::NotImplementedException&) {}
	assertTrue (target == previous);
}


void EVPTest::testMovePrivateKeyOfOtherType()
{
	ErrorQueueCleaner cleaner;

	// A private key is loaded without the type check, so moving it must not check the type either.
	std::istringstream keyStream(ED25519_PRIVATE_KEY_PEM);
	EVPPKey key(nullptr, &keyStream);
	EVPPKey moved(std::move(key));
	assertTrue (moved.type() == EVP_PKEY_ED25519);
}


void EVPTest::testKeyMovedFrom()
{
	ErrorQueueCleaner cleaner;

	EVPPKey key(EVP_PKEY_EC, NID_X9_62_prime256v1);
	const EVPPKey moved(std::move(key));
	const EVPPKey& movedFrom = key; // NOLINT(bugprone-use-after-move)
	assertTrue (movedFrom.handle() == nullptr);
	assertTrue (movedFrom.type() == NID_undef);

	EVPPKey copy(movedFrom);
	assertTrue (copy.handle() == nullptr);

	EVPPKey assigned(moved);
	assigned = movedFrom;
	assertTrue (assigned.handle() == nullptr);

	TemporaryFile publicKeyFile;
	std::ostringstream publicKeyStream;

	try
	{
		static_cast<void>(movedFrom.name());
		fail("must throw");
	}
	catch (const Poco::NullPointerException&) {}

	try
	{
		movedFrom.save(publicKeyFile.path());
		fail("must throw");
	}
	catch (const Poco::NullPointerException&) {}

	try
	{
		movedFrom.save(&publicKeyStream);
		fail("must throw");
	}
	catch (const Poco::NullPointerException&) {}

	try
	{
		static_cast<void>(movedFrom == moved);
		fail("must throw");
	}
	catch (const Poco::NullPointerException&) {}

	try
	{
		static_cast<void>(moved == movedFrom);
		fail("must throw");
	}
	catch (const Poco::NullPointerException&) {}
}


void EVPTest::testHandle()
{
	EVPPKey key(EVP_PKEY_EC, NID_X9_62_prime256v1);
	const EVPPKey& constKey = key;
	const EVP_PKEY* pKey = key.handle();
	assertTrue (pKey != nullptr);
	assertTrue (constKey.handle() == pKey);

	EVPPKey copy(key);
	assertTrue (copy.handle() != nullptr);
	assertTrue (copy.handle() != pKey);

	EVPPKey moved(std::move(key));
	assertTrue (moved.handle() == pKey);

	copy = std::move(moved);
	assertTrue (copy.handle() == pKey);
	assertTrue (moved.handle() == nullptr); // NOLINT(bugprone-use-after-move)
}

#if !POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)

void EVPTest::testDuplicateUnsupportedKeyType()
{
	ErrorQueueCleaner cleaner;

	// Before OpenSSL 3, only RSA and EC keys can be duplicated.
	std::istringstream keyStream(ED25519_PRIVATE_KEY_PEM);
	const EVPPKey key(nullptr, &keyStream);
	EVP_PKEY* pKey = nullptr;
	try
	{
		EVPPKey::duplicate(key.handle(), &pKey);
		fail("duplicating a key of an unsupported type must throw");
	}
	catch (const Poco::NotImplementedException&) {}
	assertTrue (pKey == nullptr);
}

#endif // !POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)


void EVPTest::setUp()
{
}


void EVPTest::tearDown()
{
}


CppUnit::Test* EVPTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("EVPTest");

	CppUnit_addTest(pSuite, EVPTest, testRSAEVPPKey);
	CppUnit_addTest(pSuite, EVPTest, testRSAEVPSaveLoadStream);
	CppUnit_addTest(pSuite, EVPTest, testRSAEVPSaveLoadStreamNoPass);
	CppUnit_addTest(pSuite, EVPTest, testECEVPPKey);
	CppUnit_addTest(pSuite, EVPTest, testECEVPSaveLoadStream);
	CppUnit_addTest(pSuite, EVPTest, testECEVPSaveLoadStreamNoPass);
	CppUnit_addTest(pSuite, EVPTest, testECEVPSaveLoadFile);
	CppUnit_addTest(pSuite, EVPTest, testECEVPSaveLoadFileNoPass);
	CppUnit_addTest(pSuite, EVPTest, testECEVPLoadKeyWrongPassword);
	CppUnit_addTest(pSuite, EVPTest, testRSAEVPKeyFromX509);
	CppUnit_addTest(pSuite, EVPTest, testRSAEVPKeyFromPKCS12);
	CppUnit_addTest(pSuite, EVPTest, testRSAEVPKeyByLength);
#if POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)
	CppUnit_addTest(pSuite, EVPTest, testECEVPKeyByLength);
	CppUnit_addTest(pSuite, EVPTest, testEVPKeyByModulus);
#endif // POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)
	CppUnit_addTest(pSuite, EVPTest, testCompareDifferentKeyTypes);
	CppUnit_addTest(pSuite, EVPTest, testKeyFromCertificateUnknownAlgorithm);
	CppUnit_addTest(pSuite, EVPTest, testSaveCannotCreateFile);
	CppUnit_addTest(pSuite, EVPTest, testSaveFlushFailure);
	CppUnit_addTest(pSuite, EVPTest, testSavePrivateKeyFilePermissions);
	CppUnit_addTest(pSuite, EVPTest, testSaveErrorWithoutPassphrase);
	CppUnit_addTest(pSuite, EVPTest, testECKeyFromCertificate);
	CppUnit_addTest(pSuite, EVPTest, testRSAKeyFromECCertificate);
	CppUnit_addTest(pSuite, EVPTest, testRSAKeyFromECPKCS12);
	CppUnit_addTest(pSuite, EVPTest, testUnsupportedKeyType);
	CppUnit_addTest(pSuite, EVPTest, testKeyAssignment);
	CppUnit_addTest(pSuite, EVPTest, testMovePrivateKeyOfOtherType);
	CppUnit_addTest(pSuite, EVPTest, testKeyMovedFrom);
	CppUnit_addTest(pSuite, EVPTest, testHandle);
#if !POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)
	CppUnit_addTest(pSuite, EVPTest, testDuplicateUnsupportedKeyType);
#endif // !POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)

	return pSuite;
}
