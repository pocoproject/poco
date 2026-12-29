//
// StreamClientTest.cpp
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "StreamClientTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/AI/MCP/Server.h"
#include "Poco/AI/MCP/StreamClient.h"
#include "Poco/AI/MCP/MCPException.h"
#include "Poco/JSON/Object.h"
#include "Poco/JSON/Array.h"
#include "Poco/JSON/Parser.h"
#include "Poco/Event.h"
#include "Poco/Pipe.h"
#include "Poco/PipeStream.h"
#include "Poco/Thread.h"
#include "Poco/Exception.h"
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <ios>
#include <istream>
#include <sstream>
#include <streambuf>
#include <string>
#include <vector>


using Poco::AI::MCP::Server;
using Poco::AI::MCP::Client;
using Poco::AI::MCP::StreamClient;
using Poco::AI::MCP::MCPException;
using Poco::AI::MCP::ToolResult;
using Poco::AI::MCP::Tool;
using Poco::AI::MCP::Implementation;
using ErrorCode = Poco::AI::MCP::Response::ErrorCode;
using Poco::JSON::Object;
using Poco::JSON::Array;


namespace
{
	constexpr long MAX_WAIT_MILLISECONDS = 10000;
		/// The most a test waits for what comes soon if all is well.


	[[nodiscard]] Object::Ptr parse(const std::string& json)
	{
		Poco::JSON::Parser parser;
		return parser.parse(json).extract<Object::Ptr>();
	}


	[[nodiscard]] std::vector<Object::Ptr> sent(const std::ostringstream& out)
		/// The requests the client wrote.
	{
		std::vector<Object::Ptr> requests;
		std::istringstream lines(out.str());
		std::string line;
		while (std::getline(lines, line)) requests.push_back(parse(line));
		return requests;
	}


	[[nodiscard]] std::string reply(int id, const std::string& result)
	{
		return "{\"jsonrpc\":\"2.0\",\"id\":" + std::to_string(id) + ",\"result\":" + result + "}\n";
	}


	class HoldingClient: public Client
		/// Holds each request until it is released, and then answers it.
	{
	public:
		Poco::Event called;
		Poco::Event released{Poco::Event::EVENT_MANUALRESET};
		std::atomic<int> requests{0};

	protected:
		[[nodiscard]] Object::Ptr exchange(const Object::Ptr& request) override;
	};


	Object::Ptr HoldingClient::exchange(const Object::Ptr&)
	{
		++requests;
		called.set();
		released.wait();
		return parse("{\"result\":{\"resultType\":\"complete\",\"content\":[]}}");
	}


	class ClosedBuf: public std::streambuf
		/// The buffer of an input that is closed while it is read.
	{
	protected:
		[[nodiscard]] int_type underflow() override;
	};


	ClosedBuf::int_type ClosedBuf::underflow()
	{
		throw std::ios_base::failure("the input is closed");
	}


	const std::string TOOLS_PAGE = "{\"resultType\":\"complete\",\"tools\":[{\"name\":\"a\",\"inputSchema\":{\"type\":\"object\"}}]}";
}


StreamClientTest::StreamClientTest(const std::string& name):
	CppUnit::TestCase(name)
{
}


StreamClientTest::~StreamClientTest() = default;


void StreamClientTest::testRoundTrip()
{
	Server server;
	Implementation info;
	info.name = "pipe-server";
	info.version = "1";
	server.setServerInfo(info);
	server.registerTool("echo", "Echo.", nullptr, [](const Object::Ptr& pArgs)
	{
		ToolResult toolResult;
		toolResult.addText(pArgs->optValue<std::string>("message", ""));
		return toolResult;
	});

	Poco::Pipe toServer;
	Poco::Pipe toClient;
	Poco::Thread thread;
	thread.startFunc([&server, toServer, toClient]()
	{
		Poco::PipeInputStream in(toServer);
		Poco::PipeOutputStream out(toClient);
		try
		{
			server.serve(in, out);
		}
		catch (const Poco::Exception&)
		{
		}
	});

	{
		Poco::PipeOutputStream clientOut(toServer);
		Poco::PipeInputStream clientIn(toClient);
		StreamClient client(clientIn, clientOut);
		assertEqual(std::string("pipe-server"), client.discover().serverInfo.name);
		std::vector<Tool> tools = client.listTools();
		assertEqual(1u, static_cast<unsigned>(tools.size()));
		assertEqual(std::string("echo"), tools[0].name);
		Object::Ptr pArgs = new Object;
		pArgs->set("message", "over a pipe");
		ToolResult toolResult = client.callTool("echo", pArgs);
		assertEqual(std::string("over a pipe"), toolResult.content().getObject(0)->getValue<std::string>("text"));

		// An error reply becomes an MCPException with the error's code.
		try
		{
			static_cast<void>(client.callTool("missing"));
			fail("an unknown tool must throw");
		}
		catch (const MCPException& exc)
		{
			assertEqual(static_cast<int>(ErrorCode::INVALID_PARAMS), exc.code());
		}
	}
	toServer.close(Poco::Pipe::CLOSE_WRITE);
	thread.join();
}


void StreamClientTest::testRequestCarriesMeta()
{
	std::istringstream in(reply(1, TOOLS_PAGE));
	std::ostringstream out;
	StreamClient client(in, out);
	Implementation info;
	info.name = "meta-client";
	info.version = "9";
	client.setClientInfo(info);
	static_cast<void>(client.listTools());

	std::vector<Object::Ptr> requests = sent(out);
	assertEqual(1u, static_cast<unsigned>(requests.size()));
	assertEqual(std::string("tools/list"), requests[0]->getValue<std::string>("method"));
	Object::Ptr pMeta = requests[0]->getObject("params")->getObject("_meta");
	assertEqual(std::string(Poco::AI::MCP::PROTOCOL_VERSION), pMeta->getValue<std::string>(Poco::AI::MCP::META_PROTOCOL_VERSION));
	assertTrue(pMeta->isObject(Poco::AI::MCP::META_CLIENT_CAPABILITIES));
	assertEqual(std::string("meta-client"), pMeta->getObject(Poco::AI::MCP::META_CLIENT_INFO)->getValue<std::string>("name"));
	assertTrue(!requests[0]->getObject("params")->has("cursor"));
}


void StreamClientTest::testPassesOverOtherMessages()
{
	// Before its reply come a notification, a request, the reply to another
	// id, two lines that are not JSON and a JSON line that is not an object.
	std::istringstream in(
		std::string("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/message\",\"params\":{\"level\":\"info\",\"data\":\"x\"}}\n")
		+ "{\"jsonrpc\":\"2.0\",\"id\":77,\"method\":\"ping\"}\n"
		+ reply(99, "{\"resultType\":\"complete\",\"tools\":[]}")
		+ "log output that went to stdout\n"
		+ "{ level: 'info', count: 1 }\n"
		+ "[1,2,3]\n"
		+ reply(1, TOOLS_PAGE));
	std::ostringstream out;
	StreamClient client(in, out);
	std::vector<Tool> tools = client.listTools();
	assertEqual(1u, static_cast<unsigned>(tools.size()));
	assertEqual(std::string("a"), tools[0].name);
	// The client answered nothing: it wrote only its request.
	assertEqual(1u, static_cast<unsigned>(sent(out).size()));
}


void StreamClientTest::testErrorReply()
{
	std::istringstream in("{\"jsonrpc\":\"2.0\",\"id\":1,\"error\":{\"code\":-32602,\"message\":\"Unknown tool: x\",\"data\":{\"name\":\"x\"}}}\n");
	std::ostringstream out;
	StreamClient client(in, out);
	try
	{
		static_cast<void>(client.callTool("x"));
		fail("an error reply must throw");
	}
	catch (const MCPException& exc)
	{
		assertEqual(-32602, exc.code());
		assertTrue(exc.message().find("Unknown tool: x") != std::string::npos);
	}

	// Data that is null adds nothing to the message.
	std::istringstream nullData("{\"jsonrpc\":\"2.0\",\"id\":1,\"error\":{\"code\":-32602,\"message\":\"m\",\"data\":null}}\n");
	std::ostringstream nullOut;
	StreamClient nullClient(nullData, nullOut);
	try
	{
		static_cast<void>(nullClient.callTool("x"));
		fail("an error reply must throw");
	}
	catch (const MCPException& exc)
	{
		assertEqual(-32602, exc.code());
		assertMessageEqual("m", exc.message());
	}
}


void StreamClientTest::testCancelCall()
{
	// The client asks before each message it reads. It tells the server of
	// the cancel, and goes on with the next call.
	std::istringstream in(
		std::string("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/message\",\"params\":{\"level\":\"info\",\"data\":\"x\"}}\n")
		+ reply(1, "{\"resultType\":\"complete\",\"content\":[]}")
		+ reply(2, TOOLS_PAGE));
	std::ostringstream out;
	StreamClient client(in, out);
	int asked = 0;
	try
	{
		static_cast<void>(client.callTool("t", nullptr, [&asked]() { return ++asked > 2; }));
		fail("a cancelled call must throw");
	}
	catch (const Poco::AI::MCP::CallCancelledException&)
	{
	}
	assertEqual(static_cast<std::size_t>(1), client.listTools().size());
	const std::vector<Object::Ptr> messages = sent(out);
	assertEqual(static_cast<std::size_t>(3), messages.size());
	assertEqual(std::string("notifications/cancelled"), messages[1]->getValue<std::string>("method"));
	assertEqual(1, messages[1]->getObject("params")->getValue<int>("requestId"));

	// A call that is cancelled before it goes out is not sent, also when the
	// function throws.
	const std::vector<Client::CancelCheck> checks = {[]() { return true; }, []() -> bool { throw Poco::LogicException("no answer"); }};
	for (const Client::CancelCheck& check: checks)
	{
		try
		{
			static_cast<void>(client.callTool("t", nullptr, check));
			fail("a cancelled call must throw");
		}
		catch (const Poco::AI::MCP::CallCancelledException&)
		{
		}
	}
	assertEqual(static_cast<std::size_t>(3), sent(out).size());
}


void StreamClientTest::testCancelBetweenRequests()
{
	// A call takes several requests if the server asks for input, or if it
	// has the client list its tools again. After a cancel the user is not
	// asked, and no request goes out.
	const std::string replies[] = {
		reply(1, "{\"resultType\":\"input_required\",\"inputRequests\":{\"a\":{\"method\":\"elicitation/create\",\"params\":{\"message\":\"?\"}}}}"),
		"{\"jsonrpc\":\"2.0\",\"id\":1,\"error\":{\"code\":" + std::to_string(static_cast<int>(ErrorCode::HEADER_MISMATCH)) + ",\"message\":\"m\"}}\n"
	};
	for (const std::string& text: replies)
	{
		std::istringstream in(text + reply(2, TOOLS_PAGE));
		std::ostringstream out;
		StreamClient client(in, out);
		bool isAsked = false;
		client.setInputHandler("elicitation", Object::Ptr(new Object), [&isAsked](const std::string&, const Object::Ptr&)
		{
			isAsked = true;
			return Object::Ptr(new Object);
		});
		// Asked before the request goes out, before its reply is read, and then
		// before the next step.
		int asked = 0;
		try
		{
			static_cast<void>(client.callTool("t", nullptr, [&asked]() { return ++asked > 2; }));
			fail("a cancelled call must throw");
		}
		catch (const Poco::AI::MCP::CallCancelledException&)
		{
		}
		assertTrue(!isAsked);
		assertEqual(static_cast<std::size_t>(1), sent(out).size());
	}
}


void StreamClientTest::testCancelBetweenInputs()
{
	// A cancel while the user answers the first request of a reply: the user
	// is not asked for the second one, and the answer does not go out.
	const std::string elicitation = "{\"method\":\"elicitation/create\",\"params\":{\"message\":\"?\"}}";
	std::istringstream in(reply(1, "{\"resultType\":\"input_required\",\"inputRequests\":{\"a\":" + elicitation + ",\"b\":" + elicitation + "}}")
		+ reply(2, "{\"resultType\":\"complete\",\"content\":[]}"));
	std::ostringstream out;
	StreamClient client(in, out);
	int prompts = 0;
	client.setInputHandler("elicitation", Object::Ptr(new Object), [&prompts](const std::string&, const Object::Ptr&)
	{
		++prompts;
		return parse("{\"action\":\"accept\",\"content\":{}}");
	});
	try
	{
		static_cast<void>(client.callTool("t", nullptr, [&prompts]() { return prompts > 0; }));
		fail("a cancelled call must throw");
	}
	catch (const Poco::AI::MCP::CallCancelledException&)
	{
	}
	assertEqual(1, prompts);
	assertEqual(static_cast<std::size_t>(1), sent(out).size());
}


void StreamClientTest::testCancelWhileClientIsBusy()
{
	// A cancel ends a call that waits for another one of the same client, and
	// leaves that one alone. A call that is not cancelled gets its turn.
	HoldingClient client;
	Poco::Thread holder;
	holder.startFunc([&client]() { static_cast<void>(client.callTool("a", nullptr, []() { return false; })); });
	client.called.wait();
	std::atomic<int> asked{0};
	std::atomic<bool> isCancelled{false};
	Poco::Thread waiter;
	waiter.startFunc([&client, &asked, &isCancelled]()
	{
		try
		{
			static_cast<void>(client.callTool("b", nullptr, [&asked]() { return ++asked > 1; }));
		}
		catch (const Poco::AI::MCP::CallCancelledException&)
		{
			isCancelled = true;
		}
	});
	const bool hasEnded = waiter.tryJoin(MAX_WAIT_MILLISECONDS);
	const int requests = client.requests;
	client.released.set();
	holder.join();
	if (!hasEnded) waiter.join();

	assertTrue(hasEnded);
	assertTrue(isCancelled);
	assertEqual(2, asked.load());
	assertEqual(1, requests);
	assertEqual(static_cast<std::size_t>(0), client.callTool("c", nullptr, []() { return false; }).content().size());
	assertEqual(2, client.requests.load());
}


void StreamClientTest::testCancelClosesStream()
{
	// Whatever exception ends a call once it is cancelled, the caller learns
	// of the cancel, and of the exception if it has not cancelled the call.
	for (const bool isCancelled: {true, false})
	{
		ClosedBuf buf;
		std::istream in(&buf);
		in.exceptions(std::ios::badbit);
		std::ostringstream out;
		StreamClient client(in, out);
		// Asked before the request goes out, before its reply is read, and then
		// for the exception.
		int asked = 0;
		try
		{
			static_cast<void>(client.callTool("t", nullptr, [&asked, isCancelled]() { return ++asked > 2 && isCancelled; }));
			fail("the call must throw");
		}
		catch (const Poco::AI::MCP::CallCancelledException&)
		{
			assertTrue(isCancelled);
		}
		catch (const std::ios_base::failure&)
		{
			assertTrue(!isCancelled);
		}
		assertEqual(3, asked);
	}
}


void StreamClientTest::testMalformedReplies()
{
	constexpr const char* REPLIES[] = {
		"{\"jsonrpc\":\"2.0\",\"id\":1,\"error\":\"boom\"}\n",
		"{\"jsonrpc\":\"2.0\",\"id\":1,\"error\":{\"code\":\"x\",\"message\":\"m\"}}\n",
		"{\"jsonrpc\":\"2.0\",\"id\":1,\"error\":{\"code\":9999999999,\"message\":\"m\"}}\n",
		// The first integer beyond Int64, and the last of UInt64.
		"{\"jsonrpc\":\"2.0\",\"id\":1,\"error\":{\"code\":9223372036854775808,\"message\":\"m\"}}\n",
		"{\"jsonrpc\":\"2.0\",\"id\":1,\"error\":{\"code\":18446744073709551615,\"message\":\"m\"}}\n",
		"{\"jsonrpc\":\"2.0\",\"id\":1,\"error\":{\"code\":-32602}}\n",
		"{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":5}\n",
		"{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":null}\n",
		// The reply to the request, with neither a result nor an error: refused
		// at once, not passed over until the stream ends.
		"{\"jsonrpc\":\"2.0\",\"id\":1}\n{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{\"tools\":[]}}\n"
	};
	for (const char* text: REPLIES)
	{
		std::istringstream in(text);
		std::ostringstream out;
		StreamClient client(in, out);
		try
		{
			static_cast<void>(client.listTools());
			fail(std::string("a malformed reply must throw: ") + text);
		}
		catch (const Poco::ProtocolException&)
		{
		}
	}

	// A tool result without content.
	std::istringstream in(reply(1, "{\"resultType\":\"complete\"}"));
	std::ostringstream out;
	StreamClient client(in, out);
	try
	{
		static_cast<void>(client.callTool("t"));
		fail("a tool result without content must throw");
	}
	catch (const Poco::DataFormatException&)
	{
	}
}


void StreamClientTest::testResultTypeRefused()
{
	constexpr const char* REFUSED[] = {
		// A result type the client does not know.
		"{\"resultType\":\"elsewhere\",\"content\":[]}",
		// Input the client does not declare it can give.
		"{\"resultType\":\"input_required\",\"inputRequests\":{\"login\":{\"method\":\"elicitation/create\",\"params\":{}}}}",
		// A request state that is not a string.
		"{\"resultType\":\"input_required\",\"requestState\":7}"
	};
	for (const char* result: REFUSED)
	{
		std::istringstream in(reply(1, result));
		std::ostringstream out;
		StreamClient client(in, out);
		try
		{
			static_cast<void>(client.callTool("t"));
			fail(std::string("a result that cannot be completed must throw: ") + result);
		}
		catch (const Poco::ProtocolException&)
		{
		}
		assertEqual(1u, static_cast<unsigned>(sent(out).size()));
	}

	// input_required is no answer to tools/list.
	std::istringstream list(reply(1, "{\"resultType\":\"input_required\",\"requestState\":\"s\"}"));
	std::ostringstream listOut;
	StreamClient listClient(list, listOut);
	try
	{
		static_cast<void>(listClient.listTools());
		fail("input_required to tools/list must throw");
	}
	catch (const Poco::ProtocolException&)
	{
	}

	// A result without a result type counts as complete.
	std::istringstream legacy(reply(1, "{\"content\":[]}"));
	std::ostringstream legacyOut;
	StreamClient legacyClient(legacy, legacyOut);
	assertTrue(!legacyClient.callTool("t").isError());
}


void StreamClientTest::testEndOfStream()
{
	std::istringstream in("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/progress\"}\n");
	std::ostringstream out;
	StreamClient client(in, out);
	try
	{
		static_cast<void>(client.listTools());
		fail("the end of the stream before the reply must throw");
	}
	catch (const Poco::IOException&)
	{
	}
}


void StreamClientTest::testPagination()
{
	// The empty string is a cursor too; only a missing nextCursor ends the list.
	std::istringstream in(
		reply(1, "{\"tools\":[{\"name\":\"a\",\"inputSchema\":{}}],\"nextCursor\":\"\"}")
		+ reply(2, "{\"tools\":[{\"name\":\"b\",\"inputSchema\":{}},{\"name\":\"\",\"inputSchema\":{}},{\"name\":\"c\"}],\"nextCursor\":\"page3\"}")
		+ reply(3, "{\"tools\":[{\"name\":\"d\",\"inputSchema\":{\"type\":\"object\"}}]}"));
	std::ostringstream out;
	StreamClient client(in, out);
	std::vector<Tool> tools = client.listTools();
	// Entries without a name or an input schema are left out.
	assertEqual(3u, static_cast<unsigned>(tools.size()));
	assertEqual(std::string("a"), tools[0].name);
	assertEqual(std::string("b"), tools[1].name);
	assertEqual(std::string("d"), tools[2].name);

	std::vector<Object::Ptr> requests = sent(out);
	assertEqual(3u, static_cast<unsigned>(requests.size()));
	assertTrue(!requests[0]->getObject("params")->has("cursor"));
	assertEqual(std::string(""), requests[1]->getObject("params")->getValue<std::string>("cursor"));
	assertEqual(std::string("page3"), requests[2]->getObject("params")->getValue<std::string>("cursor"));
}


void StreamClientTest::testPageLimit()
{
	std::string replies;
	for (int id = 1; id <= 3; ++id) replies += reply(id, "{\"tools\":[],\"nextCursor\":\"again\"}");
	std::istringstream in(replies);
	std::ostringstream out;
	StreamClient client(in, out);
	client.setMaxPages(2);
	try
	{
		static_cast<void>(client.listTools());
		fail("a list beyond the page limit must throw");
	}
	catch (const Poco::ProtocolException&)
	{
	}
	assertEqual(2u, static_cast<unsigned>(sent(out).size()));
}


void StreamClientTest::testListValueLimit()
{
	// The pages of a list count together: a server cannot fill the memory of
	// the client with one page after the other, each within the limits of a
	// message. A page here has eleven values: the array, the tool and its name,
	// its schema with two members, and what is in the array x.
	const std::string tools(R"({"tools":[{"name":"a","inputSchema":{"type":"object","x":[1,[2],{"y":3}]}}])");
	std::string replies;
	for (int id = 1; id <= 3; ++id) replies += reply(id, tools + R"(,"nextCursor":"next"})");
	const std::string last = reply(4, tools + "}");
	const auto list = [this, &replies, &last](std::size_t maxValues, std::size_t& requests)
	{
		std::istringstream in(replies + last);
		std::ostringstream out;
		StreamClient client(in, out);
		assertTrue(client.getMaxListValues() == StreamClient::DEFAULT_MAX_LIST_VALUES);
		client.setMaxListValues(maxValues);
		assertTrue(client.getMaxListValues() == maxValues);
		std::string result;
		try
		{
			result = std::to_string(client.listTools().size()) + " tools";
		}
		catch (const Poco::ProtocolException& exc)
		{
			result = exc.message();
		}
		requests = sent(out).size();
		return result;
	};
	std::size_t requests = 0;
	assertMessageEqual("tools/list returns pages with more values than the limit of 21", list(21, requests));
	assertEqual(static_cast<std::size_t>(2), requests);
	assertMessageEqual("tools/list returns pages with more values than the limit of 32", list(32, requests));
	assertEqual(static_cast<std::size_t>(3), requests);
	// The last page is in memory already.
	assertEqual(std::string("4 tools"), list(33, requests));
	assertEqual(static_cast<std::size_t>(4), requests);
	assertEqual(std::string("4 tools"), list(0, requests));
}


void StreamClientTest::testInputRequiredIsSentAgain()
{
	// A server under load answers input_required with only a state to echo,
	// then without one; the call is sent again each time, with a new id.
	std::istringstream in(
		reply(1, "{\"resultType\":\"input_required\",\"requestState\":\"opaque \\u00e9 state\"}")
		+ reply(2, "{\"resultType\":\"input_required\",\"inputRequests\":{}}")
		+ reply(3, "{\"resultType\":\"complete\",\"content\":[{\"type\":\"text\",\"text\":\"done\"}]}"));
	std::ostringstream out;
	StreamClient client(in, out);
	Object::Ptr pArgs = new Object;
	pArgs->set("city", "Zagreb");
	const ToolResult toolResult = client.callTool("weather", pArgs);
	assertEqual(std::string("done"), toolResult.content().getObject(0)->getValue<std::string>("text"));

	std::vector<Object::Ptr> requests = sent(out);
	assertEqual(3u, static_cast<unsigned>(requests.size()));
	for (std::size_t i = 0; i < requests.size(); ++i)
	{
		assertEqual(static_cast<int>(i + 1), requests[i]->getValue<int>("id"));
		assertEqual(std::string("tools/call"), requests[i]->getValue<std::string>("method"));
		const Object::Ptr pParams = requests[i]->getObject("params");
		assertEqual(std::string("weather"), pParams->getValue<std::string>("name"));
		assertEqual(std::string("Zagreb"), pParams->getObject("arguments")->getValue<std::string>("city"));
		assertTrue(pParams->isObject("_meta"));
	}
	assertTrue(!requests[0]->getObject("params")->has("requestState"));
	assertEqual(std::string("opaque \xC3\xA9 state"), requests[1]->getObject("params")->getValue<std::string>("requestState"));
	// The second answer had no state, so the third request carries none.
	assertTrue(!requests[2]->getObject("params")->has("requestState"));
}


void StreamClientTest::testInputRequiredLimit()
{
	std::string replies;
	for (int id = 1; id <= 3; ++id) replies += reply(id, "{\"resultType\":\"input_required\",\"requestState\":\"again\"}");
	std::istringstream in(replies);
	std::ostringstream out;
	StreamClient client(in, out);
	client.setMaxInputRounds(2);
	try
	{
		static_cast<void>(client.readResource("doc://busy"));
		fail("input_required beyond the limit must throw");
	}
	catch (const Poco::ProtocolException&)
	{
	}
	assertEqual(2u, static_cast<unsigned>(sent(out).size()));
}


void StreamClientTest::testInputHandlers()
{
	// A server asks for a form and the roots at once, then for a completion,
	// and then completes the call.
	std::istringstream in(
		reply(1, "{\"resultType\":\"input_required\",\"requestState\":\"round one\",\"inputRequests\":{"
			"\"who\":{\"method\":\"elicitation/create\",\"params\":{\"message\":\"Who are you?\"}},"
			"\"where\":{\"method\":\"roots/list\"}}}")
		+ reply(2, "{\"resultType\":\"input_required\",\"inputRequests\":{\"what\":{\"method\":\"sampling/createMessage\",\"params\":{\"maxTokens\":5}}}}")
		+ reply(3, "{\"resultType\":\"complete\",\"content\":[{\"type\":\"text\",\"text\":\"done\"}]}")
		+ reply(4, "{\"tools\":[]}"));
	std::ostringstream out;
	StreamClient client(in, out);
	std::vector<std::string> asked;
	client.setInputHandler("elicitation", parse("{\"form\":{}}"), [&asked](const std::string& method, const Object::Ptr& pParams)
	{
		asked.push_back(method + ":" + pParams->getValue<std::string>("message"));
		return parse("{\"action\":\"accept\",\"content\":{\"name\":\"Ada\"}}");
	});
	client.setInputHandler("roots", nullptr, [&asked](const std::string& method, const Object::Ptr& pParams)
	{
		asked.push_back(method + (pParams == nullptr ? ":no params" : ":params"));
		return parse("{\"roots\":[]}");
	});
	client.setInputHandler("sampling", nullptr, [&asked](const std::string& method, const Object::Ptr& pParams)
	{
		asked.push_back(method + ":" + std::to_string(pParams->getValue<int>("maxTokens")));
		return parse("{\"role\":\"assistant\",\"content\":{\"type\":\"text\",\"text\":\"hi\"},\"model\":\"m\"}");
	});

	const ToolResult toolResult = client.callTool("greet");
	assertEqual(std::string("done"), toolResult.content().getObject(0)->getValue<std::string>("text"));
	// The requests of one result are answered in no order that matters; the
	// rounds follow each other.
	assertEqual(static_cast<std::size_t>(3), asked.size());
	std::sort(asked.begin(), asked.begin() + 2);
	assertEqual(std::string("elicitation/create:Who are you?"), asked[0]);
	assertEqual(std::string("roots/list:no params"), asked[1]);
	assertEqual(std::string("sampling/createMessage:5"), asked[2]);

	std::vector<Object::Ptr> requests = sent(out);
	assertEqual(static_cast<std::size_t>(3), requests.size());
	// Every request declares the capabilities of the handlers.
	for (const Object::Ptr& pRequest: requests)
	{
		const Object::Ptr pCapabilities = pRequest->getObject("params")->getObject("_meta")->getObject(Poco::AI::MCP::META_CLIENT_CAPABILITIES);
		assertEqual(static_cast<std::size_t>(3), pCapabilities->size());
		assertTrue(pCapabilities->getObject("elicitation")->isObject("form"));
		assertEqual(static_cast<std::size_t>(0), pCapabilities->getObject("roots")->size());
	}
	// The first round carries neither answers nor a state.
	assertTrue(!requests[0]->getObject("params")->has("inputResponses"));
	assertTrue(!requests[0]->getObject("params")->has("requestState"));
	// The second carries the answers under the keys of the requests, and the
	// state as it came, with a new id.
	Object::Ptr pParams = requests[1]->getObject("params");
	assertEqual(2, requests[1]->getValue<int>("id"));
	assertEqual(std::string("round one"), pParams->getValue<std::string>("requestState"));
	assertEqual(static_cast<std::size_t>(2), pParams->getObject("inputResponses")->size());
	assertEqual(std::string("Ada"), pParams->getObject("inputResponses")->getObject("who")->getObject("content")->getValue<std::string>("name"));
	assertTrue(pParams->getObject("inputResponses")->getObject("where")->isArray("roots"));
	assertEqual(std::string("greet"), pParams->getValue<std::string>("name"));
	// The third carries the answers of its round alone, and no state, as
	// the result before it had none.
	pParams = requests[2]->getObject("params");
	assertEqual(static_cast<std::size_t>(1), pParams->getObject("inputResponses")->size());
	assertTrue(pParams->getObject("inputResponses")->isObject("what"));
	assertTrue(!pParams->has("requestState"));

	// A capability that is withdrawn is declared no more, and the answers
	// of a call stay with it.
	client.setInputHandler("sampling", nullptr, Poco::AI::MCP::Client::InputHandler());
	static_cast<void>(client.listTools());
	requests = sent(out);
	const Object::Ptr pLast = requests[3]->getObject("params");
	assertEqual(static_cast<std::size_t>(2),
		pLast->getObject("_meta")->getObject(Poco::AI::MCP::META_CLIENT_CAPABILITIES)->size());
	assertTrue(!pLast->has("inputResponses"));

	try
	{
		client.setInputHandler("tools", nullptr, [](const std::string&, const Object::Ptr&) { return Object::Ptr(new Object); });
		fail("a capability that answers no input request must be refused");
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}

	// A server asks for a form, and then only to send the call again: the
	// answers went with the round they were asked in, and with no later one.
	std::istringstream again(
		reply(1, "{\"resultType\":\"input_required\",\"inputRequests\":{\"who\":{\"method\":\"elicitation/create\",\"params\":{\"message\":\"Who?\"}}}}")
		+ reply(2, "{\"resultType\":\"input_required\",\"requestState\":\"wait\"}")
		+ reply(3, "{\"resultType\":\"complete\",\"content\":[]}"));
	std::ostringstream sentAgain;
	StreamClient patient(again, sentAgain);
	patient.setInputHandler("elicitation", parse("{\"form\":{}}"), [](const std::string&, const Object::Ptr&)
	{
		return parse("{\"action\":\"accept\",\"content\":{\"name\":\"Ada\"}}");
	});
	static_cast<void>(patient.callTool("greet"));
	const std::vector<Object::Ptr> rounds = sent(sentAgain);
	assertEqual(static_cast<std::size_t>(3), rounds.size());
	assertTrue(rounds[1]->getObject("params")->isObject("inputResponses"));
	assertTrue(!rounds[2]->getObject("params")->has("inputResponses"));
	assertEqual(std::string("wait"), rounds[2]->getObject("params")->getValue<std::string>("requestState"));
}


void StreamClientTest::testInputHandlerMissing()
{
	constexpr const char* REFUSED[] = {
		// A request the client has no handler for, beside one it has.
		"{\"resultType\":\"input_required\",\"inputRequests\":{\"who\":{\"method\":\"elicitation/create\",\"params\":{}},\"what\":{\"method\":\"sampling/createMessage\",\"params\":{}}}}",
		// A request that is none a server may send.
		"{\"resultType\":\"input_required\",\"inputRequests\":{\"list\":{\"method\":\"tools/list\"}}}",
		// Requests that are no requests.
		"{\"resultType\":\"input_required\",\"inputRequests\":{\"who\":7}}",
		"{\"resultType\":\"input_required\",\"inputRequests\":{\"who\":{\"params\":{}}}}",
		"{\"resultType\":\"input_required\",\"inputRequests\":[]}",
		// A handler without an answer.
		"{\"resultType\":\"input_required\",\"inputRequests\":{\"where\":{\"method\":\"roots/list\"}}}"
	};
	for (const char* result: REFUSED)
	{
		std::istringstream in(reply(1, result));
		std::ostringstream out;
		StreamClient client(in, out);
		client.setInputHandler("elicitation", nullptr, [](const std::string&, const Object::Ptr&) { return Object::Ptr(new Object); });
		client.setInputHandler("roots", nullptr, [](const std::string&, const Object::Ptr&) { return Object::Ptr(); });
		try
		{
			static_cast<void>(client.callTool("t"));
			fail(std::string("a request the client cannot answer must throw: ") + result);
		}
		catch (const Poco::ProtocolException&)
		{
		}
		assertEqual(1u, static_cast<unsigned>(sent(out).size()));
	}

	// What a handler throws ends the call.
	std::istringstream in(reply(1, "{\"resultType\":\"input_required\",\"inputRequests\":{\"who\":{\"method\":\"elicitation/create\"}}}"));
	std::ostringstream out;
	StreamClient client(in, out);
	client.setInputHandler("elicitation", nullptr, [](const std::string&, const Object::Ptr&) -> Object::Ptr
	{
		throw Poco::TimeoutException("the user did not answer");
	});
	try
	{
		static_cast<void>(client.callTool("t"));
		fail("the exception of a handler must end the call");
	}
	catch (const Poco::TimeoutException&)
	{
	}
}


void StreamClientTest::testInputBeyondDeclaration()
{
	const std::string form = "{\"method\":\"elicitation/create\",\"params\":{\"message\":\"Who are you?\",\"requestedSchema\":{\"type\":\"object\"}}}";
	const std::string namedForm = "{\"method\":\"elicitation/create\",\"params\":{\"mode\":\"form\",\"message\":\"Who are you?\",\"requestedSchema\":{\"type\":\"object\"}}}";
	const std::string url = "{\"method\":\"elicitation/create\",\"params\":{\"mode\":\"url\",\"message\":\"Sign in\",\"url\":\"https://example.com/login\"}}";
	const std::string sampling = "{\"method\":\"sampling/createMessage\",\"params\":{\"messages\":[],\"maxTokens\":5}}";
	const std::string tools = "{\"method\":\"sampling/createMessage\",\"params\":{\"messages\":[],\"maxTokens\":5,\"tools\":[]}}";
	const std::string toolChoice = "{\"method\":\"sampling/createMessage\",\"params\":{\"messages\":[],\"maxTokens\":5,\"toolChoice\":{\"mode\":\"auto\"}}}";

	struct Case
	{
		std::string capability;
		std::string declaration;
		std::string request;
		bool answered;
	};
	const Case cases[] = {
		// An elicitation needs its mode; a client that declares none takes
		// forms.
		{"elicitation", "{}", form, true},
		{"elicitation", "{}", namedForm, true},
		{"elicitation", "{}", url, false},
		{"elicitation", "{\"form\":{}}", form, true},
		{"elicitation", "{\"form\":{}}", url, false},
		{"elicitation", "{\"url\":{}}", url, true},
		{"elicitation", "{\"url\":{}}", form, false},
		{"elicitation", "{\"form\":{},\"url\":{}}", form, true},
		{"elicitation", "{\"form\":{},\"url\":{}}", url, true},
		// Sampling with tools needs the tools.
		{"sampling", "{}", sampling, true},
		{"sampling", "{}", tools, false},
		{"sampling", "{}", toolChoice, false},
		{"sampling", "{\"tools\":{}}", tools, true}
	};
	for (const Case& asked: cases)
	{
		// A key is the choice of the server, also an empty one.
		std::istringstream in(reply(1, "{\"resultType\":\"input_required\",\"inputRequests\":{\"\":" + asked.request + "}}") + reply(2, "{\"content\":[]}"));
		std::ostringstream out;
		StreamClient client(in, out);
		int calls = 0;
		client.setInputHandler(asked.capability, parse(asked.declaration), [&calls](const std::string&, const Object::Ptr&)
		{
			++calls;
			return Object::Ptr(new Object);
		});
		bool completed = true;
		try
		{
			static_cast<void>(client.callTool("t"));
		}
		catch (const Poco::ProtocolException&)
		{
			completed = false;
		}
		if (completed != asked.answered)
		{
			fail(asked.declaration + (asked.answered ? " must take " : " must not take ") + asked.request);
		}
		// The handler, and with it the user, never sees a request that is
		// refused, and the server gets no answer.
		assertEqual(asked.answered ? 1 : 0, calls);
		assertEqual(static_cast<std::size_t>(1 + calls), sent(out).size());
	}
}


void StreamClientTest::testCallerMeta()
{
	// What the caller puts in _meta is sent along; the protocol members are
	// the client's.
	std::istringstream in(reply(1, "{\"content\":[]}") + reply(2, "{\"content\":[]}"));
	std::ostringstream out;
	StreamClient client(in, out);
	Object::Ptr pMeta = new Object;
	pMeta->set("progressToken", 7);
	pMeta->set(Poco::AI::MCP::META_PROTOCOL_VERSION, "1999-01-01");
	Object::Ptr pParams = new Object;
	pParams->set("name", "t");
	pParams->set("_meta", pMeta);
	static_cast<void>(client.call("tools/call", pParams));

	const Object::Ptr pSent = sent(out)[0]->getObject("params")->getObject("_meta");
	assertEqual(7, pSent->getValue<int>("progressToken"));
	assertEqual(std::string(Poco::AI::MCP::PROTOCOL_VERSION), pSent->getValue<std::string>(Poco::AI::MCP::META_PROTOCOL_VERSION));
	assertTrue(pSent->isObject(Poco::AI::MCP::META_CLIENT_CAPABILITIES));
	// The caller's objects are not changed.
	assertEqual(std::string("1999-01-01"), pMeta->getValue<std::string>(Poco::AI::MCP::META_PROTOCOL_VERSION));
	assertTrue(!pMeta->has(Poco::AI::MCP::META_CLIENT_CAPABILITIES));

	// So is a _meta held by value.
	pParams->set("_meta", *pMeta);
	static_cast<void>(client.call("tools/call", pParams));
	assertEqual(7, sent(out)[1]->getObject("params")->getObject("_meta")->getValue<int>("progressToken"));

	for (const Poco::Dynamic::Var& invalid: {Poco::Dynamic::Var("not an object"), Poco::Dynamic::Var(Object::Ptr())})
	{
		pParams->set("_meta", invalid);
		try
		{
			static_cast<void>(client.call("tools/call", pParams));
			fail("a _meta that is not an object must throw");
		}
		catch (const Poco::InvalidArgumentException&)
		{
		}
	}
}


void StreamClientTest::testClientInfo()
{
	// By default the client reports this library; told not to, nothing.
	std::istringstream in(reply(1, TOOLS_PAGE) + reply(2, TOOLS_PAGE));
	std::ostringstream out;
	StreamClient client(in, out);
	static_cast<void>(client.listTools());
	client.setClientInfo(Implementation());
	static_cast<void>(client.listTools());

	std::vector<Object::Ptr> requests = sent(out);
	const Object::Ptr pFirst = requests[0]->getObject("params")->getObject("_meta");
	assertEqual(Implementation::library().name, pFirst->getObject(Poco::AI::MCP::META_CLIENT_INFO)->getValue<std::string>("name"));
	assertEqual(Implementation::library().version, pFirst->getObject(Poco::AI::MCP::META_CLIENT_INFO)->getValue<std::string>("version"));
	assertTrue(!requests[1]->getObject("params")->getObject("_meta")->has(Poco::AI::MCP::META_CLIENT_INFO));
}


void StreamClientTest::testResourcesAndPrompts()
{
	std::istringstream in(
		reply(1, "{\"resources\":[{\"uri\":\"doc://a\",\"name\":\"a\",\"mimeType\":\"text/plain\"},{\"name\":\"no uri\"}]}")
		+ reply(2, "{\"contents\":[{\"uri\":\"doc://a\",\"mimeType\":\"text/plain\",\"text\":\"hello\"},{\"uri\":\"doc://a#2\",\"blob\":\"AAEC\"}]}")
		+ reply(3, "{\"prompts\":[{\"name\":\"greet\",\"arguments\":[{\"name\":\"who\",\"required\":true}]}]}")
		+ reply(4, "{\"description\":\"Greets.\",\"messages\":[{\"role\":\"user\",\"content\":{\"type\":\"text\",\"text\":\"Hello, Ana\"}}]}"));
	std::ostringstream out;
	StreamClient client(in, out);

	const std::vector<Poco::AI::MCP::Resource> resources = client.listResources();
	assertEqual(1u, static_cast<unsigned>(resources.size()));
	assertEqual(std::string("doc://a"), resources[0].uri);
	assertEqual(std::string("text/plain"), resources[0].mimeType);

	const std::vector<Poco::AI::MCP::ResourceContents> contents = client.readResource("doc://a");
	assertEqual(2u, static_cast<unsigned>(contents.size()));
	assertEqual(std::string("hello"), contents[0].text);
	assertEqual(std::string("AAEC"), contents[1].blob);

	const std::vector<Poco::AI::MCP::Prompt> prompts = client.listPrompts();
	assertEqual(1u, static_cast<unsigned>(prompts.size()));
	assertEqual(std::string("greet"), prompts[0].name);
	assertEqual(1u, static_cast<unsigned>(prompts[0].arguments.size()));
	assertTrue(prompts[0].arguments[0].required);

	Object::Ptr pArgs = new Object;
	pArgs->set("who", "Ana");
	const Object::Ptr pPrompt = client.getPrompt("greet", pArgs);
	assertEqual(std::string("Hello, Ana"), pPrompt->getArray("messages")->getObject(0)->getObject("content")->getValue<std::string>("text"));

	std::vector<Object::Ptr> requests = sent(out);
	assertEqual(4u, static_cast<unsigned>(requests.size()));
	assertEqual(std::string("resources/list"), requests[0]->getValue<std::string>("method"));
	assertEqual(std::string("resources/read"), requests[1]->getValue<std::string>("method"));
	assertEqual(std::string("doc://a"), requests[1]->getObject("params")->getValue<std::string>("uri"));
	assertEqual(std::string("prompts/list"), requests[2]->getValue<std::string>("method"));
	assertEqual(std::string("prompts/get"), requests[3]->getValue<std::string>("method"));
	assertEqual(std::string("greet"), requests[3]->getObject("params")->getValue<std::string>("name"));
	assertEqual(std::string("Ana"), requests[3]->getObject("params")->getObject("arguments")->getValue<std::string>("who"));

	// Results without their arrays break the protocol.
	constexpr const char* BROKEN[] = {"{\"resultType\":\"complete\"}", "{\"contents\":{}}", "{\"messages\":7}"};
	std::istringstream brokenIn(reply(1, BROKEN[0]) + reply(2, BROKEN[1]) + reply(3, BROKEN[2]));
	std::ostringstream brokenOut;
	StreamClient brokenClient(brokenIn, brokenOut);
	try
	{
		static_cast<void>(brokenClient.listResources());
		fail("a resources/list result without resources must throw");
	}
	catch (const Poco::ProtocolException&)
	{
	}
	try
	{
		static_cast<void>(brokenClient.readResource("doc://a"));
		fail("a resources/read result without contents must throw");
	}
	catch (const Poco::ProtocolException&)
	{
	}
	try
	{
		static_cast<void>(brokenClient.getPrompt("greet"));
		fail("a prompts/get result without messages must throw");
	}
	catch (const Poco::ProtocolException&)
	{
	}
}


void StreamClientTest::testErrorReplyWithoutId()
{
	// The error reply to a message the server could not read has no id, or
	// a null one; either is the reply to the request in flight.
	constexpr const char* REPLIES[] = {
		"{\"jsonrpc\":\"2.0\",\"error\":{\"code\":-32700,\"message\":\"Parse error\"}}\n",
		"{\"jsonrpc\":\"2.0\",\"id\":null,\"error\":{\"code\":-32700,\"message\":\"Parse error\"}}\n"
	};
	for (const char* text: REPLIES)
	{
		std::istringstream in(text);
		std::ostringstream out;
		StreamClient client(in, out);
		try
		{
			static_cast<void>(client.listTools());
			fail(std::string("an error reply without an id must throw: ") + text);
		}
		catch (const MCPException& exc)
		{
			assertEqual(-32700, exc.code());
		}
	}
}


void StreamClientTest::testOversizedReply()
{
	// A message longer than the limit may be the reply: the request fails at
	// once instead of waiting for the end of the stream.
	std::istringstream in(reply(1, "{\"tools\":[],\"padding\":\"" + std::string(200, 'x') + "\"}") + reply(1, TOOLS_PAGE));
	std::ostringstream out;
	StreamClient client(in, out, 128);
	try
	{
		static_cast<void>(client.listTools());
		fail("an oversized message must throw");
	}
	catch (const Poco::ProtocolException& exc)
	{
		assertTrue(exc.message().find("128") != std::string::npos);
	}
}


void StreamClientTest::testUnreadableReply()
{
	// A message that cannot be parsed may be the reply: the request fails at
	// once instead of waiting for the end of the stream, and says why.
	std::istringstream in(reply(1, "{\"tools\":[],\"total\":25000000000000000000}") + reply(1, TOOLS_PAGE));
	std::ostringstream out;
	StreamClient client(in, out);
	try
	{
		static_cast<void>(client.listTools());
		fail("a message that cannot be parsed must throw");
	}
	catch (const Poco::ProtocolException& exc)
	{
		assertTrue(exc.message().find("25000000000000000000") != std::string::npos);
	}

	// One that the end of the stream cuts off is no reply.
	std::istringstream cutOff("{\"jsonrpc\":\"2.0\",\"id\":1,\"res");
	std::ostringstream cutOffOut;
	StreamClient cutOffClient(cutOff, cutOffOut);
	try
	{
		static_cast<void>(cutOffClient.listTools());
		fail("the end of the stream within the reply must throw");
	}
	catch (const Poco::IOException& exc)
	{
		assertTrue(exc.message().find("ended before the reply") != std::string::npos);
	}
}


void StreamClientTest::testTooManyValues()
{
	// A message with more values than the limit may be the reply: the request
	// fails at once, and says why. The next one gets its reply.
	std::istringstream in(reply(1, "{\"tools\":[],\"list\":[1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20]}") + reply(2, "{\"tools\":[]}"));
	std::ostringstream out;
	StreamClient client(in, out, Poco::AI::MCP::DEFAULT_MAX_MESSAGE_SIZE, 20);
	try
	{
		static_cast<void>(client.listTools());
		fail("a message with too many values must throw");
	}
	catch (const Poco::ProtocolException& exc)
	{
		assertTrue(exc.message().find("Maximum number of values exceeded") != std::string::npos);
	}
	assertTrue(client.listTools().empty());
}


void StreamClientTest::testDiscoverMalformed()
{
	constexpr const char* RESULTS[] = {
		"{\"resultType\":\"complete\",\"capabilities\":{}}",
		"{\"resultType\":\"complete\",\"supportedVersions\":\"2026-07-28\",\"capabilities\":{}}",
		"{\"resultType\":\"complete\",\"supportedVersions\":[\"2026-07-28\",7],\"capabilities\":{}}"
	};
	for (const char* result: RESULTS)
	{
		std::istringstream in(reply(1, result));
		std::ostringstream out;
		StreamClient client(in, out);
		try
		{
			static_cast<void>(client.discover());
			fail(std::string("a malformed discover result must throw: ") + result);
		}
		catch (const Poco::ProtocolException&)
		{
		}
	}
}


void StreamClientTest::testDiscoverChecksVersion()
{
	std::istringstream in(reply(1, "{\"resultType\":\"complete\",\"supportedVersions\":[\"2025-11-25\"],\"capabilities\":{\"tools\":{}},\"ttlMs\":0,\"cacheScope\":\"public\"}"));
	std::ostringstream out;
	StreamClient client(in, out);
	try
	{
		static_cast<void>(client.discover());
		fail("a server without this client's revision must throw");
	}
	catch (const MCPException& exc)
	{
		assertEqual(static_cast<int>(ErrorCode::UNSUPPORTED_PROTOCOL_VERSION), exc.code());
		assertTrue(exc.displayText().find("2025-11-25") != std::string::npos);
	}
}


void StreamClientTest::testRefusedRevisionIsSentAgain()
{
	const std::string refusal = "{\"jsonrpc\":\"2.0\",\"id\":%ID%,\"error\":{\"code\":-32022,\"message\":\"Unsupported protocol version\","
		"\"data\":{\"supported\":[%SUPPORTED%],\"requested\":\"x\"}}}\n";
	const auto refused = [&refusal](int id, const std::string& supported)
	{
		std::string text = refusal;
		text.replace(text.find("%ID%"), 4, std::to_string(id));
		text.replace(text.find("%SUPPORTED%"), 11, supported);
		return text;
	};
	const std::string ours = std::string("\"") + Poco::AI::MCP::PROTOCOL_VERSION + "\"";

	// A server that refuses the revision, and lists this client's among
	// those it implements, is asked once more, with a new id.
	std::istringstream in(refused(1, "\"2025-11-25\"," + ours) + reply(2, TOOLS_PAGE));
	std::ostringstream out;
	StreamClient client(in, out);
	assertEqual(static_cast<std::size_t>(1), client.listTools().size());
	const std::vector<Object::Ptr> requests = sent(out);
	assertEqual(static_cast<std::size_t>(2), requests.size());
	assertEqual(2, requests[1]->getValue<int>("id"));
	assertEqual(std::string(Poco::AI::MCP::PROTOCOL_VERSION), requests[1]->getObject("params")->getObject("_meta")->getValue<std::string>(Poco::AI::MCP::META_PROTOCOL_VERSION));

	// Once more, and no more than that.
	std::istringstream twice(refused(1, ours) + refused(2, ours) + reply(3, TOOLS_PAGE));
	std::ostringstream twiceOut;
	StreamClient twiceClient(twice, twiceOut);
	try
	{
		static_cast<void>(twiceClient.listTools());
		fail("a revision refused twice must throw");
	}
	catch (const MCPException& exc)
	{
		assertEqual(static_cast<int>(ErrorCode::UNSUPPORTED_PROTOCOL_VERSION), exc.code());
	}
	assertEqual(static_cast<std::size_t>(2), sent(twiceOut).size());

	// A server that does not implement this client's revision is not asked
	// again.
	constexpr const char* OTHERS[] = {"\"2025-11-25\"", "", "7"};
	for (const char* supported: OTHERS)
	{
		std::istringstream other(refused(1, supported) + reply(2, TOOLS_PAGE));
		std::ostringstream otherOut;
		StreamClient otherClient(other, otherOut);
		try
		{
			static_cast<void>(otherClient.listTools());
			fail("a server of another revision must throw");
		}
		catch (const MCPException& exc)
		{
			assertEqual(static_cast<int>(ErrorCode::UNSUPPORTED_PROTOCOL_VERSION), exc.code());
		}
		assertEqual(static_cast<std::size_t>(1), sent(otherOut).size());
	}
}


void StreamClientTest::setUp()
{
}


void StreamClientTest::tearDown()
{
}


CppUnit::Test* StreamClientTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("StreamClientTest");

	CppUnit_addTest(pSuite, StreamClientTest, testRoundTrip);
	CppUnit_addTest(pSuite, StreamClientTest, testRequestCarriesMeta);
	CppUnit_addTest(pSuite, StreamClientTest, testPassesOverOtherMessages);
	CppUnit_addTest(pSuite, StreamClientTest, testErrorReply);
	CppUnit_addTest(pSuite, StreamClientTest, testCancelCall);
	CppUnit_addTest(pSuite, StreamClientTest, testCancelBetweenRequests);
	CppUnit_addTest(pSuite, StreamClientTest, testCancelBetweenInputs);
	CppUnit_addTest(pSuite, StreamClientTest, testCancelWhileClientIsBusy);
	CppUnit_addTest(pSuite, StreamClientTest, testCancelClosesStream);
	CppUnit_addTest(pSuite, StreamClientTest, testMalformedReplies);
	CppUnit_addTest(pSuite, StreamClientTest, testResultTypeRefused);
	CppUnit_addTest(pSuite, StreamClientTest, testEndOfStream);
	CppUnit_addTest(pSuite, StreamClientTest, testPagination);
	CppUnit_addTest(pSuite, StreamClientTest, testPageLimit);
	CppUnit_addTest(pSuite, StreamClientTest, testListValueLimit);
	CppUnit_addTest(pSuite, StreamClientTest, testInputRequiredIsSentAgain);
	CppUnit_addTest(pSuite, StreamClientTest, testInputRequiredLimit);
	CppUnit_addTest(pSuite, StreamClientTest, testInputHandlers);
	CppUnit_addTest(pSuite, StreamClientTest, testInputHandlerMissing);
	CppUnit_addTest(pSuite, StreamClientTest, testInputBeyondDeclaration);
	CppUnit_addTest(pSuite, StreamClientTest, testCallerMeta);
	CppUnit_addTest(pSuite, StreamClientTest, testClientInfo);
	CppUnit_addTest(pSuite, StreamClientTest, testResourcesAndPrompts);
	CppUnit_addTest(pSuite, StreamClientTest, testErrorReplyWithoutId);
	CppUnit_addTest(pSuite, StreamClientTest, testOversizedReply);
	CppUnit_addTest(pSuite, StreamClientTest, testUnreadableReply);
	CppUnit_addTest(pSuite, StreamClientTest, testTooManyValues);
	CppUnit_addTest(pSuite, StreamClientTest, testDiscoverMalformed);
	CppUnit_addTest(pSuite, StreamClientTest, testDiscoverChecksVersion);
	CppUnit_addTest(pSuite, StreamClientTest, testRefusedRevisionIsSentAgain);

	return pSuite;
}
