//
// TimeServer.cpp
//
// Copyright (c) 2006-2016, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "TimeService.h"
#include "TimeServiceServerHelper.h"
#include "Poco/Util/ServerApplication.h"
#include "Poco/Util/Option.h"
#include "Poco/Util/OptionSet.h"
#include "Poco/Util/HelpFormatter.h"
#include "Poco/RemotingNG/TCP/ConnectionManager.h"
#include "Poco/RemotingNG/TCP/Listener.h"
#include "Poco/RemotingNG/TCP/TransportFactory.h"
#include "Poco/RemotingNG/ORB.h"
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
	int main(const std::vector<std::string>& args) override;

private:
	static constexpr const char* DEFAULT_ENDPOINT = "127.0.0.1:7777";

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
	helpFormatter.setHeader("A TCP service providing the current time.");
	helpFormatter.format(std::cout);
}


int TimeServer::main(const std::vector<std::string>& args)
{
	if (!_helpRequested)
	{
		// register TCP transport (for events)
		Poco::RemotingNG::TCP::TransportFactory::registerFactory();

		// register TCP listener
		// only programs on the same computer can connect, unless the configuration names another address
		const std::string endpoint = config().getString("TimeServer.endpoint", DEFAULT_ENDPOINT);
		Poco::RemotingNG::TCP::Listener::Ptr pListener = new Poco::RemotingNG::TCP::Listener(endpoint);
		std::string listener = Poco::RemotingNG::ORB::instance().registerListener(pListener);

		// register TimeService service object
		std::string uri = Services::TimeServiceServerHelper::registerObject(new Services::TimeService, "TheClock", listener);
		Services::TimeServiceServerHelper::enableEvents(uri, pListener->protocol());

		std::cout << "Service URI is: " << uri << std::endl;

		// wait for CTRL-C or kill
		waitForTerminationRequest();
		// stop the listener and remove the registered objects
		Poco::RemotingNG::ORB::instance().shutdown();
		// close the connections, otherwise the default thread pool waits for their threads
		Poco::RemotingNG::TCP::ConnectionManager::defaultManager().shutdown();
	}
	return Application::EXIT_OK;
}


POCO_SERVER_MAIN(TimeServer)
