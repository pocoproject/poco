//
// HTTPTimeServer.cpp
//
// This sample demonstrates how a web server can advertise itself
// on the network using DNS Service Discovery.
//
// Copyright (c) 2006-2024, Applied Informatics Software Engineering GmbH.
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
#include "Poco/Net/IPAddress.h"
#include "Poco/Util/ServerApplication.h"
#include "Poco/Util/Option.h"
#include "Poco/Util/OptionSet.h"
#include "Poco/Util/HelpFormatter.h"
#include "Poco/DNSSD/DNSSDResponder.h"
#if defined(DNSSD_SAMPLE_BONJOUR)
#include "Poco/DNSSD/Bonjour/Bonjour.h"
#else
#include "Poco/DNSSD/Avahi/Avahi.h"
#endif
#include "Poco/DateTimeFormatter.h"
#include "Poco/DateTimeFormat.h"
#include "Poco/Delegate.h"
#include "Poco/ThreadPool.h"
#include <atomic>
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
	/// The build copies DNSSDHTTPTimeServer.properties next to the program, which
	/// reads it at the start. In the configuration file, you can specify the port
	/// on which the server is listening (default 9980) and the format of the
	/// date/time string sent back to the client.
	///
	/// To test the TimeServer you can use any web browser (http://localhost:9980/).
{
public:
	HTTPTimeServer();
	~HTTPTimeServer() override;

protected:
	void initialize(Application& self) override;
	void defineOptions(OptionSet& options) override;
	void handleOption(const std::string& name, const std::string& value) override;
	void displayHelp();
	void onServiceRegistered(const void* sender, const Poco::DNSSD::DNSSDResponder::ServiceEventArgs& args);
	void onServiceRegistrationFailed(const void* sender, const Poco::DNSSD::DNSSDResponder::ErrorEventArgs& args);
	int main(const std::vector<std::string>& args) override;

private:
	static constexpr Poco::UInt16 DEFAULT_PORT = 9980;

	bool _helpRequested = false;
	std::atomic<bool> _registrationFailed = false;
};


HTTPTimeServer::HTTPTimeServer()
{
	Poco::DNSSD::initializeDNSSD();
}


HTTPTimeServer::~HTTPTimeServer()
{
	Poco::DNSSD::uninitializeDNSSD();
}


void HTTPTimeServer::initialize(Application& self)
{
	loadConfiguration(); // load default configuration files, if present
	ServerApplication::initialize(self);
}


void HTTPTimeServer::defineOptions(OptionSet& options)
{
	ServerApplication::defineOptions(options);

	options.addOption(
		Option("help", "h", "Display help information on command line arguments.")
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
	helpFormatter.setHeader(
		"A web server that serves the current date and time and announces itself via DNS Service Discovery.");
	helpFormatter.format(std::cout);
}


void HTTPTimeServer::onServiceRegistered(const void* sender, const Poco::DNSSD::DNSSDResponder::ServiceEventArgs& args)
{
	logger().information("Service registered: " + args.service.name());
}


void HTTPTimeServer::onServiceRegistrationFailed(const void* sender, const Poco::DNSSD::DNSSDResponder::ErrorEventArgs& args)
{
	logger().error("Service not registered: " + args.error.message());
	_registrationFailed = true;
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
		const Poco::UInt16 httpPort = config().getUInt16("http.port", DEFAULT_PORT);
		std::string format(config().getString("datetime.format", DateTimeFormat::SORTABLE_FORMAT));

		Poco::Net::HTTPServerParams::Ptr pHTTPParams = new Poco::Net::HTTPServerParams;
		pHTTPParams->setSoftwareVersion(config().getString("http.softwareVersion", ""));
		pHTTPParams->setMaxQueued(config().getInt("http.maxQueued", 4));
		pHTTPParams->setMaxThreads(config().getInt("http.maxThreads", 4));
		pHTTPParams->setTimeout(Poco::Timespan(config().getInt("http.timeout", 5), 0));
		pHTTPParams->setKeepAlive(config().getBool("http.keepAlive", false));
		pHTTPParams->setMaxKeepAliveRequests(config().getInt("http.maxKeepAliveRequests", 10));
		pHTTPParams->setKeepAliveTimeout(Poco::Timespan(config().getInt("http.keepAliveTimeout", 10), 0));

		ThreadPool::defaultPool().addCapacity(pHTTPParams->getMaxThreads());

		// set-up a server socket on all network interfaces, because other computers find the service with DNS-SD
		SocketAddress httpSA(Poco::Net::IPAddress(), httpPort);
		ServerSocket httpSocket(httpSA);
		// set-up a HTTPServer instance
		HTTPServer srv(new TimeRequestHandlerFactory(format), httpSocket, pHTTPParams);
		// start the HTTPServer
		srv.start();

		// register with DNSSDResponder
		Poco::DNSSD::DNSSDResponder dnssdResponder;
		dnssdResponder.serviceRegistered += Poco::delegate(this, &HTTPTimeServer::onServiceRegistered);
		dnssdResponder.serviceRegistrationFailed +=
			Poco::delegate(this, &HTTPTimeServer::onServiceRegistrationFailed);
		dnssdResponder.start();

		Poco::DNSSD::Service service("_http._tcp", httpPort);
		Poco::DNSSD::ServiceHandle serviceHandle = dnssdResponder.registerService(service);

		// wait for CTRL-C or kill
		waitForTerminationRequest();

		// shut down DNS-SD
		dnssdResponder.unregisterService(serviceHandle);
		dnssdResponder.stop();
		dnssdResponder.serviceRegistered -= Poco::delegate(this, &HTTPTimeServer::onServiceRegistered);
		dnssdResponder.serviceRegistrationFailed -=
			Poco::delegate(this, &HTTPTimeServer::onServiceRegistrationFailed);

		// Stop the HTTPServer
		srv.stop();
	}
	return _registrationFailed ? Application::EXIT_UNAVAILABLE : Application::EXIT_OK;
}


POCO_SERVER_MAIN(HTTPTimeServer)
