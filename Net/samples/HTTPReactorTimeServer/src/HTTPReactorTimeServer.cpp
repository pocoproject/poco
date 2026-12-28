//
// HTTPReactorTimeServer.cpp
//
// This sample demonstrates the HTTPReactorServer and related classes.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/HTTPReactorServer.h"
#include "Poco/Net/HTTPRequestHandler.h"
#include "Poco/Net/HTTPRequestHandlerFactory.h"
#include "Poco/Net/HTTPServerParams.h"
#include "Poco/Net/HTTPServerRequest.h"
#include "Poco/Net/HTTPServerResponse.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Thread.h"
#include "Poco/Timestamp.h"
#include "Poco/DateTimeFormatter.h"
#include "Poco/DateTimeFormat.h"
#include "Poco/StreamCopier.h"
#include "Poco/Util/ServerApplication.h"
#include "Poco/Util/Option.h"
#include "Poco/Util/OptionSet.h"
#include "Poco/Util/HelpFormatter.h"
#include <iostream>
#include <sstream>


using Poco::Net::HTTPRequestHandler;
using Poco::Net::HTTPRequestHandlerFactory;
using Poco::Net::HTTPReactorServer;
using Poco::Net::HTTPServerRequest;
using Poco::Net::HTTPServerResponse;
using Poco::Net::SocketAddress;
using Poco::Net::HTTPServerParams;
using Poco::Timestamp;
using Poco::DateTimeFormatter;
using Poco::DateTimeFormat;
using Poco::Util::ServerApplication;
using Poco::Util::Application;
using Poco::Util::Option;
using Poco::Util::OptionSet;
using Poco::Util::HelpFormatter;


class TimeRequestHandler: public HTTPRequestHandler
	/// Return a HTML document with the current date and time.
{
public:
	TimeRequestHandler(const std::string& format, long delay);
	void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override;

private:
	std::string _format;
	long _delay;
};


TimeRequestHandler::TimeRequestHandler(const std::string& format, long delay):
	_format(format),
	_delay(delay)
{
}


void TimeRequestHandler::handleRequest(HTTPServerRequest& request, HTTPServerResponse& response)
{
	Application& app = Application::instance();
	app.logger().information("Request from " + request.clientAddress().toString());

	Timestamp now;
	std::string dt(DateTimeFormatter::format(now, _format));

	response.setChunkedTransferEncoding(true);
	response.setContentType("text/html");

	Poco::Thread::sleep(_delay);

	std::ostream& ostr = response.send();
	ostr << "<html><head><title>HTTPReactorTimeServer powered by POCO C++ Libraries</title>";
	ostr << "<meta http-equiv=\"refresh\" content=\"1\"></head>";
	ostr << "<body><p style=\"text-align: center; font-size: 48px;\">";
	ostr << dt;
	ostr << "</p></body></html>";
}


class BodyEchoRequestHandler: public HTTPRequestHandler
	/// Echo the request body back to the client.
{
public:
	BodyEchoRequestHandler() = default;
	void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override;
};


void BodyEchoRequestHandler::handleRequest(HTTPServerRequest& request, HTTPServerResponse& response)
{
	Application& app = Application::instance();
	app.logger().information("Request from " + request.clientAddress().toString());

	app.logger().information("Method: " + request.getMethod() + ", URI: " + request.getURI());

	std::string contentType = request.get("Content-Type", "text/plain");
	app.logger().information("Content-Type: " + contentType);

	std::ostringstream ostrBody;
	Poco::StreamCopier::copyStream(request.stream(), ostrBody);
	std::string body = ostrBody.str();
	app.logger().information("Request body length: " + std::to_string(body.length()));

	response.setChunkedTransferEncoding(true);
	response.setContentType(contentType);

	std::ostream& ostr = response.send();
	ostr << body;
}


class TimeRequestHandlerFactory: public HTTPRequestHandlerFactory
{
public:
	TimeRequestHandlerFactory(const std::string& format, long delay);
	HTTPRequestHandler* createRequestHandler(const HTTPServerRequest& request) override;

private:
	std::string _format;
	long _delay;
};


TimeRequestHandlerFactory::TimeRequestHandlerFactory(const std::string& format, long delay):
	_format(format),
	_delay(delay)
{
}


HTTPRequestHandler* TimeRequestHandlerFactory::createRequestHandler(const HTTPServerRequest& request)
{
	if (request.getURI() == "/")
		return new TimeRequestHandler(_format, _delay);
	else if (request.getURI() == "/echo" || request.getURI() == "/body")
		return new BodyEchoRequestHandler();
	else
		return nullptr;
}


class HTTPReactorTimeServer: public Poco::Util::ServerApplication
	/// The main application class.
	///
	/// This class handles command-line arguments and
	/// configuration files.
	/// Start the HTTPReactorTimeServer executable with the help
	/// option (/help on Windows, --help on Unix) for
	/// the available command line options.
	///
	/// The build copies HTTPReactorTimeServer.properties next to the program,
	/// which reads it at the start. In the configuration file, you
	/// can specify the port on which the server is listening (default
	/// 9980) and the format of the date/time string sent back to the client.
	///
	/// Only programs on the same computer can connect, unless HTTPReactorTimeServer.address
	/// names another address; 0.0.0.0 stands for all network interfaces.
	///
	/// To test the TimeServer you can use any web browser (http://localhost:9980/).
{
public:
	HTTPReactorTimeServer() = default;
	~HTTPReactorTimeServer() override = default;

protected:
	void initialize(Application& self) override;
	void defineOptions(OptionSet& options) override;
	void handleOption(const std::string& name, const std::string& value) override;
	void displayHelp();
	int main(const std::vector<std::string>& args) override;

private:
	static constexpr const char* DEFAULT_ADDRESS = "127.0.0.1";
	static constexpr Poco::UInt16 DEFAULT_PORT = 9980;

	bool _helpRequested = false;
};


void HTTPReactorTimeServer::initialize(Application& self)
{
	loadConfiguration(); // load default configuration files, if present
	ServerApplication::initialize(self);
}


void HTTPReactorTimeServer::defineOptions(OptionSet& options)
{
	ServerApplication::defineOptions(options);

	options.addOption(
		Option("help", "h", "display help information on command line arguments")
			.required(false)
			.repeatable(false));
}


void HTTPReactorTimeServer::handleOption(const std::string& name, const std::string& value)
{
	ServerApplication::handleOption(name, value);

	if (name == "help")
		_helpRequested = true;
}


void HTTPReactorTimeServer::displayHelp()
{
	HelpFormatter helpFormatter(options());
	helpFormatter.setCommand(commandName());
	helpFormatter.setUsage("OPTIONS");
	helpFormatter.setHeader("A web server that serves the current date and time.");
	helpFormatter.format(std::cout);
}


int HTTPReactorTimeServer::main(const std::vector<std::string>& args)
{
	if (_helpRequested)
	{
		displayHelp();
	}
	else
	{
		// get parameters from configuration file
		const std::string address = config().getString("HTTPReactorTimeServer.address", DEFAULT_ADDRESS);
		const Poco::UInt16 port = config().getUInt16("HTTPReactorTimeServer.port", DEFAULT_PORT);
		std::string format(config().getString("HTTPReactorTimeServer.format", DateTimeFormat::SORTABLE_FORMAT));
		int delay  = config().getInt("HTTPReactorTimeServer.delay", 0);
		int maxThreads = config().getInt("HTTPReactorTimeServer.maxThreads", 4);
		int handlerThreads = config().getInt("HTTPReactorTimeServer.handlerThreads", 0);

		HTTPServerParams::Ptr pParams = new HTTPServerParams;
		pParams->setMaxThreads(maxThreads); // the number of reactor threads
		pParams->setReactorMode(true);
		pParams->setAcceptorNum(1);
		pParams->setUseSelfReactor(false);
		pParams->setHandlerThreads(handlerThreads);

		// set-up a HTTPReactorServer instance
		HTTPReactorServer server(SocketAddress(address, port), pParams, new TimeRequestHandlerFactory(format, delay));
		// start the HTTPReactorServer
		server.start();

		// wait for CTRL-C or kill
		waitForTerminationRequest();
		// Stop the HTTPReactorServer
		server.stop();
	}
	return Application::EXIT_OK;
}


POCO_SERVER_MAIN(HTTPReactorTimeServer)
