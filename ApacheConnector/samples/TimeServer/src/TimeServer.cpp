//
// TimeServer.cpp
//
// This sample demonstrates a request handler for the ApacheConnector.
//
// Copyright (c) 2006-2011, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/HTTPRequestHandler.h"
#include "Poco/Net/HTTPRequestHandlerFactory.h"
#include "Poco/Net/HTTPServerRequest.h"
#include "Poco/Net/HTTPServerResponse.h"
#include "Poco/Timestamp.h"
#include "Poco/DateTimeFormatter.h"
#include "Poco/DateTimeFormat.h"
#include "Poco/ClassLibrary.h"
#include <ostream>
#include <string>


using Poco::Net::HTTPRequestHandler;
using Poco::Net::HTTPRequestHandlerFactory;
using Poco::Net::HTTPServerRequest;
using Poco::Net::HTTPServerResponse;
using Poco::Timestamp;
using Poco::DateTimeFormatter;
using Poco::DateTimeFormat;


class TimeRequestHandler: public HTTPRequestHandler
	/// Return a HTML document with the current date and time.
	///
	/// Directives for the Apache configuration:
	///
	///     LoadModule poco_module <directory>/libmod_poco.so
	///     AddPocoRequestHandler TimeRequestHandlerFactory <directory>/libTimeServer-apache.so /time
	///
	/// In a debug build, the names of the libraries end in "d.so".
{
public:
	TimeRequestHandler() = default;
	void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override;
};


void TimeRequestHandler::handleRequest(HTTPServerRequest& request, HTTPServerResponse& response)
{
	Timestamp now;
	std::string dt(DateTimeFormatter::format(now, DateTimeFormat::SORTABLE_FORMAT));

	response.setChunkedTransferEncoding(true);
	response.setContentType("text/html");

	std::ostream& ostr = response.send();
	ostr << "<html><head><title>TimeServer powered by POCO ApacheConnector</title>";
	ostr << "<meta http-equiv=\"refresh\" content=\"1\"></head>";
	ostr << "<body><p style=\"text-align: center; font-size: 48px;\">";
	ostr << dt;
	ostr << "</p></body></html>";
}


class TimeRequestHandlerFactory: public HTTPRequestHandlerFactory
{
public:
	TimeRequestHandlerFactory() = default;
	HTTPRequestHandler* createRequestHandler(const HTTPServerRequest& request) override;
};


HTTPRequestHandler* TimeRequestHandlerFactory::createRequestHandler(const HTTPServerRequest& request)
{
	return new TimeRequestHandler;
}


POCO_BEGIN_MANIFEST(HTTPRequestHandlerFactory)
	POCO_EXPORT_CLASS(TimeRequestHandlerFactory)
POCO_END_MANIFEST
