//
// TimeServer.cpp
//
// Copyright (c) 2006-2024, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "TimeService.h"
#include "TimeServiceServerHelper.h"
#include "SocketPath.h"
#include "Poco/Util/ServerApplication.h"
#include "Poco/Util/Option.h"
#include "Poco/Util/OptionSet.h"
#include "Poco/Util/HelpFormatter.h"
#include "Poco/RemotingNG/TCP/ConnectionManager.h"
#include "Poco/RemotingNG/TCP/Listener.h"
#include "Poco/RemotingNG/TCP/TransportFactory.h"
#include "Poco/RemotingNG/ORB.h"
#include "Poco/Net/NetException.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Exception.h"
#include "Poco/File.h"
#include "Poco/Path.h"
#include <iostream>


using namespace Poco::Util;


class TimeServer: public Poco::Util::ServerApplication
	/// The main application class.
	///
	/// This class handles command-line arguments and
	/// configuration files.
	///
	/// Start the TimeServer executable with the help
	/// option (/help on Windows, --help on Unix) for
	/// the available command line options.
	///
	/// The build copies TimeServerUDS.properties next to the program,
	/// which reads it at the start. In the configuration file, you can
	/// specify the path of the socket.
{
public:
	TimeServer() = default;
	~TimeServer() override = default;

protected:
	void initialize(Application& self) override;
	void uninitialize() override;
	void defineOptions(OptionSet& options) override;
	void handleHelp(const std::string& name, const std::string& value);
	void displayHelp();
	void removeStaleSocket(const std::string& path);
		/// Removes a socket that nobody listens on, which remains if the
		/// server is killed. Throws an exception if the path is in use.

	int main(const std::vector<std::string>& args) override;

private:
	bool _helpRequested = false;
};


void TimeServer::initialize(Application& self)
{
	loadConfiguration(); // load default configuration files, if present
	ServerApplication::initialize(self);
}


void TimeServer::uninitialize()
{
	ServerApplication::uninitialize();
}


void TimeServer::defineOptions(OptionSet& options)
{
	ServerApplication::defineOptions(options);

	options.addOption(
		Option("help", "h", "Display help information on command line arguments.")
			.required(false)
			.repeatable(false)
			.callback(OptionCallback<TimeServer>(this, &TimeServer::handleHelp)));
}


void TimeServer::handleHelp(const std::string& name, const std::string& value)
{
	_helpRequested = true;
	displayHelp();
	stopOptionsProcessing();
}


void TimeServer::displayHelp()
{
	HelpFormatter helpFormatter(options());
	helpFormatter.setCommand(commandName());
	helpFormatter.setUsage("OPTIONS");
	helpFormatter.setHeader("A service on a UNIX domain socket providing the current time.");
	helpFormatter.format(std::cout);
}


void TimeServer::removeStaleSocket(const std::string& path)
{
	Poco::File socketFile(path);
	if (!socketFile.exists()) return;

	if (socketFile.isFile() || socketFile.isDirectory())
		throw Poco::FileExistsException("Not a socket", path);

	try
	{
		Poco::Net::StreamSocket socket{Poco::Net::SocketAddress(path)};
	}
	catch (Poco::Net::ConnectionRefusedException&)
	{
		socketFile.remove();
		return;
	}
	throw Poco::IllegalStateException("Another program listens on the socket", path);
}


int TimeServer::main(const std::vector<std::string>& args)
{
	if (!_helpRequested)
	{
		// register TCP transport (for events)
		Poco::RemotingNG::TCP::TransportFactory::registerFactory();

		// register UDS listener
		Poco::File(Poco::Path::tempHome()).createDirectories();
		const std::string socketPath = Services::socketPath(config().getString("TimeServer.socket", Services::defaultSocketPath()));
		removeStaleSocket(socketPath);

		Poco::RemotingNG::TCP::Listener::Ptr pListener = new Poco::RemotingNG::TCP::Listener(socketPath);
		std::string listener = Poco::RemotingNG::ORB::instance().registerListener(pListener);

		// register TimeService service object
		std::string uri = Services::TimeServiceServerHelper::registerObject(new Services::TimeService, "TheClock", listener);
		Services::TimeServiceServerHelper::enableEvents(uri, pListener->protocol());

		std::cout << "Service URI is: " << uri << std::endl;

		// wait for CTRL-C or kill
		waitForTerminationRequest();
		// remove the socket while this server still listens, so that it cannot be the one of a new server
		Poco::File socketFile(socketPath);
		if (socketFile.exists()) socketFile.remove();
		// stop the listener and remove the registered objects
		Poco::RemotingNG::ORB::instance().shutdown();
		// close the connections, otherwise the default thread pool waits for their threads
		Poco::RemotingNG::TCP::ConnectionManager::defaultManager().shutdown();
	}
	return Application::EXIT_OK;
}


POCO_SERVER_MAIN(TimeServer)
