//
// MCPHTTPServer.cpp
//
// A sample MCP server exposing two trivial tools (echo, ping) over the
// Streamable HTTP transport. Also provides a --selftest mode that serves on
// an ephemeral port and drives the HTTP client through discovery, the tool
// list and a tool call.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/AI/MCP/Server.h"
#include "Poco/AI/MCP/Client.h"
#include "Poco/AI/MCP/Implementation.h"
#include "Poco/AI/MCP/Tool.h"
#include "Poco/AI/MCP/ToolResult.h"
#include "Poco/AI/MCP/HTTP/ServerRequestHandler.h"
#include "Poco/AI/MCP/HTTP/ServerTransport.h"
#include "Poco/AI/MCP/HTTP/HTTPClient.h"
#include "Poco/Net/HTTPServer.h"
#include "Poco/Net/HTTPServerParams.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Util/ServerApplication.h"
#include "Poco/Util/Option.h"
#include "Poco/Util/OptionSet.h"
#include "Poco/Util/OptionCallback.h"
#include "Poco/Util/HelpFormatter.h"
#include "Poco/Util/OptionException.h"
#include "Poco/JSON/Object.h"
#include "Poco/JSON/Array.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/Clock.h"
#include "Poco/Exception.h"
#include "Poco/NumberParser.h"
#include "Poco/Thread.h"
#include "Poco/Timespan.h"
#include "Poco/URI.h"
#include <cstdlib>
#include <iostream>
#include <limits>
#include <ostream>
#include <string>
#include <vector>


using Poco::Util::Application;
using Poco::Util::ServerApplication;
using Poco::Util::Option;
using Poco::Util::OptionSet;
using Poco::Util::HelpFormatter;


namespace
{


const std::string ENDPOINT_PATH("/mcp");
constexpr Poco::UInt16 DEFAULT_PORT = 8080;

// At the stop: how long requests may take to end by themselves, and how long
// those that are cut off then.
constexpr long STOP_GRACE_MILLISECONDS = 1000;
constexpr long STOP_ABORT_MILLISECONDS = 5000;
constexpr long STOP_POLL_MILLISECONDS = 10;


[[nodiscard]] std::string firstText(const Poco::AI::MCP::ToolResult& result)
{
	const Poco::JSON::Array& content = result.content();
	if (content.size() > 0)
	{
		Poco::JSON::Object::Ptr pBlock = content.getObject(0);
		if (pBlock != nullptr && pBlock->has("text"))
		{
			return pBlock->getValue<std::string>("text");
		}
	}
	return std::string();
}


void registerTools(Poco::AI::MCP::Server& server)
{
	// echo: returns its "message" argument.
	Poco::JSON::Object::Ptr messageProp = new Poco::JSON::Object;
	messageProp->set("type", "string");
	messageProp->set("description", "The message to echo back.");

	Poco::JSON::Object::Ptr echoProps = new Poco::JSON::Object;
	echoProps->set("message", messageProp);

	Poco::JSON::Array::Ptr echoRequired = new Poco::JSON::Array;
	echoRequired->add(std::string("message"));

	Poco::JSON::Object::Ptr echoSchema = new Poco::JSON::Object;
	echoSchema->set("type", "object");
	echoSchema->set("properties", echoProps);
	echoSchema->set("required", echoRequired);

	server.registerTool("echo", "Echo back the provided message.", echoSchema,
		[](const Poco::JSON::Object::Ptr& pArgs)
		{
			// The server does not check the arguments against the schema.
			const Poco::Dynamic::Var message = pArgs->get("message");
			if (!message.isString())
			{
				return Poco::AI::MCP::ToolResult::error("The message must be a string.");
			}
			Poco::AI::MCP::ToolResult result;
			result.addText(message.extract<std::string>());
			return result;
		});

	// ping: returns "pong".
	Poco::JSON::Object::Ptr pingSchema = new Poco::JSON::Object;
	pingSchema->set("type", "object");
	pingSchema->set("properties", Poco::JSON::Object::Ptr(new Poco::JSON::Object));

	server.registerTool("ping", "Return the string 'pong'.", pingSchema,
		[](const Poco::JSON::Object::Ptr&)
		{
			Poco::AI::MCP::ToolResult result;
			result.addText("pong");
			return result;
		});
}


[[nodiscard]] bool requestsEnded(const Poco::Net::HTTPServer& httpServer, long milliseconds)
	/// Waits for the request threads to end; returns false if they have not
	/// ended in time.
{
	const Poco::Clock start;
	while (httpServer.currentThreads() > 0)
	{
		if (start.isElapsed(milliseconds*Poco::Timespan::MILLISECONDS)) return false;
		Poco::Thread::sleep(STOP_POLL_MILLISECONDS);
	}
	return true;
}


[[nodiscard]] bool stop(Poco::Net::HTTPServer& httpServer, Poco::AI::MCP::Server& server)
	/// Stops the HTTP server and waits for its request threads, which use the
	/// MCP server: stopAll(true) does not wait for them. Returns false if some
	/// still run.
{
	httpServer.stop();
	// Listening clients get the end of their subscriptions and a moment to
	// read it; then the remaining connections are cut off.
	server.closeSubscriptions();
	if (requestsEnded(httpServer, STOP_GRACE_MILLISECONDS)) return true;
	httpServer.stopAll(true);
	// A client may have subscribed since, on a connection that was open.
	server.closeSubscriptions();
	return requestsEnded(httpServer, STOP_ABORT_MILLISECONDS);
}


} // anonymous namespace


class MCPHTTPSampleServer: public ServerApplication
{
public:
	MCPHTTPSampleServer();

protected:
	void defineOptions(OptionSet& options) override;

	void handleHelp(const std::string&, const std::string&);

	void handleHost(const std::string&, const std::string& value);

	void handlePort(const std::string&, const std::string& value);

	void handleOrigin(const std::string&, const std::string& value);

	void handleSelfTest(const std::string&, const std::string&);

	int main(const std::vector<std::string>&) override;

private:
	[[nodiscard]] static Poco::AI::MCP::Implementation serverInfo();

	[[nodiscard]] static int runSelfTest(const Poco::URI& endpoint);

	std::string _host;
	Poco::UInt16 _port;
	std::vector<std::string> _origins;
	bool _selftest;
	bool _helpRequested;
};


MCPHTTPSampleServer::MCPHTTPSampleServer():
	_host("127.0.0.1"),
	_port(DEFAULT_PORT),
	_selftest(false),
	_helpRequested(false)
{
}


void MCPHTTPSampleServer::defineOptions(OptionSet& options)
{
	ServerApplication::defineOptions(options);

	options.addOption(Option("help", "h", "Display help and exit.")
		.required(false).repeatable(false)
		.callback(Poco::Util::OptionCallback<MCPHTTPSampleServer>(this, &MCPHTTPSampleServer::handleHelp)));
	options.addOption(Option("host", "", "The address to listen on; 127.0.0.1 by default.")
		.required(false).repeatable(false).argument("address")
		.callback(Poco::Util::OptionCallback<MCPHTTPSampleServer>(this, &MCPHTTPSampleServer::handleHost)));
	options.addOption(Option("port", "p", "The port to listen on; " + std::to_string(DEFAULT_PORT) + " by default.")
		.required(false).repeatable(false).argument("port")
		.callback(Poco::Util::OptionCallback<MCPHTTPSampleServer>(this, &MCPHTTPSampleServer::handlePort)));
	options.addOption(Option("origin", "", "An origin whose pages may call the server, e.g. http://localhost:3000; repeatable.")
		.required(false).repeatable(true).argument("origin")
		.callback(Poco::Util::OptionCallback<MCPHTTPSampleServer>(this, &MCPHTTPSampleServer::handleOrigin)));
	options.addOption(Option("selftest", "", "Serve on an ephemeral port, run the HTTP client against it and exit.")
		.required(false).repeatable(false)
		.callback(Poco::Util::OptionCallback<MCPHTTPSampleServer>(this, &MCPHTTPSampleServer::handleSelfTest)));
}


void MCPHTTPSampleServer::handleHelp(const std::string&, const std::string&)
{
	_helpRequested = true;
	HelpFormatter formatter(options());
	formatter.setCommand(commandName());
	formatter.setUsage("OPTIONS");
	formatter.setHeader("A sample MCP server exposing echo and ping tools over HTTP.");
	formatter.format(std::cout);
	std::cout << "\n"
		"The MCP endpoint is http://<host>:<port>" << ENDPOINT_PATH << " (protocol revision 2026-07-28).\n"
		"See the README next to this sample for curl examples and client configuration.\n";
	stopOptionsProcessing();
}


void MCPHTTPSampleServer::handleHost(const std::string&, const std::string& value)
{
	_host = value;
}


void MCPHTTPSampleServer::handlePort(const std::string&, const std::string& value)
{
	unsigned port = 0;
	if (!Poco::NumberParser::tryParseUnsigned(value, port) || port > std::numeric_limits<Poco::UInt16>::max())
	{
		throw Poco::Util::InvalidArgumentException("Not a port number", value);
	}
	_port = static_cast<Poco::UInt16>(port);
}


void MCPHTTPSampleServer::handleOrigin(const std::string&, const std::string& value)
{
	_origins.push_back(value);
}


void MCPHTTPSampleServer::handleSelfTest(const std::string&, const std::string&)
{
	_selftest = true;
}


int MCPHTTPSampleServer::main(const std::vector<std::string>&)
{
	if (_helpRequested)
	{
		return Application::EXIT_OK;
	}

	Poco::AI::MCP::Server server;
	server.setServerInfo(serverInfo());
	server.setInstructions("A sample MCP server with echo and ping tools.");
	registerTools(server);

	Poco::AI::MCP::HTTP::ServerTransport::Params params;
	params.allowedOrigins = _origins;
	Poco::Net::ServerSocket socket(Poco::Net::SocketAddress(_host, _selftest ? 0 : _port));
	const Poco::UInt16 port = socket.address().port();
	// The transport checks the MCP headers as they were sent.
	Poco::Net::HTTPServerParams::Ptr pServerParams = new Poco::Net::HTTPServerParams;
	pServerParams->setAutoDecodeHeaders(false);
	Poco::Net::HTTPServer httpServer(new Poco::AI::MCP::HTTP::ServerRequestHandlerFactory(server, ENDPOINT_PATH, params), socket, pServerParams);
	httpServer.start();

	Poco::URI endpoint;
	endpoint.setScheme("http");
	endpoint.setHost(_host);
	endpoint.setPort(port);
	endpoint.setPath(ENDPOINT_PATH);

	int status = Application::EXIT_OK;
	if (_selftest)
	{
		status = runSelfTest(endpoint);
	}
	else
	{
		logger().information("MCP endpoint: " + endpoint.toString());
		waitForTerminationRequest();
	}
	if (!stop(httpServer, server))
	{
		// The MCP server must outlive the threads that use it.
		logger().warning("Requests still run after their connections were cut off; the program ends without waiting for them");
		std::_Exit(Application::EXIT_SOFTWARE);
	}
	return status;
}


Poco::AI::MCP::Implementation MCPHTTPSampleServer::serverInfo()
{
	Poco::AI::MCP::Implementation info;
	info.name = "mcp-http-sample";
	info.version = "1.0.0";
	return info;
}


int MCPHTTPSampleServer::runSelfTest(const Poco::URI& endpoint)
{
	bool ok = true;
	try
	{
		Poco::AI::MCP::HTTP::HTTPClient client(endpoint);
		const Poco::AI::MCP::ServerDescription description = client.discover();
		const std::vector<Poco::AI::MCP::Tool> tools = client.listTools();
		Poco::JSON::Object::Ptr pArgs = new Poco::JSON::Object;
		pArgs->set("message", "hi");
		const std::string echoed = firstText(client.callTool("echo", pArgs));
		ok = (echoed == "hi") && tools.size() == 2 && description.serverInfo.name == "mcp-http-sample";
		std::cerr << "selftest http: server=" << description.serverInfo.name << " tools=" << tools.size()
			<< " echo='" << echoed << "' -> " << (ok ? "OK" : "FAIL") << std::endl;
	}
	catch (const Poco::Exception& exc)
	{
		std::cerr << "selftest http FAILED: " << exc.displayText() << std::endl;
		ok = false;
	}
	return ok ? Application::EXIT_OK : Application::EXIT_SOFTWARE;
}


POCO_SERVER_MAIN(MCPHTTPSampleServer)
