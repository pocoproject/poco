//
// HTTPLoadTest.cpp
//
// This sample demonstrates the HTTPClientSession class. It sends requests
// to a server from several threads and prints the response times.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/HTTPClientSession.h"
#include "Poco/Net/HTTPRequest.h"
#include "Poco/Net/HTTPResponse.h"
#include "Poco/Net/HTTPCookie.h"
#include "Poco/Net/NameValueCollection.h"
#include "Poco/Net/NetException.h"
#include "Poco/URI.h"
#include "Poco/Thread.h"
#include "Poco/Mutex.h"
#include "Poco/Runnable.h"
#include "Poco/Stopwatch.h"
#include "Poco/NumberParser.h"
#include "Poco/StreamCopier.h"
#include "Poco/NullStream.h"
#include "Poco/Exception.h"
#include "Poco/Util/Application.h"
#include "Poco/Util/Option.h"
#include "Poco/Util/OptionSet.h"
#include "Poco/Util/HelpFormatter.h"
#include <cstddef>
#include <iostream>
#include <memory>
#include <vector>


using Poco::Net::HTTPClientSession;
using Poco::Net::HTTPRequest;
using Poco::Net::HTTPResponse;
using Poco::Net::HTTPMessage;
using Poco::Net::HTTPCookie;
using Poco::Net::NameValueCollection;
using Poco::Util::Application;
using Poco::Util::Option;
using Poco::Util::OptionSet;
using Poco::Util::HelpFormatter;
using Poco::Thread;
using Poco::FastMutex;
using Poco::Runnable;
using Poco::Stopwatch;
using Poco::NumberParser;
using Poco::URI;
using Poco::Exception;
using Poco::StreamCopier;
using Poco::NullOutputStream;


class HTTPClient : public Runnable
	/// Sends the requests of one thread and measures the response times.
{
public:
	HTTPClient(const URI& uri, int repetitions, bool cookies=false, bool verbose=false);
	~HTTPClient() override = default;
	void run() override;

	static void printStats(const std::string& uri, int repetitions, int success, Poco::UInt64 usec,
		Poco::UInt64 elapsed);
		/// Prints the statistics. The parameter usec is the sum of the response
		/// times of the successful requests, elapsed the duration of all requests,
		/// both in microseconds.

	static int totalAttempts();
	static Poco::UInt64 totalMicroseconds();
	static int totalSuccessCount();

private:
	URI _uri;
	bool _verbose;
	bool _cookies;
	int _repetitions;
	Poco::UInt64 _usec = 0;
	int _success = 0;
	static int _gRepetitions;
	static Poco::UInt64 _gUsec;
	static int _gSuccess;
	static FastMutex _mutex;
};


HTTPClient::HTTPClient(const URI& uri, int repetitions, bool cookies, bool verbose):
  _uri(uri),
  _verbose(verbose),
  _cookies(cookies),
  _repetitions(repetitions)
{
	_gRepetitions += _repetitions;
}


void HTTPClient::run()
{
	Stopwatch total;
	total.start();
	Stopwatch sw;
	std::vector<HTTPCookie> cookies;

	for (int i = 0; i < _repetitions; ++i)
	{
		try
		{
			int usec = 0;
			std::string path(_uri.getPathAndQuery());
			if (path.empty()) path = "/";

			HTTPClientSession session(_uri.getHost(), _uri.getPort());
			HTTPRequest req(HTTPRequest::HTTP_GET, path, HTTPMessage::HTTP_1_1);

			if (_cookies && !cookies.empty())
			{
				NameValueCollection nvc;
				for (const auto& cookie: cookies)
					nvc.add(cookie.getName(), cookie.getValue());

				req.setCookies(nvc);
			}

			HTTPResponse res;
			sw.restart();
			session.sendRequest(req);
			std::istream& rs = session.receiveResponse(res);
			NullOutputStream nos;
			StreamCopier::copyStream(rs, nos);
			sw.stop();
			// A response that does not announce its length ends with the connection.
			const bool hasLength = res.hasContentLength() || res.getChunkedTransferEncoding();
			if (rs.bad() || (hasLength && !session.responseComplete()))
				throw Poco::Net::NetException("The response may be incomplete", _uri.toString());
			if (_cookies) res.getCookies(cookies);
			usec = static_cast<int>(sw.elapsed());

			if (_verbose)
			{
				FastMutex::ScopedLock lock(_mutex);
				std::cout
				<< _uri.toString() << ' ' << res.getStatus() << ' ' << res.getReason()
				<< ' ' << usec/1000.0 << "ms" << std::endl;
			}

			if (res.getStatus() == HTTPResponse::HTTP_OK)
			{
				++_success;
				_usec += usec;
			}
		}
		catch (Exception& exc)
		{
			FastMutex::ScopedLock lock(_mutex);
			std::cerr << exc.displayText() << std::endl;
		}
	}

	{
		FastMutex::ScopedLock lock(_mutex);
		_gSuccess += _success;
		_gUsec += _usec;
	}
	if (_verbose)
		printStats(_uri.toString(), _repetitions, _success, _usec, total.elapsed());
}


FastMutex HTTPClient::_mutex;
int HTTPClient::_gRepetitions;
Poco::UInt64 HTTPClient::_gUsec;
int HTTPClient::_gSuccess;


int HTTPClient::totalAttempts()
{
	return _gRepetitions;
}


Poco::UInt64 HTTPClient::totalMicroseconds()
{
	return _gUsec;
}


int HTTPClient::totalSuccessCount()
{
	return _gSuccess;
}


void HTTPClient::printStats(const std::string& uri, int repetitions, int success, Poco::UInt64 usec,
	Poco::UInt64 elapsed)
{
	FastMutex::ScopedLock lock(_mutex);

	std::cout << std::endl << "--------------" << std::endl
		<< "Statistics for " << uri << std::endl << "--------------"
		<< std::endl
		<< repetitions << " attempts, " << success << " successful";
	if (success > 0)
	{
		std::cout << " ("
			<< (static_cast<float>(success) / static_cast<float>(repetitions)) * 100.0 << "%)" << std::endl
			<< "Avg response time: " << (static_cast<float>(usec) / static_cast<float>(success)) / 1000.0
			<< "ms, " << std::endl
			<< "Avg requests/second handled: "
			<< (static_cast<float>(success) / (static_cast<float>(elapsed) / 1000000.0));
	}
	std::cout << std::endl
		<< "Total time: " << static_cast<float>(elapsed) / 1000000.0 << std::endl;
}


class HTTPLoadTest: public Application
	/// The main application class. It starts a HTTPClient in every
	/// thread and prints the statistics of all requests.
	///
	/// Try HTTPLoadTest --help (on Unix platforms) or HTTPLoadTest /help (elsewhere) for
	/// more information.
{
public:
	HTTPLoadTest() = default;

protected:
	void initialize(Application& self) override;
	void defineOptions(OptionSet& options) override;
	void handleOption(const std::string& name, const std::string& value) override;
	void displayHelp();
	int main(const std::vector<std::string>& args) override;

private:
	bool _helpRequested = false;
	bool _verbose = false;
	bool _cookies = false;
	std::string _uri;
	int _repetitions = 1;
	int _threads = 1;
};


void HTTPLoadTest::initialize(Application& self)
{
	loadConfiguration(); // load default configuration files, if present
	Application::initialize(self);
}


void HTTPLoadTest::defineOptions(OptionSet& options)
{
	Application::defineOptions(options);

	options.addOption(
		Option("help", "h", "display help information on command line arguments")
			.required(false)
			.repeatable(false));

	options.addOption(
		Option("verbose", "v", "display messages on stdout")
			.required(false)
			.repeatable(false));

	options.addOption(
		Option("cookies", "c", "resend cookies")
			.required(false)
			.repeatable(false));

	options.addOption(
		Option("uri", "u", "HTTP URI")
			.required(true)
			.repeatable(false)
			.argument("uri"));

	options.addOption(
		Option("repetitions", "r", "fetch repetitions")
			.required(false)
			.repeatable(false)
			.argument("repetitions"));

	options.addOption(
		Option("threads", "t", "thread count")
			.required(false)
			.repeatable(false)
			.argument("threads"));
}


void HTTPLoadTest::handleOption(const std::string& name, const std::string& value)
{
	Application::handleOption(name, value);

	if (name == "help")
	{
		_helpRequested = true;
		stopOptionsProcessing();
	}
	else if (name == "verbose")
		_verbose = true;
	else if (name == "cookies")
		_cookies = true;
	else if (name == "uri")
		_uri = value;
	else if (name == "repetitions")
		_repetitions = NumberParser::parse(value);
	else if (name == "threads")
		_threads = NumberParser::parse(value);
}


void HTTPLoadTest::displayHelp()
{
	HelpFormatter helpFormatter(options());
	helpFormatter.setCommand(commandName());
	helpFormatter.setUsage("OPTIONS");
	helpFormatter.setHeader("Sends HTTP GET requests from one or more threads and prints the response times.");
	helpFormatter.format(std::cout);
}


int HTTPLoadTest::main(const std::vector<std::string>& args)
{
	if (_helpRequested)
	{
		displayHelp();
	}
	else
	{
		URI uri(_uri);
		if (uri.getScheme() != "http" || uri.getHost().empty())
		{
			std::cerr << "Not an http URI with a host: " << _uri << std::endl;
			return Application::EXIT_USAGE;
		}

		std::vector<std::unique_ptr<HTTPClient>> clients;
		std::vector<std::unique_ptr<Thread>> threads;
		std::size_t started = 0;

		Stopwatch sw;
		sw.start();
		try
		{
			for (int i = 0; i < _threads; ++i)
			{
				clients.push_back(std::make_unique<HTTPClient>(uri, _repetitions, _cookies, _verbose));
				threads.push_back(std::make_unique<Thread>(_uri));
				threads.back()->start(*clients.back());
				++started;
			}
		}
		catch (...)
		{
			// The threads use the clients until they end.
			for (std::size_t i = 0; i < started; ++i) threads[i]->join();
			throw;
		}

		for (const auto& pThread: threads)
		{
			pThread->join();
		}
		sw.stop();

		HTTPClient::printStats(_uri, HTTPClient::totalAttempts(), HTTPClient::totalSuccessCount(),
			HTTPClient::totalMicroseconds(), sw.elapsed());
		if (HTTPClient::totalSuccessCount() == 0) return Application::EXIT_SOFTWARE;
	}

	return Application::EXIT_OK;
}


POCO_APP_MAIN(HTTPLoadTest)
