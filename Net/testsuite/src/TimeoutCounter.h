//
// TimeoutCounter.h
//
// Definition of the TimeoutCounter class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef TimeoutCounter_INCLUDED
#define TimeoutCounter_INCLUDED


#include "Poco/Net/SocketNotification.h"
#include "Poco/AutoPtr.h"
#include "Poco/Event.h"
#include "Poco/Timespan.h"
#include <atomic>


class TimeoutCounter
	/// Counts the timeout notifications of a reactor and lets a test wait for one.
{
public:
	TimeoutCounter() = default;

	void onReadable(const Poco::AutoPtr<Poco::Net::ReadableNotification>&);
		/// Does nothing: registered for a socket, it keeps the socket in the poll set.

	void onTimeout(const Poco::AutoPtr<Poco::Net::TimeoutNotification>&);
		/// Counts the notification and ends a wait of waitTimeout().

	[[nodiscard]] int timeouts() const;
		/// Returns the number of timeout notifications so far.

	[[nodiscard]] bool waitTimeout(const Poco::Timespan& timeout);
		/// Waits for a timeout notification. Returns false if none arrives within the given time.

private:
	std::atomic<int> _timeouts {0};
	Poco::Event      _timedOut;
};


//
// inlines
//
inline void TimeoutCounter::onReadable(const Poco::AutoPtr<Poco::Net::ReadableNotification>&)
{
}


inline void TimeoutCounter::onTimeout(const Poco::AutoPtr<Poco::Net::TimeoutNotification>&)
{
	++_timeouts;
	_timedOut.set();
}


inline int TimeoutCounter::timeouts() const
{
	return _timeouts;
}


inline bool TimeoutCounter::waitTimeout(const Poco::Timespan& timeout)
{
	return _timedOut.tryWait(static_cast<long>(timeout.totalMilliseconds()));
}


#endif // TimeoutCounter_INCLUDED
