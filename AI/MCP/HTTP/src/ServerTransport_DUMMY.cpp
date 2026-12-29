//
// ServerTransport_DUMMY.cpp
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
	[[nodiscard]] bool hasEnded(const Poco::Net::StreamSocket& connection)
		/// Returns true if the socket reads the end of the connection, or
		/// fails. A request that waits in the socket hides that the client has
		/// closed the connection. Over TLS, where looking ahead may wait for a
		/// whole record, returns false.
	{
		if (connection.secure()) return false;
		const Poco::Timespan noWait;
		Poco::Net::StreamSocket socket(connection);
		if (!socket.poll(noWait, Poco::Net::Socket::SELECT_READ)) return false;
		char next = 0;
		if (socket.receiveBytes(&next, 1, MSG_PEEK) <= 0) return true;
		return socket.poll(noWait, Poco::Net::Socket::SELECT_ERROR);
	}


	[[nodiscard]] bool hasUserTimeout(const Poco::Net::StreamSocket&)
	{
		return false;
	}


	void setUserTimeout(Poco::Net::StreamSocket&, int)
	{
		// TCP decides when it gives up a connection.
	}
}


} // namespace Poco::AI::MCP::HTTP
