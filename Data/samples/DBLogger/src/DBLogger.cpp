//
// DBLogger.cpp
//
// This sample demonstrates how to insert the messages of the SQLChannel of the
// Data library into a database: without a database connection the channel writes
// .sql files to a directory, and the program executes them in a SQLite database.
// The option --demo creates messages.
//
// The name of a file ends with
//   - .sql until the program executes it,
//   - .run while it is executed; it is then deleted,
//   - .err if it failed and its statements were rolled back.
// A file .run that remains after a crash has to be checked by hand, because its
// statements may or may not be in the database.
//
// Copyright (c) 2024, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Data/SQLChannel.h"
#include "Poco/Data/SQLite/Connector.h"
#include "Poco/Data/SQLite/SQLiteException.h"
#include "Poco/Data/Session.h"
#include "Poco/Data/Statement.h"
#include "Poco/Data/Transaction.h"
#include "Poco/Util/HelpFormatter.h"
#include "Poco/Util/Option.h"
#include "Poco/Util/OptionCallback.h"
#include "Poco/Util/OptionSet.h"
#include "Poco/Util/ServerApplication.h"
#include "Poco/AutoPtr.h"
#include "Poco/DirectoryIterator.h"
#include "Poco/Exception.h"
#include "Poco/File.h"
#include "Poco/FileStream.h"
#include "Poco/Logger.h"
#include "Poco/Path.h"
#include "Poco/StreamCopier.h"
#include "Poco/Timer.h"
#include "Poco/Timespan.h"
#include <chrono>
#include <cstddef>
#include <iostream>
#include <set>
#include <string>
#include <thread>


using Poco::Data::Keywords::now;
using Poco::Data::Session;
using Poco::Data::SQLChannel;
using Poco::Data::Transaction;
using Poco::Util::Application;
using Poco::Util::HelpFormatter;
using Poco::Util::Option;
using Poco::Util::OptionCallback;
using Poco::Util::OptionSet;
using Poco::Util::ServerApplication;
using Poco::DirectoryIterator;
using Poco::Logger;
using Poco::Timer;
using Poco::TimerCallback;


class LogInserter
	/// Executes the .sql files of a directory in a database.
{
public:
	static constexpr std::chrono::seconds MIN_FILE_AGE{2};
		/// A file that was changed more recently is left out, because its writer may not be finished.

	static constexpr std::size_t LOCK_TIMEOUT = 5;
		/// Seconds to wait for a locked database, and for one that cannot be opened.

	LogInserter(const std::string& directory, const std::string& connectionString);
	LogInserter(const LogInserter&) = delete;
	LogInserter(LogInserter&&) = delete;
	~LogInserter() = default;

	LogInserter& operator = (const LogInserter&) = delete;
	LogInserter& operator = (LogInserter&&) = delete;

	void onTimer(Timer& timer);
		/// Executes the files, for use with a Poco::Timer.

	void insertFiles();
		/// Executes the files in the order of their names, which begin with the time.
		/// Errors are logged.

	[[nodiscard]] std::size_t inserted() const;
		/// Returns the number of executed files.

private:
	[[nodiscard]] bool insertFile(const std::string& path);
		/// Executes the file in a transaction. Returns false if the database
		/// is locked, and the other files have to wait as well.

	std::string _directory;
	Session     _session;
	std::size_t _inserted = 0;
	Logger&     _logger;
};


LogInserter::LogInserter(const std::string& directory, const std::string& connectionString):
	_directory(directory),
	_session(Poco::Data::SQLite::Connector::KEY, connectionString, LOCK_TIMEOUT),
	_logger(Logger::get("LogInserter"))
{
}


void LogInserter::onTimer(Timer& timer)
{
	insertFiles();
}


void LogInserter::insertFiles()
{
	try
	{
		std::set<std::string> paths;
		const DirectoryIterator end;
		for (DirectoryIterator it(_directory); it != end; ++it)
		{
			if (it.path().getExtension() == "sql" && it->isFile()) paths.insert(it->path());
		}
		for (const auto& path: paths)
		{
			if (!insertFile(path)) break;
		}
	}
	catch (const Poco::Exception& exc)
	{
		_logger.error("Cannot process the files in %s: %s", _directory, exc.displayText());
	}
}


inline std::size_t LogInserter::inserted() const
{
	return _inserted;
}


bool LogInserter::insertFile(const std::string& path)
{
	// SQLite ends a transaction itself if the disk is full or a file contains a COMMIT.
	// The session does not notice this and begins no other transaction until it is opened again.
	// It stays closed if that failed the last time.
	if (_session.isTransaction() || !_session.isConnected()) _session.reconnect();

	Poco::Path newPath(path);
	Poco::File file(path);
	try
	{
		if (!file.getLastModified().isElapsed(Poco::Timespan(MIN_FILE_AGE).totalMicroseconds())) return true;

		// Renamed first, a file is never executed twice, also not by another program.
		file.renameTo(newPath.setExtension("run").toString());
	}
	catch (const Poco::FileNotFoundException&)
	{
		return true; // another program has taken the file
	}

	try
	{
		std::string sql;
		Poco::FileInputStream istr(file.path());
		istr.exceptions(std::ios::badbit); // a read error does not look like the end of the file
		Poco::StreamCopier::copyToString(istr, sql);

		Transaction transaction(_session);
		_session << sql, now;
		transaction.commit();
	}
	catch (const Poco::Data::SQLite::DBLockedException&)
	{
		file.renameTo(path);
		_logger.warning("The database is locked, %s is executed later.", path);
		return false;
	}
	catch (const Poco::Exception& exc)
	{
		file.renameTo(newPath.setExtension("err").toString());
		_logger.error("Cannot execute %s, the file is renamed to .err: %s", path, exc.displayText());
		return true;
	}

	++_inserted;
	file.remove();
	return true;
}


class DBLogger: public ServerApplication
	/// The main application class.
	///
	/// One timer executes the .sql files, another one creates the demo messages.
	/// The database and the directory are set in DBLogger.properties or with
	/// options; --help shows them.
{
public:
	DBLogger();
	~DBLogger() override = default;

protected:
	void initialize(Application& self) override;
	void defineOptions(OptionSet& options) override;
	void handleHelp(const std::string& name, const std::string& value);
	void handleDemo(const std::string& name, const std::string& value);
	void displayHelp();
	void createTable(const std::string& connectionString);
	void onDemoTimer(Timer& timer);
	int main(const ArgVec& args) override;

private:
	static constexpr const char* DEMO_LOGGER = "SQLDemo";
	static constexpr int DEMO_MESSAGES = 100;
	static constexpr long DEMO_INTERVAL_MS = 500;
	static constexpr long SCAN_INTERVAL_MS = 500;

	bool        _helpRequested = false;
	bool        _demoRequested = false;
	std::size_t _created = 0;
};


DBLogger::DBLogger()
{
	Poco::Data::SQLite::Connector::registerConnector();
	SQLChannel::registerChannel();
}


void DBLogger::initialize(Application& self)
{
	if (_helpRequested) return; // the logging configuration creates the directory

	loadConfiguration(); // load default configuration files, if present
	ServerApplication::initialize(self);
}


void DBLogger::defineOptions(OptionSet& options)
{
	ServerApplication::defineOptions(options);

	options.addOption(
		Option("help", "h", "display help information on command line arguments")
			.required(false)
			.repeatable(false)
			.callback(OptionCallback<DBLogger>(this, &DBLogger::handleHelp)));

	options.addOption(
		Option("dir", "d", "directory to scan for .sql files")
			.required(false)
			.repeatable(false)
			.argument("dir")
			.binding("logging.channels.sql.directory"));

	options.addOption(
		Option("constring", "s", "SQLite connection string, the path of the database")
			.required(false)
			.repeatable(false)
			.argument("cstr")
			.binding("DBLogger.constring"));

	options.addOption(
		Option("demo", "m", "create demo messages, and their table if it does not exist")
			.required(false)
			.repeatable(false)
			.callback(OptionCallback<DBLogger>(this, &DBLogger::handleDemo)));
}


void DBLogger::handleHelp(const std::string& name, const std::string& value)
{
	_helpRequested = true;
	displayHelp();
	stopOptionsProcessing();
}


void DBLogger::handleDemo(const std::string& name, const std::string& value)
{
	_demoRequested = true;
}


void DBLogger::displayHelp()
{
	HelpFormatter helpFormatter(options());
	helpFormatter.setCommand(commandName());
	helpFormatter.setUsage("OPTIONS");
	helpFormatter.setHeader("Executes the .sql files of a directory, written by the SQLChannel, in a SQLite database.");
	helpFormatter.format(std::cout);
}


void DBLogger::createTable(const std::string& connectionString)
{
	Session session(Poco::Data::SQLite::Connector::KEY, connectionString, LogInserter::LOCK_TIMEOUT);
	session << "CREATE TABLE IF NOT EXISTS " << config().getString("logging.channels.sql.table")
		<< " (Source VARCHAR, Name VARCHAR, ProcessId INTEGER, Thread VARCHAR,"
		<< " ThreadId INTEGER, Priority INTEGER, Text VARCHAR, DateTime DATETIME)", now;
}


void DBLogger::onDemoTimer(Timer& timer)
{
	Logger& demoLogger = Logger::get(DEMO_LOGGER);
	for (int i = 0; i < DEMO_MESSAGES; ++i)
	{
		demoLogger.debug("%z Informational message", _created);
		++_created;
	}
}


int DBLogger::main(const ArgVec& args)
{
	if (_helpRequested) return Application::EXIT_OK;

	const std::string directory = config().getString("logging.channels.sql.directory");
	const std::string connectionString = config().getString("DBLogger.constring");
	Poco::AutoPtr<SQLChannel> pDemoChannel;
	if (_demoRequested)
	{
		pDemoChannel = Logger::get(DEMO_LOGGER).getChannel().cast<SQLChannel>();
		if (pDemoChannel == nullptr) throw Poco::IllegalStateException("Demo logger without SQLChannel", DEMO_LOGGER);
		createTable(connectionString);
	}

	LogInserter inserter(directory, connectionString);
	Timer insertTimer(0, SCAN_INTERVAL_MS);
	Timer demoTimer(0, DEMO_INTERVAL_MS);
	insertTimer.start(TimerCallback<LogInserter>(inserter, &LogInserter::onTimer));
	if (_demoRequested) demoTimer.start(TimerCallback<DBLogger>(*this, &DBLogger::onDemoTimer));
	logger().information("Executing the .sql files in %s, database %s.", directory, connectionString);

	waitForTerminationRequest();

	logger().information("Executing the files left before the program ends.");
	if (_demoRequested)
	{
		demoTimer.stop();
		pDemoChannel->stop(); // writes the messages left
	}
	insertTimer.stop();
	std::this_thread::sleep_for(LogInserter::MIN_FILE_AGE);
	inserter.insertFiles();
	logger().information("Created %z messages, executed %z files.", _created, inserter.inserted());
	return Application::EXIT_OK;
}


POCO_SERVER_MAIN(DBLogger)
