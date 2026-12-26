//
// ProcessRunnerTest.h
//
// Definition of the ProcessRunnerTest class.
//
// Copyright (c) 2023, Applied Informatics Software Engineering GmbH.
// Aleph ONE Software Engineering LLC,
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//



#ifndef ProcessRunnerTest_INCLUDED
#define ProcessRunnerTest_INCLUDED


#include "CppUnit/TestCase.h"
#include "Poco/ProcessRunner.h"
#include "Poco/Stopwatch.h"


class ProcessRunnerTest: public CppUnit::TestCase
{
public:
	explicit ProcessRunnerTest(const std::string& name);
	~ProcessRunnerTest() override;

	void testPIDFile();
	void testProcessRunner();
	void testKillTree();
	void testKillTreeWithChild();
	void testPathResolution();
	void testFailedStartJoinsMonitorThread();
	void testStopNewGroup();
	void testStopJoinsThreadOfEndedProcess();
	void testStopWhenProcessEnds();
	void testStartAfterFailedStart();
	void testStartAfterFailedRun();
	void testErrorIsCopy();
	void testResultOfNewRun();
	void testResultOfFailedStart();
	void testSlowLaunch();
	void testSlowLaunchOfTree();
	void testStartAfterFailedLaunch();
	void testShortRun();
	void testStopKillsAfterTimeout();
	void testStopAfterExitWithCodeStillActive();
	void testStopWhileProcessIsEnding();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	std::string cmdLine(const std::string& cmd, const Poco::ProcessRunner::Args& args);
	void checkTimeout(const Poco::Stopwatch& sw, const std::string& msg, int timeoutMS, Poco::LineNumber line);
	void checkFailedLaunch(Poco::ProcessRunner& pr);
		/// Checks that start() throws the error of the launch, again and again.
	void checkSlowLaunch(const std::string& script, int options, std::size_t processes);
		/// Checks that start() ends the processes of a shell whose launch
		/// takes longer than it waits. The script writes their PIDs to the
		/// file $0.
};


#endif // ProcessRunnerTest_INCLUDED
