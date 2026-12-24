//
// NotificationCenterTest.h
//
// Definition of the NotificationCenterTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef NotificationCenterTest_INCLUDED
#define NotificationCenterTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"
#include "Poco/Notification.h"
#include "Poco/AutoPtr.h"
#include "Poco/Mutex.h"
#include <set>


class TestNotification;

namespace Poco {
	class NotificationCenter;
}


class NotificationCenterTest: public CppUnit::TestCase
{
public:
	explicit NotificationCenterTest(const std::string& name);
	~NotificationCenterTest() override;

	void testNotificationCenter1();
	void testNotificationCenter3();
	void testNotificationCenter4();
	void testNotificationCenter5();
	void testNotificationCenterAuto();
	void testMatcherChecksType();
	void testDefaultNotificationCenter();
	void testDeadlock();
	void testObserverStartedBeforeAdded();
	void testAsyncObserverDisableWhileNotified();
	void testAsyncObserverDisableHandlesQueued();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

	void handleAuto(const Poco::AutoPtr<Poco::Notification>& pNf);
	void handleDeadlock(const Poco::AutoPtr<Poco::Notification>& pNf);

protected:
	void handle1(const Poco::AutoPtr<Poco::Notification>& pNf);
	void handle2(const Poco::AutoPtr<Poco::Notification>& pNf);
	void handle3(const Poco::AutoPtr<Poco::Notification>& pNf);
	void handleTest(const Poco::AutoPtr<TestNotification>& pNf);

private:
	std::set<std::string> _set;
	std::atomic<bool> _handle1Done = false;
	std::atomic<bool> _handleAuto1Done = false;
	std::atomic<bool> _handlerStarted = false;
	std::atomic<int> _handlerCallCount = 0;
	Poco::Mutex _mutex;
	Poco::NotificationCenter* _pNC = nullptr;
};


#endif // NotificationCenterTest_INCLUDED
