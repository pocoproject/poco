//
// TestTLS.h
//
// The TLS context of the servers in the tests; needs NetSSL_OpenSSL.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AIMCPHTTPTest_TestTLS_INCLUDED
#define AIMCPHTTPTest_TestTLS_INCLUDED


#include "Poco/Net/Context.h"
#include "Poco/Crypto/EVPPKey.h"
#include "Poco/Crypto/X509Certificate.h"
#include "Poco/Environment.h"
#include <string>


[[nodiscard]] inline Poco::Net::Context::Ptr serverContext()
	/// A server context with the test certificate of NetSSL_OpenSSL.
{
	const std::string pem = Poco::Environment::get("POCO_BASE") + "/NetSSL_OpenSSL/testsuite/any.pem";
	Poco::Net::Context::Ptr pContext = new Poco::Net::Context(Poco::Net::Context::TLS_SERVER_USE, "", "", "", Poco::Net::Context::VERIFY_NONE);
	pContext->useCertificate(Poco::Crypto::X509Certificate(pem));
	pContext->usePrivateKey(Poco::Crypto::EVPPKey("", pem, "secret"));
	return pContext;
}


#endif // AIMCPHTTPTest_TestTLS_INCLUDED
