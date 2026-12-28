//
// TimeClient.cpp
//
// Copyright (c) 2006-2016, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "TimeServiceClientHelper.h"
#include "Poco/RemotingNG/TCP/TransportFactory.h"
#include "Poco/RemotingNG/TCP/ConnectionManager.h"
#include "Poco/RemotingNG/TCP/Listener.h"
#include "Poco/DateTimeFormatter.h"
#include "Poco/DateTimeFormat.h"
#include "Poco/Delegate.h"
#include "Poco/Event.h"
#include "Poco/Exception.h"
#include <chrono>
#include <iostream>


namespace
{
	constexpr std::chrono::seconds WAKE_UP_DELAY(5);
	constexpr long WAKE_UP_TIMEOUT_MS = 10000;

	Poco::Event wakeUpReceived;
}


void onWakeUp(const Services::WakeUpEvent& ev)
{
	std::cout << "WakeUp: " << ev.message << std::endl;
	wakeUpReceived.set();
}


int main(int argc, char** argv)
{
	int rc = 0;
	try
	{
		// register transport
		Poco::RemotingNG::TCP::TransportFactory::registerFactory();

		// create event listener
		Poco::RemotingNG::TCP::Listener::Ptr pListener = new Poco::RemotingNG::TCP::Listener;

		// get proxy for remote object
		Services::ITimeService::Ptr pClock = Services::TimeServiceClientHelper::find("remoting.tcp://127.0.0.1:7777/tcp/Services.TimeService/TheClock");

		// invoke method on remote object
		Poco::DateTime dt = pClock->currentTime();
		std::cout << Poco::DateTimeFormatter::format(dt, Poco::DateTimeFormat::SORTABLE_FORMAT) << std::endl;

		// enable events
		pClock->remoting__enableEvents(pListener);
		pClock->wakeUp += Poco::delegate(onWakeUp);

		// schedule wake up call
		Poco::DateTime wakeUpTime;
		wakeUpTime += Poco::Timespan(WAKE_UP_DELAY);
		pClock->wakeMeUp(wakeUpTime, "Good morning!");

		// Wait for the event. The server sends an event to every subscriber, so it can also be
		// the wake-up call of another client.
		if (!wakeUpReceived.tryWait(WAKE_UP_TIMEOUT_MS))
			throw Poco::TimeoutException("No wake-up call received");

		// disable events
		pClock->wakeUp -= Poco::delegate(onWakeUp);
		pClock->remoting__enableEvents(pListener, false);
	}
	catch (Poco::Exception& exc)
	{
		std::cerr << exc.displayText() << std::endl;
		rc = 1;
	}

	// close the connections, otherwise the default thread pool waits for their threads
	Poco::RemotingNG::TCP::ConnectionManager::defaultManager().shutdown();
	return rc;
}
