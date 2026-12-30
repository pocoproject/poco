//
// SocketWait.h
//
// Library: Net
// Package: Sockets
// Module:  SocketWait
//
// Definition of the endSocketWait() function.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Net_SocketWait_INCLUDED
#define Net_SocketWait_INCLUDED


#include "Poco/Net/StreamSocket.h"


namespace Poco::Net {


inline void endSocketWait(StreamSocket socket) noexcept
	/// Ends the waits of other threads on the socket and ignores errors.
{
	try
	{
		// On Windows, a shutdown of the socket does not end a poll() that waits on it,
		// and abortConnection() does not end one that begins later; a close ends both.
		// Elsewhere not abortConnection(), which sends no TLS close_notify.
#if defined(_WIN32)
		socket.close();
#else
		socket.shutdown();
#endif
	}
	catch (...)
	{
	}
}


} // namespace Poco::Net


#endif // Net_SocketWait_INCLUDED
