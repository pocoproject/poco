//
// SampleApp.cpp
//
// This sample demonstrates the Application class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Util/Application.h"
#include "Poco/Util/Option.h"
#include "Poco/Util/OptionSet.h"
#include "Poco/Util/HelpFormatter.h"
#include "Poco/Util/AbstractConfiguration.h"
#include "Poco/AutoPtr.h"
#include <iostream>
#include <sstream>


using Poco::Util::Application;
using Poco::Util::Option;
using Poco::Util::OptionSet;
using Poco::Util::HelpFormatter;
using Poco::Util::AbstractConfiguration;
using Poco::Util::OptionCallback;
using Poco::AutoPtr;


class SampleApp: public Application
	/// This sample demonstrates some of the features of the Util::Application class,
	/// such as configuration file handling and command line arguments processing.
	///
	/// Try SampleApp --help (on Unix platforms) or SampleApp /help (elsewhere) for
	/// more information.
{
public:
	SampleApp() = default;

protected:
	void initialize(Application& self) override;
	void uninitialize() override;
	void reinitialize(Application& self) override;
	void defineOptions(OptionSet& options) override;
	void handleHelp(const std::string& name, const std::string& value);
	void handleDefine(const std::string& name, const std::string& value);
	void handleConfig(const std::string& name, const std::string& value);
	void displayHelp();
	void defineProperty(const std::string& def);
	int main(const ArgVec& args) override;
	void printProperties(const std::string& base);

private:
	bool _helpRequested = false;
};


void SampleApp::initialize(Application& self)
{
	loadConfiguration(); // load default configuration files, if present
	Application::initialize(self);
	// add your own initialization code here
}


void SampleApp::uninitialize()
{
	// add your own uninitialization code here
	Application::uninitialize();
}


void SampleApp::reinitialize(Application& self)
{
	Application::reinitialize(self);
	// add your own reinitialization code here
}


void SampleApp::defineOptions(OptionSet& options)
{
	Application::defineOptions(options);

	options.addOption(
		Option("help", "h", "display help information on command line arguments")
			.required(false)
			.repeatable(false)
			.callback(OptionCallback<SampleApp>(this, &SampleApp::handleHelp)));

	options.addOption(
		Option("define", "D", "define a configuration property")
			.required(false)
			.repeatable(true)
			.argument("name=value")
			.callback(OptionCallback<SampleApp>(this, &SampleApp::handleDefine)));

	options.addOption(
		Option("config-file", "f", "load configuration data from a file")
			.required(false)
			.repeatable(true)
			.argument("file")
			.callback(OptionCallback<SampleApp>(this, &SampleApp::handleConfig)));

	options.addOption(
		Option("bind", "b", "bind option value to test.property")
			.required(false)
			.repeatable(false)
			.argument("value")
			.binding("test.property"));
}


void SampleApp::handleHelp(const std::string& name, const std::string& value)
{
	_helpRequested = true;
	displayHelp();
	stopOptionsProcessing();
}


void SampleApp::handleDefine(const std::string& name, const std::string& value)
{
	defineProperty(value);
}


void SampleApp::handleConfig(const std::string& name, const std::string& value)
{
	loadConfiguration(value);
}


void SampleApp::displayHelp()
{
	HelpFormatter helpFormatter(options());
	helpFormatter.setCommand(commandName());
	helpFormatter.setUsage("OPTIONS");
	helpFormatter.setHeader("A sample application that demonstrates some of the features of the Poco::Util::Application class.");
	helpFormatter.format(std::cout);
}


void SampleApp::defineProperty(const std::string& def)
{
	std::string name;
	std::string value;
	std::string::size_type pos = def.find('=');
	if (pos != std::string::npos)
	{
		name.assign(def, 0, pos);
		value.assign(def, pos + 1, def.length() - pos);
	}
	else name = def;
	config().setString(name, value);
}


int SampleApp::main(const ArgVec& args)
{
	if (!_helpRequested)
	{
		logger().information("Command line:");
		std::ostringstream ostr;
		for (const auto& arg: argv())
		{
			ostr << arg << ' ';
		}
		logger().information(ostr.str());
		logger().information("Arguments to main():");
		for (const auto& arg: args)
		{
			logger().information(arg);
		}
		logger().information("Application properties:");
		printProperties("");
	}
	return Application::EXIT_OK;
}


void SampleApp::printProperties(const std::string& base)
{
	// a property can have a value and subkeys
	if (!base.empty() && config().hasProperty(base))
	{
		std::string msg;
		msg.append(base);
		msg.append(" = ");
		msg.append(config().getString(base));
		logger().information(msg);
	}
	for (const auto& key: config().keys(base))
	{
		std::string fullKey = base;
		if (!fullKey.empty()) fullKey += '.';
		fullKey.append(key);
		printProperties(fullKey);
	}
}


POCO_APP_MAIN(SampleApp)
