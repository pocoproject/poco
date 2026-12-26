//
// RESTRequestHandler.h
//
// Library: RemotingNG/REST
// Package: REST
// Module:  RESTRequestHandler
//
// Definition of the RESTRequestHandler class.
//
// Copyright (c) 2006-2016, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef RemotingNG_REST_RESTRequestHandler_INCLUDED
#define RemotingNG_REST_RESTRequestHandler_INCLUDED


#include "Poco/RemotingNG/REST/REST.h"
#include "Poco/RemotingNG/REST/Listener.h"
#include "Poco/Net/HTTPRequestHandler.h"
#include "Poco/Logger.h"


namespace Poco::RemotingNG::REST {


class RemotingNGREST_API RESTRequestHandler: public Poco::Net::HTTPRequestHandler
	/// The HTTPRequestHandler implementation for RemotingNG REST.
{
public:
	explicit RESTRequestHandler(Listener& listener);
		/// Creates a RESTRequestHandler, using the given Listener.

	~RESTRequestHandler() override;
		/// Destroys the RESTRequestHandler.

	RESTRequestHandler() = delete;

	// Poco::Net::HTTPRequestHandler
	void handleRequest(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response) override;

protected:
	[[nodiscard]] bool handleCORS(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response);
	
private:
	Listener& _listener;
	Poco::Logger& _logger;
};


} // namespace Poco::RemotingNG::REST


#endif // RemotingNG_REST_RESTRequestHandler_INCLUDED
