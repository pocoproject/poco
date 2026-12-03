//
// AsyncNotificationCenter.cpp
//
// Library: Foundation
// Package: Notifications
// Module:  AsyncNotificationCenter
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// Aleph ONE Software Engineering LLC,
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/AsyncNotificationCenter.h"

#include "Poco/AbstractObserver.h"
#include "Poco/RWLock.h"
#include "Poco/Stopwatch.h"
#include "Poco/Debugger.h"
#include "Poco/ErrorHandler.h"
#include "Poco/Format.h"
#include <vector>

namespace Poco {

#if (POCO_HAVE_JTHREAD)

AsyncNotificationCenter::AsyncNotificationCenter(AsyncMode mode) :
	_mode(mode),
	_ra(*this, &AsyncNotificationCenter::dequeue),
	_enqueueThreadStarted(false),
	_enqueueThreadDone(false),
	_workersCount(defaultWorkersCount())
{
	start();
}


AsyncNotificationCenter::AsyncNotificationCenter(AsyncMode mode, std::size_t workersCount) :
	_mode(mode),
	_ra(*this, &AsyncNotificationCenter::dequeue),
	_enqueueThreadStarted(false),
	_enqueueThreadDone(false),
	_workersCount(workersCount)
{
	start();
}

#else

AsyncNotificationCenter::AsyncNotificationCenter() :
	_ra(*this, &AsyncNotificationCenter::dequeue),
	_enqueueThreadStarted(false),
	_enqueueThreadDone(false)
{
	start();
}

#endif // POCO_HAVE_JTHREAD

AsyncNotificationCenter::~AsyncNotificationCenter()
{
	stop();
}


#if (POCO_HAVE_JTHREAD)

std::size_t AsyncNotificationCenter::defaultWorkersCount()
{
	unsigned int cores = std::thread::hardware_concurrency();
	if (cores <= 2)       return 2;
	else if (cores <= 4)  return 3;
	else if (cores <= 8)  return 4;
	else                  return 6;
}

#endif // POCO_HAVE_JTHREAD


void AsyncNotificationCenter::postNotification(Notification::Ptr pNotification)
{
#if (POCO_HAVE_JTHREAD)
	if (_mode == AsyncMode::ENQUEUE || _mode == AsyncMode::BOTH)
	{
		_nq.enqueueNotification(pNotification);
	}
	else
	{
		// Notification enqueue is synchronous
		notifyObservers(pNotification);
	}
#else
	_nq.enqueueNotification(pNotification);
#endif
}


int AsyncNotificationCenter::backlog() const
{
	return _nq.size();
}


std::vector<NotificationResult> AsyncNotificationCenter::synchronousDispatch(Notification::Ptr pNotification)
{
	poco_check_ptr (pNotification);

	auto observers = observersToNotify(pNotification);
	if (observers.empty())
		return {};

	std::vector<NotificationResult> results;
	results.reserve(observers.size());
	for (auto& o : observers)
	{
		if (!o->acceptsSync())
			continue;

		results.push_back(o->notifySync(pNotification));
	}

	return results;
}


void AsyncNotificationCenter::notifyObservers(Notification::Ptr& pNotification)
{
	poco_check_ptr (pNotification);

#if (POCO_HAVE_JTHREAD)

	if (_mode == AsyncMode::NOTIFY || _mode == AsyncMode::BOTH)
	{
		std::unique_lock<std::mutex> lock(_listsMutex);
		// Called under _listsMutex, so that a concurrent post can not create the list
		// of an observer again after observerRemoved() erased it.
		auto observers = observersToNotify(pNotification);
		if (observers.empty())
			return;
		for (auto& o : observers)
		{
			auto& list = _lists[o];
			list.push_back(pNotification);
		}
		_listsEmpty = false;
		_listsEmptyCondition.notify_all();
		return;
	}

#endif // POCO_HAVE_JTHREAD

	NotificationCenter::notifyObservers(pNotification);
}


void AsyncNotificationCenter::start()
{
	RWLock::ScopedLock l(mutex());

	if (_mode == AsyncMode::ENQUEUE || _mode == AsyncMode::BOTH)
	{
		if (_enqueueThreadStarted)
		{
			throw Poco::InvalidAccessException(
				Poco::format("thread already started %s", poco_src_loc));
		}
		_enqueueThread.start(_ra);
		Poco::Stopwatch sw;
		sw.start();
		while (!_enqueueThreadStarted)
		{
			if (sw.elapsedSeconds() > 5)
				throw Poco::TimeoutException(poco_src_loc);
			Thread::sleep(20);
		}
	}

#if (POCO_HAVE_JTHREAD)
	_workerIterator = _lists.begin();

	if (_mode == AsyncMode::NOTIFY || _mode == AsyncMode::BOTH)
	{
		auto dispatch = [this](std::stop_token stopToken, std::size_t workerId) {
			this->dispatchNotifications(stopToken, workerId);
		};

		for (std::size_t i {0}; i < _workersCount; ++i)
		{
			auto worker = std::jthread(dispatch, i);
			_workers.push_back(std::move(worker));
		}
	}
#endif
}


void AsyncNotificationCenter::stop()
{
	if (_mode == AsyncMode::ENQUEUE || _mode == AsyncMode::BOTH)
	{
		if (_enqueueThreadStarted.exchange(false))
		{
			_nq.enqueueUrgentNotification(new ShutdownNotification);
			_nq.wakeUpAll();
		}
		// Wait and join unconditionally: dequeue() sets _enqueueThreadStarted
		// to false on exit, so a second call to stop() (or a call after the
		// thread has already finished) would skip the shutdown signal above.
		// Joining outside the guard ensures the thread is fully stopped
		// before the object is destroyed in all cases.
		// Poco::Thread::join() is safe to call on a never-started or
		// already-joined thread.
		while (!_enqueueThreadDone) Thread::sleep(100);
		_enqueueThread.join();
	}

#if (POCO_HAVE_JTHREAD)
	for (auto& t: _workers)
	{
		t.request_stop();
	}
	for (auto& t: _workers)
	{
		if (t.joinable()) t.join();
	}
#endif
}


void AsyncNotificationCenter::observerRemoved(const AbstractObserverPtr& pObserver)
{
#if (POCO_HAVE_JTHREAD)
	if (_mode == AsyncMode::NOTIFY || _mode == AsyncMode::BOTH)
	{
		std::unique_lock<std::mutex> lock(_listsMutex);
		auto it = _lists.find(pObserver);
		if (it != _lists.end())
		{
			if (_workerIterator == it)
				_workerIterator = _lists.erase(it);
			else
				_lists.erase(it);
		}
	}
#endif
}


void AsyncNotificationCenter::dequeue()
{
	Notification::Ptr pNf;
	_enqueueThreadStarted = true;
	_enqueueThreadDone = false;
	while (true)
	{
		pNf = _nq.waitDequeueNotification();
		if (!pNf) break;
		if (pNf.cast<ShutdownNotification>()) break;
		try
		{
			notifyObservers(pNf);
		}
		catch (Poco::Exception& ex)
		{
			Poco::ErrorHandler::handle(ex);
		}
		catch (std::exception& ex)
		{
			Poco::ErrorHandler::handle(ex);
		}
		catch (...)
		{
			Poco::ErrorHandler::handle();
		}
	}
	_enqueueThreadDone = true;
	_enqueueThreadStarted = false;
}

#if (POCO_HAVE_JTHREAD)

std::optional<AsyncNotificationCenter::NotificationTuple> AsyncNotificationCenter::nextNotification()
{
	std::unique_lock<std::mutex> lock(_listsMutex);

	std::size_t listsToCheck = _lists.size();
	while (listsToCheck > 0)
	{
		if (_lists.empty())
			break;

		if (_workerIterator == _lists.end())
			_workerIterator = _lists.begin();

		--listsToCheck;
		auto& o = _workerIterator->first;
		auto& l = _workerIterator->second;
		if (l.empty())
		{
			++_workerIterator;
			continue;
		}
		auto n = l.front();
		l.pop_front();
		return { {o, n} };
	}
	_listsEmpty = true;
	return {};
}

void AsyncNotificationCenter::dispatchNotifications(std::stop_token& stopToken, std::size_t workerId)
{
	while (!stopToken.stop_requested())
	{
		// get next observer and notification
		auto no = nextNotification();
		if (no.has_value())
		{
			auto [o, n] = *no;
			o->notify(n);
			continue;
		}
		// Wait until a notification arrives or stop is requested.
		std::unique_lock<std::mutex> lock(_listsMutex);
		_listsEmptyCondition.wait(lock, stopToken, [this] { return !_listsEmpty; });
		if (stopToken.stop_requested())
			break;
	}
}

#endif

} // namespace Poco
