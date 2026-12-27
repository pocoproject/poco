//
// OpenSSLInitializerTest.cpp
//
// Copyright (c) 2006-2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "OpenSSLInitializerTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Crypto/OpenSSLInitializer.h"
#include "Poco/Crypto/CryptoException.h"
#include "Poco/Crypto/Crypto.h"
#include <openssl/bio.h>
#include <openssl/conf.h>
#include <openssl/crypto.h>
#if POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)
#include <openssl/provider.h>
#include <atomic>
#include <thread>
#include <vector>
#endif
#include <memory>


using Poco::Crypto::CryptoException;
using Poco::Crypto::OpenSSLInitializer;


namespace
{
	class FIPSModeRestorer
		/// Restores the FIPS mode, also when an assertion fails.
	{
	public:
		FIPSModeRestorer(): _wasEnabled(OpenSSLInitializer::isFIPSEnabled())
		{
		}

		~FIPSModeRestorer()
		{
			try
			{
				if (OpenSSLInitializer::isFIPSEnabled() != _wasEnabled)
					OpenSSLInitializer::enableFIPSMode(_wasEnabled);
			}
			catch (...)
			{
			}
		}

		bool wasEnabled() const
		{
			return _wasEnabled;
		}

	private:
		bool _wasEnabled;
	};

	int configModuleLoads = 0;
	int configModuleUnloads = 0;

	int loadConfigModule(CONF_IMODULE*, const CONF*)
	{
		++configModuleLoads;
		return 1;
	}

	void unloadConfigModule(CONF_IMODULE*)
	{
		++configModuleUnloads;
	}
}


OpenSSLInitializerTest::OpenSSLInitializerTest(const std::string& name): CppUnit::TestCase(name)
{
}


OpenSSLInitializerTest::~OpenSSLInitializerTest() = default;


void OpenSSLInitializerTest::testMultipleInitialize()
{
	// Multiple initialize calls should not throw.
	// The reference count keeps track internally.
	OpenSSLInitializer::initialize();
	OpenSSLInitializer::initialize();
	OpenSSLInitializer::initialize();

	// Matching uninitialize calls
	OpenSSLInitializer::uninitialize();
	OpenSSLInitializer::uninitialize();
	OpenSSLInitializer::uninitialize();
}


void OpenSSLInitializerTest::testInitializeUninitialize()
{
	// RAII via constructor/destructor
	{
		OpenSSLInitializer init1;
		{
			OpenSSLInitializer init2;
			// Both should coexist without issues
		}
		// init2 destroyed, init1 still alive -- OpenSSL should still work
		// Verify by checking that the library version is available
		assertTrue(OpenSSL_version_num() > 0);
	}
	// Both destroyed -- reinitialize for remaining tests
	OpenSSLInitializer::initialize();
	assertTrue(OpenSSL_version_num() > 0);
	OpenSSLInitializer::uninitialize();
}


void OpenSSLInitializerTest::testConfigurationStaysLoaded()
{
	static constexpr char CONFIG[] =
		"openssl_conf = poco_test_modules\n"
		"[poco_test_modules]\n"
		"poco_test_module = value\n";

	std::unique_ptr<BIO, decltype(&BIO_free)> pBIO(BIO_new_mem_buf(CONFIG, -1), &BIO_free);
	std::unique_ptr<CONF, decltype(&NCONF_free)> pConfig(NCONF_new(nullptr), &NCONF_free);
	assertTrue (pBIO != nullptr && pConfig != nullptr);
	assertTrue (NCONF_load_bio(pConfig.get(), pBIO.get(), nullptr) == 1);

	assertTrue (CONF_module_add("poco_test_module", loadConfigModule, unloadConfigModule) == 1);
	assertTrue (CONF_modules_load(pConfig.get(), "openssl_conf", 0) == 1);
	assertEqual (1, configModuleLoads);

	// Release the reference held by the test runner (Driver.cpp), so that
	// the count drops to zero.
	Poco::Crypto::uninitializeCrypto();
	const int unloads = configModuleUnloads;
	Poco::Crypto::initializeCrypto();

	assertEqual (0, unloads);
}


void OpenSSLInitializerTest::testFIPSMode()
{
	OpenSSLInitializer init;
	FIPSModeRestorer restorer;
#if POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)
	const bool haveFIPS = OSSL_PROVIDER_available(nullptr, "fips") == 1;
#else
	const bool haveFIPS = false;
#endif

	if (haveFIPS)
	{
		OpenSSLInitializer::enableFIPSMode(true);
		assertTrue(OpenSSLInitializer::isFIPSEnabled());
		OpenSSLInitializer::enableFIPSMode(false);
		assertTrue(!OpenSSLInitializer::isFIPSEnabled());
	}
	else
	{
		try
		{
			OpenSSLInitializer::enableFIPSMode(true);
			fail("no FIPS provider - must throw");
		}
		catch (const CryptoException&)
		{
		}
		assertTrue(OpenSSLInitializer::isFIPSEnabled() == restorer.wasEnabled());
		if (!restorer.wasEnabled())
			OpenSSLInitializer::enableFIPSMode(false);
	}
}


#if POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)

void OpenSSLInitializerTest::testDefaultProvider()
{
	// After initialization, the default provider must be available
	OpenSSLInitializer::initialize();
	assertTrue(OSSL_PROVIDER_available(nullptr, "default"));
	OpenSSLInitializer::uninitialize();
}


void OpenSSLInitializerTest::testLegacyProvider()
{
	// The legacy provider may or may not be available depending
	// on the OpenSSL build configuration. haveLegacyProvider()
	// must reflect whether it was loaded.
	OpenSSLInitializer::initialize();
	bool haveLegacy = OpenSSLInitializer::haveLegacyProvider();
	assertTrue(haveLegacy == OSSL_PROVIDER_available(nullptr, "legacy"));
	OpenSSLInitializer::uninitialize();
}


void OpenSSLInitializerTest::testReinitialize()
{
	// Release the reference held by the test runner (Driver.cpp), so that
	// the count drops to zero; the providers must stay available.
	Poco::Crypto::uninitializeCrypto();
	try
	{
		assertTrue(OSSL_PROVIDER_available(nullptr, "default") == 1);
		OpenSSLInitializer init;
		assertTrue(OSSL_PROVIDER_available(nullptr, "default") == 1);
		assertTrue(OpenSSLInitializer::haveLegacyProvider() == (OSSL_PROVIDER_available(nullptr, "legacy") == 1));
	}
	catch (...)
	{
		Poco::Crypto::initializeCrypto();
		throw;
	}
	Poco::Crypto::initializeCrypto();
}


void OpenSSLInitializerTest::testConcurrentInitialize()
{
	// Detects unserialized initialization only under ThreadSanitizer, and only when
	// the legacy provider cannot be loaded (for example with OPENSSL_MODULES set to a
	// directory without it when the test runner starts): only then does every first
	// initialization write the legacy provider pointer again. The test cannot set
	// this up itself, because the test runner loads the providers before any test.

	static constexpr int THREADS = 8;
	static constexpr int ITERATIONS = 200;

	const bool haveLegacy = OSSL_PROVIDER_available(nullptr, "legacy") == 1;
	std::atomic<int> failures(0);
	auto initializeRepeatedly = [&]()
	{
		for (int i = 0; i < ITERATIONS; ++i)
		{
			OpenSSLInitializer::initialize();
			if (OSSL_PROVIDER_available(nullptr, "default") != 1 || OpenSSLInitializer::haveLegacyProvider() != haveLegacy)
				++failures;
			OpenSSLInitializer::uninitialize();
		}
	};

	// Release the reference held by the test runner (Driver.cpp), so that
	// the threads take the count from zero to one and back.
	Poco::Crypto::uninitializeCrypto();
	std::vector<std::thread> threads;
	threads.reserve(THREADS);
	for (int i = 0; i < THREADS; ++i)
	{
		threads.emplace_back(initializeRepeatedly);
	}
	for (auto& thread: threads)
	{
		thread.join();
	}
	Poco::Crypto::initializeCrypto();

	assertEqual (0, failures.load());
}


// Note: if anything else holds an OpenSSLInitializer, the count does not
// reach zero and testReinitialize only checks a nested cycle.

#endif // POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)


void OpenSSLInitializerTest::setUp()
{
}


void OpenSSLInitializerTest::tearDown()
{
}


CppUnit::Test* OpenSSLInitializerTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("OpenSSLInitializerTest");

	CppUnit_addTest(pSuite, OpenSSLInitializerTest, testMultipleInitialize);
	CppUnit_addTest(pSuite, OpenSSLInitializerTest, testInitializeUninitialize);
	CppUnit_addTest(pSuite, OpenSSLInitializerTest, testConfigurationStaysLoaded);
	CppUnit_addTest(pSuite, OpenSSLInitializerTest, testFIPSMode);
#if POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)
	CppUnit_addTest(pSuite, OpenSSLInitializerTest, testDefaultProvider);
	CppUnit_addTest(pSuite, OpenSSLInitializerTest, testLegacyProvider);
	CppUnit_addTest(pSuite, OpenSSLInitializerTest, testReinitialize);
	CppUnit_addTest(pSuite, OpenSSLInitializerTest, testConcurrentInitialize);
#endif

	return pSuite;
}
