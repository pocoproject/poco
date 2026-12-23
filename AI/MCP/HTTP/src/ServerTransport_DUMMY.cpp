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
	[[nodiscard]] int userTimeout(const Poco::Net::StreamSocket&)
	{
		return 0;
	}


	void setUserTimeout(Poco::Net::StreamSocket&, int)
	{
		// TCP decides when it gives up a connection.
	}
}


} // namespace Poco::AI::MCP::HTTP
