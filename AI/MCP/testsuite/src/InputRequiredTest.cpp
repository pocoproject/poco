//
// InputRequiredTest.cpp
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "InputRequiredTest.h"
#include "MCPTestHelpers.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/AI/MCP/Server.h"
#include "Poco/AI/MCP/InputRequests.h"
#include "Poco/AI/MCP/MCPException.h"
#include "Poco/AI/MCP/Message.h"
#include "Poco/AI/MCP/RequestStateSigner.h"
#include "Poco/AI/MCP/Resource.h"
#include "Poco/JSON/Object.h"
#include "Poco/JSON/Array.h"
#include "Poco/JSON/Parser.h"
#include "Poco/Exception.h"
#include "Poco/Logger.h"
#include "Poco/Message.h"
#include <atomic>
#include <chrono>
#include <map>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>


using Poco::AI::MCP::Server;
using Poco::AI::MCP::Tool;
using Poco::AI::MCP::ToolResult;
using Poco::AI::MCP::Resource;
using Poco::AI::MCP::ResourceContents;
using Poco::AI::MCP::ResourceTemplate;
using Poco::AI::MCP::Prompt;
using Poco::AI::MCP::RequestContext;
using Poco::AI::MCP::InputRequests;
using Poco::AI::MCP::InputRequiredException;
using Poco::AI::MCP::RequestStateSigner;
using ErrorCode = Poco::AI::MCP::Response::ErrorCode;
using Id = Poco::AI::MCP::Request::Id;
using Poco::JSON::Object;
using Poco::JSON::Array;
using MCPTest::request;
using MCPTest::declare;
using MCPTest::holdByValue;
using MCPTest::errorCode;
using MCPTest::result;
using MCPTest::code;


namespace
{
	[[nodiscard]] Object::Ptr parse(const std::string& json)
	{
		Poco::JSON::Parser parser;
		return parser.parse(json).extract<Object::Ptr>();
	}


	[[nodiscard]] Object::Ptr nameForm()
	{
		return parse("{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"}},\"required\":[\"name\"]}");
	}


	void addTool(Server& server, const std::string& name, Poco::AI::MCP::Tool::ContextHandler handler)
	{
		Tool tool;
		tool.name = name;
		tool.handler = handler;
		server.registerTool(tool);
	}


	void buildServer(Server& server)
		/// A server with a tool that greets the user by the name it asks for.
	{
		Poco::AI::MCP::Implementation info;
		info.name = "input-server";
		info.version = "1.0.0";
		server.setServerInfo(info);
		addTool(server, "greet", [](const Object::Ptr&, const RequestContext& context)
		{
			const Object::Ptr pAnswer = context.inputResponse("user_name");
			if (pAnswer == nullptr || context.requestState != "asked")
			{
				throw InputRequiredException(InputRequests().elicit("user_name", "What is your name?", nameForm()), "asked");
			}
			ToolResult toolResult;
			toolResult.addText("Hello, " + pAnswer->getObject("content")->getValue<std::string>("name"));
			return toolResult;
		});
	}


	[[nodiscard]] Object::Ptr call(const std::string& name, const std::string& params = "{}")
		/// A tools/call request of a client that declares no capability.
	{
		Object::Ptr pParams = parse(params);
		pParams->set("name", name);
		return request(Id(1), "tools/call", pParams);
	}
}


InputRequiredTest::InputRequiredTest(const std::string& name):
	CppUnit::TestCase(name)
{
}


InputRequiredTest::~InputRequiredTest() = default;


void InputRequiredTest::testInputRequests()
{
	InputRequests requests;
	assertTrue(requests.empty());

	Object::Ptr pSampling = parse("{\"messages\":[],\"maxTokens\":10}");
	requests.elicit("who", "Who are you?", nameForm()).listRoots("where").sample("what", pSampling);
	assertTrue(!requests.empty());

	const Object::Ptr pObject = requests.toObject();
	assertEqual(static_cast<std::size_t>(3), pObject->size());
	// The requests keep the order they were added in.
	const std::vector<std::string> keys = pObject->getNames();
	assertEqual(std::string("who"), keys[0]);
	assertEqual(std::string("where"), keys[1]);
	assertEqual(std::string("what"), keys[2]);

	const Object::Ptr pElicit = pObject->getObject("who");
	assertEqual(std::string("elicitation/create"), pElicit->getValue<std::string>("method"));
	assertEqual(std::string("Who are you?"), pElicit->getObject("params")->getValue<std::string>("message"));
	assertEqual(std::string("object"), pElicit->getObject("params")->getObject("requestedSchema")->getValue<std::string>("type"));

	const Object::Ptr pRoots = pObject->getObject("where");
	assertEqual(std::string("roots/list"), pRoots->getValue<std::string>("method"));
	assertTrue(!pRoots->has("params"));

	const Object::Ptr pSample = pObject->getObject("what");
	assertEqual(std::string("sampling/createMessage"), pSample->getValue<std::string>("method"));
	assertEqual(10, pSample->getObject("params")->getValue<int>("maxTokens"));

	// A request with params of its own.
	InputRequests other;
	other.add("login", "elicitation/create", parse("{\"mode\":\"url\",\"message\":\"Sign in\",\"url\":\"https://example.com/login\"}"));
	assertEqual(std::string("url"), other.toObject()->getObject("login")->getObject("params")->getValue<std::string>("mode"));
}


void InputRequiredTest::testInputRequestsRefused()
{
	InputRequests requests;
	requests.listRoots("roots");
	try
	{
		requests.listRoots("roots");
		fail("a key used twice must be refused");
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}
	try
	{
		requests.listRoots("");
		fail("an empty key must be refused");
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}
	try
	{
		requests.elicit("form", "A form", nullptr);
		fail("an elicitation without a schema must be refused");
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}
	try
	{
		requests.sample("sample", nullptr);
		fail("a sampling request without params must be refused");
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}
	try
	{
		// Not a request a server may send a client.
		requests.add("list", "tools/list", nullptr);
		fail("another method must be refused");
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}
	assertEqual(static_cast<std::size_t>(1), requests.toObject()->size());
}


void InputRequiredTest::testInputRequestsCopy()
{
	Object::Ptr pSchema = nameForm();
	InputRequests requests;
	requests.elicit("who", "Who are you?", pSchema);

	// The requests keep a copy of what they were given, hand out copies,
	// and a copy of the requests shares nothing with them.
	pSchema->set("type", "changed");
	assertEqual(std::string("object"), requests.toObject()->getObject("who")->getObject("params")->getObject("requestedSchema")->getValue<std::string>("type"));

	requests.toObject()->getObject("who")->set("method", "changed");
	assertEqual(std::string("elicitation/create"), requests.toObject()->getObject("who")->getValue<std::string>("method"));

	InputRequests copy(requests);
	copy.listRoots("where");
	assertEqual(static_cast<std::size_t>(1), requests.toObject()->size());
	assertEqual(static_cast<std::size_t>(2), copy.toObject()->size());

	InputRequests assigned;
	assigned = copy;
	assigned.listRoots("there");
	assertEqual(static_cast<std::size_t>(2), copy.toObject()->size());
	assertEqual(static_cast<std::size_t>(3), assigned.toObject()->size());

	// The exception carries the requests and the state, also as a clone.
	const InputRequiredException exc(requests, "state");
	Poco::Exception* pClone = exc.clone();
	try
	{
		pClone->rethrow();
		fail("rethrow() must throw");
	}
	catch (const InputRequiredException& cloned)
	{
		assertEqual(std::string("state"), cloned.requestState());
		assertEqual(static_cast<std::size_t>(1), cloned.requests().toObject()->size());
	}
	delete pClone;
}


void InputRequiredTest::testInputRequestsMoved()
{
	// Requests moved from are empty, and take new requests.
	InputRequests requests;
	requests.listRoots("where");
	InputRequests moved(std::move(requests));
	assertEqual(static_cast<std::size_t>(1), moved.toObject()->size());
	assertTrue(requests.empty());
	assertEqual(static_cast<std::size_t>(0), requests.toObject()->size());
	assertTrue(requests.missingCapabilities(nullptr) == nullptr);
	assertTrue(InputRequests(requests).empty());
	requests.listRoots("there");
	assertEqual(static_cast<std::size_t>(1), requests.toObject()->size());

	InputRequests assigned;
	assigned = std::move(moved);
	assertEqual(static_cast<std::size_t>(1), assigned.toObject()->size());
	assertTrue(moved.empty());
	assigned = moved;
	assertTrue(assigned.empty());
	assigned.listRoots("here");
	assertFalse(assigned.empty());
}


void InputRequiredTest::testMissingCapabilities()
{
	// No request needs no capability.
	assertTrue(InputRequests().missingCapabilities(nullptr) == nullptr);
	assertTrue(InputRequests().missingCapabilities(new Object) == nullptr);

	InputRequests requests;
	requests.elicit("who", "Who are you?", nameForm()).listRoots("where").sample("what", parse("{\"messages\":[],\"maxTokens\":10}"));
	requests.elicit("again", "And you?", nameForm());

	// Each capability once, in the order of the requests.
	Object::Ptr pMissing = requests.missingCapabilities(new Object);
	const std::vector<std::string> names = pMissing->getNames();
	assertEqual(static_cast<std::size_t>(3), names.size());
	assertEqual(std::string("elicitation"), names[0]);
	assertEqual(std::string("roots"), names[1]);
	assertEqual(std::string("sampling"), names[2]);
	assertTrue(pMissing->getObject("elicitation")->isObject("form"));
	assertEqual(static_cast<std::size_t>(0), pMissing->getObject("roots")->size());
	assertEqual(static_cast<std::size_t>(0), pMissing->getObject("sampling")->size());
	assertEqual(static_cast<std::size_t>(3), requests.missingCapabilities(nullptr)->size());

	// What the client declared is not missing; a capability is an object.
	pMissing = requests.missingCapabilities(parse("{\"elicitation\":{},\"roots\":{\"listChanged\":true},\"sampling\":true}"));
	assertEqual(static_cast<std::size_t>(1), pMissing->size());
	assertTrue(pMissing->isObject("sampling"));
	assertTrue(requests.missingCapabilities(parse("{\"elicitation\":{\"form\":{}},\"roots\":{},\"sampling\":{}}")) == nullptr);

	// An elicitation needs its mode: a client that declares elicitation
	// without a mode takes forms only, one that declares the url mode alone
	// takes no forms.
	InputRequests form;
	form.elicit("who", "Who are you?", nameForm());
	InputRequests url;
	url.add("login", "elicitation/create", parse("{\"mode\":\"url\",\"message\":\"Sign in\",\"url\":\"https://example.com/login\"}"));
	assertTrue(form.missingCapabilities(parse("{\"elicitation\":{}}")) == nullptr);
	assertTrue(form.missingCapabilities(parse("{\"elicitation\":{\"form\":{},\"url\":{}}}")) == nullptr);
	assertTrue(form.missingCapabilities(parse("{\"elicitation\":{\"url\":{}}}"))->getObject("elicitation")->isObject("form"));
	assertTrue(url.missingCapabilities(parse("{\"elicitation\":{\"url\":{}}}")) == nullptr);
	assertTrue(url.missingCapabilities(parse("{\"elicitation\":{}}"))->getObject("elicitation")->isObject("url"));
	assertTrue(url.missingCapabilities(parse("{\"elicitation\":{\"form\":{}}}"))->getObject("elicitation")->isObject("url"));
	assertTrue(url.missingCapabilities(parse("{}"))->getObject("elicitation")->isObject("url"));

	// A sampling request with tools needs the tools of the capability.
	InputRequests tools;
	tools.sample("what", parse("{\"messages\":[],\"maxTokens\":10,\"tools\":[]}"));
	InputRequests choice;
	choice.sample("what", parse("{\"messages\":[],\"maxTokens\":10,\"toolChoice\":{\"mode\":\"auto\"}}"));
	assertTrue(tools.missingCapabilities(parse("{\"sampling\":{\"tools\":{}}}")) == nullptr);
	assertTrue(tools.missingCapabilities(parse("{\"sampling\":{}}"))->getObject("sampling")->isObject("tools"));
	assertTrue(choice.missingCapabilities(parse("{\"sampling\":{}}"))->getObject("sampling")->isObject("tools"));
	assertTrue(choice.missingCapabilities(parse("{\"sampling\":{\"tools\":{}}}")) == nullptr);

	// A capability that an application holds by value is declared as well,
	// as RequestContext::hasCapability() has it.
	RequestContext context;
	context.clientCapabilities = holdByValue(parse("{\"sampling\":{\"tools\":{}}}"), "sampling");
	assertTrue(context.hasCapability("sampling"));
	assertTrue(tools.missingCapabilities(context.clientCapabilities) == nullptr);
}


void InputRequiredTest::testInputResponse()
{
	RequestContext context;
	assertTrue(context.inputResponse("user_name") == nullptr);

	context.inputResponses = parse("{\"user_name\":{\"action\":\"accept\",\"content\":{\"name\":\"Ada\"}},\"other\":7}");
	assertTrue(context.inputResponse("user_name") == context.inputResponses->getObject("user_name"));
	assertTrue(context.inputResponse("other") == nullptr);
	assertTrue(context.inputResponse("missing") == nullptr);

	// An application that calls a handler itself can hold an answer, and
	// what is in it, by value: that is an answer too.
	holdByValue(context.inputResponses->getObject("user_name"), "content");
	holdByValue(context.inputResponses, "user_name");
	const Object::Ptr pAnswer = context.inputResponse("user_name");
	assertTrue(pAnswer != nullptr);
	assertEqual(std::string("accept"), pAnswer->getValue<std::string>("action"));
	assertEqual(std::string("Ada"), pAnswer->getObject("content")->getValue<std::string>("name"));
}


void InputRequiredTest::testToolAsksForInput()
{
	Server server;
	buildServer(server);

	// The first round: the tool asks, and the result says so.
	Object::Ptr pReply = server.handle(declare(call("greet"), "elicitation"));
	Object::Ptr pResult = result(pReply);
	assertTrue(pResult != nullptr);
	assertEqual(std::string("input_required"), pResult->getValue<std::string>("resultType"));
	assertEqual(std::string("asked"), pResult->getValue<std::string>("requestState"));
	assertEqual(std::string("elicitation/create"), pResult->getObject("inputRequests")->getObject("user_name")->getValue<std::string>("method"));
	assertEqual(std::string("input-server"), pResult->getObject("_meta")->getObject(Poco::AI::MCP::META_SERVER_INFO)->getValue<std::string>("name"));
	assertTrue(!pResult->has("content"));
	assertTrue(!pResult->has("isError"));

	// The second round, with the answer and the state: the tool completes.
	pReply = server.handle(declare(call("greet", "{\"inputResponses\":{\"user_name\":{\"action\":\"accept\",\"content\":{\"name\":\"Ada\"}}},\"requestState\":\"asked\"}"), "elicitation"));
	pResult = result(pReply);
	assertEqual(std::string("complete"), pResult->getValue<std::string>("resultType"));
	assertEqual(std::string("Hello, Ada"), pResult->getArray("content")->getObject(0)->getValue<std::string>("text"));

	// An answer the tool did not ask for is passed over, and the tool asks
	// again for the one that is missing.
	pReply = server.handle(declare(call("greet", "{\"inputResponses\":{\"other\":{\"action\":\"accept\"}},\"requestState\":\"asked\"}"), "elicitation"));
	assertEqual(std::string("input_required"), result(pReply)->getValue<std::string>("resultType"));

	// A handler of a request without input finds no answers and no state.
	std::atomic<bool> empty(false);
	addTool(server, "look", [&empty](const Object::Ptr&, const RequestContext& context)
	{
		empty = context.inputResponses == nullptr && context.requestState.empty()
			&& context.inputResponse("any") == nullptr;
		return ToolResult();
	});
	assertEqual(0, errorCode(server.handle(call("look"))));
	assertTrue(empty);
}


void InputRequiredTest::testStateWithoutRequests()
{
	Server server;
	addTool(server, "later", [](const Object::Ptr&, const RequestContext& context) -> ToolResult
	{
		if (context.requestState.empty()) throw InputRequiredException("try again");
		return ToolResult();
	});

	// No request, so no capability is needed: the client sends the call again.
	Object::Ptr pResult = result(server.handle(call("later")));
	assertEqual(std::string("input_required"), pResult->getValue<std::string>("resultType"));
	assertEqual(std::string("try again"), pResult->getValue<std::string>("requestState"));
	assertTrue(!pResult->has("inputRequests"));

	pResult = result(server.handle(call("later", "{\"requestState\":\"try again\"}")));
	assertEqual(std::string("complete"), pResult->getValue<std::string>("resultType"));
}


void InputRequiredTest::testNeitherRequestsNorState()
{
	Server server;
	server.setLoggerName("InputRequiredTest.Server");
	Poco::Logger::get("InputRequiredTest.Server").setLevel(Poco::Message::PRIO_FATAL);
	addTool(server, "nothing", [](const Object::Ptr&, const RequestContext&) -> ToolResult
	{
		throw InputRequiredException(InputRequests());
	});

	// A result that asks for nothing and carries no state is none.
	assertEqual(code(ErrorCode::INTERNAL_ERROR), errorCode(server.handle(call("nothing"))));
}


void InputRequiredTest::testUndeclaredCapabilityRefused()
{
	Server server;
	buildServer(server);
	addTool(server, "ask", [](const Object::Ptr&, const RequestContext&) -> ToolResult
	{
		InputRequests requests;
		requests.listRoots("roots").sample("sample", parse("{\"messages\":[],\"maxTokens\":1}"));
		throw InputRequiredException(requests);
	});

	// A client is not asked for what it declared no capability for.
	Object::Ptr pReply = server.handle(call("greet"));
	assertEqual(code(ErrorCode::MISSING_REQUIRED_CLIENT_CAPABILITY), errorCode(pReply));
	assertEqual(1, pReply->getValue<int>("id"));
	assertTrue(pReply->getObject("error")->getObject("data")->getObject("requiredCapabilities")->isObject("elicitation"));

	// Of several requests, each needs its capability.
	pReply = server.handle(declare(call("ask"), "roots"));
	assertEqual(code(ErrorCode::MISSING_REQUIRED_CLIENT_CAPABILITY), errorCode(pReply));
	assertTrue(pReply->getObject("error")->getObject("data")->getObject("requiredCapabilities")->isObject("sampling"));
	pReply = server.handle(declare(declare(call("ask"), "roots"), "sampling"));
	assertEqual(std::string("input_required"), result(pReply)->getValue<std::string>("resultType"));

	// A request of a mode the client did not declare is refused with the
	// mode it needs.
	addTool(server, "login", [](const Object::Ptr&, const RequestContext&) -> ToolResult
	{
		InputRequests requests;
		requests.add("login", "elicitation/create", parse("{\"mode\":\"url\",\"message\":\"Sign in\",\"url\":\"https://example.com/login\"}"));
		throw InputRequiredException(requests);
	});
	pReply = server.handle(declare(call("login"), "elicitation"));
	assertEqual(code(ErrorCode::MISSING_REQUIRED_CLIENT_CAPABILITY), errorCode(pReply));
	assertTrue(pReply->getObject("error")->getObject("data")->getObject("requiredCapabilities")->getObject("elicitation")->isObject("url"));
}


void InputRequiredTest::testInvalidInputRefused()
{
	Server server;
	std::atomic<int> calls(0);
	addTool(server, "count", [&calls](const Object::Ptr&, const RequestContext&)
	{
		++calls;
		return ToolResult();
	});

	// What is no map of objects, or no string, never reaches the handler.
	const std::string invalid[] = {
		"{\"inputResponses\":null}",
		"{\"inputResponses\":12345}",
		"{\"inputResponses\":[]}",
		"{\"inputResponses\":{\"user_name\":12345}}",
		"{\"inputResponses\":{\"user_name\":null}}",
		"{\"inputResponses\":{\"ok\":{},\"user_name\":\"Ada\"}}",
		"{\"requestState\":null}",
		"{\"requestState\":7}",
		"{\"requestState\":{}}"
	};
	for (const std::string& params: invalid)
	{
		const Object::Ptr pReply = server.handle(call("count", params));
		assertEqual(code(ErrorCode::INVALID_PARAMS), errorCode(pReply));
		assertEqual(1, pReply->getValue<int>("id"));
	}

	// An object held by value is refused as well.
	const std::string answered("{\"inputResponses\":{\"user_name\":{\"action\":\"accept\"}}}");
	Object::Ptr pRequest = call("count", answered);
	holdByValue(pRequest->getObject("params"), "inputResponses");
	assertEqual(code(ErrorCode::INVALID_PARAMS), errorCode(server.handle(pRequest)));
	pRequest = call("count", answered);
	holdByValue(pRequest->getObject("params")->getObject("inputResponses"), "user_name");
	assertEqual(code(ErrorCode::INVALID_PARAMS), errorCode(server.handle(pRequest)));
	assertEqual(0, calls.load());

	assertEqual(0, errorCode(server.handle(call("count", "{\"inputResponses\":{},\"requestState\":\"\"}"))));
	assertEqual(1, calls.load());

	// A method of a capability the server does not have is not found,
	// whatever comes with it.
	assertEqual(code(ErrorCode::METHOD_NOT_FOUND), errorCode(server.handle(request(Id(2), "prompts/get", parse("{\"name\":\"p\",\"inputResponses\":1}")))));
	assertEqual(code(ErrorCode::METHOD_NOT_FOUND), errorCode(server.handle(request(Id(3), "resources/read", parse("{\"uri\":\"test://r\",\"requestState\":1}")))));
}


void InputRequiredTest::testPromptAndResourceAskForInput()
{
	Server server;
	Prompt prompt;
	prompt.name = "review";
	server.registerPrompt(prompt, [](const Object::Ptr&, const RequestContext& context) -> Array::Ptr
	{
		if (context.inputResponse("roots") == nullptr) throw InputRequiredException(InputRequests().listRoots("roots"));
		return new Array;
	});
	Resource resource;
	resource.uri = "test://secret";
	resource.name = "secret";
	server.registerResource(resource, [](const std::string&, const RequestContext& context) -> ResourceContents
	{
		if (context.requestState != "confirmed") throw InputRequiredException("confirmed");
		ResourceContents contents;
		contents.text = "42";
		return contents;
	});
	ResourceTemplate resourceTemplate;
	resourceTemplate.uriTemplate = "test://files/{name}";
	resourceTemplate.name = "files";
	server.registerResourceTemplate(resourceTemplate, [](const std::string&, const std::map<std::string, std::string>& values, const RequestContext& context) -> ResourceContents
	{
		if (context.inputResponse("roots") == nullptr) throw InputRequiredException(InputRequests().listRoots("roots"), values.at("name"));
		ResourceContents contents;
		contents.text = values.at("name");
		return contents;
	});

	Object::Ptr pResult = result(server.handle(declare(request(Id(1), "prompts/get", parse("{\"name\":\"review\"}")), "roots")));
	assertEqual(std::string("input_required"), pResult->getValue<std::string>("resultType"));
	assertTrue(pResult->getObject("inputRequests")->isObject("roots"));
	assertTrue(!pResult->has("messages"));
	pResult = result(server.handle(declare(request(Id(2), "prompts/get", parse("{\"name\":\"review\",\"inputResponses\":{\"roots\":{\"roots\":[]}}}")), "roots")));
	assertEqual(std::string("complete"), pResult->getValue<std::string>("resultType"));
	assertTrue(pResult->isArray("messages"));

	pResult = result(server.handle(request(Id(3), "resources/read", parse("{\"uri\":\"test://secret\"}"))));
	assertEqual(std::string("input_required"), pResult->getValue<std::string>("resultType"));
	assertEqual(std::string("confirmed"), pResult->getValue<std::string>("requestState"));
	// An input_required result is no result to keep.
	assertTrue(!pResult->has("ttlMs"));
	assertTrue(!pResult->has("contents"));
	pResult = result(server.handle(request(Id(4), "resources/read", parse("{\"uri\":\"test://secret\",\"requestState\":\"confirmed\"}"))));
	assertEqual(std::string("42"), pResult->getArray("contents")->getObject(0)->getValue<std::string>("text"));

	pResult = result(server.handle(declare(request(Id(5), "resources/read", parse("{\"uri\":\"test://files/a.txt\"}")), "roots")));
	assertEqual(std::string("input_required"), pResult->getValue<std::string>("resultType"));
	assertEqual(std::string("a.txt"), pResult->getValue<std::string>("requestState"));
}


void InputRequiredTest::testOtherMethodsDoNotAsk()
{
	Server server;
	server.setLoggerName("InputRequiredTest.Server");
	Poco::Logger::get("InputRequiredTest.Server").setLevel(Poco::Message::PRIO_FATAL);
	Prompt prompt;
	prompt.name = "review";
	server.registerPrompt(prompt, [](const Object::Ptr&, const RequestContext&) { return Array::Ptr(new Array); });
	server.registerPromptCompleter("review", [](const std::string&, const std::string&, const std::map<std::string, std::string>&, const RequestContext&) -> std::vector<std::string>
	{
		throw InputRequiredException(InputRequests().listRoots("roots"));
	});

	// Only tools/call, resources/read and prompts/get are answered with a
	// request for input.
	const Object::Ptr pReply = server.handle(declare(request(Id(1), "completion/complete",
		parse("{\"ref\":{\"type\":\"ref/prompt\",\"name\":\"review\"},\"argument\":{\"name\":\"a\",\"value\":\"\"}}")), "roots"));
	assertEqual(code(ErrorCode::INTERNAL_ERROR), errorCode(pReply));
}


void InputRequiredTest::testRequestStateSigner()
{
	const RequestStateSigner signer("a key of the test");
	RequestContext alice;
	alice.identity.principal = "alice";

	// A state comes back as it was signed, for the same purpose and caller.
	const std::string state = signer.sign(parse("{\"round\":2,\"name\":\"Ada\",\"nested\":{\"list\":[1,2]}}"), "greet", alice);
	const Object::Ptr pState = signer.verify(state, "greet", alice);
	assertEqual(2, pState->getValue<int>("round"));
	assertEqual(std::string("Ada"), pState->getValue<std::string>("name"));
	assertEqual(2, pState->getObject("nested")->getArray("list")->getElement<int>(1));

	// A signer with the same key takes it, e.g. on another server.
	const RequestStateSigner other("a key of the test");
	assertEqual(2, other.verify(state, "greet", alice)->getValue<int>("round"));

	// So does a copy, while no assignment gives a signer another key.
	const RequestStateSigner copy(signer);
	assertEqual(2, copy.verify(state, "greet", alice)->getValue<int>("round"));
	static_assert(!std::is_copy_assignable_v<RequestStateSigner> && !std::is_move_assignable_v<RequestStateSigner>);

	// A request of the first round carries no state.
	assertTrue(signer.verify("", "greet", alice) == nullptr);

	// An empty state is a state as well, and a caller no transport signed in
	// has the empty principal.
	const std::string empty = signer.sign(new Object, "greet", RequestContext());
	assertEqual(static_cast<std::size_t>(0), signer.verify(empty, "greet", RequestContext())->size());

	// The state travels in a JSON string and in no header: plain characters.
	for (const char c: state)
	{
		assertTrue((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '.' || c == '-' || c == '_');
	}

	// Keys are random, and of the size the signer names.
	const std::string key = RequestStateSigner::generateKey();
	assertEqual(RequestStateSigner::KEY_SIZE, key.size());
	assertTrue(key != RequestStateSigner::generateKey());

	try
	{
		const RequestStateSigner keyless("");
		fail("a signer without a key must be refused");
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}
	try
	{
		static_cast<void>(signer.sign(nullptr, "greet", alice));
		fail("a null state must be refused");
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}
}


void InputRequiredTest::testRequestStateRefused()
{
	const RequestStateSigner signer("a key of the test");
	RequestContext alice;
	alice.identity.principal = "alice";
	RequestContext bob;
	bob.identity.principal = "bob";
	const std::string state = signer.sign(parse("{\"round\":2}"), "greet", alice);
	const std::string::size_type separator = state.find('.');
	assertTrue(separator != std::string::npos);

	// A state past its time, signed by a signer whose states are good for
	// no time at all.
	const RequestStateSigner expiring("a key of the test", std::chrono::seconds(0));
	const std::string expired = expiring.sign(parse("{\"round\":2}"), "greet", alice);

	// The purpose and the principal do not run into each other.
	RequestContext shifted;
	shifted.identity.principal = "talice";
	const std::string joined = signer.sign(parse("{\"round\":2}"), "gree", shifted);
	// Nor do they where the border between them could be read in two ways.
	RequestContext colon;
	colon.identity.principal = "b:c";
	const std::string divided = signer.sign(parse("{\"round\":2}"), "a", colon);
	RequestContext rest;
	rest.identity.principal = "c";

	struct Case
	{
		std::string state;
		std::string purpose;
		RequestContext context;
	};
	std::string flipped = state;
	flipped[flipped.size() - 1] = flipped[flipped.size() - 1] == 'A' ? 'B' : 'A';
	std::string resigned = state;
	resigned[0] = resigned[0] == '0' ? '1' : '0';
	const Case refused[] = {
		{state + "-TAMPERED", "greet", alice},
		{flipped, "greet", alice},
		{resigned, "greet", alice},
		{state.substr(separator + 1), "greet", alice},
		{state.substr(0, separator), "greet", alice},
		{state.substr(0, separator + 1), "greet", alice},
		{"." + state.substr(separator + 1), "greet", alice},
		{"not a state", "greet", alice},
		{".", "greet", alice},
		{state, "other", alice},
		{state, "", alice},
		{state, "greet", bob},
		{state, "greet", RequestContext()},
		{joined, "greet", alice},
		{divided, "a:b", rest},
		{expired, "greet", alice},
		{RequestStateSigner("another key of the test").sign(parse("{\"round\":2}"), "greet", alice), "greet", alice}
	};
	for (const Case& refusedCase: refused)
	{
		try
		{
			static_cast<void>(signer.verify(refusedCase.state, refusedCase.purpose, refusedCase.context));
			fail("a state that is not good must be refused: " + refusedCase.state);
		}
		catch (const Poco::AI::MCP::RequestRefusedException& exc)
		{
			assertEqual(code(ErrorCode::INVALID_PARAMS), exc.code());
		}
	}

	// A tool that checks its state refuses the call with the error.
	Server server;
	addTool(server, "guarded", [&signer](const Object::Ptr&, const RequestContext& context)
	{
		static_cast<void>(signer.verify(context.requestState, "guarded", context));
		return ToolResult();
	});
	assertEqual(0, errorCode(server.handle(call("guarded"))));
	const Object::Ptr pReply = server.handle(call("guarded", "{\"requestState\":\"forged\"}"));
	assertEqual(code(ErrorCode::INVALID_PARAMS), errorCode(pReply));
	assertTrue(result(pReply) == nullptr);
}


void InputRequiredTest::testRequestStateLifetime()
{
	// A state is good for its lifetime, however long; one of zero or less is
	// over at once.
	struct Case
	{
		std::chrono::milliseconds lifetime;
		bool isGood;
	};
	constexpr Case CASES[] = {
		{std::chrono::milliseconds::max(), true},
		{std::chrono::hours(1), true},
		{std::chrono::milliseconds(0), false},
		{std::chrono::milliseconds(-1), false},
		{std::chrono::milliseconds::min(), false}
	};
	const RequestContext context;
	for (const Case& expected: CASES)
	{
		const RequestStateSigner signer("a key of the test", expected.lifetime);
		bool isGood = true;
		try
		{
			static_cast<void>(signer.verify(signer.sign(parse("{\"round\":2}"), "greet", context), "greet", context));
		}
		catch (const Poco::AI::MCP::RequestRefusedException&)
		{
			isGood = false;
		}
		assertEqual(expected.isGood, isGood);
	}
}


void InputRequiredTest::testSignerKeyTooShort()
{
	try
	{
		const RequestStateSigner signer(std::string(15, 'k'));
		fail("a key of 15 bytes must be refused");
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}
	const RequestStateSigner signer(std::string(16, 'k'));
	const RequestContext context;
	assertEqual(1, signer.verify(signer.sign(parse("{\"round\":1}"), "greet", context), "greet", context)->getValue<int>("round"));
}


void InputRequiredTest::testStatePresentedAgain()
{
	const RequestStateSigner signer("a key of the test");
	RequestContext alice;
	alice.identity.principal = "alice";
	const std::string state = signer.sign(parse("{\"round\":2}"), "greet", alice);
	assertEqual(2, signer.verify(state, "greet", alice)->getValue<int>("round"));
	assertEqual(2, signer.verify(state, "greet", alice)->getValue<int>("round"));
}


void InputRequiredTest::setUp()
{
}


void InputRequiredTest::tearDown()
{
}


CppUnit::Test* InputRequiredTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("InputRequiredTest");

	CppUnit_addTest(pSuite, InputRequiredTest, testInputRequests);
	CppUnit_addTest(pSuite, InputRequiredTest, testInputRequestsRefused);
	CppUnit_addTest(pSuite, InputRequiredTest, testInputRequestsCopy);
	CppUnit_addTest(pSuite, InputRequiredTest, testInputRequestsMoved);
	CppUnit_addTest(pSuite, InputRequiredTest, testMissingCapabilities);
	CppUnit_addTest(pSuite, InputRequiredTest, testInputResponse);
	CppUnit_addTest(pSuite, InputRequiredTest, testToolAsksForInput);
	CppUnit_addTest(pSuite, InputRequiredTest, testStateWithoutRequests);
	CppUnit_addTest(pSuite, InputRequiredTest, testNeitherRequestsNorState);
	CppUnit_addTest(pSuite, InputRequiredTest, testUndeclaredCapabilityRefused);
	CppUnit_addTest(pSuite, InputRequiredTest, testInvalidInputRefused);
	CppUnit_addTest(pSuite, InputRequiredTest, testPromptAndResourceAskForInput);
	CppUnit_addTest(pSuite, InputRequiredTest, testOtherMethodsDoNotAsk);
	CppUnit_addTest(pSuite, InputRequiredTest, testRequestStateSigner);
	CppUnit_addTest(pSuite, InputRequiredTest, testRequestStateRefused);
	CppUnit_addTest(pSuite, InputRequiredTest, testRequestStateLifetime);
	CppUnit_addTest(pSuite, InputRequiredTest, testSignerKeyTooShort);
	CppUnit_addTest(pSuite, InputRequiredTest, testStatePresentedAgain);

	return pSuite;
}
