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


namespace Poco::AI::MCP::HTTP {


namespace
{
	[[nodiscard]] int userTimeout(const Poco::Net::StreamSocket& socket)
		/// Returns how many milliseconds sent data may stay unacknowledged
		/// before the system closes the connection; zero for its default.
	{
		int milliseconds = 0;
		socket.getOption(IPPROTO_TCP, TCP_USER_TIMEOUT, milliseconds);
		return milliseconds;
	}


	void setUserTimeout(Poco::Net::StreamSocket& socket, int milliseconds)
		/// Sets how many milliseconds sent data may stay unacknowledged
		/// before the system closes the connection; zero for its default.
	{
		socket.setOption(IPPROTO_TCP, TCP_USER_TIMEOUT, milliseconds);
	}
}


} // namespace Poco::AI::MCP::HTTP
