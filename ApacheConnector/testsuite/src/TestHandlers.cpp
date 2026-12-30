//
// TestHandlers.cpp
//
// Request handlers for the ApacheConnector tests, loaded by mod_poco.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/HTTPCookie.h"
#include "Poco/Net/HTTPRequestHandler.h"
#include "Poco/Net/HTTPRequestHandlerFactory.h"
#include "Poco/Net/HTTPServerRequest.h"
#include "Poco/Net/HTTPServerResponse.h"
#include "Poco/ClassLibrary.h"
#include "Poco/Environment.h"
#include "Poco/Exception.h"
#include "Poco/Logger.h"
#include "Poco/Message.h"
#include "Poco/Path.h"
#include "Poco/StreamCopier.h"
#include <cstddef>
#include <ostream>
#include <string>


using Poco::Environment;
using Poco::Logger;
using Poco::Message;
using Poco::Path;
using Poco::StreamCopier;
using Poco::Net::HTTPCookie;
using Poco::Net::HTTPRequestHandler;
using Poco::Net::HTTPRequestHandlerFactory;
using Poco::Net::HTTPServerRequest;
using Poco::Net::HTTPServerResponse;


class TestHandler: public HTTPRequestHandler
	/// Selects its action by the path of the request. The request
	/// header X-Content-Type gives the content type of the response.
	/// With the request header X-Exception, the handler throws an
	/// exception with this text after a response that is not a file.
{
public:
	void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override;

private:
	static void sendFile(HTTPServerRequest& request, HTTPServerResponse& response);
	static void sendText(HTTPServerResponse& response);
	static void sendStream(HTTPServerResponse& response);
	static void sendHeaders(HTTPServerResponse& response);
	static void sendEcho(HTTPServerRequest& request, HTTPServerResponse& response);
	static void logMessages(const std::string& message);
};


class TestHandlerFactory: public HTTPRequestHandlerFactory
{
public:
	HTTPRequestHandler* createRequestHandler(const HTTPServerRequest& request) override;
};


class URIHandler: public HTTPRequestHandler
	/// Sends the URI of the request.
{
public:
	void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override;
};


class URIHandlerFactory: public HTTPRequestHandlerFactory
{
public:
	HTTPRequestHandler* createRequestHandler(const HTTPServerRequest& request) override;
};


void TestHandler::handleRequest(HTTPServerRequest& request, HTTPServerResponse& response)
{
	const std::string& uri = request.getURI();
	if (uri == "/test/sendFile" || uri == "/test/filtered")
	{
		sendFile(request, response);
		return;
	}

	response.setContentType(request.get("X-Content-Type", "text/plain"));
	if (uri == "/test/sendBuffer")
	{
		sendText(response);
	}
	else if (uri == "/test/send")
	{
		sendStream(response);
	}
	else if (uri == "/test/chunked")
	{
		response.setChunkedTransferEncoding(true);
		sendText(response);
	}
	else if (uri == "/test/close")
	{
		response.setKeepAlive(false);
		sendText(response);
	}
	else if (uri == "/test/length")
	{
		response.setContentLength(20000);
		response.send() << std::string(30000, 'f');
	}
	else if (uri == "/test/bufferLength")
	{
		// Apache corrects the length of a small body.
		const std::string body(30000, 'f');
		response.setContentLength(20000);
		response.add("Content-Length", "10000");
		response.sendBuffer(body.data(), body.size());
	}
	else if (uri == "/test/headers")
	{
		sendHeaders(response);
	}
	else if (uri == "/test/echo")
	{
		sendEcho(request, response);
	}
	else if (uri.starts_with("/test/cached/"))
	{
		response.set("Cache-Control", "max-age=60");
		response.send() << request.get("X-Message") << std::string(std::stoul(request.get("X-Length")), 'x');
	}
	else if (uri == "/test/redirect")
	{
		response.set("X-Message", "first value");
		response.addCookie(HTTPCookie("color", "blue"));
		response.redirect("http://localhost/elsewhere");
	}
	else if (uri == "/test/authentication")
	{
		response.requireAuthentication("test \"realm\"");
		sendText(response);
	}
	else if (uri == "/test/missingFile")
	{
		try
		{
			response.sendFile("missing.txt", "text/plain");
		}
		catch (Poco::FileNotFoundException&)
		{
			response.setStatus(HTTPServerResponse::HTTP_NOT_FOUND);
			sendText(response);
		}
	}
	else if (uri == "/test/exception")
	{
		throw Poco::ApplicationException("the handler has failed");
	}
	else if (uri == "/test/log")
	{
		logMessages(request.get("X-Message"));
		sendText(response);
	}
	else
	{
		throw Poco::NotFoundException("no action for the path", uri);
	}

	if (request.has("X-Exception")) throw Poco::ApplicationException(request.get("X-Exception"));
}


void TestHandler::sendFile(HTTPServerRequest& request, HTTPServerResponse& response)
{
	// Every local user can send requests to the test server.
	const std::string name = Path(request.get("X-File")).getFileName();
	// The content type is not set in the response as well, because
	// Apache ignores one that is equal to the current one.
	response.sendFile(Environment::get("POCO_TEST_DIRECTORY") + '/' + name, std::string(request.get("X-Content-Type")));
}


void TestHandler::sendText(HTTPServerResponse& response)
{
	const std::string text("Hello, world!");
	response.sendBuffer(text.data(), text.size());
}


void TestHandler::sendStream(HTTPServerResponse& response)
{
	static constexpr std::size_t BODY_LENGTH = 65536;

	const std::size_t length = response.getContentType().size();
	std::ostream& ostr = response.send();
	const std::string text(length, 'x');
	ostr << std::string(BODY_LENGTH - length, 'x') << text;
}


void TestHandler::sendHeaders(HTTPServerResponse& response)
{
	response.setStatus(HTTPServerResponse::HTTP_CREATED);
	response.set("X-Message", "first value");
	response.addCookie(HTTPCookie("color", "blue"));
	response.addCookie(HTTPCookie("size", "large"));
	sendText(response);
}


void TestHandler::sendEcho(HTTPServerRequest& request, HTTPServerResponse& response)
{
	std::string body;
	StreamCopier::copyToString(request.stream(), body);
	response.send()
		<< request.getMethod() << '\n'
		<< request.getVersion() << '\n'
		<< response.getVersion() << '\n'
		<< request.get("X-Message") << '\n'
		<< body;
}


void TestHandler::logMessages(const std::string& message)
{
	Logger& logger = Logger::get("TestHandler");
	logger.setLevel(Message::PRIO_TRACE);
	logger.error(message);
	logger.debug("debug message", __FILE__, __LINE__);
	logger.trace("trace message");
}


HTTPRequestHandler* TestHandlerFactory::createRequestHandler(const HTTPServerRequest&)
{
	return new TestHandler;
}


void URIHandler::handleRequest(HTTPServerRequest& request, HTTPServerResponse& response)
{
	const std::string& uri = request.getURI();
	response.sendBuffer(uri.data(), uri.size());
}


HTTPRequestHandler* URIHandlerFactory::createRequestHandler(const HTTPServerRequest&)
{
	return new URIHandler;
}


POCO_BEGIN_MANIFEST(HTTPRequestHandlerFactory)
	POCO_EXPORT_CLASS(TestHandlerFactory)
	POCO_EXPORT_CLASS(URIHandlerFactory)
POCO_END_MANIFEST
