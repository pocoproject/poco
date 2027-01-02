//
// FastLoggerTest.h
//
// Definition of the FastLoggerTest class.
//
// Copyright (c) 2004-2024, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef FastLoggerTest_INCLUDED
#define FastLoggerTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class FastLoggerTest: public CppUnit::TestCase
{
public:
	explicit FastLoggerTest(const std::string& name);
	~FastLoggerTest() override;

	void testLogger();
	void testFormat();
	void testFormatAny();
	void testDump();
	void testIdleBackendCPUUsage();
	void testTransitEventsHardLimit();
	void testRotateBySize();
	void testRotateDaily();
	void testRotateLargeFile();
	void testRotateWithPurgeCount();
	void testRotateBySizeGigabytes();
	void testRotationOverflow();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // FastLoggerTest_INCLUDED
