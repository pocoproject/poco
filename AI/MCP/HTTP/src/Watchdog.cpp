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


#include "Watchdog.h"
#include "Poco/Exception.h"
#include <algorithm>
#include <chrono>
#include <system_error>


namespace Poco::AI::MCP::HTTP {


Watchdog::Watchdog(const Poco::Net::StreamSocket& socket, const Poco::Timestamp& deadline):
	_socket(socket)
{
	const auto until = std::chrono::steady_clock::now() + std::chrono::microseconds(std::max<Poco::Timestamp::TimeDiff>(0, deadline - Poco::Timestamp()));
	try
	{
		_thread = std::thread([this, until]()
		{
			std::unique_lock<std::mutex> lock(_mutex);
			if (!_ready.wait_until(lock, until, [this]() { return _stopped; }))
			{
				_fired = true;
				lock.unlock();
				try
				{
					// The thread of the request, which waits for the peer,
					// gets an error or the end of the stream.
					(void) _socket.shutdown();
				}
				catch (...)
				{
					// The session has closed the connection already.
				}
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
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_stopped = true;
	}
	_ready.notify_all();
	if (_thread.joinable()) _thread.join();
}


bool Watchdog::fired() const
{
	std::lock_guard<std::mutex> lock(_mutex);
	return _fired;
}


} // namespace Poco::AI::MCP::HTTP
