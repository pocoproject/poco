//
// un7zip.cpp
//
// This sample demonstrates the Archive class.
//
// Copyright (c) 2014, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/SevenZip/Archive.h"
#include "Poco/Util/Application.h"
#include "Poco/Util/Option.h"
#include "Poco/Util/OptionSet.h"
#include "Poco/Util/HelpFormatter.h"
#include "Poco/Ascii.h"
#include "Poco/DateTimeFormatter.h"
#include "Poco/DateTimeFormat.h"
#include "Poco/Delegate.h"
#include <algorithm>
#include <iostream>
#include <iomanip>


using Poco::Util::Application;
using Poco::Util::Option;
using Poco::Util::OptionSet;
using Poco::Util::HelpFormatter;
using Poco::Util::OptionCallback;


class Un7zipApp: public Application
{
public:
	Un7zipApp() = default;

protected:
	void initialize(Application& self) override;
	void defineOptions(OptionSet& options) override;
	void handleHelp(const std::string& name, const std::string& value);
	void handleOutput(const std::string& name, const std::string& value);
	void handleList(const std::string& name, const std::string& value);
	void handleExtract(const std::string& name, const std::string& value);
	void displayHelp();
	static std::string printable(std::string text);
		/// Returns the text from the archive with its control characters replaced.

	void onExtracted(const Poco::SevenZip::Archive::ExtractedEventArgs& args);
	void onFailed(const Poco::SevenZip::Archive::FailedEventArgs& args);
	int main(const std::vector<std::string>& args) override;

private:
	bool _helpRequested = false;
	std::string _outputPath;
	std::string _extractFile;
	bool _list = false;
	bool _extract = false;
	bool _failed = false;
};


void Un7zipApp::initialize(Application& self)
{
	loadConfiguration(); // load default configuration files, if present
	Application::initialize(self);
}


void Un7zipApp::defineOptions(OptionSet& options)
{
	Application::defineOptions(options);

	options.addOption(
		Option("help", "h", "Display help information on command line arguments.")
			.required(false)
			.repeatable(false)
			.callback(OptionCallback<Un7zipApp>(this, &Un7zipApp::handleHelp)));

	options.addOption(
		Option("output", "o", "Specify base directory for extracted files.")
			.required(false)
			.repeatable(false)
			.argument("path")
			.callback(OptionCallback<Un7zipApp>(this, &Un7zipApp::handleOutput)));

	options.addOption(
		Option("list", "l", "List files and directories in archive.")
			.required(false)
			.repeatable(false)
			.callback(OptionCallback<Un7zipApp>(this, &Un7zipApp::handleList)));

	options.addOption(
		Option("extract", "x", "Extract single file or entire archive.")
			.required(false)
			.repeatable(false)
			.argument("file", false)
			.callback(OptionCallback<Un7zipApp>(this, &Un7zipApp::handleExtract)));
}


void Un7zipApp::handleHelp(const std::string& name, const std::string& value)
{
	_helpRequested = true;
	displayHelp();
	stopOptionsProcessing();
}


void Un7zipApp::handleOutput(const std::string& name, const std::string& value)
{
	_outputPath = value;
}


void Un7zipApp::handleList(const std::string& name, const std::string& value)
{
	_list = true;
}


void Un7zipApp::handleExtract(const std::string& name, const std::string& value)
{
	_extract = true;
	_extractFile = value;
}


void Un7zipApp::displayHelp()
{
	HelpFormatter helpFormatter(options());
	helpFormatter.setCommand(commandName());
	helpFormatter.setUsage("OPTIONS archive");
	helpFormatter.setHeader("An application that demonstrates usage of Poco::SevenZip::Archive.");
	helpFormatter.format(std::cout);
}


std::string Un7zipApp::printable(std::string text)
{
	std::replace_if(text.begin(), text.end(),
		[](char c) { return Poco::Ascii::hasProperties(c, Poco::Ascii::ACP_CONTROL); }, '?');
	return text;
}


void Un7zipApp::onExtracted(const Poco::SevenZip::Archive::ExtractedEventArgs& args)
{
	std::cout << "Extracted: " << printable(args.entry.path())
		<< " ===> " << printable(args.extractedPath) << std::endl;
}


void Un7zipApp::onFailed(const Poco::SevenZip::Archive::FailedEventArgs& args)
{
	std::cerr << "Failed: " << printable(args.entry.path())
		<< ": " << printable(args.pException->displayText()) << std::endl;
	_failed = true;
}


int Un7zipApp::main(const std::vector<std::string>& args)
{
	if (!_helpRequested)
	{
		if (args.empty() || (!_list && !_extract))
		{
			displayHelp();
			return Application::EXIT_USAGE;
		}

		Poco::SevenZip::Archive archive(args[0]);

		if (_list)
		{
			for (const auto& entry: archive)
			{
				std::cout
					<< (entry.isFile() ? '-' : 'd')
					<< " "
					<< Poco::DateTimeFormatter::format(entry.lastModified(), Poco::DateTimeFormat::SORTABLE_FORMAT)
					<< " "
					<< std::setw(12) << entry.size()
					<< " "
					<< printable(entry.path())
					<< std::endl;
			}
		}

		if (_extract)
		{
			archive.extracted += Poco::delegate(this, &Un7zipApp::onExtracted);
			archive.failed += Poco::delegate(this, &Un7zipApp::onFailed);

			if (_extractFile.empty())
			{
				archive.extract(_outputPath);
				if (_failed) return Application::EXIT_SOFTWARE;
			}
			else
			{
				bool found = false;
				for (const auto& entry: archive)
				{
					if (entry.path() == _extractFile)
					{
						found = true;
						onExtracted({entry, archive.extract(entry, _outputPath)});
					}
				}
				if (!found)
				{
					std::cerr << "Not found in the archive: " << _extractFile << std::endl;
					return Application::EXIT_DATAERR;
				}
			}
		}
	}
	return Application::EXIT_OK;
}


POCO_APP_MAIN(Un7zipApp)
