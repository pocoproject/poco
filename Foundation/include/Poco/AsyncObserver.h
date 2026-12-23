//
// AsyncObserver.h
//
// Library: Foundation
// Package: Notifications
// Module:  AsyncObserver
//
// Definition of the AsyncObserver class template.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// Aleph ONE Software Engineering LLC,
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_AsyncObserver_INCLUDED
#define Foundation_AsyncObserver_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/NObserver.h"
#include "Poco/Thread.h"
#include "Poco/Debugger.h"
#include "Poco/ErrorHandler.h"
#include "Poco/Format.h"
#include "Poco/RunnableAdapter.h"
#include "Poco/NotificationQueue.h"
#include <atomic>
#include <exception>


namespace Poco {


template <class C, class N>
class AsyncObserver: public NObserver<C, N>
	/// AsyncObserver notifies subscribers in a dedicated thread (as opposed
	/// to NObserver, which notifies subscribers synchronously).
	/// In order to become active and process notifications, the start()
	/// method must be called.
	///
	/// This class is meant to be used with the NotificationCenter only.
	/// Notification processing thread can be started only once, also not again
	/// after disable(), and copying should be done before `start()` is called.
	///
	/// disable() handles what was queued before and waits for the thread. A
	/// handler must not remove or disable its own observer or clear the
	/// center: the call would wait for itself.
{
public:
	using Type = AsyncObserver<C, N>;
	using Matcher = typename NObserver<C, N>::Matcher;
	using Handler = typename NObserver<C, N>::Handler;
	using NotificationPtr = typename NObserver<C, N>::NotificationPtr;

	AsyncObserver() = delete;

	AsyncObserver(C& object, Handler handler, Matcher matcher = nullptr):
		NObserver<C, N>(object, handler, matcher),
		_ra(*this, &AsyncObserver::dequeue),
		_started(false)
	{
	}

	AsyncObserver(const AsyncObserver& observer):
		NObserver<C, N>(observer),
		_ra(*this, &AsyncObserver::dequeue),
		_started(false)
	{
		poco_assert(observer._nq.empty());
	}

	~AsyncObserver() override
	{
		disable();
	}

	AsyncObserver& operator = (const AsyncObserver& observer)
	{
		if (&observer != this)
		{
			poco_assert(observer._nq.empty());
			NObserver<C, N>::operator = (observer);
		}
		return *this;
	}

	void notify(Notification* pNf) const override
	{
		_nq.enqueueNotification(NotificationPtr(static_cast<N*>(pNf), true));
	}

	[[nodiscard]] AbstractObserver* clone() const override
	{
		return new AsyncObserver(*this);
	}

	void start() override
	{
		bool expected = false;
		if (!_started.compare_exchange_strong(expected, true))
		{
			throw Poco::InvalidAccessException(
				Poco::format("thread already started %s", poco_src_loc));
		}

		_thread.start(_ra);
	}

	void disable() override
	{
		if (!_started.exchange(false)) return;
		_nq.wakeUpAll();
		_thread.join();
		NObserver<C, N>::disable();
	}

	[[nodiscard]] int backlog() const override
	{
		return _nq.size();
	}

private:
	void dequeue()
	{
		while (_started)
		{
			const Notification::Ptr pNf = _nq.waitDequeueNotification();
			if (pNf == nullptr) break;
			handleQueued(pNf);
		}
		// Queued by now; what a sender adds from here on is not counted.
		for (int queued = _nq.size(); queued > 0; --queued) handleQueued(_nq.dequeueNotification());
	}

	void handleQueued(const Notification::Ptr& pNf)
	{
		try
		{
			this->handle(pNf.unsafeCast<N>());
		}
		catch (...)
		{
			Poco::ErrorHandler::handle(std::current_exception());
		}
	}

	using Adapter = RunnableAdapter<AsyncObserver<C, N>>;

	Thread _thread;
	mutable NotificationQueue _nq;
	Adapter _ra;
	std::atomic<bool> _started;
};


} // namespace Poco


#endif // Foundation_AsyncObserver_INCLUDED
