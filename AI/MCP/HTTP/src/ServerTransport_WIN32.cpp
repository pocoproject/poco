//
// ServerTransport_WIN32.cpp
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


namespace Poco::AI::MCP::HTTP {


namespace
{
	[[nodiscard]] bool hasEnded(const Poco::Net::StreamSocket& connection, bool orHalfClosed)
		/// Returns true if the connection has failed, or, if orHalfClosed is
		/// true, the client has shut down its side. Reads nothing, so that it
		/// does not matter what waits in the socket, or whether it is TLS. The
		/// system does not report a shutdown by this process, but the stop of
		/// a server closes the socket here.
	{
		const int ended = POLLERR | POLLNVAL | (orHalfClosed ? POLLHUP : 0);
		WSAPOLLFD polled{.fd = connection.impl()->sockfd(), .events = POLLRDNORM, .revents = 0};
		return ::WSAPoll(&polled, 1, 0) > 0 && (polled.revents & ended) != 0;
	}


	[[nodiscard]] bool hasUserTimeout(const Poco::Net::StreamSocket& connection)
		/// Returns true if the socket has a time after which the system closes
		/// the connection when sent data stays unacknowledged.
	{
		int seconds = 0;
		connection.getOption(IPPROTO_TCP, TCP_MAXRT, seconds);
		return seconds != 0;
	}


	void setUserTimeout(Poco::Net::StreamSocket& connection, int milliseconds)
		/// Sets how many milliseconds sent data may stay unacknowledged
		/// before the system closes the connection; zero for its default.
		/// The system takes seconds: a part of one counts as a whole.
	{
		connection.setOption(IPPROTO_TCP, TCP_MAXRT, milliseconds/1000 + (milliseconds%1000 != 0 ? 1 : 0));
	}
}


} // namespace Poco::AI::MCP::HTTP
