//
// httpget.cpp
//
// This sample demonstrates the HTTPClientSession and the HTTPCredentials classes.
//
// Copyright (c) 2005-2012, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/HTTPClientSession.h"
#include "Poco/Net/HTTPRequest.h"
#include "Poco/Net/HTTPResponse.h"
#include "Poco/Net/HTTPCredentials.h"
#include "Poco/Net/NetException.h"
#include "Poco/StreamCopier.h"
#include "Poco/NullStream.h"
#include "Poco/Path.h"
#include "Poco/URI.h"
#include "Poco/Environment.h"
#include "Poco/Exception.h"
#include <iostream>


using Poco::Net::HTTPClientSession;
using Poco::Net::HTTPRequest;
using Poco::Net::HTTPResponse;
using Poco::Net::HTTPMessage;
using Poco::StreamCopier;
using Poco::Path;
using Poco::URI;
using Poco::Exception;


constexpr const char* USERNAME_VARIABLE = "HTTPGET_USERNAME";
constexpr const char* PASSWORD_VARIABLE = "HTTPGET_PASSWORD";


bool doRequest(Poco::Net::HTTPClientSession& session, Poco::Net::HTTPRequest& request, Poco::Net::HTTPResponse& response)
{
	session.sendRequest(request);
	std::istream& rs = session.receiveResponse(response);
	std::cout << response.getStatus() << " " << response.getReason() << std::endl;
	if (response.getStatus() != Poco::Net::HTTPResponse::HTTP_UNAUTHORIZED)
	{
		StreamCopier::copyStream(rs, std::cout);
		// A response that does not announce its length ends with the connection.
		const bool hasLength = response.hasContentLength() || response.getChunkedTransferEncoding();
		if (rs.bad() || (hasLength && !session.responseComplete()))
			throw Poco::Net::NetException("The response may be incomplete");
		return true;
	}
	else
	{
		Poco::NullOutputStream null;
		StreamCopier::copyStream(rs, null);
		return false;
	}
}


int main(int argc, char** argv)
{
	if (argc != 2)
	{
		Path p(argv[0]);
		std::cout << "usage: " << p.getBaseName() << " <uri>" << std::endl;
		std::cout << "       fetches the resource identified by <uri> and print it to the standard output" << std::endl;
		std::cout << "       works with http URIs, see the download sample of NetSSL for https" << std::endl;
		std::cout << "       The environment variables " << USERNAME_VARIABLE << " and " << PASSWORD_VARIABLE << std::endl;
		std::cout << "       hold the credentials for a server that requires them." << std::endl;
		return 1;
	}

	try
	{
		URI uri(argv[1]);
		if (uri.getScheme() != "http")
		{
			std::cerr << "Not an http URI, its scheme is \"" << uri.getScheme() << "\"" << std::endl;
			return 1;
		}
		if (!uri.getUserInfo().empty())
		{
			std::cerr << "The credentials must be in the environment variables, not in the URI" << std::endl;
			return 1;
		}
		std::string path(uri.getPathAndQuery());
		if (path.empty()) path = "/";

		Poco::Net::HTTPCredentials credentials(
			Poco::Environment::get(USERNAME_VARIABLE, ""),
			Poco::Environment::get(PASSWORD_VARIABLE, ""));

		HTTPClientSession session(uri.getHost(), uri.getPort());
		HTTPRequest request(HTTPRequest::HTTP_GET, path, HTTPMessage::HTTP_1_1);
		HTTPResponse response;
		if (!doRequest(session, request, response))
		{
			if (credentials.empty())
			{
				std::cerr << "The server requires credentials, set the environment variables "
						  << USERNAME_VARIABLE << " and " << PASSWORD_VARIABLE << std::endl;
				return 1;
			}
			credentials.authenticate(request, response);
			if (!doRequest(session, request, response))
			{
				std::cerr << "Invalid username or password, or unsupported authentication scheme" << std::endl;
				return 1;
			}
		}
		if (response.getStatus() != HTTPResponse::HTTP_OK)
		{
			std::cerr << "The server did not return the resource" << std::endl;
			return 1;
		}
	}
	catch (Exception& exc)
	{
		std::cerr << exc.displayText() << std::endl;
		return 1;
	}
	return 0;
}
