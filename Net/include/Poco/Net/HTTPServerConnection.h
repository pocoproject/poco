//
// HTTPServerConnection.h
//
// Library: Net
// Package: HTTPServer
// Module:  HTTPServerConnection
//
// Definition of the HTTPServerConnection class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Net_HTTPServerConnection_INCLUDED
#define Net_HTTPServerConnection_INCLUDED


#include "Poco/Net/Net.h"
#include "Poco/Net/TCPServerConnection.h"
#include "Poco/Net/HTTPResponse.h"
#include "Poco/Net/HTTPRequestHandlerFactory.h"
#include "Poco/Net/HTTPServerParams.h"
#include "Poco/Mutex.h"
#include <atomic>
#include <optional>


namespace Poco::Net {


class HTTPServer;
class HTTPServerRequestImpl;
class HTTPServerSession;


class Net_API HTTPServerConnection: public TCPServerConnection
	/// This subclass of TCPServerConnection handles HTTP
	/// connections.
{
public:
	HTTPServerConnection(const StreamSocket& socket, HTTPServerParams::Ptr pParams, HTTPRequestHandlerFactory::Ptr pFactory, const HTTPServer* pServer = nullptr);
		/// Creates the HTTPServerConnection.
		///
		/// Only HTTPServer::stopAll() of pServer stops the connection; without a
		/// server, every serverStopped event of the factory does.

	~HTTPServerConnection() override;
		/// Destroys the HTTPServerConnection.

	void run() override;
		/// Handles all HTTP requests coming in.

protected:
	void sendErrorResponse(HTTPServerSession& session, HTTPResponse::HTTPStatus status);
	void onServerStopped(const bool& abortCurrent);

private:
	void handleRequests(HTTPServerSession& session, std::optional<HTTPServerRequestImpl>& request);
		/// Handles the requests of the connection. If the last one could be read,
		/// request contains it when the function returns or throws. Its response
		/// does not exist any more.

	void discardInput(HTTPServerSession& session, std::optional<HTTPServerRequestImpl>& request) noexcept;
		/// Shuts down the sending side and reads the rest of the last request. Discards
		/// what the client sends beyond it, or after a request that could not be read,
		/// until the client closes. Takes at most 2 s in all. Does nothing if no input
		/// is outstanding, for a TLS connection, if the server stops and if a handler
		/// has taken the socket.

	void onFactoryServerStopped(const void* pSender, const bool& abortCurrent);

	HTTPServerParams::Ptr          _pParams;
	HTTPRequestHandlerFactory::Ptr _pFactory;
	const HTTPServer*              _pServer;
	std::atomic<bool> _stopped;
	Poco::FastMutex _mutex;
	bool _requestUnreadable {false}; /// the last request could not be read
};


} // namespace Poco::Net


#endif // Net_HTTPServerConnection_INCLUDED
