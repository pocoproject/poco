//
// StreamIngressTest.cpp
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "StreamIngressTest.h"
#include "MCPTestHelpers.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/AI/MCP/Server.h"
#include "Poco/AI/MCP/Message.h"
#include "Poco/AI/MCP/Resource.h"
#include "Poco/JSON/Object.h"
#include "Poco/JSON/Parser.h"
#include "Poco/Channel.h"
#include "Poco/Exception.h"
#include "Poco/Logger.h"
#include "Poco/Message.h"
#include "Poco/StreamChannel.h"
#include "Poco/Event.h"
#include "Poco/Thread.h"
#include "Poco/Timespan.h"
#include "Poco/Timestamp.h"
#include <istream>
#include <sstream>
#include <streambuf>
#include <string>
#include <vector>


using Poco::AI::MCP::Server;
using Poco::AI::MCP::Request;
using Poco::AI::MCP::ToolResult;
using ErrorCode = Poco::AI::MCP::Response::ErrorCode;
using Id = Poco::AI::MCP::Request::Id;
using Poco::JSON::Object;
using MCPTest::request;
using MCPTest::errorCode;
using MCPTest::code;


namespace
{
	void buildServer(Server& server)
	{
		server.registerTool("echo", "Echo back the message.", nullptr,
			[](const Object::Ptr& pArgs)
			{
				ToolResult toolResult;
				toolResult.addText(pArgs->optValue<std::string>("message", ""));
				return toolResult;
			});
	}


	[[nodiscard]] std::vector<Object::Ptr> serve(Server& server, std::istream& in, std::size_t maxMessageSize = Poco::AI::MCP::DEFAULT_MAX_MESSAGE_SIZE, std::size_t maxMessageValues = Poco::AI::MCP::DEFAULT_MAX_MESSAGE_VALUES)
		/// Serves the input and returns the replies, one per output line.
	{
		std::ostringstream out;
		server.serve(in, out, maxMessageSize, maxMessageValues);
		std::vector<Object::Ptr> replies;
		std::istringstream lines(out.str());
		std::string line;
		while (std::getline(lines, line))
		{
			Poco::JSON::Parser parser;
			replies.push_back(parser.parse(line).extract<Object::Ptr>());
		}
		return replies;
	}


	[[nodiscard]] std::vector<Object::Ptr> serve(Server& server, const std::string& input, std::size_t maxMessageSize = Poco::AI::MCP::DEFAULT_MAX_MESSAGE_SIZE, std::size_t maxMessageValues = Poco::AI::MCP::DEFAULT_MAX_MESSAGE_VALUES)
	{
		std::istringstream in(input);
		return serve(server, in, maxMessageSize, maxMessageValues);
	}


	[[nodiscard]] std::string line(const Object::Ptr& pMessage)
	{
		return Poco::AI::MCP::serialize(pMessage) + "\n";
	}


	[[nodiscard]] std::string cancelOf(const Id& id)
	{
		Object::Ptr pParams = new Object;
		pParams->set("requestId", id);
		return line(Request::makeNotification("notifications/cancelled", pParams));
	}


	[[nodiscard]] std::vector<std::string> entriesOf(const std::string& log)
		/// The first line of each entry about a failed request. In a build
		/// with stack traces an entry has more of them.
	{
		std::vector<std::string> entries;
		std::istringstream lines(log);
		std::string entry;
		while (std::getline(lines, entry))
		{
			if (entry.starts_with("MCP request ")) entries.push_back(entry);
		}
		return entries;
	}


	class FailingBuf: public std::streambuf
		/// A stream buffer whose every write fails.
	{
	protected:
		[[nodiscard]] int_type overflow(int_type) override;
	};


	FailingBuf::int_type FailingBuf::overflow(int_type)
	{
		return traits_type::eof();
	}


	class BreakingBuf: public std::stringbuf
		/// Gives its text, and then throws.
	{
	public:
		explicit BreakingBuf(const std::string& text);

	protected:
		[[nodiscard]] int_type underflow() override;
	};


	BreakingBuf::BreakingBuf(const std::string& text):
		std::stringbuf(text, std::ios::in)
	{
	}


	BreakingBuf::int_type BreakingBuf::underflow()
	{
		const int_type next = std::stringbuf::underflow();
		if (traits_type::eq_int_type(next, traits_type::eof())) throw Poco::ReadFileException("the input breaks");
		return next;
	}


	class PausingBuf: public std::streambuf
		/// Gives its first text, and the second one once it is released.
	{
	public:
		PausingBuf(const std::string& first, const std::string& second);

		Poco::Event released{Poco::Event::EVENT_MANUALRESET};
		Poco::Event read{Poco::Event::EVENT_MANUALRESET};
			/// Set when the reader has read both texts and asks for more.

	protected:
		[[nodiscard]] int_type underflow() override;

	private:
		std::string _first;
		std::string _second;
		bool _isPast = false;
	};


	PausingBuf::PausingBuf(const std::string& first, const std::string& second):
		_first(first),
		_second(second)
	{
		setg(_first.data(), _first.data(), _first.data() + _first.size());
	}


	PausingBuf::int_type PausingBuf::underflow()
	{
		if (_isPast)
		{
			read.set();
			return traits_type::eof();
		}
		_isPast = true;
		released.wait();
		setg(_second.data(), _second.data(), _second.data() + _second.size());
		return traits_type::to_int_type(_second.front());
	}


	class DuplexBuf: public std::stringbuf
		/// Gives its input, and keeps what is written apart from it.
	{
	public:
		explicit DuplexBuf(const std::string& input);

		std::string output;

	protected:
		[[nodiscard]] int_type overflow(int_type character) override;
		std::streamsize xsputn(const char* characters, std::streamsize count) override;
	};


	DuplexBuf::DuplexBuf(const std::string& input):
		std::stringbuf(input, std::ios::in)
	{
	}


	DuplexBuf::int_type DuplexBuf::overflow(int_type character)
	{
		output += traits_type::to_char_type(character);
		return character;
	}


	std::streamsize DuplexBuf::xsputn(const char* characters, std::streamsize count)
	{
		output.append(characters, static_cast<std::size_t>(count));
		return count;
	}


	class FailingChannel: public Poco::Channel
		/// A log channel that cannot write, as one on a full disk.
	{
	public:
		void log(const Poco::Message& msg) override;
	};


	void FailingChannel::log(const Poco::Message&)
	{
		throw Poco::WriteFileException("no space left on the device of the log");
	}
}


StreamIngressTest::StreamIngressTest(const std::string& name):
	CppUnit::TestCase(name)
{
}


StreamIngressTest::~StreamIngressTest() = default;


void StreamIngressTest::testFraming()
{
	Server server;
	buildServer(server);
	Object::Ptr pArgs = new Object;
	pArgs->set("message", "hi");
	Object::Ptr pCall = new Object;
	pCall->set("name", "echo");
	pCall->set("arguments", pArgs);

	// Blank lines and CRLF line ends are fine; notifications get no reply.
	const std::string input = "\n\r\n" + line(request(Id(1), "server/discover"))
		+ line(Request::makeNotification("notifications/cancelled"))
		+ Poco::AI::MCP::serialize(request(Id(2), "tools/call", pCall)) + "\r\n"
		+ "   \n" + Poco::AI::MCP::serialize(request(Id(3), "tools/list"));
	std::vector<Object::Ptr> replies = serve(server, input);
	assertEqual(3u, static_cast<unsigned>(replies.size()));
	assertEqual(1, replies[0]->getValue<int>("id"));
	assertEqual(2, replies[1]->getValue<int>("id"));
	assertEqual(std::string("hi"), replies[1]->getObject("result")->getArray("content")->getObject(0)->getValue<std::string>("text"));
	assertEqual(3, replies[2]->getValue<int>("id"));
}


void StreamIngressTest::testParseError()
{
	Server server;
	buildServer(server);
	std::vector<Object::Ptr> replies = serve(server, "this is not json\n{\"jsonrpc\":\n" + line(request(Id(1), "tools/list")));
	assertEqual(3u, static_cast<unsigned>(replies.size()));
	assertEqual(code(ErrorCode::PARSE_ERROR), errorCode(replies[0]));
	assertTrue(replies[0]->isNull("id"));
	assertEqual(code(ErrorCode::PARSE_ERROR), errorCode(replies[1]));
	assertTrue(replies[1]->isNull("id"));
	// Serving goes on.
	assertEqual(0, errorCode(replies[2]));
}


void StreamIngressTest::testBatchRejected()
{
	Server server;
	buildServer(server);
	std::vector<Object::Ptr> replies = serve(server, "[" + Poco::AI::MCP::serialize(request(Id(1), "tools/list")) + "]\n");
	assertEqual(1u, static_cast<unsigned>(replies.size()));
	assertEqual(code(ErrorCode::INVALID_REQUEST), errorCode(replies[0]));
	assertTrue(replies[0]->isNull("id"));
}


void StreamIngressTest::testOversizedLine()
{
	Server server;
	buildServer(server);
	Object::Ptr pArgs = new Object;
	pArgs->set("message", std::string(4096, 'x'));
	Object::Ptr pCall = new Object;
	pCall->set("name", "echo");
	pCall->set("arguments", pArgs);
	std::vector<Object::Ptr> replies = serve(server, line(request(Id(1), "tools/call", pCall)) + line(request(Id(2), "tools/list")), 1024);
	assertEqual(2u, static_cast<unsigned>(replies.size()));
	assertEqual(code(ErrorCode::INVALID_REQUEST), errorCode(replies[0]));
	assertTrue(replies[0]->isNull("id"));
	assertEqual(2, replies[1]->getValue<int>("id"));
	assertEqual(0, errorCode(replies[1]));
}


void StreamIngressTest::testTooManyValues()
{
	Server server;
	buildServer(server);
	std::string many("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\",\"params\":{\"list\":[0");
	for (int i = 0; i < 100; ++i) many += ",0";
	many += "]}}\n";
	const std::vector<Object::Ptr> replies = serve(server, many + line(request(Id(2), "tools/list")), Poco::AI::MCP::DEFAULT_MAX_MESSAGE_SIZE, 100);
	assertEqual(static_cast<std::size_t>(2), replies.size());
	assertEqual(code(ErrorCode::PARSE_ERROR), errorCode(replies[0]));
	assertTrue(replies[0]->getObject("error")->getValue<std::string>("message").find("Maximum number of values exceeded") != std::string::npos);
	assertTrue(replies[0]->isNull("id"));
	// Serving goes on.
	assertEqual(2, replies[1]->getValue<int>("id"));
	assertEqual(0, errorCode(replies[1]));
}


void StreamIngressTest::testOutputFailureStops()
{
	Server server;
	buildServer(server);
	std::istringstream in(line(request(Id(1), "tools/list")) + line(request(Id(2), "tools/list")));
	FailingBuf buf;
	std::ostream out(&buf);
	try
	{
		server.serve(in, out);
		fail("serve() must stop when its output fails");
	}
	catch (const Poco::WriteFileException&)
	{
	}
}


void StreamIngressTest::testLogFailure()
{
	Server server;
	Poco::AI::MCP::Resource resource;
	resource.uri = "test://broken";
	resource.name = "broken";
	server.registerResource(resource, [](const std::string&, const Poco::AI::MCP::RequestContext&) -> Poco::AI::MCP::ResourceContents
	{
		throw Poco::IOException("disk on fire");
	});
	server.setLoggerName("StreamIngressTest.testLogFailure");
	Poco::Logger& logger = Poco::Logger::get("StreamIngressTest.testLogFailure");
	logger.setChannel(new FailingChannel);
	logger.setLevel(Poco::Message::PRIO_ERROR);

	// The reason of the failure cannot be logged: the request is answered all
	// the same, and serving goes on.
	Object::Ptr pParams = new Object;
	pParams->set("uri", "test://broken");
	const Object::Ptr pReply = server.handle(request(Id(1), "resources/read", pParams));
	assertEqual(code(ErrorCode::INTERNAL_ERROR), errorCode(pReply));
	assertEqual(1, pReply->getValue<int>("id"));

	const std::vector<Object::Ptr> replies = serve(server, line(request(Id(2), "resources/read", pParams)) + line(request(Id(3), "tools/list")));
	assertEqual(static_cast<std::size_t>(2), replies.size());
	assertEqual(code(ErrorCode::INTERNAL_ERROR), errorCode(replies[0]));
	assertEqual(2, replies[0]->getValue<int>("id"));
	assertEqual(0, errorCode(replies[1]));
	assertEqual(3, replies[1]->getValue<int>("id"));
}


void StreamIngressTest::testReplyWithoutJSONForm()
{
	Server server;
	buildServer(server);
	server.registerTool("address", "Looks up the address in a record.", nullptr, [](const Object::Ptr&)
	{
		// A record without an address: the null pointer is JSON null.
		const Object::Ptr pRecord = new Object;
		Object::Ptr pFound = new Object;
		pFound->set("address", pRecord->getObject("address"));
		ToolResult toolResult;
		toolResult.setStructuredContent(pFound);
		return toolResult;
	});
	server.registerTool("duration", "Returns a value that is no JSON value.", nullptr, [](const Object::Ptr&)
	{
		ToolResult toolResult;
		toolResult.setStructuredContent(Poco::Timespan(1, 0));
		return toolResult;
	});
	server.registerTool("record", "Returns an object with such a value.", nullptr, [](const Object::Ptr&)
	{
		Object::Ptr pRecord = new Object;
		pRecord->set("duration", Poco::Timespan(1, 0));
		ToolResult toolResult;
		toolResult.setStructuredContent(pRecord);
		return toolResult;
	});
	server.setLoggerName("StreamIngressTest.testReplyWithoutJSONForm");
	Poco::Logger& logger = Poco::Logger::get("StreamIngressTest.testReplyWithoutJSONForm");
	std::ostringstream log;
	logger.setChannel(new Poco::StreamChannel(log));
	logger.setLevel(Poco::Message::PRIO_ERROR);

	Object::Ptr pRecord = new Object;
	pRecord->set("name", "record");
	Object::Ptr pAddress = new Object;
	pAddress->set("name", "address");
	Object::Ptr pDuration = new Object;
	pDuration->set("name", "duration");
	Object::Ptr pEcho = new Object;
	pEcho->set("name", "echo");
	const std::string input = line(request(Id(std::string("a")), "tools/call", pRecord))
		+ line(request(Id(2), "tools/call", pDuration))
		+ line(request(Id(3), "tools/call", pEcho))
		+ line(request(Id(4), "tools/call", pAddress));

	// Each request is answered once, and serving goes on.
	std::vector<Object::Ptr> replies = serve(server, input);
	assertEqual(static_cast<std::size_t>(4), replies.size());
	assertEqual(code(ErrorCode::INTERNAL_ERROR), errorCode(replies[0]));
	assertEqual(std::string("a"), replies[0]->getValue<std::string>("id"));
	assertEqual(code(ErrorCode::INTERNAL_ERROR), errorCode(replies[1]));
	assertEqual(2, replies[1]->getValue<int>("id"));
	assertTrue(replies[2]->isObject("result"));
	assertEqual(3, replies[2]->getValue<int>("id"));
	assertEqual(4, replies[3]->getValue<int>("id"));
	const Object::Ptr pStructured = replies[3]->getObject("result")->getObject("structuredContent");
	assertTrue(pStructured->has("address") && pStructured->isNull("address"));

	// The client is not told why, and the log is.
	assertEqual(std::string("Internal error"), replies[0]->getObject("error")->getValue<std::string>("message"));
	const std::vector<std::string> entries = entriesOf(log.str());
	assertEqual(static_cast<std::size_t>(2), entries.size());
	for (const std::string& entry: entries)
	{
		assertTrue(entry.find("tools/call") != std::string::npos && entry.find("Bad cast") != std::string::npos);
	}

	// A log that fails changes nothing for the client.
	logger.setChannel(new FailingChannel);
	replies = serve(server, input);
	assertEqual(static_cast<std::size_t>(4), replies.size());
	assertEqual(code(ErrorCode::INTERNAL_ERROR), errorCode(replies[0]));
	assertEqual(0, errorCode(replies[2]));

	// A client that has gone away ends the server here as well.
	std::istringstream in(input);
	FailingBuf buf;
	std::ostream out(&buf);
	try
	{
		server.serve(in, out);
		fail("serve() must stop when its output fails");
	}
	catch (const Poco::WriteFileException&)
	{
	}
}


void StreamIngressTest::testNotificationsBeforeReply()
{
	Server server;
	buildServer(server);
	Poco::AI::MCP::Tool work;
	work.name = "work";
	work.handler = [](const Object::Ptr&, const Poco::AI::MCP::RequestContext& context)
	{
		context.progress(1, 2);
		context.progress(2, 2);
		return ToolResult();
	};
	server.registerTool(work);

	Object::Ptr pParams = new Object;
	pParams->set("name", "work");
	Object::Ptr pWork = request(Id(1), "tools/call", pParams);
	MCPTest::metaOf(pWork)->set("progressToken", "t");
	Object::Ptr pEcho = new Object;
	pEcho->set("name", "echo");

	// The notifications of a handler go out ahead of its reply, and belong
	// to its request alone.
	const std::vector<Object::Ptr> messages = serve(server, line(pWork) + line(request(Id(2), "tools/call", pEcho)));
	assertEqual(static_cast<std::size_t>(4), messages.size());
	assertEqual(std::string("notifications/progress"), messages[0]->getValue<std::string>("method"));
	assertEqual(1.0, messages[0]->getObject("params")->getValue<double>("progress"));
	assertEqual(std::string("notifications/progress"), messages[1]->getValue<std::string>("method"));
	assertEqual(2.0, messages[1]->getObject("params")->getValue<double>("progress"));
	assertEqual(1, messages[2]->getValue<int>("id"));
	assertTrue(messages[2]->isObject("result"));
	assertEqual(2, messages[3]->getValue<int>("id"));
}


void StreamIngressTest::testCancelRequest()
{
	// The cancel of a request reaches its handler while it runs. A cancelled
	// request gets no reply, and one that waits does not run.
	const auto call = [](const Id& id, const std::string& name)
	{
		Object::Ptr pParams = new Object;
		pParams->set("name", name);
		return line(request(id, "tools/call", pParams));
	};
	// The id 1 and the id "1" are two; the cancel of an unknown request, and
	// a second one of the same request, do nothing. The cancels come when the
	// request 1 runs.
	PausingBuf buf(call(Id(1), "work"), call(Id(2), "count") + call(Id(std::string("1")), "count")
		+ cancelOf(Id(7)) + cancelOf(Id(2)) + cancelOf(Id(1)) + call(Id(3), "echo") + cancelOf(Id(1)));
	Server server;
	buildServer(server);
	bool isCancelled = false;
	int runs = 0;
	Poco::AI::MCP::Tool work;
	work.name = "work";
	work.handler = [&buf, &isCancelled](const Object::Ptr&, const Poco::AI::MCP::RequestContext& context)
	{
		buf.released.set();
		const Poco::Timestamp start;
		while (!context.isCancelled() && !start.isElapsed(10*Poco::Timestamp::resolution())) Poco::Thread::sleep(5);
		isCancelled = context.isCancelled();
		return ToolResult();
	};
	server.registerTool(work);
	server.registerTool("count", "Counts its calls.", nullptr, [&runs](const Object::Ptr&)
	{
		++runs;
		return ToolResult();
	});

	std::istream in(&buf);
	const std::vector<Object::Ptr> replies = serve(server, in);
	assertTrue(isCancelled);
	assertEqual(1, runs);
	assertEqual(static_cast<std::size_t>(2), replies.size());
	assertEqual(std::string("1"), replies[0]->getValue<std::string>("id"));
	assertEqual(3, replies[1]->getValue<int>("id"));
}


void StreamIngressTest::testInvalidCancel()
{
	// A message that is no valid notifications/cancelled neither cancels a
	// request that runs nor ends a subscription.
	const std::string params = "\"method\":\"notifications/cancelled\",\"params\":{\"requestId\":";
	std::string invalid;
	for (const std::string id: {"1", "2"})
	{
		Object::Ptr pParams = new Object;
		pParams->set("requestId", std::stoi(id));
		invalid += "{\"jsonrpc\":\"1.0\"," + params + id + "}}\n"
			+ "{" + params + id + "}}\n"
			+ "{\"jsonrpc\":\"2.0\",\"id\":null," + params + id + "}}\n"
			+ line(request(Id(10 + std::stoi(id)), "notifications/cancelled", pParams))
			+ "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/cancelled\",\"params\":[" + id + "]}\n"
			+ "{\"jsonrpc\":\"2.0\"," + params + "[" + id + "]}}\n";
	}
	Object::Ptr pFilter = new Object;
	pFilter->set("toolsListChanged", true);
	Object::Ptr pListen = new Object;
	pListen->set("notifications", pFilter);
	Object::Ptr pCall = new Object;
	pCall->set("name", "work");
	Object::Ptr pGrow = new Object;
	pGrow->set("name", "grow");
	PausingBuf buf(line(request(Id(2), "subscriptions/listen", pListen)) + line(request(Id(1), "tools/call", pCall)),
		invalid + line(request(Id(3), "tools/call", pGrow)));

	Server server;
	bool isRead = false;
	bool isCancelled = false;
	Poco::AI::MCP::Tool work;
	work.name = "work";
	work.handler = [&buf, &isRead, &isCancelled](const Object::Ptr&, const Poco::AI::MCP::RequestContext& context)
	{
		buf.released.set();
		isRead = buf.read.tryWait(10000);
		isCancelled = context.isCancelled();
		return ToolResult();
	};
	server.registerTool(work);
	server.registerTool("grow", "Adds a tool.", nullptr, [&server](const Object::Ptr&)
	{
		buildServer(server);
		return ToolResult();
	});
	std::istream in(&buf);
	const std::vector<Object::Ptr> messages = serve(server, in);
	assertTrue(isRead);
	assertTrue(!isCancelled);

	// The acknowledgement of the subscription, the reply to the call, an error
	// for each message with a wrong version or an id, and what the subscription
	// still tells before the last reply.
	assertEqual(static_cast<std::size_t>(12), messages.size());
	assertEqual(1, messages[1]->getValue<int>("id"));
	assertTrue(messages[1]->isObject("result"));
	for (std::size_t i = 2; i < 10; ++i) assertTrue(errorCode(messages[i]) == code(i % 4 == 1 ? ErrorCode::METHOD_NOT_FOUND : ErrorCode::INVALID_REQUEST));
	assertEqual(std::string("notifications/tools/list_changed"), messages[10]->getValue<std::string>("method"));
	assertEqual(3, messages[11]->getValue<int>("id"));
}


void StreamIngressTest::testManyRequests()
{
	// More requests than wait at a time: each gets its reply, in order, also
	// those that still wait when the input ends.
	constexpr int COUNT = 200;
	Server server;
	buildServer(server);
	std::string input;
	for (int i = 1; i <= COUNT; ++i) input += line(request(Id(i), "tools/list"));
	const std::vector<Object::Ptr> replies = serve(server, input);
	assertEqual(static_cast<std::size_t>(COUNT), replies.size());
	for (int i = 1; i <= COUNT; ++i) assertEqual(i, replies[i - 1]->getValue<int>("id"));
}


void StreamIngressTest::testInputFailure()
{
	// What reading the input throws leaves serve(), after the replies to the
	// requests before it. The stream is tied as before.
	Server server;
	buildServer(server);
	BreakingBuf buf(line(request(Id(1), "tools/list")));
	std::istream in(&buf);
	in.exceptions(std::ios::badbit);
	std::ostringstream out;
	in.tie(&out);
	try
	{
		server.serve(in, out);
		fail("serve() must throw what its input throws");
	}
	catch (const Poco::ReadFileException&)
	{
	}
	assertTrue(out.str().find("\"id\":1") != std::string::npos);
	assertTrue(in.tie() == &out);
}


void StreamIngressTest::testOneStream()
{
	// The input and the output may be one stream, as that of a socket: its
	// input ends while requests wait, which still get their replies.
	Server server;
	server.registerTool("wait", "Waits a moment.", nullptr, [](const Object::Ptr&)
	{
		Poco::Thread::sleep(100);
		return ToolResult();
	});
	Object::Ptr pParams = new Object;
	pParams->set("name", "wait");
	DuplexBuf buf(line(request(Id(1), "tools/call", pParams)) + line(request(Id(2), "tools/list")));
	std::iostream stream(&buf);
	server.serve(stream, stream);
	assertTrue(stream.eof());
	std::istringstream lines(buf.output);
	std::string reply;
	for (int i = 1; i <= 2; ++i)
	{
		assertTrue(static_cast<bool>(std::getline(lines, reply)));
		assertEqual(i, Poco::JSON::Parser().parse(reply).extract<Object::Ptr>()->getValue<int>("id"));
	}
}


void StreamIngressTest::setUp()
{
}


void StreamIngressTest::tearDown()
{
}


CppUnit::Test* StreamIngressTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("StreamIngressTest");

	CppUnit_addTest(pSuite, StreamIngressTest, testFraming);
	CppUnit_addTest(pSuite, StreamIngressTest, testParseError);
	CppUnit_addTest(pSuite, StreamIngressTest, testBatchRejected);
	CppUnit_addTest(pSuite, StreamIngressTest, testOversizedLine);
	CppUnit_addTest(pSuite, StreamIngressTest, testTooManyValues);
	CppUnit_addTest(pSuite, StreamIngressTest, testOutputFailureStops);
	CppUnit_addTest(pSuite, StreamIngressTest, testLogFailure);
	CppUnit_addTest(pSuite, StreamIngressTest, testReplyWithoutJSONForm);
	CppUnit_addTest(pSuite, StreamIngressTest, testNotificationsBeforeReply);
	CppUnit_addTest(pSuite, StreamIngressTest, testCancelRequest);
	CppUnit_addTest(pSuite, StreamIngressTest, testInvalidCancel);
	CppUnit_addTest(pSuite, StreamIngressTest, testManyRequests);
	CppUnit_addTest(pSuite, StreamIngressTest, testInputFailure);
	CppUnit_addTest(pSuite, StreamIngressTest, testOneStream);

	return pSuite;
}
