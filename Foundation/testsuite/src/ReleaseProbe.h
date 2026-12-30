//
// ReleaseProbe.h
//
// Definition of the ReleaseProbe class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ReleaseProbe_INCLUDED
#define ReleaseProbe_INCLUDED


#include "Poco/Notification.h"
#include "Poco/Thread.h"
#include "Poco/Event.h"
#include "Poco/Bugcheck.h"
#include <functional>
#include <memory>
#include <utility>


class ReleaseProbe: public Poco::Notification
	/// Its destructor reports whether another thread can use the queue meanwhile.
{
public:
	ReleaseProbe(std::function<void()> useQueue, Poco::Thread& thread, bool& used);
		/// The thread, which the caller joins, runs useQueue.

	~ReleaseProbe() override;

	ReleaseProbe() = delete;
	ReleaseProbe(const ReleaseProbe&) = delete;
	ReleaseProbe(ReleaseProbe&&) = delete;
	ReleaseProbe& operator = (const ReleaseProbe&) = delete;
	ReleaseProbe& operator = (ReleaseProbe&&) = delete;

private:
	std::function<void()> _useQueue;
	Poco::Thread& _thread;
	bool& _used;
};


//
// inlines
//
inline ReleaseProbe::ReleaseProbe(std::function<void()> useQueue, Poco::Thread& thread, bool& used):
	_useQueue(std::move(useQueue)),
	_thread(thread),
	_used(used)
{
}


inline ReleaseProbe::~ReleaseProbe()
{
	try
	{
		auto pDone = std::make_shared<Poco::Event>();
		_thread.startFunc([useQueue = std::move(_useQueue), pDone]
		{
			useQueue();
			pDone->set();
		});
		_used = pDone->tryWait(2000);
	}
	catch (...)
	{
		poco_unexpected();
	}
}


#endif // ReleaseProbe_INCLUDED
