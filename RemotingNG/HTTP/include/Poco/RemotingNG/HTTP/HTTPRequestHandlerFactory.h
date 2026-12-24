//
// HTTPRequestHandlerFactory.h
//
// Library: RemotingNG/HTTP
// Package: HTTP
// Module:  HTTPRequestHandlerFactory
//
// Definition of the HTTPRequestHandlerFactory class.
//
// Copyright (c) 2010-2017, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef RemotingNG_HTTP_HTTPRequestHandlerFactory_INCLUDED
#define RemotingNG_HTTP_HTTPRequestHandlerFactory_INCLUDED


#include "Poco/RemotingNG/HTTP/HTTP.h"
#include "Poco/Net/HTTPRequestHandlerFactory.h"
#include "Poco/Net/HTTPRequestHandler.h"


namespace Poco::RemotingNG::HTTP {


class Listener;


class RemotingNGHTTP_API HTTPRequestHandlerFactory: public Poco::Net::HTTPRequestHandlerFactory
	/// A factory for HTTPRequestHandler objects.
{
public:
	explicit HTTPRequestHandlerFactory(Listener& listener);
		/// Creates the HTTPRequestHandlerFactory.

	~HTTPRequestHandlerFactory() override;
		/// Destroys the HTTPRequestHandlerFactory.

	// Poco::Net::HTTPRequestHandlerFactory
	[[nodiscard]] Poco::Net::HTTPRequestHandler* createRequestHandler(const Poco::Net::HTTPServerRequest& request) override;

private:
	Listener& _listener;
};


} // namespace Poco::RemotingNG::HTTP


#endif // RemotingNG_HTTP_HTTPRequestHandlerFactory_INCLUDED
