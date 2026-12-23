//
// SendAll.h
//
// Definition of the sendAll() and sendSlowly() test helpers.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef SendAll_INCLUDED
#define SendAll_INCLUDED


#include "Poco/Net/StreamSocket.h"
#include "Poco/Clock.h"
#include "Poco/Exception.h"
#include "Poco/Timespan.h"
#include <string>


inline void sendAll(Poco::Net::StreamSocket& socket, const std::string& data)
	/// Sends all of data. Throws an exception if the connection fails.
{
	std::size_t sent = 0;
	while (sent < data.size())
	{
		const int n = socket.sendBytes(data.data() + sent, static_cast<int>(data.size() - sent));
		if (n <= 0) throw Poco::IOException("connection closed while sending");
		sent += static_cast<std::size_t>(n);
	}
}


[[nodiscard]] inline bool sendSlowly(Poco::Net::StreamSocket& socket, const Poco::Timespan& pause, const Poco::Timespan& limit)
	/// Sends one byte at a time, with a pause after each, until the peer sends
	/// something or ends the connection. Returns false if it does neither before
	/// limit has passed.
{
	const Poco::Clock start;
	try
	{
		while (!start.isElapsed(limit.totalMicroseconds()))
		{
			sendAll(socket, "x");
			if (socket.poll(pause, Poco::Net::Socket::SELECT_READ)) return true;
		}
	}
	catch (const Poco::IOException&)
	{
		return true;
	}
	return false;
}


#endif // SendAll_INCLUDED
