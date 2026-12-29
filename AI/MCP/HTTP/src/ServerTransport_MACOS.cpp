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


namespace Poco::AI::MCP::HTTP {


namespace
{
	[[nodiscard]] bool hasUserTimeout(const Poco::Net::StreamSocket& connection)
		/// Returns true if the socket has a time after which the system closes
		/// the connection when sent data stays unacknowledged.
	{
		int seconds = 0;
		connection.getOption(IPPROTO_TCP, TCP_RXT_CONNDROPTIME, seconds);
		return seconds != 0;
	}


	void setUserTimeout(Poco::Net::StreamSocket& connection, int milliseconds)
		/// Sets how many milliseconds sent data may stay unacknowledged
		/// before the system closes the connection; zero for its default.
		/// The system takes seconds: a part of one counts as a whole.
	{
		connection.setOption(IPPROTO_TCP, TCP_RXT_CONNDROPTIME, milliseconds/1000 + (milliseconds%1000 != 0 ? 1 : 0));
	}
}


} // namespace Poco::AI::MCP::HTTP
