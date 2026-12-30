//
// ProcessTest.h
//
// Definition of the ProcessTest class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ProcessTest_INCLUDED
#define ProcessTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class ProcessTest: public CppUnit::TestCase
{
public:
	explicit ProcessTest(const std::string& name);
	~ProcessTest() override;

	void testEscapeArgs();
	void testLaunch();
	void testLaunchRedirectIn();
	void testLaunchRedirectOut();
	void testLaunchEnv();
	void testLaunchClearedEnvironment();
	void testLaunchEnvKeepsParentEnvironment();
	void testLaunchEnvReplacesParentVariable();
	void testLaunchArgs();
	void testLaunchInvalidCommand();
	void testIsRunning();
	void testLaunchCloseHandles();
	void testLaunchClosedHandlesStayTaken();
	void testLaunchFromThreadSignals();
	void testIsRunningAllowsForTermination();
	void testIsRunningByPidAllowsForTermination();
	void testWaitAfterIsRunning();
	void testConcurrentWaitAndIsRunning();
	void testSignalExitCode();
	void testIsRunningByPidThenWaitOnHandle();
	void testIsRunningAfterWait();
	void testConcurrentWait();
	void testWaitCollectedElsewhere();
	void testWaitWithIgnoredChildSignal();
	void testWaitAfterKill();
	void testKillAfterExit();
	void testKillAfterExitWithCodeStillActive();
	void testIsRunningAfterExitWithCodeStillActive();
	void testRequestTerminationOfNewGroup();
	void testRequestTerminationSigintIgnored();
	void testRequestTerminationWithoutConsole();
	void testRequestTerminationKeepsStandardHandles();
	void testLaunchInJob();
	void testInvalidPid();
	void testRequestTerminationOfGroupZero();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	static std::string getFullName(const std::string& name);
};


#endif // ProcessTest_INCLUDED
