//
// MCPHostTest.cpp
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "MCPHostTest.h"
#include "TestHTTPHost.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/AI/MCPHost.h"
#include "Poco/AI/ToolRegistry.h"
#include "Poco/AI/MCP/Implementation.h"
#include "Poco/AI/MCP/InputRequests.h"
#include "Poco/AI/MCP/MCP.h"
#include "Poco/AI/MCP/RequestContext.h"
#include "Poco/AI/MCP/Server.h"
#include "Poco/AI/MCP/StreamClient.h"
#include "Poco/AI/MCP/Client.h"
#include "Poco/AI/MCP/Tool.h"
#include "Poco/AI/MCP/ToolResult.h"
#include "Poco/AI/MCP/HTTP/HTTPClient.h"
#include "Poco/Net/HTTPRequest.h"
#include "Poco/Net/HTTPResponse.h"
#include "Poco/Net/HTTPServerRequest.h"
#include "Poco/Net/HTTPServerResponse.h"
#include "Poco/JSON/Object.h"
#include "Poco/JSON/Array.h"
#include "Poco/JSON/Parser.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/Channel.h"
#include "Poco/Logger.h"
#include "Poco/Message.h"
#include "Poco/Pipe.h"
#include "Poco/PipeStream.h"
#include "Poco/StreamChannel.h"
#include "Poco/StreamCopier.h"
#include "Poco/Thread.h"
#include "Poco/Event.h"
#include "Poco/Clock.h"
#include "Poco/URI.h"
#include "Poco/Exception.h"
#include <atomic>
#include <cstddef>
#include <functional>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>


using Poco::AI::MCPHost;
using Poco::AI::ToolRegistry;
using Poco::AI::MCP::Server;
using Poco::AI::MCP::ToolResult;
using Poco::AI::MCP::RequestContext;
using Poco::AI::MCP::HTTP::HTTPClient;
using Poco::JSON::Object;


namespace
{
	constexpr long MAX_WAIT_MILLISECONDS = 10000;
		/// The most a test waits for what comes soon if all is well.


	[[nodiscard]] ToolResult echo(const Object::Ptr& pArgs)
	{
		ToolResult result;
		result.addText(pArgs->optValue<std::string>("message", ""));
		return result;
	}


	void buildServer(Server& server, const std::string& prefix)
	{
		Poco::AI::MCP::Implementation info;
		info.name = prefix + "-server";
		info.version = "1";
		server.setServerInfo(info);
		server.registerTool(prefix + "_echo", "Echoes.", nullptr, echo);
	}


	[[nodiscard]] std::string firstText(const ToolResult& result)
	{
		return result.content().getObject(0)->getValue<std::string>("text");
	}


	class ToollessClient: public Poco::AI::MCP::Client
		/// Talks to a server whose discover result names no tools capability,
		/// and keeps the methods it is asked to send.
	{
	public:
		std::vector<std::string> methods;

	protected:
		[[nodiscard]] Object::Ptr exchange(const Object::Ptr& request) override;
	};


	Object::Ptr ToollessClient::exchange(const Object::Ptr& request)
	{
		const std::string method = request->getValue<std::string>("method");
		methods.push_back(method);
		Object::Ptr pReply = new Object;
		pReply->set("jsonrpc", "2.0");
		pReply->set("id", request->get("id"));
		if (method != "server/discover")
		{
			Object::Ptr pError = new Object;
			pError->set("code", -32601);
			pError->set("message", "Method not found: " + method);
			pReply->set("error", pError);
			return pReply;
		}
		Poco::JSON::Array::Ptr pVersions = new Poco::JSON::Array;
		pVersions->add(std::string(Poco::AI::MCP::PROTOCOL_VERSION));
		Object::Ptr pCapabilities = new Object;
		pCapabilities->set("resources", Object::Ptr(new Object));
		Object::Ptr pResult = new Object;
		pResult->set("supportedVersions", pVersions);
		pResult->set("capabilities", pCapabilities);
		pResult->set("resultType", "complete");
		pReply->set("result", pResult);
		return pReply;
	}


	class StreamServer
		/// Serves a Server over a pair of pipes on a thread of its own, for a StreamClient.
	{
	public:
		StreamServer() = delete;
		explicit StreamServer(Server& server);
		~StreamServer();

		StreamServer(const StreamServer&) = delete;
		StreamServer(StreamServer&&) = delete;
		StreamServer& operator = (const StreamServer&) = delete;
		StreamServer& operator = (StreamServer&&) = delete;

		[[nodiscard]] std::unique_ptr<Poco::AI::MCP::Client> client();

	private:
		Server& _server;
		Poco::Pipe _toServer;
		Poco::Pipe _toClient;
		std::unique_ptr<Poco::PipeOutputStream> _pOut;
		std::unique_ptr<Poco::PipeInputStream> _pIn;
		Poco::Thread _thread;
	};


	StreamServer::StreamServer(Server& server):
		_server(server)
	{
		_thread.startFunc([this]()
		{
			Poco::PipeInputStream in(_toServer);
			Poco::PipeOutputStream out(_toClient);
			try
			{
				_server.serve(in, out);
			}
			catch (const Poco::Exception&)
			{
			}
		});
		_pOut = std::make_unique<Poco::PipeOutputStream>(_toServer);
		_pIn = std::make_unique<Poco::PipeInputStream>(_toClient);
	}


	StreamServer::~StreamServer()
	{
		_pOut.reset();
		_toServer.close(Poco::Pipe::CLOSE_WRITE);
		_thread.join();
	}


	std::unique_ptr<Poco::AI::MCP::Client> StreamServer::client()
	{
		return std::make_unique<Poco::AI::MCP::StreamClient>(*_pIn, *_pOut);
	}


	struct ToolRun
		/// A run on a thread of its own that calls one tool.
	{
		Poco::Event asked;
			/// Set when the tool has asked whether the run is cancelled.
		std::atomic<bool> cancelled{false};
		ToolResult result;
		Poco::Thread thread;
	};


	void startRun(ToolRun& run, ToolRegistry& registry, const std::string& tool)
	{
		run.thread.startFunc([&run, &registry, tool]()
		{
			RequestContext context;
			context.cancelled = [&run]()
			{
				const bool cancelled = run.cancelled;
				run.asked.set();
				return cancelled;
			};
			run.result = registry.executeTool(tool, nullptr, context);
		});
	}
}


MCPHostTest::MCPHostTest(const std::string& name):
	CppUnit::TestCase(name)
{
}


MCPHostTest::~MCPHostTest() = default;


void MCPHostTest::testRegisterIntoOverHTTP()
{
	Server server;
	buildServer(server, "web");
	TestHTTPHost host(server);
	host.start();

	MCPHost mcpHost;
	mcpHost.addServer("web", std::make_unique<HTTPClient>(Poco::URI(host.url())));
	assertEqual(static_cast<std::size_t>(1), mcpHost.serverCount());
	ToolRegistry registry;
	assertEqual(static_cast<std::size_t>(1), mcpHost.registerInto(registry));
	assertTrue(registry.hasTool("web_echo"));
	assertEqual(std::string("web"), mcpHost.toolOwners().at("web_echo"));
	ToolResult result = registry.executeTool("web_echo", Poco::JSON::Parser().parse("{\"message\":\"over http\"}").extract<Object::Ptr>());
	assertEqual(std::string("over http"), result.content().getObject(0)->getValue<std::string>("text"));
}


void MCPHostTest::testRegisterIntoOverStreams()
{
	Server server;
	buildServer(server, "local");
	StreamServer streams(server);

	MCPHost mcpHost;
	mcpHost.addServer("local", streams.client());
	ToolRegistry registry;
	assertEqual(static_cast<std::size_t>(1), mcpHost.registerInto(registry));
	ToolResult result = registry.executeTool("local_echo", Poco::JSON::Parser().parse("{\"message\":\"over streams\"}").extract<Object::Ptr>());
	assertEqual(std::string("over streams"), result.content().getObject(0)->getValue<std::string>("text"));
}


void MCPHostTest::testNamesTheModelsRefuse()
{
	Server server;
	server.registerTool("fs.read", "Dots are fine for MCP.", nullptr, echo);
	server.registerTool(std::string(65, 'n'), "Too long for a model.", nullptr, echo);
	server.registerTool("good-name_1", "Fine.", nullptr, echo);
	TestHTTPHost host(server);
	host.start();

	MCPHost mcpHost;
	mcpHost.addServer("odd", std::make_unique<HTTPClient>(Poco::URI(host.url())));
	ToolRegistry registry;
	std::vector<std::string> skipped;
	assertEqual(static_cast<std::size_t>(1), mcpHost.registerInto(registry, &skipped));
	assertTrue(registry.hasTool("good-name_1"));
	assertEqual(2u, static_cast<unsigned>(skipped.size()));
	assertTrue(skipped[0].starts_with("odd: fs.read") || skipped[1].starts_with("odd: fs.read"));
}


void MCPHostTest::testCollisions()
{
	Server first;
	first.registerTool("shared", "From the first.", nullptr, echo);
	Server second;
	second.registerTool("shared", "From the second.", nullptr, echo);
	second.registerTool("native", "Clashes with a native tool.", nullptr, echo);
	TestHTTPHost firstHost(first);
	firstHost.start();
	TestHTTPHost secondHost(second);
	secondHost.start();

	ToolRegistry registry;
	registry.registerTool("native", "", nullptr, [](const Object::Ptr&) { return std::string("native"); });
	MCPHost mcpHost;
	mcpHost.addServer("one", std::make_unique<HTTPClient>(Poco::URI(firstHost.url())));
	mcpHost.addServer("two", std::make_unique<HTTPClient>(Poco::URI(secondHost.url())));
	std::vector<std::string> skipped;
	assertEqual(static_cast<std::size_t>(1), mcpHost.registerInto(registry, &skipped));
	assertEqual(std::string("one"), mcpHost.toolOwners().at("shared"));
	assertEqual(2u, static_cast<unsigned>(skipped.size()));
	// The first server owns the name; the native tool is untouched.
	assertEqual(std::string("two: native (the name is taken)"), skipped[0]);
	assertEqual(std::string("two: shared (the name is taken by one)"), skipped[1]);
	assertEqual(std::string("native"), registry.executeTool("native", nullptr).content().getObject(0)->getValue<std::string>("text"));
}


void MCPHostTest::testResultPassesThrough()
{
	Server server;
	Poco::AI::MCP::Tool tool;
	tool.name = "structured";
	tool.outputSchema = Poco::JSON::Parser().parse("{\"type\":\"object\"}").extract<Object::Ptr>();
	tool.annotations = Poco::JSON::Parser().parse("{\"readOnlyHint\":true}").extract<Object::Ptr>();
	tool.handler = [](const Object::Ptr&, const RequestContext&)
	{
		ToolResult result;
		result.setStructuredContent(Poco::Dynamic::Var(Poco::JSON::Parser().parse("{\"answer\":42}").extract<Object::Ptr>()));
		result.setError();
		return result;
	};
	server.registerTool(tool);
	TestHTTPHost host(server);
	host.start();

	MCPHost mcpHost;
	mcpHost.addServer("s", std::make_unique<HTTPClient>(Poco::URI(host.url())));
	ToolRegistry registry;
	mcpHost.registerInto(registry);
	// The tool keeps its output schema and annotations.
	const Poco::AI::MCP::Tool registered = registry.tools()[0];
	assertTrue(registered.outputSchema != nullptr);
	assertTrue(registered.annotations->getValue<bool>("readOnlyHint"));
	// The result keeps its error flag and structured content.
	ToolResult result = registry.executeTool("structured", nullptr);
	assertTrue(result.isError());
	assertEqual(42, result.structuredContent().extract<Object::Ptr>()->getValue<int>("answer"));
	assertEqual(std::string("{\"answer\":42}"), Poco::AI::toolResultText(result));
}


void MCPHostTest::testAddServerFailure()
{
	MCPHost mcpHost;
	try
	{
		mcpHost.addServer("gone", std::make_unique<HTTPClient>(Poco::URI("http://127.0.0.1:1/mcp")));
		fail("an unreachable server must throw");
	}
	catch (const Poco::Exception&)
	{
	}
	assertEqual(static_cast<std::size_t>(0), mcpHost.serverCount());
	try
	{
		mcpHost.addServer("none", std::unique_ptr<Poco::AI::MCP::Client>());
		fail("a null client must be refused");
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}
}


void MCPHostTest::testDuplicateLabel()
{
	Server server;
	buildServer(server, "dup");
	TestHTTPHost host(server);
	host.start();
	MCPHost mcpHost;
	mcpHost.addServer("same", std::make_unique<HTTPClient>(Poco::URI(host.url())));
	try
	{
		mcpHost.addServer("same", std::make_unique<HTTPClient>(Poco::URI(host.url())));
		fail("a label must be unique");
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}
	assertEqual(static_cast<std::size_t>(1), mcpHost.serverCount());
}


void MCPHostTest::testServerWithoutTools()
{
	// A server that offers no tools is not asked for them.
	auto pClient = std::make_unique<ToollessClient>();
	ToollessClient& client = *pClient;
	MCPHost mcpHost;
	mcpHost.addServer("docs", std::move(pClient));
	assertEqual(static_cast<std::size_t>(1), mcpHost.serverCount());
	assertEqual(1u, static_cast<unsigned>(client.methods.size()));
	assertEqual(std::string("server/discover"), client.methods[0]);
	ToolRegistry registry;
	assertEqual(static_cast<std::size_t>(0), mcpHost.registerInto(registry));
}


void MCPHostTest::testPrefixedNames()
{
	// Under PREFIXED naming, tools of the same name on two servers keep apart,
	// and a name with a dot becomes one the models take; each still calls its
	// server's tool by the server's name.
	Server first;
	first.registerTool("fs.read", "Reads.", nullptr, [](const Object::Ptr&) { ToolResult result; result.addText("first"); return result; });
	Server second;
	second.registerTool("fs.read", "Reads.", nullptr, [](const Object::Ptr&) { ToolResult result; result.addText("second"); return result; });
	TestHTTPHost firstHost(first);
	firstHost.start();
	TestHTTPHost secondHost(second);
	secondHost.start();

	MCPHost mcpHost;
	assertTrue(mcpHost.getNaming() == MCPHost::Naming::REMOTE);
	mcpHost.setNaming(MCPHost::Naming::PREFIXED);
	assertTrue(mcpHost.getNaming() == MCPHost::Naming::PREFIXED);
	mcpHost.addServer("one", std::make_unique<HTTPClient>(Poco::URI(firstHost.url())));
	mcpHost.addServer("two hosts", std::make_unique<HTTPClient>(Poco::URI(secondHost.url())));
	ToolRegistry registry;
	std::vector<std::string> skipped;
	assertEqual(static_cast<std::size_t>(2), mcpHost.registerInto(registry, &skipped));
	assertTrue(skipped.empty());
	assertEqual(std::string("first"), registry.executeTool("one_fs_read", nullptr).content().getObject(0)->getValue<std::string>("text"));
	assertEqual(std::string("second"), registry.executeTool("two_hosts_fs_read", nullptr).content().getObject(0)->getValue<std::string>("text"));
	assertEqual(std::string("two hosts"), mcpHost.toolOwners().at("two_hosts_fs_read"));
}


void MCPHostTest::testPrefixOfAnotherServer()
{
	// A server cannot offer a tool under a name that is one of a server with a
	// longer label, whether that one has the tool or not.
	const auto answer = [](const std::string& text)
	{
		return [text](const Object::Ptr&) { ToolResult result; result.addText(text); return result; };
	};
	Server first;
	first.registerTool("hub_create", "Creates.", nullptr, answer("first"));
	first.registerTool("hub_delete", "Deletes.", nullptr, answer("first"));
	first.registerTool("status", "Tells.", nullptr, answer("first"));
	Server second;
	second.registerTool("create", "Creates.", nullptr, answer("second"));
	TestHTTPHost firstHost(first);
	firstHost.start();
	TestHTTPHost secondHost(second);
	secondHost.start();

	MCPHost mcpHost;
	mcpHost.setNaming(MCPHost::Naming::PREFIXED);
	mcpHost.addServer("git", std::make_unique<HTTPClient>(Poco::URI(firstHost.url())));
	mcpHost.addServer("git hub", std::make_unique<HTTPClient>(Poco::URI(secondHost.url())));
	ToolRegistry registry;
	std::vector<std::string> skipped;
	assertEqual(static_cast<std::size_t>(2), mcpHost.registerInto(registry, &skipped));
	assertEqual(std::string("git hub"), mcpHost.toolOwners().at("git_hub_create"));
	assertEqual(std::string("second"), firstText(registry.executeTool("git_hub_create", nullptr)));
	assertEqual(std::string("git"), mcpHost.toolOwners().at("git_status"));
	assertEqual(2u, static_cast<unsigned>(skipped.size()));
	assertEqual(std::string("git: git_hub_create (the name begins with the label of git hub)"), skipped[0]);
	assertEqual(std::string("git: git_hub_delete (the name begins with the label of git hub)"), skipped[1]);

	// A name as the server gives it has no label.
	MCPHost remoteNames;
	remoteNames.addServer("a", std::make_unique<HTTPClient>(Poco::URI(firstHost.url())));
	remoteNames.addServer("hub", std::make_unique<HTTPClient>(Poco::URI(secondHost.url())));
	ToolRegistry other;
	assertEqual(static_cast<std::size_t>(4), remoteNames.registerInto(other));
	assertEqual(std::string("a"), remoteNames.toolOwners().at("hub_create"));
}


void MCPHostTest::testCancelledRunCallsNoTool()
{
	// A tool of a run that is cancelled is not called on its server.
	Server server;
	int calls = 0;
	server.registerTool("count", "Counts.", nullptr, [&calls](const Object::Ptr&) { ++calls; return ToolResult(); });
	TestHTTPHost host(server);
	host.start();
	MCPHost mcpHost;
	mcpHost.addServer("s", std::make_unique<HTTPClient>(Poco::URI(host.url())));
	ToolRegistry registry;
	mcpHost.registerInto(registry);

	RequestContext context;
	context.cancelled = []() { return true; };
	ToolResult result = registry.executeTool("count", nullptr, context);
	assertTrue(result.isError());
	assertEqual(0, calls);
	// Nor is one whose run is cancelled while it waits for its turn.
	int asked = 0;
	context.cancelled = [&asked]() { return ++asked > 1; };
	assertTrue(registry.executeTool("count", nullptr, context).isError());
	assertEqual(0, calls);
	static_cast<void>(registry.executeTool("count", nullptr));
	assertEqual(1, calls);
}


void MCPHostTest::testCancelWhileServerIsBusy()
{
	// The calls to a server run one at a time. A tool that waits for its turn
	// ends when its run is cancelled, and is not called; one whose run goes on
	// is called when the server is free.
	std::atomic<int> calls{0};
	Poco::Event called;
	Poco::Event release(Poco::Event::EVENT_MANUALRESET);
	Server server;
	server.registerTool("hold", "Holds its caller.", nullptr, [&calls, &called, &release](const Object::Ptr&)
	{
		++calls;
		called.set();
		release.tryWait(30000);
		return ToolResult();
	});
	TestHTTPHost host(server);
	host.start();
	MCPHost mcpHost;
	mcpHost.addServer("s", std::make_unique<HTTPClient>(Poco::URI(host.url())));
	ToolRegistry registry;
	mcpHost.registerInto(registry);

	ToolRun busy;
	ToolRun stopped;
	ToolRun patient;
	startRun(busy, registry, "hold");
	const bool isBusy = called.tryWait(MAX_WAIT_MILLISECONDS);
	startRun(stopped, registry, "hold");
	startRun(patient, registry, "hold");
	const bool isAsked = stopped.asked.tryWait(MAX_WAIT_MILLISECONDS) && patient.asked.tryWait(MAX_WAIT_MILLISECONDS);
	stopped.cancelled = true;
	const bool hasEnded = stopped.thread.tryJoin(MAX_WAIT_MILLISECONDS);
	const int callsWhileBusy = calls;
	release.set();
	busy.thread.join();
	patient.thread.join();
	if (!hasEnded) stopped.thread.join();

	assertTrue(isBusy && isAsked);
	assertTrue(hasEnded);
	assertTrue(stopped.result.isError());
	assertEqual(1, callsWhileBusy);
	assertEqual(2, calls.load());
	assertTrue(!busy.result.isError());
	assertTrue(!patient.result.isError());
}


void MCPHostTest::testCancelOfRunningCall()
{
	// A cancel of the run ends the wait for a call that runs on its server.
	Poco::Event called;
	Poco::Event release(Poco::Event::EVENT_MANUALRESET);
	Server server;
	server.registerTool("hold", "Holds its caller.", nullptr, [&called, &release](const Object::Ptr&)
	{
		called.set();
		release.tryWait(30000);
		return ToolResult();
	});
	TestHTTPHost host(server);
	host.start();
	MCPHost mcpHost;
	mcpHost.addServer("s", std::make_unique<HTTPClient>(Poco::URI(host.url())));
	ToolRegistry registry;
	mcpHost.registerInto(registry);

	ToolRun run;
	startRun(run, registry, "hold");
	const bool isCalled = called.tryWait(MAX_WAIT_MILLISECONDS);
	run.cancelled = true;
	const bool hasEnded = run.thread.tryJoin(MAX_WAIT_MILLISECONDS);
	release.set();
	if (!hasEnded) run.thread.join();

	assertTrue(isCalled);
	assertTrue(hasEnded);
	assertTrue(run.result.isError());
	assertEqual(std::string("The run was cancelled during the call: the tool may have run."), firstText(run.result));
}


void MCPHostTest::testFailedCallFreesServer()
{
	// The server lists a tool it does not have: the call ends with an
	// exception. The next call does not wait for it.
	Server server;
	buildServer(server, "web");
	TestHTTPHost host(server);
	host.addListedTool("{\"name\":\"gone\",\"inputSchema\":{\"type\":\"object\"}}");
	host.start();
	MCPHost mcpHost;
	mcpHost.addServer("web", std::make_unique<HTTPClient>(Poco::URI(host.url())));
	ToolRegistry registry;
	assertEqual(static_cast<std::size_t>(2), mcpHost.registerInto(registry));

	assertTrue(registry.executeTool("gone", nullptr).isError());
	const Poco::Clock start;
	RequestContext context;
	context.cancelled = [&start]() { return start.isElapsed(10*Poco::Clock::resolution()); };
	assertTrue(!registry.executeTool("web_echo", nullptr, context).isError());
}


void MCPHostTest::testFailedCallNamesNoAddress()
{
	// The result of a call goes to the model and into the chat. What a
	// failure tells of the network of the host is for the log only, and what
	// the server answers is for both.
	Server server;
	buildServer(server, "web");
	std::atomic<bool> isBroken{false};
	TestHTTPHost host(server);
	host.addListedTool("{\"name\":\"gone\",\"inputSchema\":{\"type\":\"object\"}}");
	host.setInterceptor([&isBroken](Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response)
	{
		if (!isBroken) return false;
		std::string body;
		Poco::StreamCopier::copyToString(request.stream(), body);
		response.setStatusAndReason(Poco::Net::HTTPResponse::HTTP_BAD_GATEWAY);
		response.send() << "No route to 10.1.2.3";
		return true;
	});
	host.start();
	std::function<void ()> failure;
	auto pClient = std::make_unique<HTTPClient>(Poco::URI(host.url()));
	pClient->setRequestHook([&failure](Poco::Net::HTTPRequest&)
	{
		if (failure != nullptr) failure();
	});
	MCPHost mcpHost;
	mcpHost.addServer("web", std::move(pClient));
	ToolRegistry registry;
	mcpHost.registerInto(registry);
	std::ostringstream log;
	Poco::Logger& logger = Poco::Logger::get("AI.MCPHost");
	const Poco::Channel::Ptr pChannel = logger.getChannel();
	const int level = logger.getLevel();
	logger.setChannel(new Poco::StreamChannel(log));
	logger.setLevel(Poco::Message::PRIO_WARNING);
	const std::string answered = firstText(registry.executeTool("gone", nullptr));
	const std::string logged = log.str();
	isBroken = true;
	const std::string refused = firstText(registry.executeTool("web_echo", nullptr));
	// A hook of the application may throw what it likes.
	failure = []() { throw std::runtime_error("no tunnel to 10.1.2.4"); };
	const std::string failed = firstText(registry.executeTool("web_echo", nullptr));
	failure = nullptr;
	const std::string port = std::to_string(host.port());
	host.stop();
	const std::string unreachable = firstText(registry.executeTool("web_echo", nullptr));
	logger.setChannel(pChannel);
	logger.setLevel(level);
	assertTrue(answered.find("gone") != std::string::npos);
	assertEqual(std::string(), logged);
	assertEqual(std::string("Tool execution failed: HTTP Exception"), refused);
	assertEqual(std::string("Tool execution failed"), failed);
	assertTrue(unreachable.starts_with("Tool execution failed: "));
	assertTrue(unreachable.find(port) == std::string::npos);
	assertTrue(log.str().find("10.1.2.3") != std::string::npos);
	assertTrue(log.str().find("10.1.2.4") != std::string::npos);
	assertTrue(log.str().find(port) != std::string::npos);
}


void MCPHostTest::testExceptionsOfTheClient()
{
	// What a server sends may be long: the log gets only its start. A
	// question for the client of the application is no failure.
	Server server;
	buildServer(server, "web");
	TestHTTPHost host(server);
	host.start();
	std::function<void ()> failure;
	auto pClient = std::make_unique<HTTPClient>(Poco::URI(host.url()));
	pClient->setRequestHook([&failure](Poco::Net::HTTPRequest&)
	{
		if (failure != nullptr) failure();
	});
	MCPHost mcpHost;
	mcpHost.addServer("web", std::move(pClient));
	ToolRegistry registry;
	assertEqual(static_cast<std::size_t>(1), mcpHost.registerInto(registry));
	std::ostringstream log;
	Poco::Logger& logger = Poco::Logger::get("AI.MCPHost");
	const Poco::Channel::Ptr pChannel = logger.getChannel();
	const int level = logger.getLevel();
	logger.setChannel(new Poco::StreamChannel(log));
	logger.setLevel(Poco::Message::PRIO_WARNING);
	failure = []() { throw Poco::ProtocolException(std::string(100000, 'x')); };
	const std::string failed = firstText(registry.executeTool("web_echo", nullptr));
	logger.setChannel(pChannel);
	logger.setLevel(level);
	assertEqual(std::string("Tool execution failed: Protocol error"), failed);
	assertTrue(log.str().find("xxx") != std::string::npos);
	assertTrue(log.str().size() < 1000);

	failure = []() { throw Poco::AI::MCP::InputRequiredException("state"); };
	const std::vector<Poco::AI::MCP::Tool> tools = registry.tools();
	try
	{
		tools[0].handler(new Object, RequestContext());
		fail("the question must reach the caller of the tool");
	}
	catch (const Poco::AI::MCP::InputRequiredException& exc)
	{
		assertEqual(std::string("state"), exc.requestState());
	}
}


void MCPHostTest::setUp()
{
}


void MCPHostTest::tearDown()
{
}


CppUnit::Test* MCPHostTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("MCPHostTest");

	CppUnit_addTest(pSuite, MCPHostTest, testRegisterIntoOverHTTP);
	CppUnit_addTest(pSuite, MCPHostTest, testRegisterIntoOverStreams);
	CppUnit_addTest(pSuite, MCPHostTest, testNamesTheModelsRefuse);
	CppUnit_addTest(pSuite, MCPHostTest, testCollisions);
	CppUnit_addTest(pSuite, MCPHostTest, testResultPassesThrough);
	CppUnit_addTest(pSuite, MCPHostTest, testAddServerFailure);
	CppUnit_addTest(pSuite, MCPHostTest, testDuplicateLabel);
	CppUnit_addTest(pSuite, MCPHostTest, testServerWithoutTools);
	CppUnit_addTest(pSuite, MCPHostTest, testPrefixedNames);
	CppUnit_addTest(pSuite, MCPHostTest, testPrefixOfAnotherServer);
	CppUnit_addTest(pSuite, MCPHostTest, testCancelledRunCallsNoTool);
	CppUnit_addTest(pSuite, MCPHostTest, testCancelWhileServerIsBusy);
	CppUnit_addTest(pSuite, MCPHostTest, testCancelOfRunningCall);
	CppUnit_addTest(pSuite, MCPHostTest, testFailedCallFreesServer);
	CppUnit_addTest(pSuite, MCPHostTest, testFailedCallNamesNoAddress);
	CppUnit_addTest(pSuite, MCPHostTest, testExceptionsOfTheClient);

	return pSuite;
}
