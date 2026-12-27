//
// SampleServer.cpp
//
// This sample demonstrates the ServerApplication class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Util/ServerApplication.h"
#include "Poco/Util/Option.h"
#include "Poco/Util/OptionSet.h"
#include "Poco/Util/HelpFormatter.h"
#include "Poco/Task.h"
#include "Poco/TaskManager.h"
#include "Poco/DateTimeFormatter.h"
#include <iostream>


using Poco::Util::Application;
using Poco::Util::ServerApplication;
using Poco::Util::Option;
using Poco::Util::OptionSet;
using Poco::Util::OptionCallback;
using Poco::Util::HelpFormatter;
using Poco::Task;
using Poco::TaskManager;
using Poco::DateTimeFormatter;


class SampleTask: public Task
{
public:
	SampleTask();
	void runTask() override;
};


SampleTask::SampleTask(): Task("SampleTask")
{
}


void SampleTask::runTask()
{
	Application& app = Application::instance();
	while (!sleep(5000))
	{
		Application::instance().logger().information("busy doing nothing... " + DateTimeFormatter::format(app.uptime()));
	}
}


class SampleServer: public ServerApplication
{
public:
	SampleServer() = default;
	~SampleServer() override = default;

protected:
	void initialize(Application& self) override;
	void defineOptions(OptionSet& options) override;
	void handleHelp(const std::string& name, const std::string& value);
	void displayHelp();
	int main(const ArgVec& args) override;

private:
	bool _helpRequested = false;
};


void SampleServer::initialize(Application& self)
{
	loadConfiguration(); // load default configuration files, if present
	ServerApplication::initialize(self);
}


void SampleServer::defineOptions(OptionSet& options)
{
	ServerApplication::defineOptions(options);

	options.addOption(
		Option("help", "h", "display help information on command line arguments")
			.required(false)
			.repeatable(false)
			.callback(OptionCallback<SampleServer>(this, &SampleServer::handleHelp)));
}


void SampleServer::handleHelp(const std::string& name, const std::string& value)
{
	_helpRequested = true;
	displayHelp();
	stopOptionsProcessing();
}


void SampleServer::displayHelp()
{
	HelpFormatter helpFormatter(options());
	helpFormatter.setCommand(commandName());
	helpFormatter.setUsage("OPTIONS");
	helpFormatter.setHeader("A sample server application that demonstrates some of the features of the Util::ServerApplication class.");
	helpFormatter.format(std::cout);
}


int SampleServer::main(const ArgVec& args)
{
	if (!_helpRequested)
	{
		logger().information("starting up");
		TaskManager tm;
		if (!tm.start(new SampleTask))
		{
			logger().error("The sample task was not started, the server ends.");
			return Application::EXIT_SOFTWARE;
		}
		waitForTerminationRequest();
		logger().information("shutting down");
		tm.cancelAll();
		tm.joinAll();
	}
	return Application::EXIT_OK;
}


POCO_SERVER_MAIN(SampleServer)
