//
// ServerTransport_MACOS.cpp
//
// Library: AI/MCP/HTTP
// Package: HTTP
// Module:  ServerTransport
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/StreamSocket.h"
#include <poll.h>


namespace Poco::AI::MCP::HTTP {


namespace
{
	[[nodiscard]] bool hasEnded(const Poco::Net::StreamSocket& connection, bool orHalfClosed)
		/// Returns true if this process has shut down the connection, or it
		/// has failed, or, if orHalfClosed is true, the client has shut down
		/// its side. Reads nothing, so that it does not matter what waits in
		/// the socket, or whether it is TLS.
	{
		// The system reports the end of a direction only to a poll for it. A
		// failure ends both.
		pollfd polled{.fd = connection.impl()->sockfd(), .events = static_cast<short>(orHalfClosed ? POLLIN | POLLOUT : POLLOUT), .revents = 0};
		return ::poll(&polled, 1, 0) > 0 && (polled.revents & (POLLHUP | POLLERR | POLLNVAL)) != 0;
	}


	[[nodiscard]] std::optional<int> replaceUserTimeout(Poco::Net::StreamSocket& connection, int milliseconds)
		/// Sets how many milliseconds sent data may stay unacknowledged
		/// before the system closes the connection. Returns the former value
		/// of the option, for restoreUserTimeout(), or an empty optional if
		/// the host has set one, which stays.
		/// The system takes seconds: a part of one counts as a whole.
	{
		int former = 0;
		connection.getOption(IPPROTO_TCP, TCP_RXT_CONNDROPTIME, former);
		if (former != 0) return std::nullopt;
		connection.setOption(IPPROTO_TCP, TCP_RXT_CONNDROPTIME, milliseconds/1000 + (milliseconds%1000 != 0 ? 1 : 0));
		return former;
	}


	void restoreUserTimeout(Poco::Net::StreamSocket& connection, int former)
	{
		connection.setOption(IPPROTO_TCP, TCP_RXT_CONNDROPTIME, former);
	}
}


} // namespace Poco::AI::MCP::HTTP
