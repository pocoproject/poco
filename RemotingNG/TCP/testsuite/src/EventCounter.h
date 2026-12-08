//
// EventCounter.h
//
// Definition of the EventCounter class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef EventCounter_INCLUDED
#define EventCounter_INCLUDED


#include "Poco/Event.h"
#include "Poco/AtomicCounter.h"
#include <string>


class EventCounter
	/// Tells when and how often an event arrives at its subscriber.
{
public:
	EventCounter() = default;
	~EventCounter() = default;

	void onEvent(const void* /*pSender*/, std::string& /*arg*/);
		/// Records the arrival of the event.

	[[nodiscard]] bool received(long milliseconds);
		/// Waits up to the given time for an event, and returns true if one has arrived.

	[[nodiscard]] int count() const;
		/// Returns the number of events that have arrived.

private:
	Poco::Event _received;
	Poco::AtomicCounter _count;
};


#endif // EventCounter_INCLUDED
