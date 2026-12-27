//
// ContextTest.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ContextTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Net/CertificateHandlerFactory.h"
#include "Poco/Net/Context.h"
#include "Poco/Net/KeyFileHandler.h"
#include "Poco/Net/PrivateKeyFactory.h"
#include "Poco/Net/PrivateKeyPassphraseHandler.h"
#include "Poco/Net/RejectCertificateHandler.h"
#include "Poco/Net/SSLException.h"
#include "Poco/Net/SSLManager.h"
#include "Poco/Net/X509Certificate.h"
#include "Poco/Util/Application.h"
#include "Poco/AutoPtr.h"
#include "Poco/Delegate.h"
#include <memory>
#include <string>


using Poco::Net::CertificateHandlerFactoryImpl;
using Poco::Net::Context;
using Poco::Net::InvalidCertificateHandler;
using Poco::Net::KeyFileHandler;
using Poco::Net::PrivateKeyFactoryImpl;
using Poco::Net::PrivateKeyPassphraseHandler;
using Poco::Net::RejectCertificateHandler;
using Poco::Net::SSLContextException;
using Poco::Net::SSLManager;
using Poco::Util::Application;


namespace
{
	void supplyNonASCIIPassword(const void*, std::string& password)
		/// Sets the password of nonascii.pfx: 40 times U+00E4, which is
		/// 80 bytes in UTF-8 but 40 UTF-16 code units.
	{
		password.clear();
		for (int i = 0; i < 40; ++i) password += "\xC3\xA4";
	}

	class ProtocolContext: public Context
		/// Gives the tests access to the Schannel protocol flags of a Context.
	{
	public:
		ProtocolContext() = delete;
		explicit ProtocolContext(Context::Usage usage);
		~ProtocolContext() override = default;

		using Context::disabledProtocols;
		using Context::proto;
	};


	ProtocolContext::ProtocolContext(Context::Usage usage):
		Context(usage, "")
	{
	}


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


void ContextTest::testImportPKCS12FileWithChain()
{
	// The file holds the key and certificate of the server with the intermediate
	// and root CA certificates, so it is larger than a single certificate with its key.
	const std::string path = Application::instance().config().getString("application.dir") + "chain.pfx";

	// The handler of the server configuration supplies the password of the file.
	const SSLManager::PrivateKeyPassphraseHandlerPtr pPassphraseHandler = SSLManager::instance().serverPassphraseHandler();
	assertFalse (pPassphraseHandler.isNull());
	Context::Ptr pContext = new Context(Context::TLS_SERVER_USE, path, Context::VERIFY_NONE, Context::OPT_LOAD_CERT_FROM_FILE);

	const Poco::Net::X509Certificate cert = pContext->certificate();
	assertEqual ("localhost", cert.commonName());
	assertEqual ("Poco Test Intermediate CA", cert.issuerName(Poco::Net::X509Certificate::NID_COMMON_NAME));
}


void ContextTest::testImportPKCS12FileWithNonASCIIPassword()
{
	const std::string path = Application::instance().config().getString("application.dir") + "nonascii.pfx";

	// Registered after the handlers of the configuration, so this password is the one used.
	SSLManager::instance().PrivateKeyPassphraseRequired += Poco::delegate(&supplyNonASCIIPassword);
	Context::Ptr pContext;
	try
	{
		pContext = new Context(Context::TLS_SERVER_USE, path, Context::VERIFY_NONE, Context::OPT_LOAD_CERT_FROM_FILE);
		const Poco::Net::X509Certificate cert = pContext->certificate();
		assertEqual ("localhost", cert.commonName());
	}
	catch (...)
	{
		SSLManager::instance().PrivateKeyPassphraseRequired -= Poco::delegate(&supplyNonASCIIPassword);
		throw;
	}
	SSLManager::instance().PrivateKeyPassphraseRequired -= Poco::delegate(&supplyNonASCIIPassword);
}


void ContextTest::testDisableProtocolsKeepsMinimum()
{
	Poco::AutoPtr<ProtocolContext> pContext = new ProtocolContext(Context::TLS_CLIENT_USE);
	pContext->requireMinimumProtocol(Context::PROTO_TLSV1_2);
	pContext->disableProtocols(Context::PROTO_SSLV2 | Context::PROTO_SSLV3);

	assertEqual (static_cast<DWORD>(SP_PROT_SSL3 | SP_PROT_TLS1 | SP_PROT_TLS1_1), pContext->disabledProtocols());
	assertEqual (static_cast<DWORD>(SP_PROT_TLS1_2_CLIENT | SP_PROT_TLS1_3_CLIENT), pContext->proto());
}


void ContextTest::testMinimumProtocolKeepsDisabled()
{
	Poco::AutoPtr<ProtocolContext> pContext = new ProtocolContext(Context::TLS_SERVER_USE);
	pContext->disableProtocols(Context::PROTO_TLSV1_3);
	pContext->requireMinimumProtocol(Context::PROTO_TLSV1_2);

	assertEqual (static_cast<DWORD>(SP_PROT_SSL3 | SP_PROT_TLS1 | SP_PROT_TLS1_1 | SP_PROT_TLS1_3), pContext->disabledProtocols());
	assertEqual (static_cast<DWORD>(SP_PROT_TLS1_2_SERVER), pContext->proto());
}


void ContextTest::testMinimumProtocolReplacesMinimum()
{
	Poco::AutoPtr<ProtocolContext> pContext = new ProtocolContext(Context::TLS_CLIENT_USE);
	pContext->requireMinimumProtocol(Context::PROTO_TLSV1_2);
	pContext->requireMinimumProtocol(Context::PROTO_TLSV1_1);

	assertEqual (static_cast<DWORD>(SP_PROT_SSL3 | SP_PROT_TLS1), pContext->disabledProtocols());
	assertEqual (static_cast<DWORD>(SP_PROT_TLS1_1_CLIENT | SP_PROT_TLS1_2_CLIENT | SP_PROT_TLS1_3_CLIENT), pContext->proto());
}


void ContextTest::testNoProtocolEnabled()
{
	Context::Ptr pContext = new Context(Context::TLS_CLIENT_USE, "");
	pContext->requireMinimumProtocol(Context::PROTO_TLSV1_3);
	pContext->disableProtocols(Context::PROTO_TLSV1_3);

	try
	{
		static_cast<void>(pContext->credentials());
		fail("no protocol version is enabled - must throw");
	}
	catch (SSLContextException&)
	{
	}
}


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
	CppUnit_addTest(pSuite, ContextTest, testImportPKCS12FileWithChain);
	CppUnit_addTest(pSuite, ContextTest, testImportPKCS12FileWithNonASCIIPassword);
	CppUnit_addTest(pSuite, ContextTest, testDisableProtocolsKeepsMinimum);
	CppUnit_addTest(pSuite, ContextTest, testMinimumProtocolKeepsDisabled);
	CppUnit_addTest(pSuite, ContextTest, testMinimumProtocolReplacesMinimum);
	CppUnit_addTest(pSuite, ContextTest, testNoProtocolEnabled);

	return pSuite;
}
