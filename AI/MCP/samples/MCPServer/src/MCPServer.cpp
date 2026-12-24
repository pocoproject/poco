//
// MCPServer.cpp
//
// A sample MCP server exposing two trivial tools (echo, ping) over stdio.
// Also provides a --selftest mode that drives an in-process client through
// discovery, the tool list and a tool call.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/AI/MCP/Server.h"
#include "Poco/AI/MCP/StreamClient.h"
#include "Poco/AI/MCP/ToolResult.h"
#include "Poco/Util/Application.h"
#include "Poco/Util/Option.h"
#include "Poco/Util/OptionSet.h"
#include "Poco/Util/OptionCallback.h"
#include "Poco/Util/HelpFormatter.h"
#include "Poco/JSON/Object.h"
#include "Poco/JSON/Array.h"
#include "Poco/Exception.h"
#include "Poco/Pipe.h"
#include "Poco/PipeStream.h"
#include "Poco/Thread.h"
#include "Poco/Runnable.h"
#include <iostream>
#include <ostream>
#include <string>
#include <vector>
#if defined(POCO_OS_FAMILY_UNIX)
#include <unistd.h>
#endif


using Poco::Util::Application;
using Poco::Util::Option;
using Poco::Util::OptionSet;
using Poco::Util::HelpFormatter;


namespace
{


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


class ServeRunnable: public Poco::Runnable
	/// Runs Server::serve over a pipe pair on a background thread.
{
public:
	ServeRunnable() = delete;
	ServeRunnable(Poco::AI::MCP::Server& server, Poco::Pipe& in, Poco::Pipe& out);
	void run() override;

private:
	Poco::AI::MCP::Server& _server;
	Poco::Pipe& _in;
	Poco::Pipe& _out;
};


ServeRunnable::ServeRunnable(Poco::AI::MCP::Server& server, Poco::Pipe& in, Poco::Pipe& out):
	_server(server),
	_in(in),
	_out(out)
{
}


void ServeRunnable::run()
{
	Poco::PipeInputStream input(_in);
	Poco::PipeOutputStream output(_out);
	_server.serve(input, output);
}


} // anonymous namespace


class MCPSampleServer: public Poco::Util::Application
{
public:
	MCPSampleServer();

protected:
	void defineOptions(OptionSet& options) override;
	void handleHelp(const std::string&, const std::string&);
	void printExamples(std::ostream& out) const;
	void handleFlag(const std::string& name, const std::string&);
	int main(const std::vector<std::string>&) override;

private:
	[[nodiscard]] static Poco::AI::MCP::Implementation serverInfo();
	[[nodiscard]] int runStdIO(Poco::AI::MCP::Server& server) const;
	[[nodiscard]] static int runSelfTest();

	bool _selftest;
	bool _helpRequested;
};


MCPSampleServer::MCPSampleServer():
	_selftest(false),
	_helpRequested(false)
{
}


void MCPSampleServer::defineOptions(OptionSet& options)
{
	Application::defineOptions(options);

	options.addOption(Option("help", "h", "Display help and exit.")
		.required(false).repeatable(false)
		.callback(Poco::Util::OptionCallback<MCPSampleServer>(this, &MCPSampleServer::handleHelp)));
	options.addOption(Option("selftest", "", "Run an in-process client smoke test and exit.")
		.required(false).repeatable(false)
		.callback(Poco::Util::OptionCallback<MCPSampleServer>(this, &MCPSampleServer::handleFlag)));
}


void MCPSampleServer::handleHelp(const std::string&, const std::string&)
{
	_helpRequested = true;
	HelpFormatter formatter(options());
	formatter.setCommand(commandName());
	formatter.setUsage("OPTIONS");
	formatter.setHeader("A sample MCP server exposing echo and ping tools.");
	formatter.format(std::cout);
	printExamples(std::cout);
	stopOptionsProcessing();
}


void MCPSampleServer::printExamples(std::ostream& out) const
{
	const std::string cmd = commandName();
	out << "\n"
		"This is a stdio MCP server (protocol revision 2026-07-28), not a REPL.\n"
		"It reads newline-delimited JSON-RPC 2.0 from stdin and writes one JSON\n"
		"reply per line to stdout (logs go to stderr). Plain text is a parse error.\n"
		"\n"
		"Quick start:\n"
		"  " << cmd << " --selftest   # in-process smoke test, no client needed\n"
		"\n"
		"For stdio JSON-RPC examples and how to register this server with an MCP\n"
		"client, see the README next to this sample.\n";
}


void MCPSampleServer::handleFlag(const std::string& name, const std::string&)
{
	if (name == "selftest") _selftest = true;
}


int MCPSampleServer::main(const std::vector<std::string>&)
{
	if (_helpRequested)
	{
		return Application::EXIT_OK;
	}

	if (_selftest)
	{
		return runSelfTest();
	}

	Poco::AI::MCP::Server server;
	server.setServerInfo(serverInfo());
	server.setInstructions("A sample MCP server with echo and ping tools.");
	registerTools(server);
	return runStdIO(server);
}


Poco::AI::MCP::Implementation MCPSampleServer::serverInfo()
{
	Poco::AI::MCP::Implementation info;
	info.name = "mcp-sample";
	info.version = "1.0.0";
	return info;
}


int MCPSampleServer::runStdIO(Poco::AI::MCP::Server& server) const
{
#if defined(POCO_OS_FAMILY_UNIX)
	// A naive interactive run (stdin is a TTY) looks like a hang. Nudge the
	// user - to stderr, so stdout stays protocol-clean for real clients (which
	// pipe stdin and never see this).
	if (::isatty(STDIN_FILENO))
	{
		std::cerr <<
			"[" << commandName() << "] stdio MCP server: reading newline-delimited JSON-RPC 2.0 from stdin.\n"
			"[" << commandName() << "] This is a server, not a REPL - plain text is a parse error.\n"
			"[" << commandName() << "] Run --help or see the README next to this sample; --selftest to self-check. Ctrl-D to exit.\n";
	}
#endif
	// stdout carries protocol bytes only: nothing else may write to it. The
	// application's logger writes to stderr (the console channel's default).
	try
	{
		server.serve(std::cin, std::cout);
	}
	catch (const Poco::Exception& exc)
	{
		// The client has gone away.
		logger().information(exc.displayText());
	}
	return Application::EXIT_OK;
}


int MCPSampleServer::runSelfTest()
{
	Poco::AI::MCP::Server server;
	server.setServerInfo(serverInfo());
	registerTools(server);

	Poco::Pipe toServer;
	Poco::Pipe toClient;
	ServeRunnable runnable(server, toServer, toClient);
	Poco::Thread thread;
	thread.start(runnable);

	Poco::PipeOutputStream clientOut(toServer);
	Poco::PipeInputStream clientIn(toClient);
	Poco::AI::MCP::StreamClient client(clientIn, clientOut);

	bool ok = true;
	try
	{
		const Poco::AI::MCP::ServerDescription description = client.discover();
		const std::vector<Poco::AI::MCP::Tool> tools = client.listTools();
		Poco::JSON::Object::Ptr pArgs = new Poco::JSON::Object;
		pArgs->set("message", "hi");
		const std::string echoed = firstText(client.callTool("echo", pArgs));
		ok = (echoed == "hi") && tools.size() == 2 && description.serverInfo.name == "mcp-sample";
		std::cerr << "selftest stdio: server=" << description.serverInfo.name << " tools=" << tools.size()
			<< " echo='" << echoed << "' -> " << (ok ? "OK" : "FAIL") << std::endl;
	}
	catch (Poco::Exception& exc)
	{
		std::cerr << "selftest stdio FAILED: " << exc.displayText() << std::endl;
		ok = false;
	}

	toServer.close(Poco::Pipe::CLOSE_WRITE);
	thread.join();
	return ok ? Application::EXIT_OK : Application::EXIT_SOFTWARE;
}


POCO_APP_MAIN(MCPSampleServer)
