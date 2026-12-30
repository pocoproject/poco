//
// Ping.cpp
//
// This sample demonstrates the ICMPClient class.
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
#include "Poco/Net/ICMPClient.h"
#include "Poco/Net/IPAddress.h"
#include "Poco/Net/ICMPEventArgs.h"
#include "Poco/NumberParser.h"
#include "Poco/Delegate.h"
#include <iostream>
#include <sstream>


using Poco::Util::Application;
using Poco::Util::Option;
using Poco::Util::OptionSet;
using Poco::Util::HelpFormatter;
using Poco::Net::ICMPClient;
using Poco::Net::IPAddress;
using Poco::Net::ICMPEventArgs;
using Poco::NumberParser;
using Poco::Delegate;


class Ping: public Application
	/// This sample demonstrates the Poco::Net::ICMPClient in conjunction with
	/// Poco Foundation C#-like events functionality.
	///
	/// The raw socket needs the privileges of an administrator (on Linux,
	/// the capability CAP_NET_RAW is sufficient).
	///
	/// The build copies Ping.properties next to the program,
	/// which reads it at the start.
	///
	/// Try Ping --help (on Unix platforms) or Ping /help (elsewhere) for
	/// more information.
{
public:
	Ping();

protected:
	void initialize(Application& self) override;
	void uninitialize() override;
	void defineOptions(OptionSet& options) override;
	void handleOption(const std::string& name, const std::string& value) override;
	void displayHelp();


	int main(const std::vector<std::string>& args) override;


	void onBegin(const void* pSender, ICMPEventArgs& args);
	void onReply(const void* pSender, ICMPEventArgs& args);
	void onError(const void* pSender, ICMPEventArgs& args);
	void onEnd(const void* pSender, ICMPEventArgs& args);

private:
	bool        _helpRequested = false;
	ICMPClient  _icmpClient;
	int         _repetitions = 4;
	std::string _target;
};


Ping::Ping():
	_icmpClient(IPAddress::IPv4),
	_target("localhost")
{
}


void Ping::initialize(Application& self)
{
	loadConfiguration(); // load default configuration files, if present
	Application::initialize(self);

	_icmpClient.pingBegin += delegate(this, &Ping::onBegin);
	_icmpClient.pingReply += delegate(this, &Ping::onReply);
	_icmpClient.pingError += delegate(this, &Ping::onError);
	_icmpClient.pingEnd   += delegate(this, &Ping::onEnd);
}


void Ping::uninitialize()
{
	_icmpClient.pingBegin -= delegate(this, &Ping::onBegin);
	_icmpClient.pingReply -= delegate(this, &Ping::onReply);
	_icmpClient.pingError -= delegate(this, &Ping::onError);
	_icmpClient.pingEnd   -= delegate(this, &Ping::onEnd);

	Application::uninitialize();
}


void Ping::defineOptions(OptionSet& options)
{
	Application::defineOptions(options);

	options.addOption(
		Option("help", "h", "display help information on command line arguments")
			.required(false)
			.repeatable(false));

	options.addOption(
		Option("repetitions", "r", "define the number of repetitions")
			.required(false)
			.repeatable(false)
			.argument("repetitions"));

	options.addOption(
		Option("target", "t", "define the target address")
			.required(false)
			.repeatable(false)
			.argument("target"));
}


void Ping::handleOption(const std::string& name, const std::string& value)
{
	Application::handleOption(name, value);

	if (name == "help")
		_helpRequested = true;
	else if (name == "repetitions")
		_repetitions = NumberParser::parse(value);
	else if (name == "target")
		_target = value;
}


void Ping::displayHelp()
{
	HelpFormatter helpFormatter(options());
	helpFormatter.setCommand(commandName());
	helpFormatter.setUsage("OPTIONS");
	helpFormatter.setHeader(
		"A sample application that demonstrates the functionality of the "
		"Poco::Net::ICMPClient class in conjunction with Poco::Events package functionality. "
		"It needs the privileges of an administrator for the raw socket. "
		"The target is an IPv4 address or host name.");
	helpFormatter.format(std::cout);
}


int Ping::main(const std::vector<std::string>& args)
{
	if (_helpRequested)
		displayHelp();
	else if (_icmpClient.ping(_target, _repetitions) == 0)
		return Application::EXIT_UNAVAILABLE;

	return Application::EXIT_OK;
}


void Ping::onBegin(const void* pSender, ICMPEventArgs& args)
{
	std::ostringstream os;
	os << "Pinging " << args.hostName() << " [" << args.hostAddress() << "] with " << args.dataSize() << " bytes of data:"
	   << std::endl << "---------------------------------------------" << std::endl;
	logger().information(os.str());
}


void Ping::onReply(const void* pSender, ICMPEventArgs& args)
{
	std::ostringstream os;
	os << "Reply from " << args.hostAddress()
	   << " bytes=" << args.dataSize()
	   << " time=" << args.replyTime() << "ms"
	   << " TTL=" << args.ttl();
	logger().information(os.str());
}


void Ping::onError(const void* pSender, ICMPEventArgs& args)
{
	std::ostringstream os;
	os << args.error();
	logger().error(os.str());
}


void Ping::onEnd(const void* pSender, ICMPEventArgs& args)
{
	std::ostringstream os;
	os << std::endl << "--- Ping statistics for " << args.hostName() << " ---"
	   << std::endl << "Packets: Sent=" << args.sent() << ", Received=" << args.received()
	   << " Lost=" << args.repetitions() - args.received() << " (" << 100.0 - args.percent() << "% loss),"
	   << std::endl << "Approximate round trip times in milliseconds: " << std::endl
	   << "Minimum=" << args.minRTT() << "ms, Maximum=" << args.maxRTT()
	   << "ms, Average=" << args.avgRTT() << "ms"
	   << std::endl << "------------------------------------------";
	logger().information(os.str());
}


POCO_APP_MAIN(Ping)
