//
// TaskManagerTest.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "TaskManagerTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Exception.h"
#include "Poco/TaskManager.h"
#include "Poco/Task.h"
#include "Poco/TaskNotification.h"
#include "Poco/NotificationCenter.h"
#include "Poco/Thread.h"
#include "Poco/ThreadPool.h"
#include "Poco/Event.h"
#include "Poco/Stopwatch.h"
#include "Poco/NObserver.h"
#include "Poco/Exception.h"
#include "Poco/AutoPtr.h"
#include <iostream>


using Poco::TaskManager;
using Poco::Task;
using Poco::NotificationCenter;
using Poco::TaskStartedNotification;
using Poco::TaskCancelledNotification;
using Poco::TaskFinishedNotification;
using Poco::TaskFailedNotification;
using Poco::TaskProgressNotification;
using Poco::TaskCustomNotification;
using Poco::Thread;
using Poco::ThreadPool;
using Poco::Event;
using Poco::NObserver;
using Poco::Exception;
using Poco::NoThreadAvailableException;
using Poco::SystemException;
using Poco::NullPointerException;
using Poco::AutoPtr;
using Poco::Stopwatch;
using CppUnit::waitForCondition;


namespace
{
	class TestTask: public Task
	{
	public:
		TestTask():
			Task("TestTask"),
			_fail(false),
			_started(false),
			_letGo(false)
		{
		}

		void runTask() override
		{
			_started = true;
			waitForTest();
			setProgress(0.5);
			waitForTest();
			if (isCancelled())
				return;
			if (_fail)
				throw SystemException("warp core breach detected");
			setProgress(1.0);
			waitForTest();
		}

		void fail()
		{
			_fail = true;
		}

		void cont()
		{
			_event.set();
		}

		void letGo()
			/// Lets the task run to its end without waiting for the test again.
		{
			_letGo = true;
			_event.set();
		}

		bool started() const
		{
			return _started;
		}

	private:
		void waitForTest()
		{
			if (!_letGo) _event.wait();
		}

		Event _event;
		std::atomic<bool> _fail;
		std::atomic<bool> _started;
		std::atomic<bool> _letGo;
	};

	class TaskGuard
		/// Lets a TestTask go and waits for the tasks of its manager when a
		/// test is left, also by a failed assertion. The thread of a task
		/// that still waited would outlive the task, its manager and the
		/// observer, and the test would never end: a task cannot be
		/// destroyed while its thread waits in it.
	{
	public:
		TaskGuard(TaskManager& tm, TestTask& task):
			_tm(tm),
			_task(task)
		{
		}

		~TaskGuard()
		{
			try
			{
				_task.letGo();
				_tm.joinAll();
			}
			catch (...)
			{
			}
		}

	private:
		TaskManager& _tm;
		TestTask& _task;
	};

	class SimpleTask: public Task
	{
	public:
		SimpleTask(): Task("SimpleTask")
		{
		}

		void runTask() override
		{
			sleep(10000);
		}
	};

	class TaskObserver
	{
	public:
		TaskObserver():
			_started(false),
			_cancelled(false),
			_finished(false),
			_pException(nullptr),
			_progress(0.0)
		{
		}

		~TaskObserver()
		{
			delete _pException;
		}

		void taskStarted(const AutoPtr<TaskStartedNotification>& pNf)
		{
			_started = true;
		}

		void taskCancelled(const AutoPtr<TaskCancelledNotification>& pNf)
		{
			_cancelled = true;
		}

		void taskFinished(const AutoPtr<TaskFinishedNotification>& pNf)
		{
			_finished = true;
		}

		void taskFailed(const AutoPtr<TaskFailedNotification>& pNf)
		{
			_pException = pNf->reason().clone();
		}

		void taskProgress(const AutoPtr<TaskProgressNotification>& pNf)
		{
			_progress = pNf->progress();
		}

		bool started() const
		{
			return _started;
		}

		bool cancelled() const
		{
			return _cancelled;
		}

		bool finished() const
		{
			return _finished;
		}

		float progress() const
		{
			return _progress;
		}

		Exception* error() const
		{
			return _pException;
		}

	private:
		std::atomic<bool>       _started;
		std::atomic<bool>       _cancelled;
		std::atomic<bool>       _finished;
		std::atomic<Exception*> _pException;
		std::atomic<float>      _progress;
	};


	template <typename T>
	class CustomNotificationTask: public Task
	{
	public:
		explicit CustomNotificationTask(const T& t):
			Task("CustomNotificationTask"),
			_custom(t)
		{
		}

		void runTask() override
		{
			sleep(10000);
		}

		void setCustom(const T& custom)
		{
			_custom = custom;
			postNotification(new TaskCustomNotification<T>(this, _custom));
		}

	private:
		T _custom;
	};


	template <class C>
	class CustomTaskObserver
	{
	public:
		explicit CustomTaskObserver(const C& custom): _custom(custom)
		{
		}

		~CustomTaskObserver() = default;

		void taskCustom(const AutoPtr<TaskCustomNotification<C>>& pNf)
		{
			_custom = pNf->custom();
		}

		const C& custom() const
		{
			return _custom;
		}

	private:
		C _custom;
	};
}


TaskManagerTest::TaskManagerTest(const std::string& name): CppUnit::TestCase(name)
{
}


TaskManagerTest::~TaskManagerTest() = default;


void TaskManagerTest::testFinish()
{
	TaskManager tm;
	TaskObserver to;
	tm.addObserver(NObserver<TaskObserver, TaskStartedNotification>(to, &TaskObserver::taskStarted));
	tm.addObserver(NObserver<TaskObserver, TaskCancelledNotification>(to, &TaskObserver::taskCancelled));
	tm.addObserver(NObserver<TaskObserver, TaskFailedNotification>(to, &TaskObserver::taskFailed));
	tm.addObserver(NObserver<TaskObserver, TaskFinishedNotification>(to, &TaskObserver::taskFinished));
	tm.addObserver(NObserver<TaskObserver, TaskProgressNotification>(to, &TaskObserver::taskProgress));
	AutoPtr<TestTask> pTT = new TestTask;
	TaskGuard guard(tm, *pTT);
	static_cast<void>(tm.start(pTT.duplicate()));
	assertTrue (waitForCondition([&]{ return pTT->state() >= Task::TASK_RUNNING; }, 5000));
	assertTrue (pTT->progress() == 0);
	Thread::sleep(200);
	pTT->cont();
	assertTrue (waitForCondition([&]{ return to.progress() > 0; }, 5000));
	assertTrue (to.progress() == 0.5);
	assertTrue (to.started());
	assertTrue (pTT->state() == Task::TASK_RUNNING);
	TaskManager::TaskList list = tm.taskList();
	assertTrue (list.size() == 1);
	assertTrue (tm.count() == 1);
	pTT->cont();
	assertTrue (waitForCondition([&]{ return pTT->progress() == 1.0f; }, 5000));
	pTT->cont();
	assertTrue (waitForCondition([&]{ return pTT->state() == Task::TASK_FINISHED; }, 5000));
	assertTrue (pTT->state() == Task::TASK_FINISHED);
	assertTrue (waitForCondition([&]{ return to.finished(); }, 5000));
	assertTrue (to.finished());
	assertTrue (waitForCondition([&]{ return tm.count() == 0; }, 5000));
	list = tm.taskList();
	assertTrue (list.empty());
	assertTrue (to.error() == nullptr);
	tm.cancelAll();
	tm.joinAll();
	tm.removeObserver(NObserver<TaskObserver, TaskStartedNotification>(to, &TaskObserver::taskStarted));
	tm.removeObserver(NObserver<TaskObserver, TaskCancelledNotification>(to, &TaskObserver::taskCancelled));
	tm.removeObserver(NObserver<TaskObserver, TaskFailedNotification>(to, &TaskObserver::taskFailed));
	tm.removeObserver(NObserver<TaskObserver, TaskFinishedNotification>(to, &TaskObserver::taskFinished));
	tm.removeObserver(NObserver<TaskObserver, TaskProgressNotification>(to, &TaskObserver::taskProgress));
}


void TaskManagerTest::testCancel()
{
	TaskManager tm;
	TaskObserver to;
	tm.addObserver(NObserver<TaskObserver, TaskStartedNotification>(to, &TaskObserver::taskStarted));
	tm.addObserver(NObserver<TaskObserver, TaskCancelledNotification>(to, &TaskObserver::taskCancelled));
	tm.addObserver(NObserver<TaskObserver, TaskFailedNotification>(to, &TaskObserver::taskFailed));
	tm.addObserver(NObserver<TaskObserver, TaskFinishedNotification>(to, &TaskObserver::taskFinished));
	tm.addObserver(NObserver<TaskObserver, TaskProgressNotification>(to, &TaskObserver::taskProgress));
	AutoPtr<TestTask> pTT = new TestTask;
	TaskGuard guard(tm, *pTT);
	static_cast<void>(tm.start(pTT.duplicate()));
	assertTrue (waitForCondition([&]{ return pTT->state() >= Task::TASK_RUNNING; }, 5000));
	assertTrue (pTT->progress() == 0);
	Thread::sleep(200);
	pTT->cont();
	assertTrue (waitForCondition([&]{ return to.progress() > 0; }, 5000));
	assertTrue (to.progress() == 0.5);
	assertTrue (to.started());
	assertTrue (pTT->state() == Task::TASK_RUNNING);
	TaskManager::TaskList list = tm.taskList();
	assertTrue (list.size() == 1);
	assertTrue (tm.count() == 1);
	tm.cancelAll();
	assertTrue (waitForCondition([&]{ return pTT->state() == Task::TASK_CANCELLING; }, 5000));
	pTT->cont();
	assertTrue (to.cancelled());
	pTT->cont();
	assertTrue (waitForCondition([&]{ return pTT->state() == Task::TASK_FINISHED; }, 5000));
	assertTrue (pTT->state() == Task::TASK_FINISHED);
	assertTrue (waitForCondition([&]{ return to.finished(); }, 5000));
	assertTrue (to.finished());
	assertTrue (waitForCondition([&]{ return tm.count() == 0; }, 5000));
	list = tm.taskList();
	assertTrue (list.empty());
	assertTrue (to.error() == nullptr);
	tm.cancelAll();
	tm.joinAll();
	tm.removeObserver(NObserver<TaskObserver, TaskStartedNotification>(to, &TaskObserver::taskStarted));
	tm.removeObserver(NObserver<TaskObserver, TaskCancelledNotification>(to, &TaskObserver::taskCancelled));
	tm.removeObserver(NObserver<TaskObserver, TaskFailedNotification>(to, &TaskObserver::taskFailed));
	tm.removeObserver(NObserver<TaskObserver, TaskFinishedNotification>(to, &TaskObserver::taskFinished));
	tm.removeObserver(NObserver<TaskObserver, TaskProgressNotification>(to, &TaskObserver::taskProgress));
}


void TaskManagerTest::testError()
{
	TaskManager tm;
	TaskObserver to;
	tm.addObserver(NObserver<TaskObserver, TaskStartedNotification>(to, &TaskObserver::taskStarted));
	tm.addObserver(NObserver<TaskObserver, TaskCancelledNotification>(to, &TaskObserver::taskCancelled));
	tm.addObserver(NObserver<TaskObserver, TaskFailedNotification>(to, &TaskObserver::taskFailed));
	tm.addObserver(NObserver<TaskObserver, TaskFinishedNotification>(to, &TaskObserver::taskFinished));
	tm.addObserver(NObserver<TaskObserver, TaskProgressNotification>(to, &TaskObserver::taskProgress));
	AutoPtr<TestTask> pTT = new TestTask;
	TaskGuard guard(tm, *pTT);
	assertTrue (tm.start(pTT.duplicate()));
	Stopwatch sw;
	sw.start();
	while (pTT->state() < Task::TASK_RUNNING)
	{
		Thread::sleep(50);
		assertTrue (sw.elapsed() < 5000000); // 5 second timeout
	}
	assertTrue (pTT->progress() == 0);
	Thread::sleep(200);
	pTT->cont();
	sw.restart();
	while (to.progress() < 0.5)
	{
		Thread::sleep(50);
		assertTrue (sw.elapsed() < 5000000); // 5 second timeout
	}
	assertTrue (to.progress() >= 0.5);
	assertTrue (to.started());
	assertTrue (pTT->state() == Task::TASK_RUNNING);
	TaskManager::TaskList list = tm.taskList();
	assertTrue (list.size() == 1);
	assertTrue (tm.count() == 1);
	pTT->fail();
	pTT->cont();
	sw.restart();
	while (pTT->state() != Task::TASK_FINISHED)
	{
		Thread::sleep(50);
		assertTrue (sw.elapsed() < 5000000); // 5 second timeout
	}
	pTT->cont();
	sw.restart();
	while (pTT->state() != Task::TASK_FINISHED)
	{
		Thread::sleep(50);
		assertTrue (sw.elapsed() < 5000000); // 5 second timeout
	}
	assertTrue (pTT->state() == Task::TASK_FINISHED);
	sw.restart();
	while (!to.finished())
	{
		Thread::sleep(50);
		assertTrue (sw.elapsed() < 5000000); // 5 second timeout
	}
	assertTrue (to.finished());
	assertTrue (to.error() != nullptr);
	sw.restart();
	while (tm.count() == 1)
	{
		Thread::sleep(50);
		assertTrue (sw.elapsed() < 5000000); // 5 second timeout
	}
	list = tm.taskList();
	assertTrue (list.empty());
	tm.cancelAll();
	tm.joinAll();
	tm.removeObserver(NObserver<TaskObserver, TaskStartedNotification>(to, &TaskObserver::taskStarted));
	tm.removeObserver(NObserver<TaskObserver, TaskCancelledNotification>(to, &TaskObserver::taskCancelled));
	tm.removeObserver(NObserver<TaskObserver, TaskFailedNotification>(to, &TaskObserver::taskFailed));
	tm.removeObserver(NObserver<TaskObserver, TaskFinishedNotification>(to, &TaskObserver::taskFinished));
	tm.removeObserver(NObserver<TaskObserver, TaskProgressNotification>(to, &TaskObserver::taskProgress));
}


void TaskManagerTest::testCustom()
{
	TaskManager tm;

	CustomTaskObserver<int> ti(0);
	tm.addObserver(
		NObserver<CustomTaskObserver<int>, TaskCustomNotification<int> >
			(ti, &CustomTaskObserver<int>::taskCustom));

	AutoPtr<CustomNotificationTask<int> > pCNT1 = new CustomNotificationTask<int>(0);
	static_cast<void>(tm.start(pCNT1.duplicate()));
	assertTrue (ti.custom() == 0);

	for (int i = 1; i < 10; ++i)
	{
		pCNT1->setCustom(i);
		assertTrue (ti.custom() == i);
	}

	CustomTaskObserver<std::string> ts("");
	tm.addObserver(
		NObserver<CustomTaskObserver<std::string>, TaskCustomNotification<std::string> >
			(ts, &CustomTaskObserver<std::string>::taskCustom));

	AutoPtr<CustomNotificationTask<std::string> > pCNT2 = new CustomNotificationTask<std::string>("");
	static_cast<void>(tm.start(pCNT2.duplicate()));
	assertTrue (tm.taskList().size() == 2);
	assertTrue (ts.custom() == "");
	std::string str("notify me");
	pCNT2->setCustom(str);
	assertTrue (ts.custom() == str);

	S s;
	s.i = 0;
	s.str = "";

	CustomTaskObserver<S*> ptst(&s);

	tm.addObserver(
		NObserver<CustomTaskObserver<S*>, TaskCustomNotification<S*> >
			(ptst, &CustomTaskObserver<S*>::taskCustom));

	AutoPtr<CustomNotificationTask<S*> > pCNT3 = new CustomNotificationTask<S*>(&s);
	static_cast<void>(tm.start(pCNT3.duplicate()));
	assertTrue (tm.taskList().size() == 3);
	assertTrue (ptst.custom()->i == 0);
	assertTrue (ptst.custom()->str == "");
	s.i = 123;
	s.str = "123";
	pCNT3->setCustom(&s);
	assertTrue (ptst.custom()->i == 123);
	assertTrue (ptst.custom()->str == "123");

	s.i = 0;
	s.str = "";

	CustomTaskObserver<S> tst(s);

	tm.addObserver(
		NObserver<CustomTaskObserver<S>, TaskCustomNotification<S> >
			(tst, &CustomTaskObserver<S>::taskCustom));

	AutoPtr<CustomNotificationTask<S> > pCNT4 = new CustomNotificationTask<S>(s);
	static_cast<void>(tm.start(pCNT4.duplicate()));
	assertTrue (tm.taskList().size() == 4);
	assertTrue (tst.custom().i == 0);
	assertTrue (tst.custom().str == "");
	s.i = 123;
	s.str = "123";
	pCNT4->setCustom(s);
	assertTrue (tst.custom().i == 123);
	assertTrue (tst.custom().str == "123");

	AutoPtr<SimpleTask> pST = new SimpleTask;
	static_cast<void>(tm.start(pST.duplicate()));
	assertTrue (tm.taskList().size() == 5);

	tm.cancelAll();
	assertTrue (waitForCondition([&]{ return tm.count() == 0; }, 5000));
	assertTrue (tm.count() == 0);
	tm.joinAll();
}


void TaskManagerTest::testCancelNoStart()
{
	TaskManager tm;
	TaskObserver to;
	tm.addObserver(NObserver<TaskObserver, TaskStartedNotification>(to, &TaskObserver::taskStarted));
	tm.addObserver(NObserver<TaskObserver, TaskCancelledNotification>(to, &TaskObserver::taskCancelled));
	tm.addObserver(NObserver<TaskObserver, TaskFailedNotification>(to, &TaskObserver::taskFailed));
	tm.addObserver(NObserver<TaskObserver, TaskFinishedNotification>(to, &TaskObserver::taskFinished));
	tm.addObserver(NObserver<TaskObserver, TaskProgressNotification>(to, &TaskObserver::taskProgress));
	AutoPtr<TestTask> pTT = new TestTask;
	pTT->cancel();
	assertTrue (pTT->isCancelled());
	assertFalse(tm.start(pTT.duplicate()));
	assertTrue (pTT->progress() == 0);
	assertTrue (pTT->isCancelled());
	assertFalse (pTT->hasOwner());
	tm.removeObserver(NObserver<TaskObserver, TaskStartedNotification>(to, &TaskObserver::taskStarted));
	tm.removeObserver(NObserver<TaskObserver, TaskCancelledNotification>(to, &TaskObserver::taskCancelled));
	tm.removeObserver(NObserver<TaskObserver, TaskFailedNotification>(to, &TaskObserver::taskFailed));
	tm.removeObserver(NObserver<TaskObserver, TaskFinishedNotification>(to, &TaskObserver::taskFinished));
	tm.removeObserver(NObserver<TaskObserver, TaskProgressNotification>(to, &TaskObserver::taskProgress));
}


void TaskManagerTest::testMultiTasks()
{
	TaskManager tm;

	AutoPtr<SimpleTask> pTT1 = new SimpleTask;
	AutoPtr<SimpleTask> pTT2 = new SimpleTask;
	AutoPtr<SimpleTask> pTT3 = new SimpleTask;

	static_cast<void>(tm.start(pTT1.duplicate()));
	static_cast<void>(tm.start(pTT2.duplicate()));
	static_cast<void>(tm.start(pTT3.duplicate()));

	assertTrue (pTT1->hasOwner());
	assertTrue (pTT2->hasOwner());
	assertTrue (pTT3->hasOwner());

	TaskManager::TaskList list = tm.taskList();
	assertTrue (list.size() == 3);

	tm.cancelAll();
	assertTrue (waitForCondition([&]{ return tm.count() == 0; }, 5000));
	assertTrue (tm.count() == 0);
	tm.joinAll();

	assertTrue (waitForCondition([&]{ return pTT1->state() == Task::TASK_FINISHED; }, 5000));
	assertFalse (pTT1->hasOwner());
	assertTrue (waitForCondition([&]{ return pTT2->state() == Task::TASK_FINISHED; }, 5000));
	assertFalse (pTT2->hasOwner());
	assertTrue (waitForCondition([&]{ return pTT3->state() == Task::TASK_FINISHED; }, 5000));
	assertFalse (pTT3->hasOwner());
}


void TaskManagerTest::testCustomThreadPool()
{
	ThreadPool  tp(2, 5, 120);
	TaskManager tm(tp);

	// fill up the thread pool
	for (int i=0; i < tp.capacity(); ++i)
	{
		static_cast<void>(tm.start(new SimpleTask));
	}
	assertTrue (tp.allocated() == tp.capacity());
	assertTrue (tm.count() == tp.allocated());

	// the next one should fail
	try
	{
		static_cast<void>(tm.start(new SimpleTask));
		failmsg("thread pool exhausted - must throw exception");
	}
	catch (NoThreadAvailableException const&)
	{
	}
	catch (...)
	{
		failmsg("wrong exception thrown");
	}

	assertTrue (tm.count() == tp.allocated());

	tm.cancelAll();
	tm.joinAll();
}

void TaskManagerTest::setUp()
{
}


void TaskManagerTest::tearDown()
{
}


CppUnit::Test* TaskManagerTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("TaskManagerTest");

	CppUnit_addTest(pSuite, TaskManagerTest, testFinish);
	CppUnit_addTest(pSuite, TaskManagerTest, testCancel);
	CppUnit_addTest(pSuite, TaskManagerTest, testError);
	CppUnit_addTest(pSuite, TaskManagerTest, testCancelNoStart);
	CppUnit_addTest(pSuite, TaskManagerTest, testMultiTasks);
	CppUnit_addTest(pSuite, TaskManagerTest, testCustom);
	CppUnit_addTest(pSuite, TaskManagerTest, testCustomThreadPool);

	return pSuite;
}
