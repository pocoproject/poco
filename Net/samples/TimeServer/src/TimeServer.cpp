//
// TimeServer.cpp
//
// This sample demonstrates the TCPServer and ServerSocket classes.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/TCPServer.h"
#include "Poco/Net/TCPServerConnection.h"
#include "Poco/Net/TCPServerConnectionFactory.h"
#include "Poco/Net/TCPServerParams.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Timestamp.h"
#include "Poco/DateTimeFormatter.h"
#include "Poco/DateTimeFormat.h"
#include "Poco/Exception.h"
#include "Poco/Util/ServerApplication.h"
#include "Poco/Util/Option.h"
#include "Poco/Util/OptionSet.h"
#include "Poco/Util/HelpFormatter.h"
#include <iostream>


using Poco::Net::ServerSocket;
using Poco::Net::SocketAddress;
using Poco::Net::StreamSocket;
using Poco::Net::TCPServerConnection;
using Poco::Net::TCPServerConnectionFactory;
using Poco::Net::TCPServer;
using Poco::Timestamp;
using Poco::DateTimeFormatter;
using Poco::DateTimeFormat;
using Poco::Util::ServerApplication;
using Poco::Util::Application;
using Poco::Util::Option;
using Poco::Util::OptionSet;
using Poco::Util::HelpFormatter;


class TimeServerConnection: public TCPServerConnection
	/// This class handles all client connections.
	///
	/// A string with the current date and time is sent back to the client.
{
public:
	TimeServerConnection(const StreamSocket& s, const std::string& format);
	void run() override;

private:
	std::string _format;
};


TimeServerConnection::TimeServerConnection(const StreamSocket& s, const std::string& format):
	TCPServerConnection(s),
	_format(format)
{
}


void TimeServerConnection::run()
{
	Application& app = Application::instance();
	app.logger().information("Request from " + this->socket().peerAddress().toString());
	try
	{
		Timestamp now;
		std::string dt(DateTimeFormatter::format(now, _format));
		dt.append("\r\n");
		socket().sendBytes(dt.data(), static_cast<int>(dt.length()));
	}
	catch (Poco::Exception& exc)
	{
		app.logger().log(exc);
	}
}


class TimeServerConnectionFactory: public TCPServerConnectionFactory
	/// A factory for TimeServerConnection.
{
public:
	explicit TimeServerConnectionFactory(const std::string& format);
	TCPServerConnection* createConnection(const StreamSocket& socket) override;

private:
	std::string _format;
};


TimeServerConnectionFactory::TimeServerConnectionFactory(const std::string& format):
	_format(format)
{
}


TCPServerConnection* TimeServerConnectionFactory::createConnection(const StreamSocket& socket)
{
	return new TimeServerConnection(socket, _format);
}


class TimeServer: public Poco::Util::ServerApplication
	/// The main application class.
	///
	/// This class handles command-line arguments and
	/// configuration files.
	/// Start the TimeServer executable with the help
	/// option (/help on Windows, --help on Unix) for
	/// the available command line options.
	///
	/// The build copies TimeServer.properties next to the program,
	/// which reads it at the start. In the configuration file, you
	/// can specify the port on which the server is listening (default
	/// 9911) and the format of the date/time string sent back to the client.
	///
	/// Only programs on the same computer can connect, unless TimeServer.address
	/// names another address; 0.0.0.0 stands for all network interfaces.
	///
	/// To test the TimeServer you can use any telnet client (telnet localhost 9911).
{
public:
	TimeServer() = default;
	~TimeServer() override = default;

protected:
	void initialize(Application& self) override;
	void defineOptions(OptionSet& options) override;
	void handleOption(const std::string& name, const std::string& value) override;
	void displayHelp();
	int main(const std::vector<std::string>& args) override;

private:
	static constexpr const char* DEFAULT_ADDRESS = "127.0.0.1";
	static constexpr Poco::UInt16 DEFAULT_PORT = 9911;

	bool _helpRequested = false;
};


void TimeServer::initialize(Application& self)
{
	loadConfiguration(); // load default configuration files, if present
	ServerApplication::initialize(self);
}


void TimeServer::defineOptions(OptionSet& options)
{
	ServerApplication::defineOptions(options);

	options.addOption(
		Option("help", "h", "display help information on command line arguments")
			.required(false)
			.repeatable(false));
}


void TimeServer::handleOption(const std::string& name, const std::string& value)
{
	ServerApplication::handleOption(name, value);

	if (name == "help")
		_helpRequested = true;
}


void TimeServer::displayHelp()
{
	HelpFormatter helpFormatter(options());
	helpFormatter.setCommand(commandName());
	helpFormatter.setUsage("OPTIONS");
	helpFormatter.setHeader("A server application that serves the current date and time.");
	helpFormatter.format(std::cout);
}


int TimeServer::main(const std::vector<std::string>& args)
{
	if (_helpRequested)
	{
		displayHelp();
	}
	else
	{
		// get parameters from configuration file
		const std::string address = config().getString("TimeServer.address", DEFAULT_ADDRESS);
		const Poco::UInt16 port = config().getUInt16("TimeServer.port", DEFAULT_PORT);
		std::string format(config().getString("TimeServer.format", DateTimeFormat::ISO8601_FORMAT));

		// set-up a server socket
		ServerSocket svs(SocketAddress(address, port));
		// set-up a TCPServer instance
		TCPServer srv(new TimeServerConnectionFactory(format), svs);
		// start the TCPServer
		srv.start();
		// wait for CTRL-C or kill
		waitForTerminationRequest();
		// Stop the TCPServer
		srv.stop();
	}
	return Application::EXIT_OK;
}


POCO_SERVER_MAIN(TimeServer)
