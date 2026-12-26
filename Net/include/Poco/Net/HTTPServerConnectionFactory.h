//
// HTTPServerConnectionFactory.h
//
// Library: Net
// Package: HTTPServer
// Module:  HTTPServerConnectionFactory
//
// Definition of the HTTPServerConnectionFactory class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Net_HTTPServerConnectionFactory_INCLUDED
#define Net_HTTPServerConnectionFactory_INCLUDED


#include "Poco/Net/Net.h"
#include "Poco/Net/TCPServerConnectionFactory.h"
#include "Poco/Net/HTTPRequestHandlerFactory.h"
#include "Poco/Net/HTTPServerParams.h"


namespace Poco::Net {


class HTTPServer;


class Net_API HTTPServerConnectionFactory: public TCPServerConnectionFactory
	/// This implementation of a TCPServerConnectionFactory
	/// is used by HTTPServer to create HTTPServerConnection objects.
{
public:
	HTTPServerConnectionFactory(HTTPServerParams::Ptr pParams, HTTPRequestHandlerFactory::Ptr pFactory, const HTTPServer* pServer = nullptr);
		/// Creates the HTTPServerConnectionFactory.
		///
		/// The connections belong to pServer (see HTTPServerConnection).

	~HTTPServerConnectionFactory() override;
		/// Destroys the HTTPServerConnectionFactory.

	[[nodiscard]] TCPServerConnection* createConnection(const StreamSocket& socket) override;
		/// Creates an instance of HTTPServerConnection
		/// using the given StreamSocket.

private:
	HTTPServerParams::Ptr          _pParams;
	HTTPRequestHandlerFactory::Ptr _pFactory;
	const HTTPServer*              _pServer;
};


} // namespace Poco::Net


#endif // Net_HTTPServerConnectionFactory_INCLUDED
