//
// OpenSSLInitializer.cpp
//
// Library: Crypto
// Package: CryptoCore
// Module:  OpenSSLInitializer
//
// Copyright (c) 2006-2009, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Crypto/OpenSSLInitializer.h"
#include "Poco/Crypto/CryptoException.h"
#include <openssl/ssl.h>
#include <openssl/crypto.h>
#include <openssl/err.h>
#include <openssl/conf.h>
#include <mutex>


#if defined(POCO_OS_FAMILY_WINDOWS)
	#define POCO_STR_HELPER(x) #x
	#define POCO_STR(x) POCO_STR_HELPER(x)
	#if defined POCO_INTERNAL_OPENSSL_MSVC_VER
		#define POCO_INTERNAL_OPENSSL_BUILD          \
				" (POCO internal build, MSVC version " \
				POCO_STR(POCO_INTERNAL_OPENSSL_MSVC_VER) ")"
	#else
		#define POCO_INTERNAL_OPENSSL_BUILD ""
	#endif
	#pragma message (OPENSSL_VERSION_TEXT POCO_INTERNAL_OPENSSL_BUILD)
#endif


#if defined(_MSC_VER) && !defined(_DLL) && defined(POCO_INTERNAL_OPENSSL_MSVC_VER)

	FILE _iob[] = { *stdin, *stdout, *stderr };
	extern "C" FILE * __cdecl __iob_func(void) { return _iob; }

#endif // _MSC_VER && !_DLL && POCO_INTERNAL_OPENSSL_MSVC_VER


namespace
{
	// OpenSSLInitializer objects with static storage duration in other translation
	// units call initialize() before main(). std::mutex has a constexpr constructor,
	// so this mutex, like the int count, is constant-initialized and usable then.
	std::mutex initializerMutex;
}


namespace Poco::Crypto {


int OpenSSLInitializer::_rc(0);

#if POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)
OSSL_PROVIDER* OpenSSLInitializer::_defaultProvider(nullptr);
OSSL_PROVIDER* OpenSSLInitializer::_legacyProvider(nullptr);
#endif


OpenSSLInitializer::OpenSSLInitializer()
{
	initialize();
}


OpenSSLInitializer::~OpenSSLInitializer()
{
	try
	{
		uninitialize();
	}
	catch (...)
	{
		poco_unexpected();
	}
}


void OpenSSLInitializer::initialize()
{
	std::lock_guard<std::mutex> lock(initializerMutex);
	// The count is incremented after a successful initialization, so that a
	// failed one leaves it unchanged and the next call tries again.
	if (_rc == 0)
	{
		CONF_modules_load(nullptr, nullptr, 0);

#if POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)
		if (_defaultProvider == nullptr)
		{
			_defaultProvider = OSSL_PROVIDER_load(nullptr, "default");
			if (_defaultProvider == nullptr) throw CryptoException("Failed to load OpenSSL default provider");
		}
		if (_legacyProvider == nullptr)
		{
			// The legacy provider is optional: a failed load must not leave its errors on the queue.
			ERR_set_mark();
			_legacyProvider = OSSL_PROVIDER_load(nullptr, "legacy");
			if (_legacyProvider == nullptr)
				ERR_pop_to_mark();
			else
				ERR_clear_last_mark();
			// Note: use haveLegacyProvider() to check if legacy provider has been loaded
		}
#endif
	}
	++_rc;
}


void OpenSSLInitializer::uninitialize()
{
	std::lock_guard<std::mutex> lock(initializerMutex);
	// The providers stay loaded and referenced until the process exits.
	// Unloading the default provider leaves the process without one
	// (OpenSSL does not activate its fallback provider again), and
	// resetting the pointers without unloading leaks the providers on
	// the next initialize(). The configuration modules stay loaded as well:
	// OpenSSL reads its configuration file only once, so unloading them
	// removes its settings from every SSL_CTX created later in the process.
	// OPENSSL_cleanup() is left to the application: OpenSSL cannot be
	// initialized again after it.
	--_rc;
}


void OpenSSLInitializer::enableFIPSMode(bool enabled)
{
#if POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)
	// Only the errors of this call belong in the exception message.
	ERR_clear_error();
	std::string msg;
	if (enabled && OSSL_PROVIDER_available(nullptr, "fips") != 1)
		msg = "Cannot enable FIPS mode: the OpenSSL FIPS provider is not available";
	else if (EVP_default_properties_enable_fips(nullptr, enabled ? 1 : 0) != 1)
		msg = "Cannot change the OpenSSL FIPS mode";
	if (!msg.empty()) throw CryptoException(getError(msg));
#else
	if (enabled)
		throw CryptoException("Cannot enable FIPS mode: OpenSSL 3.0 or newer is required");
#endif
}


void initializeCrypto()
{
	OpenSSLInitializer::initialize();
}


void uninitializeCrypto()
{
	OpenSSLInitializer::uninitialize();
}


} // namespace Poco::Crypto
