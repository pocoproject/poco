//
// HTTPTimeServer.cpp
//
// This sample demonstrates the HTTPServer and related classes.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/HTTPServer.h"
#include "Poco/Net/HTTPRequestHandler.h"
#include "Poco/Net/HTTPRequestHandlerFactory.h"
#include "Poco/Net/HTTPServerParams.h"
#include "Poco/Net/HTTPServerRequest.h"
#include "Poco/Net/HTTPServerResponse.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Timestamp.h"
#include "Poco/DateTimeFormatter.h"
#include "Poco/DateTimeFormat.h"
#include "Poco/ThreadPool.h"
#include "Poco/Util/ServerApplication.h"
#include "Poco/Util/Option.h"
#include "Poco/Util/OptionSet.h"
#include "Poco/Util/HelpFormatter.h"
#include <iostream>


using Poco::Net::ServerSocket;
using Poco::Net::SocketAddress;
using Poco::Net::HTTPRequestHandler;
using Poco::Net::HTTPRequestHandlerFactory;
using Poco::Net::HTTPServer;
using Poco::Net::HTTPServerRequest;
using Poco::Net::HTTPServerResponse;
using Poco::Net::HTTPServerParams;
using Poco::Timestamp;
using Poco::DateTimeFormatter;
using Poco::DateTimeFormat;
using Poco::ThreadPool;
using Poco::Util::ServerApplication;
using Poco::Util::Application;
using Poco::Util::Option;
using Poco::Util::OptionSet;
using Poco::Util::HelpFormatter;


class TimeRequestHandler: public HTTPRequestHandler
	/// Return a HTML document with the current date and time.
{
public:
	explicit TimeRequestHandler(const std::string& format);
	void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override;

private:
	std::string _format;
};


TimeRequestHandler::TimeRequestHandler(const std::string& format):
	_format(format)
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

	std::ostream& ostr = response.send();
	ostr << "<html><head><title>HTTPTimeServer powered by POCO C++ Libraries</title>";
	ostr << "<meta http-equiv=\"refresh\" content=\"1\"></head>";
	ostr << "<body><p style=\"text-align: center; font-size: 48px;\">";
	ostr << dt;
	ostr << "</p></body></html>";
}


class TimeRequestHandlerFactory: public HTTPRequestHandlerFactory
{
public:
	explicit TimeRequestHandlerFactory(const std::string& format);
	HTTPRequestHandler* createRequestHandler(const HTTPServerRequest& request) override;

private:
	std::string _format;
};


TimeRequestHandlerFactory::TimeRequestHandlerFactory(const std::string& format):
	_format(format)
{
}


HTTPRequestHandler* TimeRequestHandlerFactory::createRequestHandler(const HTTPServerRequest& request)
{
	if (request.getURI() == "/")
		return new TimeRequestHandler(_format);
	else
		return nullptr;
}


class HTTPTimeServer: public Poco::Util::ServerApplication
	/// The main application class.
	///
	/// This class handles command-line arguments and
	/// configuration files.
	/// Start the HTTPTimeServer executable with the help
	/// option (/help on Windows, --help on Unix) for
	/// the available command line options.
	///
	/// The build copies HTTPTimeServer.properties next to the program,
	/// which reads it at the start. In the configuration file, you
	/// can specify the port on which the server is listening (default
	/// 9980) and the format of the date/time string sent back to the client.
	///
	/// Only programs on the same computer can connect, unless HTTPTimeServer.address
	/// names another address; 0.0.0.0 stands for all network interfaces.
	///
	/// To test the TimeServer you can use any web browser (http://localhost:9980/).
{
public:
	HTTPTimeServer() = default;
	~HTTPTimeServer() override = default;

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


void HTTPTimeServer::initialize(Application& self)
{
	loadConfiguration(); // load default configuration files, if present
	ServerApplication::initialize(self);
}


void HTTPTimeServer::defineOptions(OptionSet& options)
{
	ServerApplication::defineOptions(options);

	options.addOption(
		Option("help", "h", "display help information on command line arguments")
			.required(false)
			.repeatable(false));
}


void HTTPTimeServer::handleOption(const std::string& name, const std::string& value)
{
	ServerApplication::handleOption(name, value);

	if (name == "help")
		_helpRequested = true;
}


void HTTPTimeServer::displayHelp()
{
	HelpFormatter helpFormatter(options());
	helpFormatter.setCommand(commandName());
	helpFormatter.setUsage("OPTIONS");
	helpFormatter.setHeader("A web server that serves the current date and time.");
	helpFormatter.format(std::cout);
}


int HTTPTimeServer::main(const std::vector<std::string>& args)
{
	if (_helpRequested)
	{
		displayHelp();
	}
	else
	{
		// get parameters from configuration file
		const std::string address = config().getString("HTTPTimeServer.address", DEFAULT_ADDRESS);
		const Poco::UInt16 port = config().getUInt16("HTTPTimeServer.port", DEFAULT_PORT);
		std::string format(config().getString("HTTPTimeServer.format", DateTimeFormat::SORTABLE_FORMAT));
		int maxQueued  = config().getInt("HTTPTimeServer.maxQueued", 100);
		int maxThreads = config().getInt("HTTPTimeServer.maxThreads", 16);
		ThreadPool::defaultPool().addCapacity(maxThreads);

		HTTPServerParams::Ptr pParams = new HTTPServerParams;
		pParams->setMaxQueued(maxQueued);
		pParams->setMaxThreads(maxThreads);

		// set-up a server socket
		ServerSocket svs(SocketAddress(address, port));
		// set-up a HTTPServer instance
		HTTPServer srv(new TimeRequestHandlerFactory(format), svs, pParams);
		// start the HTTPServer
		srv.start();
		// wait for CTRL-C or kill
		waitForTerminationRequest();
		// Stop the HTTPServer
		srv.stop();
	}
	return Application::EXIT_OK;
}


POCO_SERVER_MAIN(HTTPTimeServer)
