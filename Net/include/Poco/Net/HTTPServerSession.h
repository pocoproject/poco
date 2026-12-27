//
// HTTPServerSession.h
//
// Library: Net
// Package: HTTPServer
// Module:  HTTPServerSession
//
// Definition of the HTTPServerSession class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Net_HTTPServerSession_INCLUDED
#define Net_HTTPServerSession_INCLUDED


#include "Poco/Net/Net.h"
#include "Poco/Net/HTTPSession.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/HTTPServerSession.h"
#include "Poco/Net/HTTPServerParams.h"
#include "Poco/Timespan.h"


namespace Poco::Net {


class Net_API HTTPServerSession: public HTTPSession
	/// This class handles the server side of a
	/// HTTP session. It is used internally by
	/// HTTPServer.
{
public:
	HTTPServerSession(const StreamSocket& socket, HTTPServerParams::Ptr pParams);
		/// Creates the HTTPServerSession.

	~HTTPServerSession() override;
		/// Destroys the HTTPServerSession.

	[[nodiscard]] bool hasMoreRequests();
		/// Returns true if there are requests available.

	[[nodiscard]] bool canKeepAlive() const;
		/// Returns true if the session can be kept alive.

	[[nodiscard]] SocketAddress clientAddress() override;
		/// Returns the client's address.

	[[nodiscard]] SocketAddress serverAddress() override;
		/// Returns the server's address.

private:
	bool           _firstRequest = true;
	Poco::Timespan _keepAliveTimeout;
	int            _maxKeepAliveRequests;
};


//
// inlines
//
inline bool HTTPServerSession::canKeepAlive() const
{
	return _maxKeepAliveRequests != 0;
}


} // namespace Poco::Net


#endif // Net_HTTPServerSession_INCLUDED
