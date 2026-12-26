//
// SocketProactorTest.h
//
// Definition of the SocketProactorTest class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef SocketProactorTest_INCLUDED
#define SocketProactorTest_INCLUDED


#include "Poco/Net/Net.h"
#include "Poco/Thread.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/SocketProactor.h"
#include "Poco/Net/SocketNotification.h"
#include "CppUnit/TestCase.h"
#include "EchoServer.h"


class SocketProactorTest: public CppUnit::TestCase
{
public:
	explicit SocketProactorTest(const std::string& name);
	~SocketProactorTest() override;

	void testTCPSocketProactor();
	void testUDPSocketProactor();
	void testSocketProactorStartStop();

	void testWork();
	void testTimedWork();
	void testReleasesThrowingHandler();
	void testStopLosesNoCompletion();
	void testDestructorCallsNoHandler();
	void testRunsAgainAfterStop();
	void testStopBeforeRunCallsNoHandler();
	void testStopWhileStopping();
	void testNoCompletionWithoutIO();
	void testIdleAfterCompletion();
	void testIdleWhileRunning();
	void testReleasesUnsentDatagram();
	void testTimeout();
	void testLowerTimeoutWhileIdle();
	void testSocketWithoutImpl();
	void testResetReportsError();
	void testHandlersAddedWhilePolling();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // SocketProactorTest_INCLUDED
