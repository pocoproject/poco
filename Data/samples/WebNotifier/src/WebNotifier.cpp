//
// WebNotifier.cpp
//
// This sample demonstrates a combination of the Data and Net libraries: a shell
// executes SQL statements in an SQLite database in memory, and every row of the
// table Person that a statement inserts or updates is sent to all open web pages
// by WebSocket.
//
// The server listens on 127.0.0.1:9980 and has threads for 16 connections; the
// WebSocket of an open page takes one of them.
//
// Copyright (c) 2008, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Data/Session.h"
#include "Poco/Data/Statement.h"
#include "Poco/Data/SQLite/Connector.h"
#include "Poco/Data/SQLite/Notifier.h"
#include "Poco/JSON/Object.h"
#include "Poco/Net/HTTPRequestHandler.h"
#include "Poco/Net/HTTPRequestHandlerFactory.h"
#include "Poco/Net/HTTPResponse.h"
#include "Poco/Net/HTTPServer.h"
#include "Poco/Net/HTTPServerParams.h"
#include "Poco/Net/HTTPServerRequest.h"
#include "Poco/Net/HTTPServerResponse.h"
#include "Poco/Net/NetException.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/SocketImpl.h"
#include "Poco/Net/WebSocket.h"
#include "Poco/Bugcheck.h"
#include "Poco/Delegate.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/Exception.h"
#include "Poco/JSONString.h"
#include "Poco/Mutex.h"
#include "Poco/Path.h"
#include "Poco/ThreadPool.h"
#include "Poco/Timespan.h"
#include "Poco/Types.h"
#include <chrono>
#include <cstddef>
#include <iostream>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>


using namespace Poco::Data::Keywords;
using Poco::Data::Session;
using Poco::Data::Statement;
using Poco::Data::SQLite::Notifier;
using Poco::Net::HTTPRequestHandler;
using Poco::Net::HTTPRequestHandlerFactory;
using Poco::Net::HTTPResponse;
using Poco::Net::HTTPServer;
using Poco::Net::HTTPServerParams;
using Poco::Net::HTTPServerRequest;
using Poco::Net::HTTPServerResponse;
using Poco::Net::ServerSocket;
using Poco::Net::SocketAddress;
using Poco::Net::WebSocket;
using Poco::Net::WebSocketException;


constexpr const char* ADDRESS = "127.0.0.1";
constexpr Poco::UInt16 PORT = 9980;
constexpr const char* PROMPT = "sql>";


class WebSocketList
	/// The WebSocket connections of all open pages.
	///
	/// Its lock covers every frame that is sent to a connection in the list, because
	/// the shell and the handler of the connection send to the same socket.
{
public:
	WebSocketList() = default;

	[[nodiscard]] bool add(const WebSocket& webSocket);
		/// Returns false, and does not add the connection, after closeAll().

	void remove(const WebSocket& webSocket);
		/// Removes the connection, if it is in the list.

	void send(const std::string& text);
		/// Sends the text to all connections. A connection that fails is ended and removed.

	void sendFrame(WebSocket& webSocket, const char* pData, int length, int flags);
		/// Sends a frame to one connection.

	void closeAll();
		/// Sends a close frame to all connections. No connection can be added afterwards.

private:
	Poco::FastMutex        _mutex;
	std::vector<WebSocket> _webSockets;
	bool                   _closed = false;
};


bool WebSocketList::add(const WebSocket& webSocket)
{
	Poco::FastMutex::ScopedLock lock(_mutex);

	if (_closed) return false;
	_webSockets.push_back(webSocket);
	return true;
}


void WebSocketList::remove(const WebSocket& webSocket)
{
	Poco::FastMutex::ScopedLock lock(_mutex);

	std::erase(_webSockets, webSocket);
}


void WebSocketList::send(const std::string& text)
{
	Poco::FastMutex::ScopedLock lock(_mutex);

	for (auto it = _webSockets.begin(); it != _webSockets.end();)
	{
		try
		{
			it->sendFrame(text.data(), static_cast<int>(text.size()), WebSocket::FRAME_TEXT);
			++it;
		}
		catch (const Poco::Exception&)
		{
			// ends receiveFrame() in the handler of the connection
			it->impl()->abortConnection();
			it = _webSockets.erase(it);
		}
	}
}


void WebSocketList::sendFrame(WebSocket& webSocket, const char* pData, int length, int flags)
{
	Poco::FastMutex::ScopedLock lock(_mutex);

	webSocket.sendFrame(pData, length, flags);
}


void WebSocketList::closeAll()
{
	Poco::FastMutex::ScopedLock lock(_mutex);

	_closed = true;
	for (auto& webSocket: _webSockets)
	{
		try
		{
			webSocket.shutdown(WebSocket::WS_ENDPOINT_GOING_AWAY);
		}
		catch (const Poco::Exception&)
		{
			webSocket.impl()->abortConnection();
		}
	}
}


class PageRequestHandler: public HTTPRequestHandler
	/// Returns the page WebNotifier.html, which opens the WebSocket. The build
	/// copies the file next to the program.
{
public:
	void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override;
};


void PageRequestHandler::handleRequest(HTTPServerRequest& request, HTTPServerResponse& response)
{
	response.sendFile(Poco::Path(Poco::Path::self()).setFileName("WebNotifier.html").toString(), "text/html");
}


class ErrorRequestHandler: public HTTPRequestHandler
	/// Responds with the status 404 (Not Found).
{
public:
	void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override;
};


void ErrorRequestHandler::handleRequest(HTTPServerRequest& request, HTTPServerResponse& response)
{
	response.setStatusAndReason(HTTPResponse::HTTP_NOT_FOUND);
	response.setContentLength(0);
	response.send();
}


class WebSocketRequestHandler: public HTTPRequestHandler
	/// Accepts the WebSocket connection of a page, and keeps it in the list until it ends.
	///
	/// Answers a ping with a pong and ignores all other messages of the page.
{
public:
	explicit WebSocketRequestHandler(WebSocketList& webSockets);

	void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override;

private:
	static constexpr int MAX_PAYLOAD_SIZE = 1024;
	static constexpr int PONG_FLAGS = static_cast<int>(WebSocket::FRAME_FLAG_FIN) |
		static_cast<int>(WebSocket::FRAME_OP_PONG);
	static constexpr std::chrono::seconds SEND_TIMEOUT {2};
		/// Limits the time that a page that does not read can block the shell.

	[[nodiscard]] static bool isOwnOrigin(const std::string& origin);
		/// Returns true if the origin is that of the page of this server.

	void receiveFrames(WebSocket& webSocket);
		/// Receives until the connection ends, and removes it from the list.

	WebSocketList& _webSockets;
};


WebSocketRequestHandler::WebSocketRequestHandler(WebSocketList& webSockets):
	_webSockets(webSockets)
{
}


void WebSocketRequestHandler::handleRequest(HTTPServerRequest& request, HTTPServerResponse& response)
{
	// A browser lets every page connect to this server, and names the origin of the page.
	if (!isOwnOrigin(request.get("Origin", "")))
	{
		response.setStatusAndReason(HTTPResponse::HTTP_FORBIDDEN);
		response.setContentLength(0);
		response.send();
		return;
	}

	try
	{
		WebSocket webSocket(request, response);
		webSocket.setMaxPayloadSize(MAX_PAYLOAD_SIZE);
		webSocket.setSendTimeout(SEND_TIMEOUT);
		// The server has set a timeout, which would end the connection of a page that sends nothing.
		webSocket.setReceiveTimeout(Poco::Timespan());
		if (_webSockets.add(webSocket)) receiveFrames(webSocket);
	}
	catch (const WebSocketException& exc)
	{
		switch (exc.code())
		{
		case WebSocket::WS_ERR_HANDSHAKE_UNSUPPORTED_VERSION:
			response.set("Sec-WebSocket-Version", WebSocket::WEBSOCKET_VERSION);
			[[fallthrough]];
		case WebSocket::WS_ERR_NO_HANDSHAKE:
		case WebSocket::WS_ERR_HANDSHAKE_NO_VERSION:
		case WebSocket::WS_ERR_HANDSHAKE_NO_KEY:
			response.setStatusAndReason(HTTPResponse::HTTP_BAD_REQUEST);
			response.setContentLength(0);
			response.send();
			break;
		default:
			// the connection has been accepted, and has ended with an error
			break;
		}
	}
}


bool WebSocketRequestHandler::isOwnOrigin(const std::string& origin)
{
	const std::string port = std::to_string(PORT);
	return origin == "http://localhost:" + port || origin == "http://127.0.0.1:" + port;
}


void WebSocketRequestHandler::receiveFrames(WebSocket& webSocket)
{
	char buffer[MAX_PAYLOAD_SIZE];
	int n = 0;
	int flags = 0;
	int opcode = 0;
	try
	{
		do
		{
			n = webSocket.receiveFrame(buffer, sizeof(buffer), flags);
			opcode = flags & WebSocket::FRAME_OP_BITMASK;
			if (opcode == WebSocket::FRAME_OP_PING) _webSockets.sendFrame(webSocket, buffer, n, PONG_FLAGS);
		}
		// an empty message has flags, the end of the connection has none
		while ((n != 0 || flags != 0) && opcode != WebSocket::FRAME_OP_CLOSE);
	}
	catch (const WebSocketException& exc)
	{
		_webSockets.remove(webSocket);
		if (exc.code() == WebSocket::WS_ERR_PAYLOAD_TOO_BIG) webSocket.shutdown(WebSocket::WS_PAYLOAD_TOO_BIG);
		throw;
	}
	catch (...)
	{
		_webSockets.remove(webSocket);
		throw;
	}

	// The shell must not send anything after the close frame.
	_webSockets.remove(webSocket);
	if (opcode == WebSocket::FRAME_OP_CLOSE) webSocket.sendFrame(buffer, n, flags);
}


class RequestHandlerFactory: public HTTPRequestHandlerFactory
	/// Creates the handler for the path of a request: "/" is the page, "/ws" its WebSocket.
{
public:
	explicit RequestHandlerFactory(WebSocketList& webSockets);

	HTTPRequestHandler* createRequestHandler(const HTTPServerRequest& request) override;

private:
	WebSocketList& _webSockets;
};


RequestHandlerFactory::RequestHandlerFactory(WebSocketList& webSockets):
	_webSockets(webSockets)
{
}


HTTPRequestHandler* RequestHandlerFactory::createRequestHandler(const HTTPServerRequest& request)
{
	if (request.getURI() == "/") return new PageRequestHandler;
	if (request.getURI() == "/ws") return new WebSocketRequestHandler(_webSockets);
	return new ErrorRequestHandler;
}


class Database
	/// The table Person, and the rows that the last statement changed.
{
public:
	Database();
	Database(const Database&) = delete;
	Database(Database&&) = delete;
	~Database();
	Database& operator = (const Database&) = delete;
	Database& operator = (Database&&) = delete;

	std::size_t execute(const std::string& sql);
		/// Executes the SQL statement and returns the number of affected rows.

	[[nodiscard]] std::vector<std::string> changedRows();
		/// Returns the rows of the table Person that were inserted or updated since
		/// the last call, each as a JSON object. Rows that no longer exist are left out.

private:
	void onChange(const void* pSender);
		/// Stores the number of the row that is inserted or updated. SQLite does not allow
		/// a statement of the same session here, so changedRows() reads the row later.

	Session               _session;
	Notifier              _notifier;
	std::set<Poco::Int64> _changed;
};


Database::Database():
	_session("SQLite", ":memory:"),
	_notifier(_session)
{
	_session << "CREATE TABLE Person (Name VARCHAR(30), Address VARCHAR, Age INTEGER(3))", now;
	_notifier.insert += Poco::delegate(this, &Database::onChange);
	_notifier.update += Poco::delegate(this, &Database::onChange);
}


Database::~Database()
{
	try
	{
		_notifier.insert -= Poco::delegate(this, &Database::onChange);
		_notifier.update -= Poco::delegate(this, &Database::onChange);
	}
	catch (...)
	{
		poco_unexpected();
	}
}


std::size_t Database::execute(const std::string& sql)
{
	Statement statement = (_session << sql);
	return statement.execute();
}


std::vector<std::string> Database::changedRows()
{
	const std::set<Poco::Int64> changed = std::exchange(_changed, {});

	Poco::Int64 id = 0;
	Poco::Dynamic::Var name;
	Poco::Dynamic::Var address;
	Poco::Dynamic::Var age;
	Statement select(_session);
	select << "SELECT Name, Address, Age FROM Person WHERE rowid = ?",
		into(name),
		into(address),
		into(age),
		use(id);

	std::vector<std::string> rows;
	for (const auto rowID: changed)
	{
		id = rowID;
		if (select.execute() > 0)
		{
			// the value of a NULL column is empty, and is written as null
			Poco::JSON::Object row(Poco::JSON_PRESERVE_KEY_ORDER);
			row.set("id", id);
			row.set("name", name);
			row.set("address", address);
			row.set("age", age);
			std::ostringstream ostr;
			row.stringify(ostr);
			rows.push_back(ostr.str());
		}
	}
	return rows;
}


void Database::onChange(const void* pSender)
{
	if (_notifier.getTable() == "Person") _changed.insert(_notifier.getRow());
}


void printHelp()
	/// Prints the help.
{
	std::cout <<
		"Poco Data/Net example - HTML page notifications from database changes\n"
		"\n"
		"To observe the functionality, take the following steps:\n"
		"\n"
		"1) Open http://localhost:" << PORT << "/ in a web browser.\n"
		"2) Wait until the page shows \"WebSocket opened.\"\n"
		"3) Enter SQL statements to see the page updated, e.g.:\n"
		"\tINSERT INTO Person VALUES('Alice Miller', 'Graz', 42);\n"
		"\tINSERT INTO Person VALUES('bob Smith', 'Graz', 12);\n"
		"\tUPDATE Person SET Age=38 WHERE Name='Alice Miller';\n"
		"\tUPDATE Person SET Name='Bob Smith' WHERE Name='bob Smith';\n"
		"\n"
		"To end the program, enter \"exit\".\n"
		"\n"
		"To view this help, enter \"help\" or \"?\".\n";
}


void executeStatement(const std::string& sql, Database& database, WebSocketList& webSockets)
	/// Executes the SQL statement and sends the changed rows to the pages.
{
	try
	{
		const std::size_t rows = database.execute(sql);
		std::cout << rows << " row" << ((rows != 1) ? "s" : "") << " affected.\n";
	}
	catch (const Poco::Exception& exc)
	{
		std::cout << exc.displayText() << '\n';
	}

	// Also after an error: the statements before the one that failed have been executed.
	try
	{
		for (const auto& row: database.changedRows())
		{
			std::cout << "Sending data: " << row << '\n';
			webSockets.send(row);
		}
	}
	catch (const Poco::Exception& exc)
	{
		std::cout << exc.displayText() << '\n';
	}
}


void runShell(Database& database, WebSocketList& webSockets)
	/// Executes the lines of the standard input until "exit" or the end of the input.
{
	printHelp();

	std::string line;
	std::cout << PROMPT << std::flush;
	while (std::getline(std::cin, line) && line != "exit")
	{
		if (line == "help" || line == "?")
			printHelp();
		else if (!line.empty())
			executeStatement(line, database, webSockets);
		std::cout << PROMPT << std::flush;
	}
}


int main(int argc, char** argv)
{
	try
	{
		constexpr int MIN_THREADS = 2;
		constexpr int MAX_THREADS = 16;

		Poco::Data::SQLite::Connector::registerConnector();

		// The handlers of the server use the list, so it is destroyed after the server and its threads.
		Database database;
		WebSocketList webSockets;
		Poco::ThreadPool threadPool(MIN_THREADS, MAX_THREADS);
		HTTPServer server(new RequestHandlerFactory(webSockets), threadPool,
			ServerSocket(SocketAddress(ADDRESS, PORT)), new HTTPServerParams);
		server.start();

		runShell(database, webSockets);

		// stop() would leave idle connections open, and joinAll() would wait for their timeout.
		webSockets.closeAll();
		server.stopAll(true);
		threadPool.joinAll();
	}
	catch (const Poco::Exception& exc)
	{
		std::cerr << exc.displayText() << '\n';
		return 1;
	}

	return 0;
}
