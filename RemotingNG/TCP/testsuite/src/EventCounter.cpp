//
// EventCounter.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "EventCounter.h"


void EventCounter::onEvent(const void* /*pSender*/, std::string& /*arg*/)
{
	++_count;
	_received.set();
}


bool EventCounter::received(long milliseconds)
{
	return _received.tryWait(milliseconds);
}


int EventCounter::count() const
{
	return _count;
}
