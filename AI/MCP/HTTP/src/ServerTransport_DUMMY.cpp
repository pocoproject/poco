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
	[[nodiscard]] bool hasEnded(const Poco::Net::StreamSocket& connection, bool orHalfClosed)
		/// Returns true if this process has shut down the connection, or it
		/// has failed, or, if orHalfClosed is true, the socket reads the end
		/// of what the client sends. A request that waits in the socket hides
		/// that end. Over TLS, where looking ahead may wait for a whole
		/// record, returns false.
	{
		if (connection.secure()) return false;
		const Poco::Timespan noWait;
		Poco::Net::StreamSocket socket(connection);
		if (socket.poll(noWait, Poco::Net::Socket::SELECT_ERROR)) return true;
		if (!orHalfClosed || !socket.poll(noWait, Poco::Net::Socket::SELECT_READ)) return false;
		char next = 0;
		return socket.receiveBytes(&next, 1, MSG_PEEK) <= 0;
	}


	[[nodiscard]] std::optional<int> replaceUserTimeout(Poco::Net::StreamSocket&, int)
	{
		// TCP decides when it gives up a connection.
		return std::nullopt;
	}


	void restoreUserTimeout(Poco::Net::StreamSocket&, int)
	{
	}
}


} // namespace Poco::AI::MCP::HTTP
