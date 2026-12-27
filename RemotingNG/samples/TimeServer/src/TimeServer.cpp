//
// TimeServer.cpp
//
// Copyright (c) 2006-2012, Applied Informatics Software Engineering GmbH.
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
#include "Poco/RemotingNG/SOAP/Listener.h"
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
	static constexpr const char* DEFAULT_ENDPOINT = "127.0.0.1:8080";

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
	helpFormatter.setHeader("A SOAP service providing the current time.");
	helpFormatter.format(std::cout);
}


int TimeServer::main(const std::vector<std::string>& args)
{
	if (!_helpRequested)
	{
		// register SOAP listener
		// only programs on the same computer can connect, unless the configuration names another address
		const std::string endpoint = config().getString("TimeServer.endpoint", DEFAULT_ENDPOINT);
		Poco::RemotingNG::SOAP::Listener::Ptr pListener = new Poco::RemotingNG::SOAP::Listener(endpoint, config().getString("application.dir") + "wsdl");
		pListener->enableCompression(true); // not really necessary, for demonstration only
		std::string listener = Poco::RemotingNG::ORB::instance().registerListener(pListener);
		std::cout << listener << std::endl;

		// register TimeService service object
		std::string uri = Services::TimeServiceServerHelper::registerObject(new Services::TimeService, "TheClock", listener);
		std::cout << "Service URI is: " << uri << std::endl;

		// wait for CTRL-C or kill
		waitForTerminationRequest();
		// stop the listener and remove the registered objects
		Poco::RemotingNG::ORB::instance().shutdown();
	}
	return Application::EXIT_OK;
}


POCO_SERVER_MAIN(TimeServer)
