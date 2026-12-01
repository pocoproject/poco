//
// Watchdog.h
//
// Library: AI/MCP/HTTP
// Package: HTTP
// Module:  Watchdog
//
// The watchdog that holds a request of a client to its deadline, which the
// MCP client and the OAuth client share. Not installed.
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
#include "Poco/Timestamp.h"
#include <condition_variable>
#include <mutex>
#include <thread>


namespace Poco::AI::MCP::HTTP {


class Watchdog
	/// Shuts a connection down once the deadline passes, until it is
	/// destroyed. The session bounds each read and write by itself only:
	/// a server that sends the head of its answer a byte at a time, or one
	/// 100 Continue after another, would hold a request past its deadline.
	/// The watchdog holds the socket of the connection, as the session
	/// does, and shuts the connection down through it.
{
public:
	Watchdog(const Poco::Net::StreamSocket& socket, const Poco::Timestamp& deadline);
		/// Starts to watch the connection of the socket.
		///
		/// Throws Poco::SystemException if its thread cannot be started.

	~Watchdog();
		/// Stops watching.

	[[nodiscard]] bool fired() const;
		/// Returns true if the deadline passed, and the connection was shut
		/// down.

	Watchdog(const Watchdog&) = delete;
	Watchdog& operator = (const Watchdog&) = delete;

private:
	Poco::Net::StreamSocket _socket;
	mutable std::mutex _mutex;
	std::condition_variable _ready;
	bool _stopped = false;
	bool _fired = false;
	std::thread _thread;
};


} // namespace Poco::AI::MCP::HTTP


#endif // AIMCPHTTP_Watchdog_INCLUDED
