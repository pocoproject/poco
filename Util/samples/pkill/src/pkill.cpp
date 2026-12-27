//
// pkill.cpp
//
// Process killer utility application.
//
// Copyright (c) 2010, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Util/Application.h"
#include "Poco/Util/Option.h"
#include "Poco/Util/OptionSet.h"
#include "Poco/Util/HelpFormatter.h"
#include "Poco/Process.h"
#include "Poco/NumberParser.h"
#include "Poco/Exception.h"
#include <iostream>
#include <utility>


using Poco::Util::Application;
using Poco::Util::Option;
using Poco::Util::OptionSet;
using Poco::Util::HelpFormatter;
using Poco::Util::OptionCallback;


class ProcessKillerApp: public Application
{
public:
	ProcessKillerApp() = default;

protected:
	void defineOptions(OptionSet& options) override
	{
		Application::defineOptions(options);

		options.addOption(
			Option("help", "h", "Display help information on command line arguments.")
				.required(false)
				.repeatable(false)
				.callback(OptionCallback<ProcessKillerApp>(this, &ProcessKillerApp::handleHelp)));

		options.addOption(
			Option("friendly", "f", "Kindly ask application to shut down.")
				.required(false)
				.repeatable(false)
				.callback(OptionCallback<ProcessKillerApp>(this, &ProcessKillerApp::handleFriendly)));
	}

	void handleHelp(const std::string& name, const std::string& value)
	{
		_helpRequested = true;
		stopOptionsProcessing();
	}

	void handleFriendly(const std::string& name, const std::string& value)
	{
		_friendly = true;
	}

	void displayHelp()
	{
		HelpFormatter helpFormatter(options());
		helpFormatter.setCommand(commandName());
		helpFormatter.setUsage("[options] <pid> ...");
		helpFormatter.setHeader("A utility application to kill processes.");
		helpFormatter.setFooter("On Windows, the friendly option only works with applications using Poco::Util::ServerApplication::waitForTerminationRequest().");
		helpFormatter.format(std::cout);
	}

	int main(const std::vector<std::string>& args) override
	{
		if (_helpRequested || args.empty())
		{
			displayHelp();
			return _helpRequested ? Application::EXIT_OK : Application::EXIT_USAGE;
		}

		int rc = Application::EXIT_OK;
		for (auto& arg: args)
		{
			try
			{
				// 0 and negative numbers mean groups of processes
				const unsigned value = Poco::NumberParser::parseUnsigned(arg);
				if (value == 0 || !std::in_range<Poco::Process::PID>(value))
					throw Poco::InvalidArgumentException("Not a process number");

				const auto pid = static_cast<Poco::Process::PID>(value);
				if (_friendly)
					Poco::Process::requestTermination(pid);
				else
					Poco::Process::kill(pid);
			}
			catch (const Poco::Exception& exc)
			{
				logger().error(arg + ": " + exc.displayText());
				rc = Application::EXIT_SOFTWARE;
			}
		}
		return rc;
	}

private:
	bool _helpRequested = false;
	bool _friendly = false;
};


POCO_APP_MAIN(ProcessKillerApp)
