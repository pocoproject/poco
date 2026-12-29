//
// Watchdog.h
//
// Library: AI/MCP/HTTP
// Package: HTTP
// Module:  Watchdog
//
// The watchdog that holds an HTTP request of the AI libraries to its deadline.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AIMCPHTTP_Watchdog_INCLUDED
#define AIMCPHTTP_Watchdog_INCLUDED


#include "Poco/AI/MCP/HTTP/HTTP.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Clock.h"
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>


namespace Poco::AI::MCP::HTTP {


namespace Impl {
	// Internal to the AI libraries, which share this class: it is no part
	// of the public interface and may change.


class AIMCPHTTP_API Watchdog
	/// Shuts a connection down once the deadline passes, or a function says
	/// that the request is cancelled, also a connection that is
	/// opened later, until it is destroyed. The session bounds each read
	/// and write by itself only: a server that sends the head of its answer
	/// a byte at a time, or one 100 Continue after another, would hold a
	/// request past its deadline. It aborts the connection of the socket it
	/// shares with the session (SocketImpl::abortConnection()).
{
public:
	POCO_NODISCARD_CTOR Watchdog(const Poco::Net::StreamSocket& socket, const Poco::Clock& deadline, const std::function<bool ()>& cancelled = {});
		/// Starts to watch the connection of the socket. Its thread asks
		/// cancelled, if there is one, now and then; it must not throw.
		///
		/// Throws Poco::SystemException if its thread cannot be started.

	~Watchdog();
		/// Stops watching.

	[[nodiscard]] bool fired() const;
		/// Returns true if the deadline passed or the request was cancelled,
		/// and the connection was aborted.

	Watchdog() = delete;
	Watchdog(const Watchdog&) = delete;
	Watchdog(Watchdog&&) = delete;
	Watchdog& operator = (const Watchdog&) = delete;
	Watchdog& operator = (Watchdog&&) = delete;

private:
	Poco::Net::StreamSocket _socket;
	mutable std::mutex _mutex;
	std::condition_variable _ready;
	bool _stopped = false;
	bool _fired = false;
	std::thread _thread;
};


} // namespace Impl


} // namespace Poco::AI::MCP::HTTP


#endif // AIMCPHTTP_Watchdog_INCLUDED
