//
// MemoryDBBrowser.cpp
//
// A web console for a Poco::Data::SQLite::MemoryDB, and a worked example of
// Poco::Data::SQLite::MemoryDBInspector.
//
// This process OWNS the store it serves - that is the only sound arrangement.
// A MemoryDB's data lives in its owner's memory, so a second process could see
// nothing but flushed shard files, and merely holding one of those open blocks
// the owner's atomic rename and defers its flushes. An inspector belongs to
// whoever owns the database; that is what this sample demonstrates, and what
// lets a service expose its own store the same way.
//
// The interesting part is not the HTTP: it is Store below, which is deliberately
// written to show MemoryDBInspector's three-group threading contract, since
// getting that wrong is the one way to misuse the class.
//
// The database directory comes from the command line (--db=DIR) or from
// MemoryDBBrowser.properties (memorydb.directory); everything else - bind
// address, port, webroot, row cap, write policy - is configurable the same way.
//
// HTTP is served by Poco::Net::HTTPReactorServer: idle keep-alive connections
// sit in a PollSet instead of pinning a thread, so several open browser tabs
// cost almost nothing. The request handlers run in a pool of handler threads, so
// a long query does not hold a reactor thread. Several of them can be inside
// Store at once, which is exactly why Store has a mutex.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0


#include "Poco/Data/SQLite/MemoryDB.h"
#include "Poco/Data/SQLite/MemoryDBInspector.h"
#include "Poco/Net/HTTPReactorServer.h"
#include "Poco/Net/HTTPRequest.h"
#include "Poco/Net/HTTPRequestHandler.h"
#include "Poco/Net/HTTPRequestHandlerFactory.h"
#include "Poco/Net/HTTPServerParams.h"
#include "Poco/Net/HTTPServerRequest.h"
#include "Poco/Net/HTTPServerResponse.h"
#include "Poco/Net/IPAddress.h"
#include "Poco/Net/MediaType.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/JSON/Object.h"
#include "Poco/JSON/Parser.h"
#include "Poco/Util/HelpFormatter.h"
#include "Poco/Util/Option.h"
#include "Poco/Util/OptionSet.h"
#include "Poco/Util/ServerApplication.h"
#include "Poco/Ascii.h"
#include "Poco/Exception.h"
#include "Poco/File.h"
#include "Poco/JSONString.h"
#include "Poco/Mutex.h"
#include "Poco/Path.h"
#include "Poco/String.h"
#include "Poco/URI.h"
#include <algorithm>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>


using Poco::Data::SQLite::MemoryDB;
using Poco::Data::SQLite::MemoryDBInspector;


namespace
{


[[nodiscard]] std::string mimeType(const std::string& path)
{
	const auto pos = path.find_last_of('.');
	if (pos == std::string::npos) return "application/octet-stream";
	static const std::unordered_map<std::string, std::string> map = {
		{".html", "text/html; charset=utf-8"},
		{".js",   "application/javascript; charset=utf-8"},
		{".css",  "text/css; charset=utf-8"},
		{".json", "application/json; charset=utf-8"},
		{".svg",  "image/svg+xml"},
		{".png",  "image/png"},
		{".ico",  "image/x-icon"},
		{".txt",  "text/plain; charset=utf-8"},
	};
	const auto it = map.find(path.substr(pos));
	return it != map.end() ? it->second : std::string("application/octet-stream");
}


[[nodiscard]] bool isServerHost(const std::string& host, const std::string& address)
	/// Returns true if the Host header of a request names the configured address,
	/// localhost or a loopback address. The port is not compared.
	///
	/// A web page on another site can lead its own host name to this server and
	/// read the answers, but the browser sends that name in the Host header.
{
	Poco::URI uri;
	try
	{
		uri.setAuthority(host);
	}
	catch (const Poco::Exception&)
	{
		return false;
	}

	const std::string& name = uri.getHost();
	Poco::Net::IPAddress ip;
	return Poco::icompare(name, address) == 0 || Poco::icompare(name, "localhost") == 0 ||
		(Poco::Net::IPAddress::tryParse(name, ip) && ip.isLoopback());
}


void sendJSON(Poco::Net::HTTPServerResponse& response, const std::string& body,
	Poco::Net::HTTPResponse::HTTPStatus status = Poco::Net::HTTPResponse::HTTP_OK)
{
	response.setStatusAndReason(status);
	response.setContentType("application/json; charset=utf-8");
	response.set("Cache-Control", "no-store");
	response.setContentLength(static_cast<std::streamsize>(body.size()));
	response.send().write(body.data(), static_cast<std::streamsize>(body.size()));
}


void sendError(Poco::Net::HTTPServerResponse& response, const std::string& message,
	Poco::Net::HTTPResponse::HTTPStatus status)
{
	std::ostringstream os;
	os << "{\"ok\":false,\"error\":";
	Poco::toJSON(message, os, Poco::JSON_WRAP_STRINGS);
	os << '}';
	sendJSON(response, os.str(), status);
}


class Store
	/// Owns the MemoryDB and an inspector over it, and shows how an owner is meant
	/// to honour MemoryDBInspector's threading contract. Each method below is
	/// annotated with the group it belongs to; the differences between them are
	/// the whole point of this class.
{
public:
	Store(const std::string& dir, const MemoryDB::Options& options,
		MemoryDBInspector::SQLPolicy policy, std::size_t maxRows);

	std::string statusJSON();
		/// Group A: no lock at all. status() runs no SQL - it reads MemoryDB's own
		/// thread-safe accessors and walks the directory - so a browser polling
		/// this never contends with a writer.

	std::string schemaJSON();
		/// Group B: gather under the lock, serialize outside it.

	std::string rowCountJSON(const std::string& database, const std::string& table);
		/// Group B. An exact count reads the whole table, so it is made for one
		/// table on demand and not for every table of the schema.

	std::string queryJSON(const std::string& sql);
		/// Group B, and the reason the API hands back a struct rather than a
		/// string: formatting a 500-row grid is pure string work and has no
		/// business happening while a writer waits for the lock.

	std::string actionJSON(const std::string& action, Poco::UInt32 shardId,
		const std::string& table);
		/// Group C: deliberately NOT under _mutex. perform("flush") holds
		/// MemoryDB's _flushMutex across the whole of the file IO, so taking the
		/// session lock here would stall every reader and writer for the duration.

private:
	Poco::FastMutex   _mutex;   // serialises Session access, as any owner must
	MemoryDB          _db;
	MemoryDBInspector _inspector;
};


Store::Store(const std::string& dir, const MemoryDB::Options& options,
	MemoryDBInspector::SQLPolicy policy, std::size_t maxRows):
	_db(dir, options),
	_inspector(_db, policy)
{
	_inspector.setMaxRows(maxRows);
}


std::string Store::statusJSON()
{
	std::ostringstream os;
	_inspector.writeStatusJSON(os);
	return os.str();
}


std::string Store::schemaJSON()
{
	MemoryDBInspector::Schema schema;
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		schema = _inspector.schema(MemoryDBInspector::RowCounts::OMIT);
	}
	std::ostringstream os;
	MemoryDBInspector::writeJSON(os, schema);
	return os.str();
}


std::string Store::rowCountJSON(const std::string& database, const std::string& table)
{
	MemoryDBInspector::RowCount rowCount;
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		rowCount = _inspector.rowCount(database, table);
	}
	std::ostringstream os;
	MemoryDBInspector::writeJSON(os, rowCount);
	return os.str();
}


std::string Store::queryJSON(const std::string& sql)
{
	MemoryDBInspector::QueryResult result;
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		result = _inspector.query(sql);
	}
	std::ostringstream os;
	MemoryDBInspector::writeJSON(os, result);
	return os.str();
}


std::string Store::actionJSON(const std::string& action, Poco::UInt32 shardId,
	const std::string& table)
{
	std::ostringstream os;
	_inspector.writeActionJSON(os, action, shardId, table);
	return os.str();
}


class ApiHandler: public Poco::Net::HTTPRequestHandler
	/// GET /api/status, GET /api/schema, POST /api/rowcount, POST /api/query,
	/// POST /api/action.
{
public:
	ApiHandler(Store& store, std::string path);

	void handleRequest(Poco::Net::HTTPServerRequest& request,
		Poco::Net::HTTPServerResponse& response) override;

private:
	Store&      _store;
	std::string _path;
};


ApiHandler::ApiHandler(Store& store, std::string path): _store(store), _path(std::move(path))
{
}


void ApiHandler::handleRequest(Poco::Net::HTTPServerRequest& request,
	Poco::Net::HTTPServerResponse& response)
{
	try
	{
		const bool isPost = request.getMethod() == Poco::Net::HTTPRequest::HTTP_POST;
		// A web page on another site can send a POST of another type without
		// asking the server first.
		if (isPost && !Poco::Net::MediaType(request.getContentType()).matches("application", "json"))
		{
			sendError(response, "application/json required",
				Poco::Net::HTTPResponse::HTTP_UNSUPPORTED_MEDIA_TYPE);
			return;
		}

		if (_path == "/api/status") { sendJSON(response, _store.statusJSON()); return; }
		if (_path == "/api/schema") { sendJSON(response, _store.schemaJSON()); return; }

		if (!isPost)
		{
			sendError(response, "POST required", Poco::Net::HTTPResponse::HTTP_METHOD_NOT_ALLOWED);
			return;
		}

		// Poco::JSON parses the request body; the inspector writes the responses.
		Poco::JSON::Parser parser;
		Poco::JSON::Object::Ptr body =
			parser.parse(request.stream()).extract<Poco::JSON::Object::Ptr>();

		if (_path == "/api/query")
		{
			const std::string sql = Poco::trim(body->optValue<std::string>("sql", ""));
			if (sql.empty())
			{
				sendError(response, "empty sql", Poco::Net::HTTPResponse::HTTP_BAD_REQUEST);
				return;
			}
			sendJSON(response, _store.queryJSON(sql));
			return;
		}

		if (_path == "/api/rowcount")
		{
			sendJSON(response, _store.rowCountJSON(
				body->optValue<std::string>("database", "main"),
				body->optValue<std::string>("table", "")));
			return;
		}

		if (_path == "/api/action")
		{
			// getValue() throws for an id that is out of range, optValue() would
			// return the default.
			sendJSON(response, _store.actionJSON(
				body->optValue<std::string>("action", ""),
				body->has("shardId") ? body->getValue<Poco::UInt32>("shardId") : 0,
				body->optValue<std::string>("table", "")));
			return;
		}

		sendError(response, "not found", Poco::Net::HTTPResponse::HTTP_NOT_FOUND);
	}
	catch (const Poco::Exception& exc)
	{
		sendError(response, exc.displayText(), Poco::Net::HTTPResponse::HTTP_BAD_REQUEST);
	}
}


class StaticFileHandler: public Poco::Net::HTTPRequestHandler
	/// Serves the web UI out of the webroot directory. Files are re-read per
	/// request and sent with Cache-Control: no-store, so editing the UI on a
	/// deployed box takes effect on reload.
{
public:
	StaticFileHandler(std::string webroot, std::string relpath);

	void handleRequest(Poco::Net::HTTPServerRequest&,
		Poco::Net::HTTPServerResponse& response) override;

private:
	std::string _webroot;
	std::string _relpath;
};


StaticFileHandler::StaticFileHandler(std::string webroot, std::string relpath):
	_webroot(std::move(webroot)), _relpath(std::move(relpath))
{
}


void StaticFileHandler::handleRequest(Poco::Net::HTTPServerRequest&,
	Poco::Net::HTTPServerResponse& response)
{
	if (_relpath.empty() || _relpath == "/") _relpath = "/index.html";
	if (_relpath.find("..") != std::string::npos)
	{
		response.setStatusAndReason(Poco::Net::HTTPResponse::HTTP_BAD_REQUEST);
		response.setContentLength(0);
		response.send();
		return;
	}

	Poco::Path path(_webroot);
	path.append(Poco::Path(_relpath, Poco::Path::PATH_UNIX));
	std::string full = path.toString();

	Poco::File file(full);
	if (!file.exists() || !file.isFile())
	{
		std::replace_if(full.begin(), full.end(),
			[](char c) { return Poco::Ascii::hasProperties(c, Poco::Ascii::ACP_CONTROL); }, '?');
		Poco::Util::Application::instance().logger().information("File not found: %s", full);

		response.setStatusAndReason(Poco::Net::HTTPResponse::HTTP_NOT_FOUND);
		response.setContentType("text/plain; charset=utf-8");
		const std::string body = "Not found: " + _relpath;
		response.setContentLength(static_cast<std::streamsize>(body.size()));
		response.send().write(body.data(), static_cast<std::streamsize>(body.size()));
		return;
	}

	response.set("Cache-Control", "no-store");
	response.sendFile(full, mimeType(full));
}


class ForbiddenHandler: public Poco::Net::HTTPRequestHandler
	/// Refuses a request whose Host header does not name this server.
{
public:
	void handleRequest(Poco::Net::HTTPServerRequest&,
		Poco::Net::HTTPServerResponse& response) override;
};


void ForbiddenHandler::handleRequest(Poco::Net::HTTPServerRequest&,
	Poco::Net::HTTPServerResponse& response)
{
	sendError(response, "unknown host", Poco::Net::HTTPResponse::HTTP_FORBIDDEN);
}


class HandlerFactory: public Poco::Net::HTTPRequestHandlerFactory
{
public:
	HandlerFactory(Store& store, std::string webroot, std::string address);

	Poco::Net::HTTPRequestHandler* createRequestHandler(
		const Poco::Net::HTTPServerRequest& request) override;

private:
	Store&      _store;
	std::string _webroot;
	std::string _address;
};


HandlerFactory::HandlerFactory(Store& store, std::string webroot, std::string address):
	_store(store), _webroot(std::move(webroot)), _address(std::move(address))
{
}


Poco::Net::HTTPRequestHandler* HandlerFactory::createRequestHandler(
	const Poco::Net::HTTPServerRequest& request)
{
	if (!isServerHost(request.get(Poco::Net::HTTPRequest::HOST, ""), _address)) return new ForbiddenHandler;

	Poco::URI uri;
	try { uri = Poco::URI(request.getURI()); } catch (...) { uri = Poco::URI("/"); }
	const std::string& path = uri.getPath();

	if (path.starts_with("/api/")) return new ApiHandler(_store, path);
	return new StaticFileHandler(_webroot, path == "/" ? "/index.html" : path);
}


} // namespace


class MemoryDBBrowser: public Poco::Util::ServerApplication
{
public:
	MemoryDBBrowser() = default;

protected:
	void initialize(Application& self) override;
	void defineOptions(Poco::Util::OptionSet& options) override;
	void handleOption(const std::string& name, const std::string& value) override;
	int main(const std::vector<std::string>& args) override;

private:
	std::string resolveWebroot() const;
		/// Configured value wins, then webui/ next to the executable (what CMake
		/// stages, and what a deployment copies alongside the binary), then webui/
		/// under the working directory.

	void displayHelp() const;

	static constexpr Poco::UInt16 DEFAULT_PORT = 9880;
	static constexpr int REACTOR_THREADS = 4;
	static constexpr int HANDLER_THREADS = 4;

	bool _helpRequested = false;
};


void MemoryDBBrowser::initialize(Application& self)
{
	loadConfiguration();
	ServerApplication::initialize(self);
}


void MemoryDBBrowser::defineOptions(Poco::Util::OptionSet& options)
{
	ServerApplication::defineOptions(options);

	options.addOption(Poco::Util::Option("help", "h",
		"display help information and exit")
		.required(false).repeatable(false));

	options.addOption(Poco::Util::Option("db", "d",
		"MemoryDB persistence directory (created if missing). This process opens "
		"it for writing, so nothing else may have it open")
		.required(false).repeatable(false)
		.argument("DIR").binding("memorydb.directory"));

	options.addOption(Poco::Util::Option("allow-writes", "W",
		"let the SQL console run statements other than SELECT. Off by default")
		.required(false).repeatable(false));

	options.addOption(Poco::Util::Option("bind", "b",
		"address to listen on (default 127.0.0.1)")
		.required(false).repeatable(false)
		.argument("ADDRESS").binding("memorydb.http.bind"));

	options.addOption(Poco::Util::Option("port", "p",
		"port to listen on (default 9880)")
		.required(false).repeatable(false)
		.argument("PORT").binding("memorydb.http.port"));

	options.addOption(Poco::Util::Option("webroot", "w",
		"directory holding the web UI (default <exe dir>/webui)")
		.required(false).repeatable(false)
		.argument("DIR").binding("memorydb.webroot"));

	options.addOption(Poco::Util::Option("max-rows", "m",
		"maximum result rows sent to the browser (default 500)")
		.required(false).repeatable(false)
		.argument("N").binding("memorydb.query.maxRows"));

	options.addOption(Poco::Util::Option("load-archived", "a",
		"merge every sealed shard into RAM on open, so plain SELECTs see all history")
		.required(false).repeatable(false));
}


void MemoryDBBrowser::handleOption(const std::string& name, const std::string& value)
{
	ServerApplication::handleOption(name, value);

	if (name == "help")
	{
		_helpRequested = true;
		stopOptionsProcessing();
	}
	else if (name == "load-archived") config().setBool("memorydb.loadArchivedShards", true);
	else if (name == "allow-writes")   config().setBool("memorydb.allowWrites", true);
}


int MemoryDBBrowser::main(const std::vector<std::string>& args)
{
	if (_helpRequested)
	{
		displayHelp();
		return Application::EXIT_OK;
	}

	// A bare positional argument is the database directory, so
	// `MemoryDBBrowser /var/lib/myapp/db` works without any option syntax.
	const std::string dir = args.empty() ? config().getString("memorydb.directory", "") : args[0];
	if (dir.empty())
	{
		logger().error("No database directory. Pass one as an argument, as "
			"--db=DIR, or set memorydb.directory in MemoryDBBrowser.properties.");
		displayHelp();
		return Application::EXIT_USAGE;
	}

	const bool allowWrites = config().getBool("memorydb.allowWrites", false);
	const std::string bind = config().getString("memorydb.http.bind", "127.0.0.1");
	const Poco::UInt16 port = config().getUInt16("memorydb.http.port", DEFAULT_PORT);
	const std::string webroot = resolveWebroot();
	const std::size_t maxRows =
		static_cast<std::size_t>(config().getUInt64("memorydb.query.maxRows", 500));

	MemoryDB::Options options;
	options.loadArchivedShards = config().getBool("memorydb.loadArchivedShards", false);
	options.idleInterval = Poco::Timespan(config().getInt("memorydb.idleIntervalSeconds", 30), 0);
	options.shardMaxBytes = config().getUInt64("memorydb.shardMaxBytes", options.shardMaxBytes);

	try
	{
		Store store(dir, options,
			allowWrites ? MemoryDBInspector::SQLPolicy::ALLOW_WRITES
			            : MemoryDBInspector::SQLPolicy::READ_ONLY,
			maxRows);

		Poco::Net::HTTPServerParams::Ptr params = new Poco::Net::HTTPServerParams;
		params->setReactorMode(true); // required by HTTPReactorServer
		params->setKeepAlive(true);
		params->setKeepAliveTimeout(Poco::Timespan(15, 0));
		params->setServerName("MemoryDBBrowser");
		params->setMaxThreads(REACTOR_THREADS);
		params->setHandlerThreads(HANDLER_THREADS);
		// A client that stops reading its response holds a handler thread until
		// the send timeout.
		params->setSendTimeout(Poco::Timespan(30, 0));

		Poco::Net::HTTPReactorServer server(
			Poco::Net::SocketAddress(bind, port),
			params, new HandlerFactory(store, webroot, bind));
		server.start();

		logger().information("MemoryDB directory: %s (SQL console is %s)", dir,
			std::string(allowWrites ? "read-write" : "read-only"));
		logger().information("Web UI on http://%s:%hu/ (webroot=%s)", bind, port, webroot);
		if (!Poco::File(webroot).exists())
		{
			logger().warning("Webroot %s does not exist - the UI will 404. "
				"Copy the webui directory next to the executable or pass --webroot=DIR.",
				webroot);
		}
		std::cout << "MemoryDBBrowser listening on http://" << bind << ':' << port
			<< "/  (database: " << dir << ")" << std::endl;

		waitForTerminationRequest();

		server.stop();
	}
	catch (const Poco::Exception& exc)
	{
		logger().error("MemoryDBBrowser failed: %s", exc.displayText());
		std::cerr << exc.displayText() << std::endl;
		return Application::EXIT_SOFTWARE;
	}

	return Application::EXIT_OK;
}


std::string MemoryDBBrowser::resolveWebroot() const
{
	const std::string configured = config().getString("memorydb.webroot", "");
	if (!configured.empty()) return configured;

	Poco::Path beside(config().getString("application.dir"));
	beside.pushDirectory("webui");
	if (Poco::File(beside.toString()).exists()) return beside.toString();

	return Poco::Path::current() + "webui";
}


void MemoryDBBrowser::displayHelp() const
{
	Poco::Util::HelpFormatter formatter(options());
	formatter.setCommand(commandName());
	formatter.setUsage("[OPTIONS] [DIRECTORY]");
	formatter.setHeader("A web console for a Poco::Data::SQLite::MemoryDB store, "
		"built on MemoryDBInspector: browse its shard files and schema, and run SQL "
		"against it. This process owns the store, so nothing else may have the "
		"directory open.");
	formatter.format(std::cout);
}


POCO_SERVER_MAIN(MemoryDBBrowser)
