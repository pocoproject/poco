//
// NotificationQueue.cpp
//
// This sample demonstrates the NotificationQueue, ThreadPool,
// FastMutex and ScopedLock classes.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Notification.h"
#include "Poco/NotificationQueue.h"
#include "Poco/ThreadPool.h"
#include "Poco/Thread.h"
#include "Poco/Runnable.h"
#include "Poco/Mutex.h"
#include "Poco/Random.h"
#include "Poco/AutoPtr.h"
#include <iostream>


using Poco::Notification;
using Poco::NotificationQueue;
using Poco::ThreadPool;
using Poco::Thread;
using Poco::Runnable;
using Poco::FastMutex;
using Poco::AutoPtr;


class WorkNotification: public Notification
	// The notification sent to worker threads.
{
public:
	using Ptr = AutoPtr<WorkNotification>;

	explicit WorkNotification(int data);
	int data() const;

private:
	int _data;
};


WorkNotification::WorkNotification(int data):
	_data(data)
{
}


int WorkNotification::data() const
{
	return _data;
}


class Worker: public Runnable
	// A worker thread that gets work items
	// from a NotificationQueue.
{
public:
	Worker(const std::string& name, NotificationQueue& queue);
	void run() override;

private:
	std::string        _name;
	NotificationQueue& _queue;
	static FastMutex   _mutex;
};


Worker::Worker(const std::string& name, NotificationQueue& queue):
	_name(name),
	_queue(queue)
{
}


void Worker::run()
{
	Poco::Random rnd;
	while (true)
	{
		Notification::Ptr pNf(_queue.waitDequeueNotification());
		if (pNf != nullptr)
		{
			WorkNotification::Ptr pWorkNf = pNf.cast<WorkNotification>();
			if (pWorkNf != nullptr)
			{
				{
					FastMutex::ScopedLock lock(_mutex);
					std::cout << _name << " got work notification " << pWorkNf->data() << std::endl;
				}
				Thread::sleep(rnd.next(200));
			}
		}
		else break;
	}
}


FastMutex Worker::_mutex;


int main(int argc, char** argv)
{
	NotificationQueue queue;

	// create some worker threads
	Worker worker1("Worker 1", queue);
	Worker worker2("Worker 2", queue);
	Worker worker3("Worker 3", queue);

	// start worker threads
	ThreadPool::defaultPool().start(worker1);
	ThreadPool::defaultPool().start(worker2);
	ThreadPool::defaultPool().start(worker3);

	// distribute some work
	for (int i = 0; i < 50; ++i)
	{
		queue.enqueueNotification(new WorkNotification(i));
	}

	// stop all worker threads; they handle the
	// notifications left in the queue first
	queue.wakeUpAll();
	ThreadPool::defaultPool().joinAll();

	return 0;
}
