//
// SendAll.h
//
// Definition of the sendAll() test helper.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef SendAll_INCLUDED
#define SendAll_INCLUDED


#include "Poco/Net/StreamSocket.h"
#include "Poco/Exception.h"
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


#endif // SendAll_INCLUDED
