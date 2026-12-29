//
// ToolsTest.cpp
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ToolsTest.h"
#include "MCPTestHelpers.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/AI/MCP/Server.h"
#include "Poco/AI/MCP/Message.h"
#include "Poco/AI/MCP/MCPException.h"
#include "Poco/JSON/Object.h"
#include "Poco/JSON/Array.h"
#include "Poco/JSON/Parser.h"
#include "Poco/Event.h"
#include "Poco/Thread.h"
#include "Poco/Exception.h"
#include <atomic>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <algorithm>
#include <type_traits>
#include <utility>
#include <vector>


using Poco::AI::MCP::Server;
using Poco::AI::MCP::Request;
using Poco::AI::MCP::Tool;
using Poco::AI::MCP::ToolResult;
using Poco::AI::MCP::ResourceContents;
using Poco::AI::MCP::RequestContext;
using ErrorCode = Poco::AI::MCP::Response::ErrorCode;
using Id = Poco::AI::MCP::Request::Id;
using Poco::JSON::Object;
using Poco::JSON::Array;
using MCPTest::request;
using MCPTest::errorCode;
using MCPTest::holdByValue;
using MCPTest::result;
using MCPTest::code;


namespace
{
	[[nodiscard]] Object::Ptr parse(const std::string& json)
	{
		Poco::JSON::Parser parser;
		return parser.parse(json).extract<Object::Ptr>();
	}


	void buildServer(Server& server)
	{
		server.registerTool("echo", "Echo back the message.", parse("{\"type\":\"object\",\"properties\":{\"message\":{\"type\":\"string\"}}}"),
			[](const Object::Ptr& pArgs)
			{
				ToolResult toolResult;
				toolResult.addText(pArgs->optValue<std::string>("message", ""));
				return toolResult;
			});

		server.registerTool("boom", "Always throws.", nullptr,
			[](const Object::Ptr&) -> ToolResult
			{
				throw Poco::RuntimeException("kaboom");
			});
	}


	[[nodiscard]] Object::Ptr callTool(Server& server, int id, const Poco::Dynamic::Var& name, const Poco::Dynamic::Var& arguments = Poco::Dynamic::Var())
	{
		Object::Ptr pParams = new Object;
		pParams->set("name", name);
		if (!arguments.isEmpty()) pParams->set("arguments", arguments);
		return server.handle(request(Id(id), "tools/call", pParams));
	}


	[[nodiscard]] std::string firstText(const Object::Ptr& pResult)
	{
		return pResult->getArray("content")->getObject(0)->getValue<std::string>("text");
	}


	[[nodiscard]] Tool annotatedTool(const std::string& parent, std::size_t count)
		/// A tool with count annotated parameters (p0, p1, ...) in an object
		/// parameter named parent.
	{
		Object::Ptr pParameters = new Object;
		for (std::size_t i = 0; i < count; ++i)
		{
			const std::string name = "p" + std::to_string(i);
			Object::Ptr pParameter = new Object;
			pParameter->set("type", "string");
			pParameter->set("x-mcp-header", name);
			pParameters->set(name, pParameter);
		}
		Object::Ptr pParent = new Object;
		pParent->set("type", "object");
		pParent->set("properties", pParameters);
		Object::Ptr pProperties = new Object;
		pProperties->set(parent, pParent);
		Tool tool;
		tool.name = "annotated";
		tool.inputSchema = new Object;
		tool.inputSchema->set("type", "object");
		tool.inputSchema->set("properties", pProperties);
		tool.handler = [](const Object::Ptr&, const RequestContext&) { return ToolResult(); };
		return tool;
	}


	[[nodiscard]] Tool namedTool(const std::string& name)
		/// A tool with one annotated parameter, with the name in its
		/// annotation.
	{
		Tool tool = annotatedTool("parent", 1);
		tool.inputSchema->getObject("properties")->getObject("parent")->getObject("properties")->getObject("p0")->set("x-mcp-header", name);
		return tool;
	}


	[[nodiscard]] std::string textOf(const ToolResult& toolResult, unsigned index)
		/// The text of a block of the result.
	{
		return toolResult.content().getObject(index)->getValue<std::string>("text");
	}


	[[nodiscard]] bool hasContent(const ToolResult& toolResult)
		/// Returns false for a result that was moved from, which has no content
		/// array.
	{
		try
		{
			static_cast<void>(toolResult.content());
			return true;
		}
		catch (const Poco::NullPointerException&)
		{
			return false;
		}
	}
}


ToolsTest::ToolsTest(const std::string& name):
	CppUnit::TestCase(name)
{
}


ToolsTest::~ToolsTest() = default;


void ToolsTest::testToolsList()
{
	Server server;
	buildServer(server);
	Tool tool;
	tool.name = "annotated";
	tool.title = "Annotated tool";
	tool.description = "Has every optional member.";
	tool.inputSchema = parse("{\"type\":\"object\",\"additionalProperties\":false}");
	tool.outputSchema = parse("{\"type\":\"object\",\"properties\":{\"n\":{\"type\":\"integer\"}}}");
	tool.annotations = parse("{\"readOnlyHint\":true}");
	tool.handler = [](const Object::Ptr&, const RequestContext&) { return ToolResult(); };
	server.registerTool(tool);

	Array::Ptr pTools = result(server.handle(request(Id(1), "tools/list")))->getArray("tools");
	assertEqual(3u, static_cast<unsigned>(pTools->size()));
	// In name order.
	assertEqual(std::string("annotated"), pTools->getObject(0)->getValue<std::string>("name"));
	assertEqual(std::string("boom"), pTools->getObject(1)->getValue<std::string>("name"));
	assertEqual(std::string("echo"), pTools->getObject(2)->getValue<std::string>("name"));

	Object::Ptr pAnnotated = pTools->getObject(0);
	assertEqual(std::string("Annotated tool"), pAnnotated->getValue<std::string>("title"));
	assertTrue(pAnnotated->getObject("outputSchema")->isObject("properties"));
	assertTrue(pAnnotated->getObject("annotations")->getValue<bool>("readOnlyHint"));

	// A tool registered without a schema takes no particular arguments.
	Object::Ptr pBoomSchema = pTools->getObject(1)->getObject("inputSchema");
	assertEqual(std::string("object"), pBoomSchema->getValue<std::string>("type"));
	assertTrue(!pTools->getObject(1)->has("outputSchema"));
	assertTrue(!pTools->getObject(1)->has("title"));
}


void ToolsTest::testSchemasAreCopied()
{
	Server server;
	Object::Ptr pSchema = parse("{\"type\":\"object\",\"properties\":{\"a\":{\"type\":\"string\"}}}");
	server.registerTool("t", "", pSchema, [](const Object::Ptr&) { return ToolResult(); });

	Object::Ptr pListed = result(server.handle(request(Id(1), "tools/list")))->getArray("tools")->getObject(0)->getObject("inputSchema");
	assertTrue(pListed.get() != pSchema.get());
	assertTrue(pListed->getObject("properties").get() != pSchema->getObject("properties").get());
	assertEqual(std::string("string"), pListed->getObject("properties")->getObject("a")->getValue<std::string>("type"));
}


void ToolsTest::testConcurrentReplies()
{
	// Replies serialized on several threads at once share no JSON object, so
	// each serialization equals the one made alone. A shared schema object
	// rarely shows here as a wrong reply: the data race it causes is what
	// ThreadSanitizer reports, so the test catches it only in a TSan build.
	Server server;
	Object::Ptr pSchema = parse("{\"type\":\"object\",\"properties\":{\"text\":{\"type\":\"string\",\"description\":\"caf\\u00e9 \\u20ac \\u65e5\"}}}");
	server.registerTool("unicode", "Unicode in the schema.", pSchema, [](const Object::Ptr&) { return ToolResult(); });
	const std::string expected = Poco::AI::MCP::serialize(server.handle(request(Id(1), "tools/list")));

	std::atomic<int> mismatches(0);
	std::vector<std::unique_ptr<Poco::Thread>> threads;
	for (int t = 0; t < 4; ++t)
	{
		threads.push_back(std::make_unique<Poco::Thread>());
		threads.back()->startFunc([&server, &expected, &mismatches]()
		{
			for (int i = 0; i < 50; ++i)
			{
				if (Poco::AI::MCP::serialize(server.handle(request(Id(1), "tools/list"))) != expected) ++mismatches;
			}
		});
	}
	for (auto& pThread: threads) pThread->join();
	assertEqual(0, mismatches.load());
}


void ToolsTest::testKeptResultIsExtended()
{
	// A tool that keeps a result and adds to a copy of it: every caller gets
	// what the tool keeps and its own part, also when calls run at the same
	// time.
	Server server;
	ToolResult kept;
	kept.addText("The accounts:");
	server.registerTool("balance", "Keeps the first line of its answer.", nullptr,
		[kept](const Object::Ptr& pArgs)
		{
			ToolResult toolResult(kept);
			toolResult.addText(pArgs->getValue<std::string>("user"));
			return toolResult;
		});
	const auto answered = [&server](const std::string& user)
	{
		Object::Ptr pArgs = new Object;
		pArgs->set("user", user);
		const Array::Ptr pContent = result(callTool(server, 1, std::string("balance"), pArgs))->getArray("content");
		return pContent->size() == 2 && pContent->getObject(1)->getValue<std::string>("text") == user;
	};
	assertTrue(answered("alice"));
	assertTrue(answered("bob"));

	std::atomic<int> failures(0);
	std::vector<std::unique_ptr<Poco::Thread>> threads;
	for (int t = 0; t < 4; ++t)
	{
		threads.push_back(std::make_unique<Poco::Thread>());
		threads.back()->startFunc([&answered, &failures, t]()
		{
			const std::string user = "user " + std::to_string(t);
			for (int i = 0; i < 50; ++i)
			{
				if (!answered(user)) ++failures;
			}
		});
	}
	for (auto& pThread: threads) pThread->join();
	assertEqual(0, failures.load());
}


void ToolsTest::testToolsCall()
{
	Server server;
	buildServer(server);
	Object::Ptr pArgs = new Object;
	pArgs->set("message", "hello");
	Object::Ptr pReply = callTool(server, 2, std::string("echo"), pArgs);
	Object::Ptr pResult = result(pReply);
	assertEqual(2, pReply->getValue<int>("id"));
	assertTrue(!pResult->getValue<bool>("isError"));
	assertEqual(std::string("hello"), firstText(pResult));

	// Arguments may be left out.
	pResult = result(callTool(server, 3, std::string("echo")));
	assertEqual(std::string(""), firstText(pResult));

	// A handler may ask cancelled() itself: nothing cancels a request the
	// server serves.
	Tool asks;
	asks.name = "asks";
	asks.handler = [](const Object::Ptr&, const Poco::AI::MCP::RequestContext& context)
	{
		ToolResult answer;
		answer.addText(context.cancelled() ? "cancelled" : "running");
		return answer;
	};
	server.registerTool(asks);
	pResult = result(callTool(server, 4, std::string("asks")));
	assertTrue(!pResult->getValue<bool>("isError"));
	assertEqual(std::string("running"), firstText(pResult));
}


void ToolsTest::testCallErrors()
{
	Server server;
	buildServer(server);

	// Unknown tool.
	Object::Ptr pReply = callTool(server, 1, std::string("nope"));
	assertEqual(code(ErrorCode::INVALID_PARAMS), errorCode(pReply));
	assertEqual(1, pReply->getValue<int>("id"));

	// A name that is not a string, null included.
	assertEqual(code(ErrorCode::INVALID_PARAMS), errorCode(callTool(server, 2, 42)));
	assertEqual(code(ErrorCode::INVALID_PARAMS), errorCode(server.handle(MCPTest::request(Id(3), "tools/call", parse("{\"name\":null}")))));
	assertEqual(code(ErrorCode::INVALID_PARAMS), errorCode(server.handle(MCPTest::request(Id(4), "tools/call"))));

	// Arguments that are not an object.
	assertEqual(code(ErrorCode::INVALID_PARAMS), errorCode(callTool(server, 5, std::string("echo"), std::string("not an object"))));
	pReply = server.handle(MCPTest::request(Id(6), "tools/call", parse("{\"name\":\"echo\",\"arguments\":[1,2]}")));
	assertEqual(code(ErrorCode::INVALID_PARAMS), errorCode(pReply));
	assertEqual(6, pReply->getValue<int>("id"));
	// An object held by value is refused too: the handler gets a non-null arguments object.
	assertEqual(code(ErrorCode::INVALID_PARAMS), errorCode(callTool(server, 7, std::string("echo"), Poco::JSON::Object())));
}


void ToolsTest::testHandlerThrowIsToolError()
{
	Server server;
	buildServer(server);
	Object::Ptr pResult = result(callTool(server, 1, std::string("boom")));
	assertTrue(pResult != nullptr);
	assertTrue(pResult->getValue<bool>("isError"));
	assertEqual(std::string("Runtime exception: kaboom"), firstText(pResult));

	// An exception of another library is a failure of the tool as well, also
	// one that is no std::exception and has no text.
	server.registerTool("standard", "Throws a standard exception.", nullptr, [](const Object::Ptr&) -> ToolResult { throw std::runtime_error("no such table"); });
	pResult = result(callTool(server, 2, std::string("standard")));
	assertTrue(pResult != nullptr);
	assertTrue(pResult->getValue<bool>("isError"));
	assertEqual(std::string("no such table"), firstText(pResult));
	server.registerTool("other", "Throws a number.", nullptr, [](const Object::Ptr&) -> ToolResult { throw 42; });
	pResult = result(callTool(server, 3, std::string("other")));
	assertTrue(pResult != nullptr);
	assertTrue(pResult->getValue<bool>("isError"));
	assertEqual(std::string("unknown exception"), firstText(pResult));
}


void ToolsTest::testHandlerRefusesCall()
{
	Server server;
	buildServer(server);
	server.registerTool("guarded", "Refuses the call.", nullptr,
		[](const Object::Ptr&) -> ToolResult
		{
			throw Poco::AI::MCP::RequestRefusedException("The request state was changed", static_cast<int>(ErrorCode::INVALID_PARAMS));
		});
	server.registerTool("proxy", "Fails with the error of another server.", nullptr,
		[](const Object::Ptr&) -> ToolResult
		{
			throw Poco::AI::MCP::MCPException("Method not found: upstream/method", static_cast<int>(ErrorCode::METHOD_NOT_FOUND));
		});

	// A RequestRefusedException refuses the call itself: an error reply
	// with its code and message, not a result of the tool.
	Object::Ptr pReply = callTool(server, 7, std::string("guarded"));
	assertEqual(code(ErrorCode::INVALID_PARAMS), errorCode(pReply));
	assertEqual(7, pReply->getValue<int>("id"));
	assertEqual(std::string("The request state was changed"), pReply->getObject("error")->getValue<std::string>("message"));
	assertTrue(result(pReply) == nullptr);

	// An MCPException of another kind, e.g. the error of a server the tool
	// called itself, is a failure of the tool.
	pReply = callTool(server, 8, std::string("proxy"));
	assertEqual(0, errorCode(pReply));
	assertTrue(result(pReply)->getValue<bool>("isError"));
	assertTrue(firstText(result(pReply)).find("upstream/method") != std::string::npos);
}


void ToolsTest::testMissingCapability()
{
	Server server;
	Tool summarize;
	summarize.name = "summarize";
	summarize.handler = [](const Object::Ptr&, const RequestContext& context)
	{
		context.requireCapability("sampling");
		ToolResult toolResult;
		toolResult.addText(context.hasCapability("roots") ? "sampling and roots" : "sampling");
		return toolResult;
	};
	server.registerTool(summarize);

	// A client that did not declare the capability is told which one the
	// request needs.
	Object::Ptr pReply = callTool(server, 3, std::string("summarize"));
	assertEqual(code(ErrorCode::MISSING_REQUIRED_CLIENT_CAPABILITY), errorCode(pReply));
	assertEqual(3, pReply->getValue<int>("id"));
	const Object::Ptr pRequired = pReply->getObject("error")->getObject("data")->getObject("requiredCapabilities");
	assertEqual(static_cast<std::size_t>(1), pRequired->size());
	assertTrue(pRequired->isObject("sampling"));

	Object::Ptr pParams = new Object;
	pParams->set("name", "summarize");
	Object::Ptr pRequest = MCPTest::declare(request(Id(4), "tools/call", pParams), "sampling");
	assertEqual(std::string("sampling"), firstText(result(server.handle(pRequest))));

	// The exception names the capability, and carries the code of the error.
	try
	{
		RequestContext().requireCapability("roots");
		fail("a capability that was not declared must throw");
	}
	catch (const Poco::AI::MCP::MissingCapabilityException& exc)
	{
		assertEqual(std::string("roots"), exc.capability());
		assertEqual(code(ErrorCode::MISSING_REQUIRED_CLIENT_CAPABILITY), exc.code());
		Poco::Exception* pClone = exc.clone();
		assertEqual(std::string("roots"), dynamic_cast<Poco::AI::MCP::MissingCapabilityException&>(*pClone).capability());
		delete pClone;
	}

	// A capability is an object: a client that sets it to another value did
	// not declare it.
	MCPTest::metaOf(pRequest)->getObject(Poco::AI::MCP::META_CLIENT_CAPABILITIES)->set("sampling", true);
	assertEqual(code(ErrorCode::MISSING_REQUIRED_CLIENT_CAPABILITY), errorCode(server.handle(pRequest)));
}


void ToolsTest::testProgress()
{
	Server server;
	Tool work;
	work.name = "work";
	work.handler = [](const Object::Ptr&, const RequestContext& context)
	{
		context.progress(1, 4, "one of four");
		context.progress(2.5);
		return ToolResult();
	};
	server.registerTool(work);
	Object::Ptr pParams = new Object;
	pParams->set("name", "work");

	// The transport takes the notifications of a handler.
	std::vector<Object::Ptr> notifications;
	RequestContext context;
	context.notify = [&notifications](const Object::Ptr& pNotification) { notifications.push_back(pNotification); };

	Object::Ptr pRequest = request(Id(1), "tools/call", pParams);
	MCPTest::metaOf(pRequest)->set("progressToken", "token-1");
	assertEqual(0, errorCode(server.handle(pRequest, context)));
	assertEqual(static_cast<std::size_t>(2), notifications.size());
	assertEqual(std::string("notifications/progress"), notifications[0]->getValue<std::string>("method"));
	assertTrue(!notifications[0]->has("id"));
	Object::Ptr pProgress = notifications[0]->getObject("params");
	assertEqual(std::string("token-1"), pProgress->getValue<std::string>("progressToken"));
	assertEqual(1.0, pProgress->getValue<double>("progress"));
	assertEqual(4.0, pProgress->getValue<double>("total"));
	assertEqual(std::string("one of four"), pProgress->getValue<std::string>("message"));
	pProgress = notifications[1]->getObject("params");
	assertEqual(2.5, pProgress->getValue<double>("progress"));
	assertTrue(!pProgress->has("total"));
	assertTrue(!pProgress->has("message"));

	// A token is a string or an integer, and comes back as it was sent.
	notifications.clear();
	MCPTest::metaOf(pRequest)->set("progressToken", 17);
	assertEqual(0, errorCode(server.handle(pRequest, context)));
	assertEqual(static_cast<std::size_t>(2), notifications.size());
	assertTrue(notifications[0]->getObject("params")->get("progressToken").isInteger());
	assertEqual(17, notifications[0]->getObject("params")->getValue<int>("progressToken"));

	// A progress that is no number is not sent, and a total that is none
	// is left out.
	Tool broken;
	broken.name = "broken";
	broken.handler = [](const Object::Ptr&, const RequestContext& callContext)
	{
		callContext.progress(std::numeric_limits<double>::quiet_NaN());
		callContext.progress(std::numeric_limits<double>::infinity());
		callContext.progress(1, std::numeric_limits<double>::infinity());
		return ToolResult();
	};
	server.registerTool(broken);
	notifications.clear();
	Object::Ptr pBroken = new Object;
	pBroken->set("name", "broken");
	Object::Ptr pBrokenRequest = request(Id(2), "tools/call", pBroken);
	MCPTest::metaOf(pBrokenRequest)->set("progressToken", "token-3");
	assertEqual(0, errorCode(server.handle(pBrokenRequest, context)));
	assertEqual(static_cast<std::size_t>(1), notifications.size());
	assertEqual(1.0, notifications[0]->getObject("params")->getValue<double>("progress"));
	assertTrue(!notifications[0]->getObject("params")->has("total"));

	// No token, or a value that is none: the client asked for no progress.
	notifications.clear();
	MCPTest::metaOf(pRequest)->set("progressToken", true);
	assertEqual(0, errorCode(server.handle(pRequest, context)));
	MCPTest::metaOf(pRequest)->remove("progressToken");
	assertEqual(0, errorCode(server.handle(pRequest, context)));
	assertTrue(notifications.empty());

	// A transport that sends no notifications: the handler runs as well.
	MCPTest::metaOf(pRequest)->set("progressToken", "token-2");
	assertEqual(0, errorCode(server.handle(pRequest)));
}


void ToolsTest::testReplacedHandlerEndsAfterTheLock()
{
	// What a handler holds may take its time to end, such as the client of
	// another server. The server answers other threads meanwhile.
	using Registration = std::function<void (Server& server, const std::shared_ptr<void>& pHeld)>;
	const std::vector<Registration> registrations = {
		[](Server& server, const std::shared_ptr<void>& pHeld)
		{
			server.registerTool("t", "", nullptr, [pHeld](const Object::Ptr&) { return ToolResult(); });
		},
		[](Server& server, const std::shared_ptr<void>& pHeld)
		{
			Poco::AI::MCP::Resource resource;
			resource.uri = "r:1";
			server.registerResource(resource, [pHeld](const std::string&, const RequestContext&) { return ResourceContents(); });
		},
		[](Server& server, const std::shared_ptr<void>& pHeld)
		{
			Poco::AI::MCP::ResourceTemplate resourceTemplate;
			resourceTemplate.uriTemplate = "r:{id}";
			server.registerResourceTemplate(resourceTemplate, [pHeld](const std::string&, const std::map<std::string, std::string>&, const RequestContext&) { return ResourceContents(); });
		},
		[](Server& server, const std::shared_ptr<void>& pHeld)
		{
			Poco::AI::MCP::Prompt prompt;
			prompt.name = "p";
			server.registerPrompt(prompt, [pHeld](const Object::Ptr&, const RequestContext&) { return Array::Ptr(); });
		},
		[](Server& server, const std::shared_ptr<void>& pHeld)
		{
			server.registerPromptCompleter("p", [pHeld](const std::string&, const std::string&, const std::map<std::string, std::string>&, const RequestContext&) { return std::vector<std::string>(); });
		},
		[](Server& server, const std::shared_ptr<void>& pHeld)
		{
			server.registerResourceCompleter("r:{id}", [pHeld](const std::string&, const std::string&, const std::map<std::string, std::string>&, const RequestContext&) { return std::vector<std::string>(); });
		}
	};
	for (const Registration& registerHandler: registrations)
	{
		Server server;
		Poco::Event ending;
		Poco::Event answered;
		bool answeredInTime = false;
		std::shared_ptr<void> pHeld(nullptr, [&ending, &answered, &answeredInTime](void*)
		{
			ending.set();
			answeredInTime = answered.tryWait(10000);
		});
		registerHandler(server, pHeld);
		pHeld.reset();

		Poco::Thread other;
		other.startFunc([&server, &ending, &answered]()
		{
			ending.tryWait(10000);
			static_cast<void>(server.findTool("t"));
			answered.set();
		});
		registerHandler(server, nullptr);
		other.join();
		assertTrue(answeredInTime);
	}
}


void ToolsTest::testRegistrationRefused()
{
	Server server;
	try
	{
		server.registerTool("", "", nullptr, [](const Object::Ptr&) { return ToolResult(); });
		fail("a tool without a name must be refused");
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}
	try
	{
		server.registerTool("x", "", nullptr, Poco::AI::MCP::Tool::Handler());
		fail("a tool without a handler must be refused");
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}
	Tool tool;
	tool.name = "no-handler";
	try
	{
		server.registerTool(tool);
		fail("a tool without a handler must be refused");
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}

	// An input schema must describe an object.
	constexpr const char* SCHEMAS[] = {"{}", "{\"type\":\"string\"}", "{\"type\":[\"object\",\"null\"]}"};
	for (const char* schema: SCHEMAS)
	{
		try
		{
			server.registerTool("bad-schema", "", parse(schema), [](const Object::Ptr&) { return ToolResult(); });
			fail(std::string("an input schema that is not of type object must be refused: ") + schema);
		}
		catch (const Poco::InvalidArgumentException&)
		{
		}
	}

	// So must its x-mcp-header annotations, which clients would leave out.
	constexpr const char* ANNOTATED[] = {
		"{\"type\":\"object\",\"x-mcp-header\":\"Root\"}",
		"{\"type\":\"object\",\"properties\":{\"a\":{\"type\":\"string\",\"x-mcp-header\":\"\"}}}",
		"{\"type\":\"object\",\"properties\":{\"a\":{\"type\":\"string\",\"x-mcp-header\":\"Not a token\"}}}",
		"{\"type\":\"object\",\"properties\":{\"a\":{\"type\":\"number\",\"x-mcp-header\":\"A\"}}}",
		"{\"type\":\"object\",\"properties\":{\"a\":{\"type\":\"string\",\"x-mcp-header\":\"Same\"},\"b\":{\"type\":\"string\",\"x-mcp-header\":\"SAME\"}}}",
		"{\"type\":\"object\",\"properties\":{\"a\":{\"type\":\"array\",\"items\":{\"type\":\"string\",\"x-mcp-header\":\"Item\"}}}}",
		"{\"type\":\"object\",\"properties\":{\"a\":{\"oneOf\":[{\"type\":\"string\",\"x-mcp-header\":\"One\"}]}}}"
	};
	for (const char* schema: ANNOTATED)
	{
		try
		{
			server.registerTool("bad-annotation", "", parse(schema), [](const Object::Ptr&) { return ToolResult(); });
			fail(std::string("an x-mcp-header annotation that is not valid must be refused: ") + schema);
		}
		catch (const Poco::InvalidArgumentException&)
		{
		}
	}
	assertEqual(0u, static_cast<unsigned>(result(server.handle(request(Id(1), "tools/list")))->getArray("tools")->size()));
}


void ToolsTest::testHeaderAnnotations()
{
	Tool tool;
	tool.name = "route";
	assertTrue(tool.headerAnnotations().empty());
	tool.inputSchema = parse(
		"{\"type\":\"object\",\"properties\":{"
		"\"region\":{\"type\":\"string\",\"x-mcp-header\":\"Region\"},"
		"\"plain\":{\"type\":\"string\"},"
		"\"nested\":{\"type\":\"object\",\"properties\":{\"count\":{\"type\":\"integer\",\"x-mcp-header\":\"Count\"}}}}}");
	const std::vector<Tool::HeaderAnnotation> annotations = tool.headerAnnotations();
	assertEqual(2u, static_cast<unsigned>(annotations.size()));
	const auto named = [&annotations](const std::string& name)
	{
		const auto it = std::find_if(annotations.begin(), annotations.end(), [&name](const Tool::HeaderAnnotation& annotation) { return annotation.name == name; });
		return it == annotations.end() ? Tool::HeaderAnnotation() : *it;
	};
	assertTrue(named("Region").path == std::vector<std::string>({"region"}));
	assertEqual(std::string("string"), named("Region").type);
	assertTrue(named("Count").path == std::vector<std::string>({"nested", "count"}));
	assertEqual(std::string("integer"), named("Count").type);

	tool.inputSchema = parse("{\"type\":\"object\",\"properties\":{\"n\":{\"type\":\"number\",\"x-mcp-header\":\"N\"}}}");
	try
	{
		static_cast<void>(tool.headerAnnotations());
		fail("an annotation on a number is not valid");
	}
	catch (const Poco::DataFormatException&)
	{
	}
}


void ToolsTest::testSchemaHeldByValue()
{
	// An application that builds a schema can hold the objects and arrays in
	// it by value.
	Object region;
	region.set("type", "string");
	region.set("x-mcp-header", "Region");
	Object properties;
	properties.set("region", region);
	Object route;
	route.set("type", "object");
	route.set("properties", properties);
	Object::Ptr pProperties = new Object;
	pProperties->set("route", route);
	Tool tool;
	tool.name = "route";
	tool.handler = [](const Object::Ptr&, const RequestContext&) { return ToolResult(); };
	tool.inputSchema = new Object;
	tool.inputSchema->set("type", "object");
	tool.inputSchema->set("properties", pProperties);
	const std::vector<Tool::HeaderAnnotation> annotations = tool.headerAnnotations();
	assertEqual(static_cast<std::size_t>(1), annotations.size());
	assertEqual(std::string("Region"), annotations[0].name);
	assertTrue(annotations[0].path == std::vector<std::string>({"route", "region"}));

	// The server registers such a tool, and lists it like any other.
	Server server;
	server.registerTool(tool);
	const Object::Ptr pListed = result(server.handle(request(Id(1), "tools/list")))->getArray("tools")->getObject(0);
	assertEqual(annotations.size(), Tool::fromObject(pListed).headerAnnotations().size());

	// So can one that builds the entry of a list.
	const Object::Ptr pEntry = parse("{\"name\":\"route\",\"inputSchema\":{\"type\":\"object\"},\"outputSchema\":{\"type\":\"array\"},\"annotations\":{\"title\":\"Route\"}}");
	for (const char* pName: {"inputSchema", "outputSchema", "annotations"}) holdByValue(pEntry, pName);
	const Tool read = Tool::fromObject(pEntry);
	assertEqual(std::string("object"), read.inputSchema->getValue<std::string>("type"));
	assertEqual(std::string("array"), read.outputSchema->getValue<std::string>("type"));
	assertEqual(std::string("Route"), read.annotations->getValue<std::string>("title"));

	// An annotation that is not valid is found in them as well.
	Array alternatives;
	alternatives.add(region);
	const std::map<std::string, Poco::Dynamic::Var> keywords{{"items", region}, {"anyOf", alternatives}};
	for (const auto& keyword: keywords)
	{
		Object::Ptr pRoute = new Object;
		pRoute->set(keyword.first, keyword.second);
		pProperties->set("route", pRoute);
		try
		{
			static_cast<void>(tool.headerAnnotations());
			fail("an annotation that is not reached through properties alone is not valid");
		}
		catch (const Poco::DataFormatException&)
		{
		}
	}
}


void ToolsTest::testHeaderAnnotationLimits()
{
	// The most annotations, and the longest path, that of p0.
	const std::string longest(Tool::MAX_ANNOTATION_PATH - 2, 'x');
	assertEqual(Tool::MAX_HEADER_ANNOTATIONS, annotatedTool("parent", Tool::MAX_HEADER_ANNOTATIONS).headerAnnotations().size());
	const std::vector<Tool::HeaderAnnotation> annotations = annotatedTool(longest, 1).headerAnnotations();
	assertEqual(static_cast<std::size_t>(1), annotations.size());
	assertTrue(annotations[0].path == std::vector<std::string>({longest, "p0"}));
	// The longest name, which makes a header name of 256 characters.
	const std::string name(Tool::MAX_ANNOTATION_NAME, 'N');
	assertEqual(name, namedTool(name).headerAnnotations().at(0).name);
	assertEqual(static_cast<std::size_t>(256), ("Mcp-Param-" + name).size());

	// Beyond the limits, a definition is not valid, and a server refuses it.
	const Tool beyond[] = {
		annotatedTool("parent", Tool::MAX_HEADER_ANNOTATIONS + 1),
		annotatedTool(longest + "x", 1),
		namedTool(name + "N")
	};
	Server server;
	for (const Tool& tool: beyond)
	{
		try
		{
			static_cast<void>(tool.headerAnnotations());
			fail("a definition beyond the limits is not valid");
		}
		catch (const Poco::DataFormatException&)
		{
		}
		try
		{
			server.registerTool(tool);
			fail("a definition beyond the limits must be refused");
		}
		catch (const Poco::InvalidArgumentException&)
		{
		}
	}

	// The names of parameters without an annotation are of no concern.
	assertTrue(annotatedTool(std::string(4*Tool::MAX_ANNOTATION_PATH, 'x'), 0).headerAnnotations().empty());
}


void ToolsTest::testToolResultForms()
{
	ResourceContents contents;
	contents.uri = "test://doc";
	contents.mimeType = "text/plain";
	contents.text = "embedded";
	ToolResult toolResult;
	toolResult.addText("t").addImage("aW1n", "image/png").addAudio("YXVk", "audio/wav").addResourceLink("test://other", "other").addResource(contents);
	toolResult.setStructuredContent(Poco::Dynamic::Var(42));

	Object::Ptr pObject = toolResult.toObject();
	Array::Ptr pContent = pObject->getArray("content");
	assertEqual(5u, static_cast<unsigned>(pContent->size()));
	assertEqual(std::string("text"), pContent->getObject(0)->getValue<std::string>("type"));
	assertEqual(std::string("image"), pContent->getObject(1)->getValue<std::string>("type"));
	assertEqual(std::string("image/png"), pContent->getObject(1)->getValue<std::string>("mimeType"));
	assertEqual(std::string("audio"), pContent->getObject(2)->getValue<std::string>("type"));
	assertEqual(std::string("resource_link"), pContent->getObject(3)->getValue<std::string>("type"));
	assertEqual(std::string("resource"), pContent->getObject(4)->getValue<std::string>("type"));
	assertEqual(std::string("embedded"), pContent->getObject(4)->getObject("resource")->getValue<std::string>("text"));
	// Structured content may be any JSON value.
	assertEqual(42, pObject->getValue<int>("structuredContent"));
	assertTrue(!pObject->getValue<bool>("isError"));

	// A binary resource of zero bytes stays binary.
	ResourceContents empty = ResourceContents::fromObject(parse("{\"uri\":\"test://empty\",\"blob\":\"\"}"));
	assertTrue(empty.binary);
	Object::Ptr pEmpty = empty.toObject();
	assertEqual(std::string(""), pEmpty->getValue<std::string>("blob"));
	assertTrue(!pEmpty->has("text"));
	ResourceContents zeroBytes;
	zeroBytes.uri = "test://zero";
	zeroBytes.binary = true;
	assertTrue(zeroBytes.toObject()->has("blob"));
	ResourceContents textual = ResourceContents::fromObject(parse("{\"uri\":\"test://text\",\"text\":\"\"}"));
	assertTrue(!textual.binary);
	assertTrue(textual.toObject()->has("text"));

	ToolResult failed = ToolResult::error("went wrong");
	assertTrue(failed.isError());
	assertEqual(std::string("went wrong"), failed.content().getObject(0)->getValue<std::string>("text"));
	failed = ToolResult::error("Not found: note\nStack trace (most recent call first):\n#0 0x00000000004005a0 in handler() at /srv/build/Handler.cpp:42:7\n");
	assertEqual(std::string("Not found: note"), failed.content().getObject(0)->getValue<std::string>("text"));

	try
	{
		toolResult.addContent(parse("{\"text\":\"no type\"}"));
		fail("a block without a type must be refused");
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}
}


void ToolsTest::testToolResultFromObject()
{
	ToolResult structuredOnly = ToolResult::fromObject(parse("{\"content\":[],\"structuredContent\":{\"n\":1}}"));
	assertTrue(!structuredOnly.isError());
	assertEqual(0u, static_cast<unsigned>(structuredOnly.content().size()));
	assertEqual(1, structuredOnly.structuredContent().extract<Object::Ptr>()->getValue<int>("n"));

	ToolResult arrayContent = ToolResult::fromObject(parse("{\"content\":[{\"type\":\"text\",\"text\":\"a\"}],\"structuredContent\":[1,2],\"isError\":true}"));
	assertTrue(arrayContent.isError());
	assertEqual(2u, static_cast<unsigned>(arrayContent.structuredContent().extract<Array::Ptr>()->size()));

	// Null is structured content too, and stays; absence stays absence.
	ToolResult nullContent = ToolResult::fromObject(parse("{\"content\":[],\"structuredContent\":null}"));
	assertTrue(nullContent.hasStructuredContent());
	assertTrue(nullContent.structuredContent().isEmpty());
	Object::Ptr pNull = nullContent.toObject();
	assertTrue(pNull->has("structuredContent"));
	assertTrue(pNull->isNull("structuredContent"));
	ToolResult none = ToolResult::fromObject(parse("{\"content\":[]}"));
	assertTrue(!none.hasStructuredContent());
	assertTrue(!none.toObject()->has("structuredContent"));
	ToolResult built;
	built.setStructuredContent(Poco::Dynamic::Var());
	assertTrue(built.toObject()->isNull("structuredContent"));
	built.removeStructuredContent();
	assertTrue(!built.hasStructuredContent());
	assertTrue(!built.toObject()->has("structuredContent"));

	// An application can hold the content, and a block in it, by value.
	Object block;
	block.set("type", "text");
	block.set("text", "b");
	Array content;
	content.add(block);
	const Poco::Dynamic::Var forms[] = {content, Array::Ptr(new Array(content))};
	for (const Poco::Dynamic::Var& form: forms)
	{
		Object::Ptr pByValue = new Object;
		pByValue->set("content", form);
		const ToolResult byValue = ToolResult::fromObject(pByValue);
		assertEqual(std::string("b"), byValue.content().getObject(0)->getValue<std::string>("text"));
	}

	constexpr const char* MALFORMED[] = {
		"{}",
		"{\"content\":\"text\"}",
		"{\"content\":[1]}",
		"{\"content\":[{\"text\":\"no type\"}]}",
		"{\"content\":[],\"isError\":\"yes\"}"
	};
	for (const char* text: MALFORMED)
	{
		try
		{
			static_cast<void>(ToolResult::fromObject(parse(text)));
			fail(std::string("must be refused: ") + text);
		}
		catch (const Poco::DataFormatException&)
		{
		}
	}
}


void ToolsTest::testToolResultNullPointer()
{
	// A null pointer is null like an empty Var, and is structured content.
	for (const Poco::Dynamic::Var& null: {Poco::Dynamic::Var(), Poco::Dynamic::Var(Object::Ptr()), Poco::Dynamic::Var(Array::Ptr())})
	{
		ToolResult result;
		result.setStructuredContent(null);
		assertTrue(result.hasStructuredContent());
		assertTrue(result.structuredContent().isEmpty());
		assertTrue(result.toObject()->has("structuredContent"));
		assertTrue(result.toObject()->isNull("structuredContent"));

		Object::Ptr pObject = new Object;
		pObject->set("content", Array::Ptr(new Array));
		pObject->set("structuredContent", null);
		const ToolResult parsed = ToolResult::fromObject(pObject);
		assertTrue(parsed.hasStructuredContent());
		assertTrue(parsed.structuredContent().isEmpty());
	}
}


void ToolsTest::testToolResultCopied()
{
	ToolResult original;
	original.addText("first").setError();
	original.setStructuredContent(parse("{\"list\":[1,2]}"));

	// A copy has what the original has, and shares neither the array, nor a
	// block, nor the structured content.
	ToolResult copy(original);
	assertTrue(copy.isError());
	assertTrue(copy.hasStructuredContent());
	assertEqual(std::string("first"), textOf(copy, 0));
	copy.addText("second");
	copy.content().getObject(0)->set("text", "changed");
	copy.structuredContent().extract<Object::Ptr>()->getArray("list")->add(3);
	assertEqual(static_cast<std::size_t>(2), copy.content().size());
	assertEqual(static_cast<std::size_t>(1), original.content().size());
	assertEqual(std::string("first"), textOf(original, 0));
	assertEqual(static_cast<std::size_t>(2),
		original.structuredContent().extract<Object::Ptr>()->getArray("list")->size());

	ToolResult assigned = ToolResult::error("replaced");
	assigned = copy;
	assigned.addText("third");
	assigned.content().getObject(0)->set("text", "changed again");
	assigned.structuredContent().extract<Object::Ptr>()->getArray("list")->clear();
	assertEqual(static_cast<std::size_t>(3), assigned.content().size());
	assertEqual(static_cast<std::size_t>(2), copy.content().size());
	assertEqual(std::string("changed"), textOf(copy, 0));
	assertEqual(static_cast<std::size_t>(3), copy.structuredContent().extract<Object::Ptr>()->getArray("list")->size());

	const ToolResult& same = copy;
	copy = same;
	assertEqual(static_cast<std::size_t>(2), copy.content().size());
	assertEqual(std::string("second"), textOf(copy, 1));

	// A copy of a result without structured content has none.
	copy = ToolResult();
	assertFalse(ToolResult(copy).hasStructuredContent());
	assertFalse(ToolResult(copy).isError());
}


void ToolsTest::testToolResultMoved()
{
	static_assert(std::is_nothrow_move_constructible_v<ToolResult>);
	static_assert(std::is_nothrow_move_assignable_v<ToolResult>);

	// A move takes the content along without a copy.
	ToolResult original;
	original.addText("text").setStructuredContent(42);
	const Array* pContent = &original.content();
	ToolResult moved(std::move(original));
	assertTrue(&moved.content() == pContent);
	assertEqual(42, moved.structuredContent().convert<int>());

	// What is left has no content array, and says so.
	assertFalse(hasContent(original));
	try
	{
		original.addText("more");
		fail("a result that was moved from must take no block");
	}
	catch (const Poco::NullPointerException&)
	{
	}
	try
	{
		static_cast<void>(original.toObject());
		fail("a result that was moved from must not be serialized");
	}
	catch (const Poco::NullPointerException&)
	{
	}
	const ToolResult copy(original);
	assertFalse(hasContent(copy));

	// It takes the content of another result, by copy or by move.
	original = moved;
	original.addText("more");
	assertEqual(static_cast<std::size_t>(2), original.content().size());
	assertEqual(static_cast<std::size_t>(1), moved.content().size());
	ToolResult assigned;
	assigned = std::move(moved);
	assertTrue(&assigned.content() == pContent);
	assertFalse(hasContent(moved));
	moved = ToolResult::error("used again");
	assertEqual(std::string("used again"), textOf(moved, 0));
}


void ToolsTest::setUp()
{
}


void ToolsTest::tearDown()
{
}


CppUnit::Test* ToolsTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("ToolsTest");

	CppUnit_addTest(pSuite, ToolsTest, testToolsList);
	CppUnit_addTest(pSuite, ToolsTest, testSchemasAreCopied);
	CppUnit_addTest(pSuite, ToolsTest, testConcurrentReplies);
	CppUnit_addTest(pSuite, ToolsTest, testKeptResultIsExtended);
	CppUnit_addTest(pSuite, ToolsTest, testToolsCall);
	CppUnit_addTest(pSuite, ToolsTest, testCallErrors);
	CppUnit_addTest(pSuite, ToolsTest, testHandlerThrowIsToolError);
	CppUnit_addTest(pSuite, ToolsTest, testHandlerRefusesCall);
	CppUnit_addTest(pSuite, ToolsTest, testMissingCapability);
	CppUnit_addTest(pSuite, ToolsTest, testProgress);
	CppUnit_addTest(pSuite, ToolsTest, testRegistrationRefused);
	CppUnit_addTest(pSuite, ToolsTest, testReplacedHandlerEndsAfterTheLock);
	CppUnit_addTest(pSuite, ToolsTest, testHeaderAnnotations);
	CppUnit_addTest(pSuite, ToolsTest, testSchemaHeldByValue);
	CppUnit_addTest(pSuite, ToolsTest, testHeaderAnnotationLimits);
	CppUnit_addTest(pSuite, ToolsTest, testToolResultForms);
	CppUnit_addTest(pSuite, ToolsTest, testToolResultFromObject);
	CppUnit_addTest(pSuite, ToolsTest, testToolResultNullPointer);
	CppUnit_addTest(pSuite, ToolsTest, testToolResultCopied);
	CppUnit_addTest(pSuite, ToolsTest, testToolResultMoved);

	return pSuite;
}
