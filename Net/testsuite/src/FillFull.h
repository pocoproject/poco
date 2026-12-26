//
// FillFull.h
//
// Definition of the fillFull() test helper.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef FillFull_INCLUDED
#define FillFull_INCLUDED


#include "Poco/Net/Socket.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Timespan.h"
#include <cstddef>
#include <string>


[[nodiscard]] inline std::size_t fillFull(Poco::Net::StreamSocket& socket, std::size_t maxWritten)
	/// Writes to a non-blocking socket, whose peer does not read, in rounds
	/// until IDLE_ROUNDS rounds in a row take nothing, or more than
	/// maxWritten bytes are written. The next round starts when the socket
	/// is writable, at the latest after 200 ms. Returns the number of bytes
	/// written.
{
	// Under load, a socket that takes nothing in one round can take more in the next.
	static constexpr int IDLE_ROUNDS = 3;
#if defined(POCO_OS_FAMILY_WINDOWS)
	// Winsock takes a whole block while anything is free: after a large one, the
	// little that moves on later does not make room for the next.
	static constexpr int SEND_SIZES[] = {64*1024, 1024, 1};
#else
	// macOS refuses a send of 1 KB while less is free, so single bytes follow.
	static constexpr int SEND_SIZES[] = {1024, 1};
#endif
	const std::string chunk(SEND_SIZES[0], 'f');
	std::size_t written = 0;
	int idleRounds = 0;
	while (idleRounds < IDLE_ROUNDS && written <= maxWritten)
	{
		std::size_t round = 0;
		for (const int size: SEND_SIZES)
		{
			while (written <= maxWritten)
			{
				const int n = socket.sendBytes(chunk.data(), size);
				if (n <= 0) break;
				written += static_cast<std::size_t>(n);
				round += static_cast<std::size_t>(n);
			}
		}
		idleRounds = (round == 0) ? idleRounds + 1 : 0;
		// What was written moves on to the peer meanwhile.
		socket.poll(Poco::Timespan(200*1000), Poco::Net::Socket::SELECT_WRITE);
	}
	return written;
}


#endif // FillFull_INCLUDED
