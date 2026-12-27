//
// PizzeriaServer.cpp
//
// Copyright (c) 2006-2016, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Pizzeria/PizzaDeliveryService.h"
#include "Pizzeria/PizzaPickupService.h"
#include "Pizzeria/PizzaDeliveryServiceServerHelper.h"
#include "Pizzeria/PizzaPickupServiceServerHelper.h"
#include "Poco/RemotingNG/SOAP/Listener.h"
#include "Poco/RemotingNG/ORB.h"
#include "Poco/Util/ServerApplication.h"
#include "Poco/Util/Option.h"
#include "Poco/Util/OptionSet.h"
#include "Poco/Util/HelpFormatter.h"
#include <iostream>


using namespace Poco::Util;


class PizzeriaServer: public Poco::Util::ServerApplication
	/// The main application class.
	///
	/// This class handles command-line arguments and
	/// configuration files.
	///
	/// Start the PizzeriaServer executable with the help
	/// option (/help on Windows, --help on Unix) for
	/// the available command line options.
{
public:
	PizzeriaServer() = default;
	~PizzeriaServer() override = default;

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


void PizzeriaServer::initialize(Application& self)
{
	loadConfiguration(); // load default configuration files, if present
	ServerApplication::initialize(self);
}


void PizzeriaServer::uninitialize()
{
	ServerApplication::uninitialize();
}


void PizzeriaServer::defineOptions(OptionSet& options)
{
	ServerApplication::defineOptions(options);

	options.addOption(
		Option("help", "h", "Display help information on command line arguments.")
			.required(false)
			.repeatable(false)
			.callback(OptionCallback<PizzeriaServer>(this, &PizzeriaServer::handleHelp)));
}


void PizzeriaServer::handleHelp(const std::string& name, const std::string& value)
{
	_helpRequested = true;
	displayHelp();
	stopOptionsProcessing();
}


void PizzeriaServer::displayHelp()
{
	HelpFormatter helpFormatter(options());
	helpFormatter.setCommand(commandName());
	helpFormatter.setUsage("OPTIONS");
	helpFormatter.setHeader("Pizzeria web service sample for Remoting NG.");
	helpFormatter.format(std::cout);
}


int PizzeriaServer::main(const std::vector<std::string>& args)
{
	if (!_helpRequested)
	{
		// create and register SOAP listener
		// only programs on the same computer can connect, unless the configuration names another address
		const std::string endpoint = config().getString("PizzeriaServer.endpoint", DEFAULT_ENDPOINT);
		Poco::RemotingNG::SOAP::Listener::Ptr pListener = new Poco::RemotingNG::SOAP::Listener(endpoint, config().getString("application.dir") + "wsdl");
		pListener->enableCompression(true);
		std::string listener = Poco::RemotingNG::ORB::instance().registerListener(pListener);

		// register Pizzeria remote object
		std::string uri1 = Pizzeria::PizzaDeliveryServiceServerHelper::registerObject(new Pizzeria::PizzaDeliveryService, "ThePizzeria", listener);
		std::string uri2 = Pizzeria::PizzaPickupServiceServerHelper::registerObject(new Pizzeria::PizzaPickupService, "ThePizzeria", listener);

		// wait for CTRL-C or kill
		waitForTerminationRequest();

		Pizzeria::PizzaDeliveryServiceServerHelper::unregisterObject(uri1);
		Pizzeria::PizzaPickupServiceServerHelper::unregisterObject(uri2);

		// stop the listener and remove the registered objects
		Poco::RemotingNG::ORB::instance().shutdown();
	}
	return Application::EXIT_OK;
}


POCO_SERVER_MAIN(PizzeriaServer)
