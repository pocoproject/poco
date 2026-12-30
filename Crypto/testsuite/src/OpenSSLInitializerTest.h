//
// OpenSSLInitializerTest.h
//
// Definition of the OpenSSLInitializerTest class.
//
// Copyright (c) 2006-2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef OpenSSLInitializerTest_INCLUDED
#define OpenSSLInitializerTest_INCLUDED


#include "Poco/Crypto/Crypto.h"
#include "CppUnit/TestCase.h"


class OpenSSLInitializerTest: public CppUnit::TestCase
{
public:
	explicit OpenSSLInitializerTest(const std::string& name);
	~OpenSSLInitializerTest() override;

	void testMultipleInitialize();
	void testInitializeUninitialize();
	void testConfigurationStaysLoaded();
	void testFIPSMode();
#if POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)
	void testDefaultProvider();
	void testLegacyProvider();
	void testReinitialize();
	void testConcurrentInitialize();
#endif

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // OpenSSLInitializerTest_INCLUDED
