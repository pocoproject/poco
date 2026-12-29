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
	[[nodiscard]] bool hasUserTimeout(const Poco::Net::StreamSocket& connection)
		/// Returns true if the socket has a time after which the system closes
		/// the connection when sent data stays unacknowledged.
	{
		int milliseconds = 0;
		connection.getOption(IPPROTO_TCP, TCP_USER_TIMEOUT, milliseconds);
		return milliseconds != 0;
	}


	void setUserTimeout(Poco::Net::StreamSocket& connection, int milliseconds)
		/// Sets how many milliseconds sent data may stay unacknowledged
		/// before the system closes the connection; zero for its default.
	{
		connection.setOption(IPPROTO_TCP, TCP_USER_TIMEOUT, milliseconds);
	}
}


} // namespace Poco::AI::MCP::HTTP
