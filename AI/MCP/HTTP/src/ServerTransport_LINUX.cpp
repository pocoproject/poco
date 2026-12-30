//
// ServerTransport_LINUX.cpp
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
		// The poll reports a failure in any case.
		pollfd polled{.fd = connection.impl()->sockfd(), .events = static_cast<short>(orHalfClosed ? POLLRDHUP : 0), .revents = 0};
		if (::poll(&polled, 1, 0) > 0) return true;
		// The poll does not tell that only the sending side is shut down, as
		// the stop of a server does it over TLS.
		tcp_info info{};
		socklen_t length = sizeof(info);
		return ::getsockopt(connection.impl()->sockfd(), IPPROTO_TCP, TCP_INFO, &info, &length) == 0
			&& (info.tcpi_state == TCP_FIN_WAIT1 || info.tcpi_state == TCP_FIN_WAIT2);
	}


	[[nodiscard]] std::optional<int> replaceUserTimeout(Poco::Net::StreamSocket& connection, int milliseconds)
		/// Sets how many milliseconds sent data may stay unacknowledged
		/// before the system closes the connection. Returns the former value
		/// of the option, for restoreUserTimeout(), or an empty optional if
		/// the host has set one, which stays.
	{
		int former = 0;
		connection.getOption(IPPROTO_TCP, TCP_USER_TIMEOUT, former);
		if (former != 0) return std::nullopt;
		connection.setOption(IPPROTO_TCP, TCP_USER_TIMEOUT, milliseconds);
		return former;
	}


	void restoreUserTimeout(Poco::Net::StreamSocket& connection, int former)
	{
		connection.setOption(IPPROTO_TCP, TCP_USER_TIMEOUT, former);
	}
}


} // namespace Poco::AI::MCP::HTTP
