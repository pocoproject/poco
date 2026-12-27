//
// unzip.cpp
//
// This sample demonstrates the Decompress class.
//
// Copyright (c) 2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Util/Application.h"
#include "Poco/Util/Option.h"
#include "Poco/Util/OptionSet.h"
#include "Poco/Util/HelpFormatter.h"
#include "Poco/Zip/Decompress.h"
#include "Poco/Zip/ZipLocalFileHeader.h"
#include "Poco/Zip/ZipArchive.h"
#include "Poco/Ascii.h"
#include "Poco/Path.h"
#include "Poco/Delegate.h"
#include "Poco/Exception.h"
#include "Poco/FileStream.h"
#include <algorithm>
#include <iostream>
#include <string>
#include <utility>


using Poco::Util::Application;
using Poco::Util::Option;
using Poco::Util::OptionSet;
using Poco::Util::HelpFormatter;
using Poco::Util::OptionCallback;
using Poco::Zip::ZipLocalFileHeader;


class DecompressHandler
{
public:
	DecompressHandler() = default;

	~DecompressHandler() = default;

	void onError(const void*, std::pair<const ZipLocalFileHeader, const std::string>& info)
	{
		Poco::Util::Application::instance().logger().error("ERR: " + printable(info.second));
		_failed = true;
	}

	void onOk(const void*, std::pair<const ZipLocalFileHeader, const Poco::Path>& info)
	{
		Poco::Util::Application::instance().logger().information(
			"OK: " + printable(info.second.toString(Poco::Path::PATH_UNIX)));
	}

	bool failed() const
		/// Returns true if an entry was not extracted.
	{
		return _failed;
	}

	static std::string printable(std::string text)
		/// Returns the text from the archive with its control characters replaced.
	{
		std::replace_if(text.begin(), text.end(),
			[](char c) { return Poco::Ascii::hasProperties(c, Poco::Ascii::ACP_CONTROL); }, '?');
		return text;
	}

private:
	bool _failed = false;
};


class UnzipApp: public Application
	/// Extracts all files of a Zip archive.
	///
	/// Try sample-unzip --help (on Unix platforms) or sample-unzip /help (elsewhere) for
	/// more information.
{
public:
	UnzipApp() = default;

protected:
	void initialize(Application& self) override
	{
		loadConfiguration(); // load default configuration files, if present
		Application::initialize(self);
	}

	void defineOptions(OptionSet& options) override
	{
		Application::defineOptions(options);

		options.addOption(
			Option("help", "h", "display help information on command line arguments")
				.required(false)
				.repeatable(false)
				.callback(OptionCallback<UnzipApp>(this, &UnzipApp::handleHelp)));

		options.addOption(
			Option("file", "f", "specifies the input zip file")
				.required(true)
				.repeatable(false)
				.argument("filename")
				.callback(OptionCallback<UnzipApp>(this, &UnzipApp::handleFile)));
	}

	void handleHelp(const std::string& name, const std::string& value)
	{
		_helpRequested = true;
		displayHelp();
		stopOptionsProcessing();
	}

	void handleFile(const std::string& name, const std::string& value)
	{
		_zipFile = value;
	}

	void displayHelp()
	{
		HelpFormatter helpFormatter(options());
		helpFormatter.setCommand(commandName());
		helpFormatter.setUsage("OPTIONS outdir");
		helpFormatter.setHeader("An application that demonstrates usage of Poco::Zip::Decompress class.");
		helpFormatter.format(std::cout);
	}


	int main(const std::vector<std::string>& args) override
	{
		if (!_helpRequested)
		{
			Poco::Path outputDir;
			if (!args.empty())
				outputDir.parseDirectory(args[0]);

			Poco::FileInputStream in(_zipFile);
			Poco::Zip::Decompress c(in, outputDir);
			// By default, a symbolic link becomes a file.
			// setSymbolicLinkMode(SymbolicLinkMode::CONTAINED) creates the link.
			DecompressHandler handler;
			c.EError += Poco::delegate(&handler, &DecompressHandler::onError);
			c.EOk += Poco::delegate(&handler, &DecompressHandler::onOk);
			try
			{
				c.decompressAllFiles();
			}
			catch (const Poco::Exception& exc)
			{
				// The message can contain the name of an entry.
				logger().error(DecompressHandler::printable(exc.displayText()));
				return Application::EXIT_DATAERR;
			}
			c.EError -= Poco::delegate(&handler, &DecompressHandler::onError);
			c.EOk -= Poco::delegate(&handler, &DecompressHandler::onOk);
			if (handler.failed()) return Application::EXIT_DATAERR;
		}
		return Application::EXIT_OK;
	}

private:
	bool _helpRequested = false;
	std::string _zipFile;
};


POCO_APP_MAIN(UnzipApp)
