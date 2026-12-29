//
// SocketReactorTest.h
//
// Definition of the SocketReactorTest class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef SocketReactorTest_INCLUDED
#define SocketReactorTest_INCLUDED


#include "Poco/Net/Net.h"
#include "CppUnit/TestCase.h"
#include "Poco/AutoPtr.h"

namespace Poco::Net {

class ReadableNotification;
class WritableNotification;

} // namespace Poco::Net


class SocketReactorTest: public CppUnit::TestCase
{
public:
	explicit SocketReactorTest(const std::string& name);
	~SocketReactorTest() override;

	void testSocketReactor();
	void testSetSocketReactor();
	void testParallelSocketReactor();
	void testRunningParallelReactorSubclass();
	void testSocketConnectorFail();
	void testSocketConnectorTimeout();
	void testDataCollection();
	void testSocketConnectorDeadlock();
	void testSocketReactorWakeup();
	void testSocketReactorRemove();
	void testRemoveHandlerAfterClose();
	void testRemoveHandlerAfterReopen();
	void testHandlersBelongToSocket();
	void testRemoveHandlerOfSocketWithSharedDescriptor();
	void testHandlerClosesSocket();
	void testRemoveHandlersInTwoThreads();
	void testRemoveSameHandlerInTwoThreads();
	void testAddHandlerWhileOthersAreRemoved();
	void testRemoveHandlerOfUnpolledSocket();
	void testPausedSocketDoesNotEndPoll();
	void testFailedRegistration();
	void testDestructorWaitsForHandlers();
	void testSocketWithoutImpl();
	void testSocketReactorClose();
	void testConcurrentHandlerRemoval();
	void testUnregisterAfterSocketMovedOut();
	void testRegisterAgainAfterSocketMovedOut();
	void testAcceptNotificationAfterUnregister();
	void testConnectorErrorAfterSocketMovedOut();
	void testAcceptAfterSocketMovedOut();
	void testConnectorReleasesSocketAfterConnect();
	void testSocketAddedToIdleReactorIsPolled();
	void testSocketAddedToPollingReactorIsPolled();
	void testAcceptDispatchesNoTimeout();
	void testHTTPObserverAssignmentKeepsName();
	void testHTTPObserverConcurrentCalls();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	void onReadable(const Poco::AutoPtr<Poco::Net::ReadableNotification>& pNf);
	void onWritable(const Poco::AutoPtr<Poco::Net::WritableNotification>& pNf);
};


#endif // SocketReactorTest_INCLUDED
