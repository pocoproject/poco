//
// zip.cpp
//
// This sample demonstrates the Compress class.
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
#include "Poco/Zip/Compress.h"
#include "Poco/Zip/ZipCommon.h"
#include "Poco/Zip/ZipLocalFileHeader.h"
#include "Poco/Path.h"
#include "Poco/File.h"
#include "Poco/Delegate.h"
#include "Poco/Exception.h"
#include "Poco/FileStream.h"
#include <algorithm>
#include <filesystem>
#include <iostream>
#include <set>
#include <string>


using Poco::Util::Application;
using Poco::Util::Option;
using Poco::Util::OptionSet;
using Poco::Util::HelpFormatter;
using Poco::Util::OptionCallback;


class ZipApp: public Application
	/// Compresses files and directories to a Zip archive.
	///
	/// Try sample-zip --help (on Unix platforms) or sample-zip /help (elsewhere) for
	/// more information.
{
public:
	ZipApp() = default;

protected:
	void initialize(Application& self) override;
	void defineOptions(OptionSet& options) override;
	void handleHelp(const std::string& name, const std::string& value);
	void handleFile(const std::string& name, const std::string& value);
	void displayHelp();
	void onDone(const void*, const Poco::Zip::ZipLocalFileHeader& hdr);
	static std::filesystem::path canonicalPath(const std::string& path);
		/// Returns the absolute path without symbolic links of a path in UTF-8, which need not exist.

	void checkOutputFile(const std::vector<std::string>& args) const;
		/// Throws an InvalidArgumentException if the archive would be one of its own input files.

	int main(const std::vector<std::string>& args) override;

private:
	bool _helpRequested = false;
	std::string _outFile;
	std::set<std::string> _entryNames;
	bool _duplicateEntry = false;
};


void ZipApp::initialize(Application& self)
{
	loadConfiguration(); // load default configuration files, if present
	Application::initialize(self);
}


void ZipApp::defineOptions(OptionSet& options)
{
	Application::defineOptions(options);

	options.addOption(
		Option("help", "h", "display help information on command line arguments")
			.required(false)
			.repeatable(false)
			.callback(OptionCallback<ZipApp>(this, &ZipApp::handleHelp)));

	options.addOption(
		Option("file", "f", "specifies the output zip file")
			.required(true)
			.repeatable(false)
			.argument("filename")
			.callback(OptionCallback<ZipApp>(this, &ZipApp::handleFile)));
}


void ZipApp::handleHelp(const std::string& name, const std::string& value)
{
	_helpRequested = true;
	displayHelp();
	stopOptionsProcessing();
}


void ZipApp::handleFile(const std::string& name, const std::string& value)
{
	_outFile = value;
}


void ZipApp::displayHelp()
{
	HelpFormatter helpFormatter(options());
	helpFormatter.setCommand(commandName());
	helpFormatter.setUsage("OPTIONS <set of input files>");
	helpFormatter.setHeader("An application that demonstrates usage of Poco::Zip::Compress class.");
	helpFormatter.format(std::cout);
}


void ZipApp::onDone(const void*, const Poco::Zip::ZipLocalFileHeader& hdr)
{
	if (_entryNames.insert(hdr.getFileName()).second)
	{
		logger().information("DONE: " + hdr.getFileName());
	}
	else
	{
		logger().error("Duplicate entry name, only the first file is in the archive: " + hdr.getFileName());
		_duplicateEntry = true;
	}
}


std::filesystem::path ZipApp::canonicalPath(const std::string& path)
{
	return std::filesystem::weakly_canonical(std::filesystem::absolute(std::u8string(path.begin(), path.end())));
}


void ZipApp::checkOutputFile(const std::vector<std::string>& args) const
{
	const std::filesystem::path outPath = canonicalPath(_outFile);
	for (const auto& arg: args)
	{
		const std::filesystem::path inPath = canonicalPath(arg);
		if (std::ranges::mismatch(inPath, outPath).in1 == inPath.end())
			throw Poco::InvalidArgumentException("Output file " + _outFile + " is part of the input " + arg);
	}
}


int ZipApp::main(const std::vector<std::string>& args)
{
	int rc = Application::EXIT_OK;
	if (!_helpRequested)
	{
		if (args.empty())
		{
			logger().warning("No input files specified for compression");
			rc = Application::EXIT_USAGE;
		}
		else
		{
			checkOutputFile(args);
			Poco::FileOutputStream out(_outFile);
			Poco::Zip::Compress c(out, true);
			// setPreserveSymbolicLinks() and setPreserveUnixMode() keep the symbolic links and the permissions.
			c.EDone += Poco::delegate(this, &ZipApp::onDone);
			for (const auto& arg: args)
			{
				// no WILDCARD support!
				Poco::File aFile(arg);
				if (!aFile.exists())
				{
					logger().error("File not found: " + arg);
					rc = Application::EXIT_NOINPUT;
				}
				else
				{
					Poco::Path anEntry(arg);
					if (aFile.isDirectory())
					{
						anEntry.makeDirectory();
						c.addRecursive(anEntry, Poco::Zip::ZipCommon::CL_MAXIMUM, (args.size() == 1)); // add root if we have more than one entry
					}
					else
					{
						anEntry.makeFile();
						// An absolute path or a path with ".." is not a valid entry name.
						const std::string entryName = anEntry.toString(Poco::Path::PATH_UNIX);
						const bool valid = Poco::Zip::ZipCommon::isValidPath(entryName);
						c.addFile(anEntry, valid ? anEntry : Poco::Path(anEntry.getFileName()));
					}
				}
			}
			c.close();
			c.EDone -= Poco::delegate(this, &ZipApp::onDone);
			out.close();
			if (!out.good()) throw Poco::WriteFileException(_outFile);
			if (_duplicateEntry) rc = Application::EXIT_DATAERR;
		}
	}
	return rc;
}


POCO_APP_MAIN(ZipApp)
