//
// Watchdog.cpp
//
// Library: AI/MCP/HTTP
// Package: HTTP
// Module:  Watchdog
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/AI/MCP/HTTP/Watchdog.h"
#include "Poco/Bugcheck.h"
#include "Poco/Exception.h"
#include <algorithm>
#include <chrono>
#include <system_error>


namespace Poco::AI::MCP::HTTP::Impl {


Watchdog::Watchdog(const Poco::Net::StreamSocket& socket, const Poco::Clock& deadline, const std::function<bool ()>& cancelled):
	_socket(socket)
{
	const auto until = std::chrono::steady_clock::now() + std::chrono::microseconds(std::max<Poco::Clock::ClockDiff>(0, deadline - Poco::Clock()));
	try
	{
		_thread = std::thread([this, until, cancelled]()
		{
			// The session may have no connection yet when the deadline passes,
			// as during a slow lookup of its host name: the abort is repeated.
			constexpr std::chrono::milliseconds REPEAT_INTERVAL{20};
			constexpr std::chrono::milliseconds CANCEL_INTERVAL{100};
			std::unique_lock lock(_mutex);
			while (!_stopped)
			{
				auto next = until;
				if (_fired || std::chrono::steady_clock::now() >= until || (cancelled != nullptr && cancelled()))
				{
					// The abort does not wait, so it runs under the lock: a thread
					// whose read it ended sees fired() true.
					_socket.impl()->abortConnection();
					_fired = true;
					next = std::chrono::steady_clock::now() + REPEAT_INTERVAL;
				}
				else if (cancelled != nullptr)
				{
					next = std::min(until, std::chrono::steady_clock::now() + CANCEL_INTERVAL);
				}
				_ready.wait_until(lock, next, [this]() { return _stopped; });
			}
		});
	}
	catch (const std::system_error& exc)
	{
		throw Poco::SystemException("Cannot start the watchdog of a request", exc.what());
	}
}


Watchdog::~Watchdog()
{
	try
	{
		{
			std::scoped_lock lock(_mutex);
			_stopped = true;
		}
		_ready.notify_all();
		if (_thread.joinable()) _thread.join();
	}
	catch (...)
	{
		poco_unexpected();
	}
}


bool Watchdog::fired() const
{
	std::scoped_lock lock(_mutex);
	return _fired;
}


} // namespace Poco::AI::MCP::HTTP::Impl
