//
// LoggingConfiguratorTest.h
//
// Definition of the LoggingConfiguratorTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef LoggingConfiguratorTest_INCLUDED
#define LoggingConfiguratorTest_INCLUDED


#include "Poco/Util/Util.h"
#include "CppUnit/TestCase.h"


class LoggingConfiguratorTest: public CppUnit::TestCase
{
public:
	explicit LoggingConfiguratorTest(const std::string& name);
	~LoggingConfiguratorTest() override;

	void testConfigurator();
	void testConfigureLeftOutChannel();
	void testFastLoggerConfigurator();
	void testFastLoggerRootConfigurator();
	void testFastLoggerRootPocoLoggerWritesFile();
	void testFastLoggerPerLoggerTraceIndependence();
	void testFastLoggerFlushDrainsPerSourceLoggers();
	void testFastLoggerMultipleSourcesRouted();
	void testFastLoggerNamedLoggerWritesChannel();
	void testFastLoggerReconfigureRoutesToNewSinks();
	void testFastLoggerConcurrentSourcesRouted();
	void testFastLoggerPerLoggerLevelWithSplitter();
	void testFastLoggerMalformedBackendOption();
	void testFastLoggerEventChannelOnlyNoConsole();
	void testFastLoggerWithRegistry();
	void testFastLoggerOptions();
	void testFastLoggerOptionsWarnings();
	void testBadConfiguration1();
	void testBadConfiguration2();
	void testBadConfiguration3();
	void testBadConfiguration4();
	void testAsyncChannelShutdown();
	void testGetLogger();
	void testGetLoggerExisting();
	void testGetLoggerCollision();
	void testGetLoggerNoFormattersNoChannels();
	void testConfigureLogger();
	void testConfigureLoggerNestedSplitter();
	void testReconfigureLogger();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // LoggingConfiguratorTest_INCLUDED
