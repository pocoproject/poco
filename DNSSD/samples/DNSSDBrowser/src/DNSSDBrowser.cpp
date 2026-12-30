//
// DNSSDBrowser.cpp
//
// This sample demonstrates the DNSSDBrowser and DNSSDResponder classes.
//
// Copyright (c) 2006-2024, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Util/ServerApplication.h"
#include "Poco/Util/Option.h"
#include "Poco/Util/OptionSet.h"
#include "Poco/Util/HelpFormatter.h"
#include "Poco/Util/IntValidator.h"
#include "Poco/DNSSD/DNSSDResponder.h"
#include "Poco/DNSSD/DNSSDBrowser.h"
#if defined(DNSSD_SAMPLE_BONJOUR)
#include "Poco/DNSSD/Bonjour/Bonjour.h"
#else
#include "Poco/DNSSD/Avahi/Avahi.h"
#endif
#include "Poco/Ascii.h"
#include "Poco/Delegate.h"
#include "Poco/NumberParser.h"
#include "Poco/Thread.h"
#include <algorithm>
#include <atomic>
#include <limits>
#include <set>
#include <iostream>


using Poco::Util::Application;
using Poco::Util::ServerApplication;
using Poco::Util::Option;
using Poco::Util::OptionSet;
using Poco::Util::OptionCallback;
using Poco::Util::HelpFormatter;
using Poco::DNSSD::DNSSDResponder;
using Poco::DNSSD::Service;
using Poco::DNSSD::BrowseHandle;
using Poco::DNSSD::ServiceHandle;


class DNSSDBrowserApp: public ServerApplication
{
public:
	DNSSDBrowserApp();
	~DNSSDBrowserApp() override;

protected:
	void initialize(Application& self) override;
	void defineOptions(OptionSet& options) override;
	void handleHelp(const std::string& name, const std::string& value);
	void handleBrowse(const std::string& name, const std::string& value);
	void handleResolve(const std::string& name, const std::string& value);
	void handleDomain(const std::string& name, const std::string& value);
	void handleEnumerate(const std::string& name, const std::string& value);
	void handleRegister(const std::string& name, const std::string& value);
	void handleName(const std::string& name, const std::string& value);
	void handleHost(const std::string& name, const std::string& value);
	void handlePort(const std::string& name, const std::string& value);
	void handleTXT(const std::string& name, const std::string& value);
	void handleInterface(const std::string& name, const std::string& value);
	void displayHelp();
	static std::string printable(std::string text);
		/// Returns the text from the network with its control characters replaced.

	void onError(const void* sender, const Poco::DNSSD::DNSSDBrowser::ErrorEventArgs& args);
	void onServiceFound(const void* sender, const Poco::DNSSD::DNSSDBrowser::ServiceEventArgs& args);
	void onServiceRemoved(const void* sender, const Poco::DNSSD::DNSSDBrowser::ServiceEventArgs& args);
	void onServiceResolved(const void* sender, const Poco::DNSSD::DNSSDBrowser::ServiceEventArgs& args);
	void onHostResolved(const void* sender, const Poco::DNSSD::DNSSDBrowser::ResolveHostEventArgs& args);
	void onBrowseDomainFound(const void* sender, const Poco::DNSSD::DNSSDBrowser::DomainEventArgs& args);
	void onBrowseDomainRemoved(const void* sender, const Poco::DNSSD::DNSSDBrowser::DomainEventArgs& args);
	void onRegistrationDomainFound(const void* sender, const Poco::DNSSD::DNSSDBrowser::DomainEventArgs& args);
	void onRegistrationDomainRemoved(const void* sender, const Poco::DNSSD::DNSSDBrowser::DomainEventArgs& args);
	void onServiceRegistered(const void* sender, const DNSSDResponder::ServiceEventArgs& args);
	void onServiceRegistrationFailed(const void* sender, const DNSSDResponder::ErrorEventArgs& args);
	int main(const std::vector<std::string>& args) override;

private:
	static constexpr long REMOVE_EVENT_DELAY = 2500; // milliseconds

	bool _helpRequested = false;
	bool _autoResolve = false;
	bool _enumerateDomains = false;
	std::set<std::string> _browseTypes;
	std::string _domain;
	std::string _registeredService;
	std::string _name;
	std::string _host;
	Service::Properties _properties;
	Poco::UInt16 _port = 0;
	Poco::Int32 _interface = 0;
	std::atomic<bool> _registrationFailed = false;
};


DNSSDBrowserApp::DNSSDBrowserApp()
{
	Poco::DNSSD::initializeDNSSD();
}


DNSSDBrowserApp::~DNSSDBrowserApp()
{
	Poco::DNSSD::uninitializeDNSSD();
}


void DNSSDBrowserApp::initialize(Application& self)
{
	loadConfiguration(); // load default configuration files, if present
	ServerApplication::initialize(self);
}


void DNSSDBrowserApp::defineOptions(OptionSet& options)
{
	ServerApplication::defineOptions(options);

	options.addOption(
		Option("help", "h", "Display help information on command line arguments.")
			.required(false)
			.repeatable(false)
			.callback(OptionCallback<DNSSDBrowserApp>(this, &DNSSDBrowserApp::handleHelp)));

	options.addOption(
		Option("browse", "b",
			"Browse for services with the type given in the argument (e.g., _ftp._tcp). "
			"Can be specified multiple times to browse for different types of services.")
			.required(false)
			.repeatable(true)
			.argument("<service-type>")
			.callback(OptionCallback<DNSSDBrowserApp>(this, &DNSSDBrowserApp::handleBrowse)));

	options.addOption(
		Option("resolve", "r",
			"Automatically resolve all discovered services.")
			.required(false)
			.repeatable(false)
			.callback(OptionCallback<DNSSDBrowserApp>(this, &DNSSDBrowserApp::handleResolve)));

	options.addOption(
		Option("domain", "d",
			"Specify the domain to browse, or register a service in. "
			"If not specified, the default domain will be used.")
			.required(false)
			.repeatable(false)
			.argument("<domain>")
			.callback(OptionCallback<DNSSDBrowserApp>(this, &DNSSDBrowserApp::handleDomain)));

	options.addOption(
		Option("enumerate-domains", "e", "Enumerate browse- and registration-domains.")
			.required(false)
			.repeatable(false)
			.callback(OptionCallback<DNSSDBrowserApp>(this, &DNSSDBrowserApp::handleEnumerate)));

	options.addOption(
		Option("register", "R",
			"Register a service with the given type (e.g., _ftp._tcp).")
			.required(false)
			.repeatable(false)
			.argument("<service-type>")
			.callback(OptionCallback<DNSSDBrowserApp>(this, &DNSSDBrowserApp::handleRegister)));

	options.addOption(
		Option("name", "n",
			"Specify the service name for the service to be registered. "
			"If not specified, the name of the machine will be used.")
			.required(false)
			.repeatable(false)
			.argument("<name>")
			.callback(OptionCallback<DNSSDBrowserApp>(this, &DNSSDBrowserApp::handleName)));

	options.addOption(
		Option("host", "H",
			"Specify the host name for the service to be registered. "
			"If not specified, the machine's host name will be used.")
			.required(false)
			.repeatable(false)
			.argument("<host>")
			.callback(OptionCallback<DNSSDBrowserApp>(this, &DNSSDBrowserApp::handleHost)));

	options.addOption(
		Option("port", "p",
			"Specify the port number for the service to be registered. "
			"If not specified, the service will be registered with port 0.")
			.required(false)
			.repeatable(false)
			.argument("<port>")
			.validator(new Poco::Util::IntValidator(0, 65535))
			.callback(OptionCallback<DNSSDBrowserApp>(this, &DNSSDBrowserApp::handlePort)));

	options.addOption(
		Option("txt", "t",
			"Specify a key-value pair for a registered service's TXT record. "
			"Can be given multiple times.")
			.required(false)
			.repeatable(true)
			.argument("<key><[=value]>")
			.callback(OptionCallback<DNSSDBrowserApp>(this, &DNSSDBrowserApp::handleTXT)));

	options.addOption(
		Option("interface", "i",
			"Specify a specific network interface for browsing and registration, by its "
			"interface index. Specify 0 to browse/register on all interfaces (default).")
			.required(false)
			.repeatable(false)
			.argument("<intf-index>")
			.validator(new Poco::Util::IntValidator(0, std::numeric_limits<Poco::Int32>::max()))
			.callback(OptionCallback<DNSSDBrowserApp>(this, &DNSSDBrowserApp::handleInterface)));
}


void DNSSDBrowserApp::handleHelp(const std::string& name, const std::string& value)
{
	_helpRequested = true;
	stopOptionsProcessing();
}


void DNSSDBrowserApp::handleBrowse(const std::string& name, const std::string& value)
{
	_browseTypes.insert(value);
}


void DNSSDBrowserApp::handleResolve(const std::string& name, const std::string& value)
{
	_autoResolve = true;
}


void DNSSDBrowserApp::handleDomain(const std::string& name, const std::string& value)
{
	_domain = value;
}


void DNSSDBrowserApp::handleEnumerate(const std::string& name, const std::string& value)
{
	_enumerateDomains = true;
}


void DNSSDBrowserApp::handleRegister(const std::string& name, const std::string& value)
{
	_registeredService = value;
}


void DNSSDBrowserApp::handleName(const std::string& name, const std::string& value)
{
	_name = value;
}


void DNSSDBrowserApp::handleHost(const std::string& name, const std::string& value)
{
	_host = value;
}


void DNSSDBrowserApp::handlePort(const std::string& name, const std::string& value)
{
	_port = static_cast<Poco::UInt16>(Poco::NumberParser::parseUnsigned(value));
}


void DNSSDBrowserApp::handleTXT(const std::string& name, const std::string& value)
{
	std::string::size_type pos = value.find('=');
	if (pos != std::string::npos)
	{
		_properties.add(value.substr(0, pos), value.substr(pos + 1));
	}
	else
	{
		_properties.add(value, "");
	}
}


void DNSSDBrowserApp::handleInterface(const std::string& name, const std::string& value)
{
	_interface = Poco::NumberParser::parse(value);
}


void DNSSDBrowserApp::displayHelp()
{
	HelpFormatter helpFormatter(options());
	helpFormatter.setCommand(commandName());
	helpFormatter.setUsage("OPTIONS");
	helpFormatter.setHeader(
		"\n"
		"A sample application demonstrating the use of the DNSSDBrowser and DNSSDResponder classes. "
		"The following command line options are supported:");
	helpFormatter.setFooter(
		"For more information, please see the POCO C++ Libraries "
		"documentation at <https://docs.pocoproject.org>."
	);
	helpFormatter.setIndent(8);
	helpFormatter.format(std::cout);
}


std::string DNSSDBrowserApp::printable(std::string text)
{
	std::replace_if(text.begin(), text.end(),
		[](char c) { return Poco::Ascii::hasProperties(c, Poco::Ascii::ACP_CONTROL); }, '?');
	return text;
}


void DNSSDBrowserApp::onError(const void* sender, const Poco::DNSSD::DNSSDBrowser::ErrorEventArgs& args)
{
	std::cout << args.error.message() << " (" << args.error.code() << ")" << std::endl;
}


void DNSSDBrowserApp::onServiceFound(const void* sender, const Poco::DNSSD::DNSSDBrowser::ServiceEventArgs& args)
{
	std::cout << "Service Found: \n"
		<< "  Name:      " << printable(args.service.name()) << "\n"
		<< "  Domain:    " << printable(args.service.domain()) << "\n"
		<< "  Type:      " << printable(args.service.type()) << "\n"
		<< "  Interface: " << args.service.networkInterface() << "\n" << std::endl;

	if (_autoResolve)
	{
		static_cast<Poco::DNSSD::DNSSDBrowser*>(const_cast<void*>(sender))->resolve(args.service);
	}
}


void DNSSDBrowserApp::onServiceRemoved(const void* sender, const Poco::DNSSD::DNSSDBrowser::ServiceEventArgs& args)
{
	std::cout << "Service Removed: \n"
		<< "  Name:      " << printable(args.service.name()) << "\n"
		<< "  Domain:    " << printable(args.service.domain()) << "\n"
		<< "  Type:      " << printable(args.service.type()) << "\n"
		<< "  Interface: " << args.service.networkInterface() << "\n" << std::endl;
}


void DNSSDBrowserApp::onServiceResolved(const void* sender, const Poco::DNSSD::DNSSDBrowser::ServiceEventArgs& args)
{
	std::cout << "Service Resolved: \n"
		<< "  Name:      " << printable(args.service.name()) << "\n"
		<< "  Full Name: " << printable(args.service.fullName()) << "\n"
		<< "  Domain:    " << printable(args.service.domain()) << "\n"
		<< "  Type:      " << printable(args.service.type()) << "\n"
		<< "  Interface: " << args.service.networkInterface() << "\n"
		<< "  Host:      " << printable(args.service.host()) << "\n"
		<< "  Port:      " << args.service.port() << "\n"
		<< "  Properties: \n";

	for (const auto& [name, value]: args.service.properties())
	{
		std::cout << "    " << printable(name) << ": " << printable(value) << "\n";
	}
	std::cout << std::endl;

	static_cast<Poco::DNSSD::DNSSDBrowser*>(const_cast<void*>(sender))->resolveHost(args.service.host());
}


void DNSSDBrowserApp::onHostResolved(const void* sender, const Poco::DNSSD::DNSSDBrowser::ResolveHostEventArgs& args)
{
	std::cout << "Host Resolved: \n"
		<< "  Host:      " << printable(args.host) << "\n"
		<< "  Interface: " << args.networkInterface << "\n"
		<< "  Address:   " << args.address.toString() << "\n"
		<< "  TTL:       " << args.ttl << "\n" << std::endl;
}


void DNSSDBrowserApp::onBrowseDomainFound(const void* sender, const Poco::DNSSD::DNSSDBrowser::DomainEventArgs& args)
{
	std::cout << "Browse Domain Found:\n"
		<< "  Name:      " << printable(args.domain.name()) << "\n"
		<< "  Interface: " << args.domain.networkInterface() << "\n"
		<< "  Default:   " << args.domain.isDefault() << "\n" << std::endl;
}


void DNSSDBrowserApp::onBrowseDomainRemoved(const void* sender, const Poco::DNSSD::DNSSDBrowser::DomainEventArgs& args)
{
	std::cout << "Browse Domain Removed:\n"
		<< "  Name:      " << printable(args.domain.name()) << "\n"
		<< "  Interface: " << args.domain.networkInterface() << "\n"
		<< "  Default:   " << args.domain.isDefault() << "\n" << std::endl;
}


void DNSSDBrowserApp::onRegistrationDomainFound(const void* sender, const Poco::DNSSD::DNSSDBrowser::DomainEventArgs& args)
{
	std::cout << "Registration Domain Found:\n"
		<< "  Name:      " << printable(args.domain.name()) << "\n"
		<< "  Interface: " << args.domain.networkInterface() << "\n"
		<< "  Default:   " << args.domain.isDefault() << "\n" << std::endl;
}


void DNSSDBrowserApp::onRegistrationDomainRemoved(const void* sender, const Poco::DNSSD::DNSSDBrowser::DomainEventArgs& args)
{
	std::cout << "Registration Domain Removed:\n"
		<< "  Name:      " << printable(args.domain.name()) << "\n"
		<< "  Interface: " << args.domain.networkInterface() << "\n"
		<< "  Default:   " << args.domain.isDefault() << "\n" << std::endl;
}


void DNSSDBrowserApp::onServiceRegistered(const void* sender, const DNSSDResponder::ServiceEventArgs& args)
{
	std::cout << "Service Registered: " << printable(args.service.name()) << std::endl;
}


void DNSSDBrowserApp::onServiceRegistrationFailed(const void* sender, const DNSSDResponder::ErrorEventArgs& args)
{
	std::cerr << "Service Registration Failed: "
		<< args.error.message() << " (" << args.error.code() << ")" << std::endl;
	_registrationFailed = true;
}


int DNSSDBrowserApp::main(const std::vector<std::string>& args)
{
	if (_helpRequested || (_browseTypes.empty() && _registeredService.empty() && !_enumerateDomains))
	{
		displayHelp();
	}
	else
	{
		DNSSDResponder dnssdResponder;

		dnssdResponder.browser().browseError               += Poco::delegate(this, &DNSSDBrowserApp::onError);
		dnssdResponder.browser().resolveError              += Poco::delegate(this, &DNSSDBrowserApp::onError);
		dnssdResponder.browser().serviceFound              += Poco::delegate(this, &DNSSDBrowserApp::onServiceFound);
		dnssdResponder.browser().serviceRemoved            += Poco::delegate(this, &DNSSDBrowserApp::onServiceRemoved);
		dnssdResponder.browser().serviceResolved           += Poco::delegate(this, &DNSSDBrowserApp::onServiceResolved);
		dnssdResponder.browser().browseDomainError         += Poco::delegate(this, &DNSSDBrowserApp::onError);
		dnssdResponder.browser().browseDomainFound         += Poco::delegate(this, &DNSSDBrowserApp::onBrowseDomainFound);
		dnssdResponder.browser().browseDomainRemoved       += Poco::delegate(this, &DNSSDBrowserApp::onBrowseDomainRemoved);
		dnssdResponder.browser().registrationDomainError   += Poco::delegate(this, &DNSSDBrowserApp::onError);
		dnssdResponder.browser().registrationDomainFound   += Poco::delegate(this, &DNSSDBrowserApp::onRegistrationDomainFound);
		dnssdResponder.browser().registrationDomainRemoved += Poco::delegate(this, &DNSSDBrowserApp::onRegistrationDomainRemoved);
		dnssdResponder.browser().hostResolveError          += Poco::delegate(this, &DNSSDBrowserApp::onError);
		dnssdResponder.browser().hostResolved              += Poco::delegate(this, &DNSSDBrowserApp::onHostResolved);
		dnssdResponder.serviceRegistered                   += Poco::delegate(this, &DNSSDBrowserApp::onServiceRegistered);
		dnssdResponder.serviceRegistrationFailed           += Poco::delegate(this, &DNSSDBrowserApp::onServiceRegistrationFailed);

		dnssdResponder.start();

		std::vector<BrowseHandle> browseHandles;
		for (const auto& type: _browseTypes)
		{
			browseHandles.push_back(dnssdResponder.browser().browse(type, _domain, 0, _interface));
		}

		if (_enumerateDomains)
		{
			browseHandles.push_back(dnssdResponder.browser().enumerateBrowseDomains(_interface));
			browseHandles.push_back(dnssdResponder.browser().enumerateRegistrationDomains(_interface));
		}

		ServiceHandle serviceHandle;
		if (!_registeredService.empty())
		{
			Service service(_interface, _name, "", _registeredService, _domain, _host, _port, _properties);
			serviceHandle = dnssdResponder.registerService(service);
		}

		waitForTerminationRequest();

		if (serviceHandle.isValid())
		{
			dnssdResponder.unregisterService(serviceHandle);
			Poco::Thread::sleep(REMOVE_EVENT_DELAY); // allow time for delivery of remove event
		}

		for (auto& browseHandle: browseHandles)
		{
			dnssdResponder.browser().cancel(browseHandle);
		}

		dnssdResponder.stop();

		dnssdResponder.browser().browseError               -= Poco::delegate(this, &DNSSDBrowserApp::onError);
		dnssdResponder.browser().resolveError              -= Poco::delegate(this, &DNSSDBrowserApp::onError);
		dnssdResponder.browser().serviceFound              -= Poco::delegate(this, &DNSSDBrowserApp::onServiceFound);
		dnssdResponder.browser().serviceRemoved            -= Poco::delegate(this, &DNSSDBrowserApp::onServiceRemoved);
		dnssdResponder.browser().serviceResolved           -= Poco::delegate(this, &DNSSDBrowserApp::onServiceResolved);
		dnssdResponder.browser().browseDomainError         -= Poco::delegate(this, &DNSSDBrowserApp::onError);
		dnssdResponder.browser().browseDomainFound         -= Poco::delegate(this, &DNSSDBrowserApp::onBrowseDomainFound);
		dnssdResponder.browser().browseDomainRemoved       -= Poco::delegate(this, &DNSSDBrowserApp::onBrowseDomainRemoved);
		dnssdResponder.browser().registrationDomainError   -= Poco::delegate(this, &DNSSDBrowserApp::onError);
		dnssdResponder.browser().registrationDomainFound   -= Poco::delegate(this, &DNSSDBrowserApp::onRegistrationDomainFound);
		dnssdResponder.browser().registrationDomainRemoved -= Poco::delegate(this, &DNSSDBrowserApp::onRegistrationDomainRemoved);
		dnssdResponder.browser().hostResolveError          -= Poco::delegate(this, &DNSSDBrowserApp::onError);
		dnssdResponder.browser().hostResolved              -= Poco::delegate(this, &DNSSDBrowserApp::onHostResolved);
		dnssdResponder.serviceRegistered                   -= Poco::delegate(this, &DNSSDBrowserApp::onServiceRegistered);
		dnssdResponder.serviceRegistrationFailed           -= Poco::delegate(this, &DNSSDBrowserApp::onServiceRegistrationFailed);
	}

	return _registrationFailed ? Application::EXIT_UNAVAILABLE : Application::EXIT_OK;
}


POCO_SERVER_MAIN(DNSSDBrowserApp)
