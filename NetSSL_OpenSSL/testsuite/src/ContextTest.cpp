//
// ContextTest.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ContextTest.h"
#include "ErrorQueueCleaner.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Net/CertificateHandlerFactory.h"
#include "Poco/Net/KeyFileHandler.h"
#include "Poco/Net/PrivateKeyFactory.h"
#include "Poco/Net/PrivateKeyPassphraseHandler.h"
#include "Poco/Net/RejectCertificateHandler.h"
#include "Poco/Net/SSLException.h"
#include "Poco/Net/SSLManager.h"
#include "Poco/Net/PrivateKeyPassphraseHandler.h"
#include "Poco/Net/VerificationErrorArgs.h"
#include "Poco/Net/X509Certificate.h"
#include "Poco/Crypto/EVPPKey.h"
#include "Poco/Crypto/X509Certificate.h"
#include "Poco/Util/AbstractConfiguration.h"
#include "Poco/Util/Application.h"
#include "Poco/Util/LayeredConfiguration.h"
#include "Poco/Exception.h"
#include "Poco/FileStream.h"
#include "Poco/TemporaryFile.h"
#include <openssl/bio.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>
#include <openssl/x509_vfy.h>
#if POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)
#include <openssl/core_names.h>
#endif
#include <memory>
#include <string>
#include <utility>


using Poco::Crypto::EVPPKey;
using Poco::Crypto::X509Certificate;
using Poco::Net::CertificateHandlerFactoryImpl;
using Poco::Net::Context;
using Poco::Net::InvalidCertificateHandler;
using Poco::Net::KeyFileHandler;
using Poco::Net::PrivateKeyFactoryImpl;
using Poco::Net::PrivateKeyPassphraseHandler;
using Poco::Net::RejectCertificateHandler;
using Poco::Net::SSLContextException;
using Poco::Net::SSLException;
using Poco::Net::SSLManager;
using Poco::Net::VerificationErrorArgs;
using Poco::Util::AbstractConfiguration;
using Poco::Util::Application;
using Poco::Util::LayeredConfiguration;


namespace
{
	class PrivateCertificateHandler: public RejectCertificateHandler
		/// Only its factory creates it. The class is incomplete where it
		/// names and instantiates the factory.
	{
		friend class CertificateHandlerFactoryImpl<PrivateCertificateHandler>;

	public:
		class Factory: public CertificateHandlerFactoryImpl<PrivateCertificateHandler>
		{
		};

	private:
		explicit PrivateCertificateHandler(bool server): RejectCertificateHandler(server)
		{
		}
	};

	class PrivatePassphraseHandler: public KeyFileHandler
		/// Only its factory creates it. The class is incomplete where it
		/// names and instantiates the factory.
	{
		friend class PrivateKeyFactoryImpl<PrivatePassphraseHandler>;

	public:
		class Factory: public PrivateKeyFactoryImpl<PrivatePassphraseHandler>
		{
		};

	private:
		explicit PrivatePassphraseHandler(bool server): KeyFileHandler(server)
		{
		}
	};
}


ContextTest::ContextTest(const std::string& name): CppUnit::TestCase(name)
{
}


ContextTest::~ContextTest() = default;


void ContextTest::testHandlerFactoriesInClass()
{
	const PrivateCertificateHandler::Factory certificateHandlerFactory;
	std::unique_ptr<InvalidCertificateHandler> pCertificateHandler(certificateHandlerFactory.create(false));
	assertTrue (pCertificateHandler != nullptr);

	const PrivatePassphraseHandler::Factory passphraseHandlerFactory;
	std::unique_ptr<PrivateKeyPassphraseHandler> pPassphraseHandler(passphraseHandlerFactory.create(false));
	assertTrue (pPassphraseHandler != nullptr);
}


void ContextTest::testValidCipherConfiguration()
{
	Context::Params params;	// default cipher list
	Context::Ptr pDefault = new Context(Context::TLS_SERVER_USE, params);

	params.cipherList = "ALL";
	params.cipherSuites = "TLS_AES_256_GCM_SHA384";
	Context::Ptr pClient = new Context(Context::TLS_CLIENT_USE, params);

	params.cipherList = "ALL:!ADH:!LOW:!EXP:!MD5:@STRENGTH";
	params.cipherSuites.clear();
	params.securityLevel = Context::SECURITY_LEVEL_112_BITS;
	Context::Ptr pLevel2 = new Context(Context::TLS_SERVER_USE, params);
}


void ContextTest::testInvalidCipherList()
{
	Context::Params params;
	params.cipherList = "ALL:!ADH:!LOW:!EXP:!MD5:@STRENGHT";	// unknown command
	assertRejected(params);
	params.cipherList = "\"ALL\"";	// invalid character
	assertRejected(params);
}


void ContextTest::testCipherListWithoutMatch()
{
	ErrorQueueCleaner cleaner;

	// accepted: such a list leaves the TLS 1.3 cipher suites only
	const std::string lists[] = {"", "TLS_AES_256_GCM_SHA384", "NOSUCHCIPHER"};
	for (const auto& list: lists)
	{
		Context::Params params;
		params.cipherList = list;
		ERR_clear_error();

		Context::Ptr pContext = new Context(Context::TLS_SERVER_USE, params);
		assertTrue (ERR_peek_error() == 0);
	}
}


void ContextTest::testDefaultCipherListExcludesWeak()
{
	// the security level does not filter this list: the cipher list alone keeps these suites out
	const Context::Params params;

	const Context::Ptr contexts[] =
	{
		new Context(Context::TLS_CLIENT_USE, params),
		new Context(Context::TLS_CLIENT_USE, ""),
		new Context(Context::TLS_CLIENT_USE, "", "", "")
	};
	for (const auto& pContext: contexts)
	{
		const STACK_OF(SSL_CIPHER)* pCiphers = SSL_CTX_get_ciphers(pContext->sslContext());
		assertTrue (pCiphers != nullptr);
		const int count = sk_SSL_CIPHER_num(pCiphers);
		assertTrue (count > 0);
		for (int i = 0; i < count; ++i)
		{
			const SSL_CIPHER* pCipher = sk_SSL_CIPHER_value(pCiphers, i);
			assertTrue (SSL_CIPHER_get_auth_nid(pCipher) != NID_auth_null);
			assertTrue (SSL_CIPHER_get_kx_nid(pCipher) != NID_kx_rsa);
			assertTrue (SSL_CIPHER_get_kx_nid(pCipher) != NID_kx_dhe);
			assertTrue (SSL_CIPHER_get_cipher_nid(pCipher) != NID_des_ede3_cbc);
			assertTrue (SSL_CIPHER_get_cipher_nid(pCipher) != NID_idea_cbc);
		}
	}
}


void ContextTest::testDefaultSecurityLevel()
{
	std::unique_ptr<SSL_CTX, decltype(&SSL_CTX_free)> pBare(SSL_CTX_new(TLS_client_method()), &SSL_CTX_free);
	assertNotNullPtr (pBare.get());
	const int opensslLevel = SSL_CTX_get_security_level(pBare.get());

	Context::Params params;
	const Context::Ptr contexts[] =
	{
		new Context(Context::TLS_CLIENT_USE, params),
		new Context(Context::TLS_CLIENT_USE, ""),
		new Context(Context::TLS_CLIENT_USE, "", "", "")
	};
	for (const auto& pContext: contexts)
	{
		assertEqual (opensslLevel, SSL_CTX_get_security_level(pContext->sslContext()));
		assertEqual (opensslLevel, static_cast<int>(pContext->getSecurityLevel()));
	}

	params.securityLevel = Context::SECURITY_LEVEL_NONE;
	Context::Ptr pContext = new Context(Context::TLS_CLIENT_USE, params);
	assertEqual (0, SSL_CTX_get_security_level(pContext->sslContext()));

	pContext->setSecurityLevel(Context::SECURITY_LEVEL_128_BITS);
	assertTrue (pContext->getSecurityLevel() == Context::SECURITY_LEVEL_128_BITS);
	pContext->setSecurityLevel(Context::SECURITY_LEVEL_DEFAULT);
	assertTrue (pContext->getSecurityLevel() == Context::SECURITY_LEVEL_128_BITS);

	// the configuration of the test suite sets no security level
	assertEqual (opensslLevel, static_cast<int>(SSLManager::instance().defaultClientContext()->getSecurityLevel()));
	assertEqual (opensslLevel, static_cast<int>(SSLManager::instance().defaultServerContext()->getSecurityLevel()));
}


void ContextTest::testConfiguredSecurityLevel()
{
	ErrorQueueCleaner cleaner;

	const std::string key("openSSL.client.securityLevel");
	Poco::Util::AbstractConfiguration& config = Application::instance().config();
	SSLManager& manager = SSLManager::instance();
	const Context::Ptr pDefaultContext = manager.defaultClientContext();
	// without a default context the SSLManager creates one from the configuration
	const auto configuredContext = [&](int level)
	{
		config.setInt(key, level);
		manager.initializeClient(manager.clientPassphraseHandler(), manager.clientCertificateHandler(), nullptr);
		return manager.defaultClientContext();
	};
	const auto restore = [&]()
	{
		config.remove(key);
		manager.initializeClient(manager.clientPassphraseHandler(), manager.clientCertificateHandler(), pDefaultContext);
	};

	try
	{
		assertTrue (configuredContext(0)->getSecurityLevel() == Context::SECURITY_LEVEL_NONE);
		assertTrue (configuredContext(1)->getSecurityLevel() == Context::SECURITY_LEVEL_80_BITS);
		for (const int level: {-1, 6})
		{
			try
			{
				configuredContext(level);
				fail("security level out of range - must throw");
			}
			catch (SSLException&)
			{
			}
		}
	}
	catch (...)
	{
		restore();
		throw;
	}
	restore();
}


void ContextTest::testInvalidCipherSuites()
{
	Context::Params params;
	params.cipherSuites = "TLS_AES_256_GCM_SHA385";
	assertRejected(params);
}


void ContextTest::testInvalidECDHGroups()
{
	Context::Params params;
	params.ecdhCurve = "P-256//X25519";
	assertRejected(params);
}


void ContextTest::testDHParametersRejectedBySecurityLevel()
{
	// in FIPS mode the DH parameters are ignored
	if (SSLManager::isFIPSEnabled()) return;

	Context::Params params(Context::KEY_DH_GROUP_1024);
	params.securityLevel = Context::SECURITY_LEVEL_112_BITS;
	assertRejected(params);

	params = Context::Params();
	params.securityLevel = Context::SECURITY_LEVEL_128_BITS;
	params.dhParamsFile = Application::instance().config().getString("openSSL.server.dhParamsFile");
	assertRejected(params);
}


void ContextTest::testDefaultDHParametersRejectedBySecurityLevel()
{
	// in FIPS mode the DH parameters are ignored
	if (SSLManager::isFIPSEnabled()) return;

	ErrorQueueCleaner cleaner;

	// the application has not chosen the built-in 2048-bit group: OpenSSL selects the parameters instead
	Context::Params params;
	params.securityLevel = Context::SECURITY_LEVEL_128_BITS;
	ERR_clear_error();
	Context::Ptr pContext = new Context(Context::TLS_SERVER_USE, params);
	assertTrue (ERR_peek_error() == 0);
}


#if POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)
void ContextTest::testBuiltInDHParameters()
{
	// in FIPS mode the DH parameters are ignored
	if (SSLManager::isFIPSEnabled()) return;

	assertEqual (std::string("dh_2048_256"), negotiatedDHGroup(Context::KEY_DH_GROUP_2048));
	assertEqual (std::string("dh_1024_160"), negotiatedDHGroup(Context::KEY_DH_GROUP_1024));
}


void ContextTest::testDHParametersInDERFormat()
{
	// in FIPS mode the DH parameters are ignored
	if (SSLManager::isFIPSEnabled()) return;

	const std::string pemFile = Application::instance().config().getString("openSSL.server.dhParamsFile");
	std::unique_ptr<BIO, decltype(&BIO_free)> pBIO(BIO_new_file(pemFile.c_str(), "r"), &BIO_free);
	assertTrue (pBIO != nullptr);
	char* pName = nullptr;
	char* pHeader = nullptr;
	unsigned char* pData = nullptr;
	long length = 0;
	assertTrue (PEM_read_bio(pBIO.get(), &pName, &pHeader, &pData, &length) == 1);
	const std::string der(reinterpret_cast<const char*>(pData), static_cast<std::size_t>(length));
	OPENSSL_free(pName);
	OPENSSL_free(pHeader);
	OPENSSL_free(pData);
	// this byte ends a file that is read in text mode on Windows
	assertTrue (der.find('\x1A') != std::string::npos);

	Poco::TemporaryFile derFile;
	Poco::FileOutputStream ostr(derFile.path(), std::ios::binary);
	ostr << der;
	ostr.close();

	Context::Params params;
	params.dhParamsFile = derFile.path();
	Context::Ptr pContext = new Context(Context::TLS_SERVER_USE, params);
}
#endif


void ContextTest::testPrivateKeyOfOtherCertificate()
{
	const std::string pemFile = Application::instance().config().getString("openSSL.server.privateKeyFile");
	const Poco::TemporaryFile keyFile;

	Context::Params params;
	params.privateKeyFile = keyFile.path();
	params.certificateFile = pemFile;
	for (const int type: {EVP_PKEY_RSA, EVP_PKEY_EC})
	{
		const EVPPKey key(type, type == EVP_PKEY_RSA ? 2048 : NID_X9_62_prime256v1);
		key.save("", keyFile.path());
		assertRejected(params);
	}

	params.privateKeyFile = pemFile;
	Context::Ptr pServerContext = new Context(Context::TLS_SERVER_USE, params);
	Context::Ptr pClientContext = new Context(Context::TLS_CLIENT_USE, params);
}


void ContextTest::testAddChainCertificateWithoutX509()
{
	ErrorQueueCleaner cleaner;

	X509Certificate certificate(Application::instance().config().getString("openSSL.server.privateKeyFile"));
	X509Certificate owner(std::move(certificate));

	Context::Params params;
	Context::Ptr pContext = new Context(Context::TLS_SERVER_USE, params);
	try
	{
		// the moved-from certificate has no X509 object
		pContext->addChainCertificate(certificate);
		fail("chain certificate without an X509 object - must throw");
	}
	catch (Poco::InvalidArgumentException&)
	{
	}
}


void ContextTest::testClientContextIgnoresDHParameters()
{
	Context::Params params(Context::KEY_DH_GROUP_1024);
	params.securityLevel = Context::SECURITY_LEVEL_112_BITS;
	Context::Ptr pContext = new Context(Context::TLS_CLIENT_USE, params);
}


void ContextTest::testVerifyErrorWithoutCertificate()
{
	ErrorQueueCleaner cleaner;

	// OpenSSL reports some verification errors, for example a missing explicit
	// policy, without a current certificate. The callback must reject them.
	Context::Ptr pContext = new Context(Context::TLS_CLIENT_USE, Context::Params());
	std::unique_ptr<SSL, decltype(&SSL_free)> pSSL(SSL_new(pContext->sslContext()), &SSL_free);
	assertNotNullPtr (pSSL.get());
	std::unique_ptr<X509_STORE_CTX, decltype(&X509_STORE_CTX_free)> pStore(X509_STORE_CTX_new(), &X509_STORE_CTX_free);
	assertNotNullPtr (pStore.get());
	assertTrue (X509_STORE_CTX_init(pStore.get(), SSL_CTX_get_cert_store(pContext->sslContext()), nullptr, nullptr) == 1);
	assertTrue (X509_STORE_CTX_set_ex_data(pStore.get(), SSL_get_ex_data_X509_STORE_CTX_idx(), pSSL.get()) == 1);
	X509_STORE_CTX_set_error(pStore.get(), X509_V_ERR_NO_EXPLICIT_POLICY);
	X509_STORE_CTX_set_current_cert(pStore.get(), nullptr);

	SSL_verify_cb verify = SSL_CTX_get_verify_callback(pContext->sslContext());
	assertTrue (verify != nullptr);
	assertTrue (verify(0, pStore.get()) == 0);
}


void ContextTest::testDefaultCertificateHandler()
{
	SSLManager& manager = SSLManager::instance();
	const SSLManager::PrivateKeyPassphraseHandlerPtr pPassphraseHandler = manager.clientPassphraseHandler();
	const SSLManager::InvalidCertificateHandlerPtr pConfiguredHandler = manager.clientCertificateHandler();
	const Context::Ptr pContext = manager.defaultClientContext();

	// The configuration file names a handler and its layer is read-only, so the layers before the
	// system properties are removed while the SSLManager creates the handler. Neither has a label:
	// the first is the writeable layer of the Application, the second the configuration file.
	LayeredConfiguration& config = Application::instance().config();
	const AbstractConfiguration::Ptr pApplicationLayer = config.find("");
	config.removeConfiguration(pApplicationLayer);
	const AbstractConfiguration::Ptr pFileLayer = config.find("");
	config.removeConfiguration(pFileLayer);
	const bool configured = config.has(SSLManager::CFG_CLIENT_PREFIX + "invalidCertificateHandler.name");

	SSLManager::InvalidCertificateHandlerPtr pDefaultHandler;
	manager.initializeClient(pPassphraseHandler, nullptr, pContext);
	try
	{
		pDefaultHandler = manager.clientCertificateHandler();
	}
	catch (Poco::Exception&)
	{
	}
	manager.initializeClient(pPassphraseHandler, pConfiguredHandler, pContext);
	config.add(pFileLayer, Application::PRIO_DEFAULT, false);
	config.add(pApplicationLayer, Application::PRIO_APPLICATION, true);

	assertFalse (configured);
	assertFalse (pDefaultHandler.isNull());
	// a handler that asks on the console would block this thread in the call below
	assertNotNullPtr (dynamic_cast<RejectCertificateHandler*>(pDefaultHandler.get()));

	const Poco::Net::X509Certificate certificate(config.getString("openSSL.server.privateKeyFile"));
	VerificationErrorArgs args(pContext, certificate, 0, X509_V_ERR_DEPTH_ZERO_SELF_SIGNED_CERT, "self-signed certificate");
	args.setIgnoreError(true);
	pDefaultHandler->onInvalidCertificate(&manager, args);
	assertFalse (args.getIgnoreError());

	assertTrue (manager.certificateHandlerFactoryMgr().hasFactory("ConsoleCertificateHandler"));
}


void ContextTest::assertRejected(const Context::Params& params)
{
	ErrorQueueCleaner cleaner;

	ERR_clear_error();
	try
	{
		Context::Ptr pContext = new Context(Context::TLS_SERVER_USE, params);
		fail("rejected by OpenSSL - must throw");
	}
	catch (SSLContextException&)
	{
	}
	// the exception has consumed the OpenSSL errors
	assertTrue (ERR_peek_error() == 0);
}


#if POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)
std::string ContextTest::negotiatedDHGroup(Context::KeyDHGroup dhGroup)
{
	// neither a failed handshake nor an unnamed group may leave its errors to the following tests
	ErrorQueueCleaner cleaner;

	// the default security level rejects the 1024-bit parameters on both sides
	Context::Params serverParams(dhGroup);
	serverParams.securityLevel = Context::SECURITY_LEVEL_NONE;
	serverParams.privateKeyFile = Application::instance().config().getString("openSSL.server.privateKeyFile");
	serverParams.verificationMode = Context::VERIFY_NONE;
	// the default cipher list has no DHE cipher suites
	serverParams.cipherList = "DHE-RSA-AES256-GCM-SHA384";
	Context::Ptr pServerContext = new Context(Context::TLS_SERVER_USE, serverParams);

	Context::Params clientParams;
	clientParams.verificationMode = Context::VERIFY_NONE;
	clientParams.securityLevel = Context::SECURITY_LEVEL_NONE;
	clientParams.cipherList = serverParams.cipherList;
	// without ffdhe groups the server has to send its own DH parameters (OpenSSL 4.0 prefers RFC 7919 groups)
	clientParams.ecdhCurve = "X25519:P-256";
	Context::Ptr pClientContext = new Context(Context::TLS_CLIENT_USE, clientParams);

	using SSLPtr = std::unique_ptr<SSL, decltype(&SSL_free)>;
	SSLPtr pServer(SSL_new(pServerContext->sslContext()), &SSL_free);
	SSLPtr pClient(SSL_new(pClientContext->sslContext()), &SSL_free);
	assertNotNullPtr (pServer.get());
	assertNotNullPtr (pClient.get());
	// DHE cipher suites exist up to TLS 1.2 only
	assertTrue (SSL_set_max_proto_version(pClient.get(), TLS1_2_VERSION) == 1);

	BIO* pServerBIO = nullptr;
	BIO* pClientBIO = nullptr;
	assertTrue (BIO_new_bio_pair(&pServerBIO, 0, &pClientBIO, 0) == 1);
	SSL_set_bio(pServer.get(), pServerBIO, pServerBIO);
	SSL_set_bio(pClient.get(), pClientBIO, pClientBIO);
	SSL_set_accept_state(pServer.get());
	SSL_set_connect_state(pClient.get());

	bool clientDone = false;
	bool serverDone = false;
	for (int i = 0; i < 10 && !(clientDone && serverDone); ++i)
	{
		if (!clientDone) clientDone = SSL_do_handshake(pClient.get()) == 1;
		if (!serverDone) serverDone = SSL_do_handshake(pServer.get()) == 1;
	}
	assertTrue (clientDone && serverDone);

	EVP_PKEY* pKey = nullptr;
	assertTrue (SSL_get_peer_tmp_key(pClient.get(), &pKey) == 1);
	std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> pServerDHKey(pKey, &EVP_PKEY_free);

	// OpenSSL names the group only if p and g are those of a group it knows
	char groupName[32] = "";
	EVP_PKEY_get_utf8_string_param(pServerDHKey.get(), OSSL_PKEY_PARAM_GROUP_NAME, groupName, sizeof(groupName), nullptr);
	return groupName;
}
#endif


void ContextTest::setUp()
{
}


void ContextTest::tearDown()
{
}


CppUnit::Test* ContextTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("ContextTest");

	CppUnit_addTest(pSuite, ContextTest, testHandlerFactoriesInClass);
	CppUnit_addTest(pSuite, ContextTest, testValidCipherConfiguration);
	CppUnit_addTest(pSuite, ContextTest, testInvalidCipherList);
	CppUnit_addTest(pSuite, ContextTest, testCipherListWithoutMatch);
	CppUnit_addTest(pSuite, ContextTest, testDefaultCipherListExcludesWeak);
	CppUnit_addTest(pSuite, ContextTest, testDefaultSecurityLevel);
	CppUnit_addTest(pSuite, ContextTest, testConfiguredSecurityLevel);
	CppUnit_addTest(pSuite, ContextTest, testInvalidCipherSuites);
	CppUnit_addTest(pSuite, ContextTest, testInvalidECDHGroups);
	CppUnit_addTest(pSuite, ContextTest, testDHParametersRejectedBySecurityLevel);
	CppUnit_addTest(pSuite, ContextTest, testDefaultDHParametersRejectedBySecurityLevel);
#if POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)
	CppUnit_addTest(pSuite, ContextTest, testBuiltInDHParameters);
	CppUnit_addTest(pSuite, ContextTest, testDHParametersInDERFormat);
#endif
	CppUnit_addTest(pSuite, ContextTest, testPrivateKeyOfOtherCertificate);
	CppUnit_addTest(pSuite, ContextTest, testAddChainCertificateWithoutX509);
	CppUnit_addTest(pSuite, ContextTest, testClientContextIgnoresDHParameters);
	CppUnit_addTest(pSuite, ContextTest, testVerifyErrorWithoutCertificate);
	CppUnit_addTest(pSuite, ContextTest, testDefaultCertificateHandler);

	return pSuite;
}
