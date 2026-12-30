//
// EnvelopeTest.cpp
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "EnvelopeTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/AI/MCP/Message.h"
#include "Poco/AI/MCP/MCPException.h"
#include "Poco/JSON/Parser.h"
#include "Poco/JSON/Object.h"
#include "Poco/JSON/Array.h"
#include "Poco/Exception.h"
#include "Poco/Timespan.h"
#include <limits>
#include <map>
#include <sstream>
#include <streambuf>


using Poco::AI::MCP::Request;
using Poco::AI::MCP::Response;
using Id = Poco::AI::MCP::Request::Id;
using ErrorCode = Poco::AI::MCP::Response::ErrorCode;
using Poco::AI::MCP::MCPException;
using Poco::AI::MCP::UnreadableMessageException;
using Poco::JSON::Object;


namespace
{
	[[nodiscard]] Object::Ptr roundTrip(const Object::Ptr& message)
	{
		Poco::JSON::Parser parser;
		return parser.parse(Poco::AI::MCP::serialize(message)).extract<Object::Ptr>();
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


	[[nodiscard]] int readError(std::istream& in, std::size_t maxSize)
		/// The code of the MCPException readMessage() throws, or 0.
	{
		try
		{
			static_cast<void>(Poco::AI::MCP::readMessage(in, maxSize));
		}
		catch (const MCPException& exc)
		{
			return exc.code();
		}
		return 0;
	}


	[[nodiscard]] int parseError(const std::string& text)
		/// The code of the MCPException parseMessage() throws, or 0.
	{
		try
		{
			static_cast<void>(Poco::AI::MCP::parseMessage(text));
		}
		catch (const MCPException& exc)
		{
			return exc.code();
		}
		return 0;
	}
}


EnvelopeTest::EnvelopeTest(const std::string& name):
	CppUnit::TestCase(name)
{
}


EnvelopeTest::~EnvelopeTest() = default;


void EnvelopeTest::testRequestBuild()
{
	Object::Ptr params = new Object;
	params->set("k", "v");
	Object::Ptr req = roundTrip(Request::make(Id(7), "tools/list", params));

	assertEqual(std::string("2.0"), req->getValue<std::string>("jsonrpc"));
	assertEqual(7, req->getValue<int>("id"));
	assertEqual(std::string("tools/list"), req->getValue<std::string>("method"));
	assertTrue(req->isObject("params"));
}


void EnvelopeTest::testNotificationBuild()
{
	Object::Ptr note = roundTrip(Request::makeNotification("notifications/cancelled", nullptr));

	assertEqual(std::string("2.0"), note->getValue<std::string>("jsonrpc"));
	assertTrue(!note->has("id"));
	assertEqual(std::string("notifications/cancelled"), note->getValue<std::string>("method"));
}


void EnvelopeTest::testResultRoundTrip()
{
	Object::Ptr result = new Object;
	result->set("ok", true);
	Object::Ptr resp = roundTrip(Response::result(Id(std::string("abc")), result));

	assertEqual(std::string("abc"), resp->getValue<std::string>("id"));
	assertTrue(resp->isObject("result"));
	assertTrue(!resp->has("error"));
	assertTrue(resp->getObject("result")->getValue<bool>("ok"));
}


void EnvelopeTest::testErrorRoundTrip()
{
	Object::Ptr resp = roundTrip(Response::error(Id(3), ErrorCode::METHOD_NOT_FOUND, "nope"));

	assertEqual(3, resp->getValue<int>("id"));
	assertTrue(resp->isObject("error"));
	assertTrue(!resp->has("result"));
	Object::Ptr error = resp->getObject("error");
	assertEqual(-32601, error->getValue<int>("code"));
	assertEqual(std::string("nope"), error->getValue<std::string>("message"));
}


void EnvelopeTest::testErrorWithoutTrace()
{
	const std::string trace("\nStack trace (most recent call first):\n#0 0x00000000004005a0 in handler() at /srv/build/Handler.cpp:42:7\n");
	const std::map<std::string, std::string> messages =
	{
		{"No such note", "No such note"},
		{"Two\nlines", "Two\nlines"},
		{"No such note" + trace, "No such note"},
		{"Parse error: line 1" + trace + trace, "Parse error: line 1"},
		{"Not found: " + trace, "Not found"},
		{trace, ""}
	};
	for (const auto& [message, expected]: messages)
	{
		const Object::Ptr pReply = Response::error(Id(1), ErrorCode::INTERNAL_ERROR, message);
		assertEqual(expected, pReply->getObject("error")->getValue<std::string>("message"));
	}

	const MCPException exc("No such note", static_cast<int>(ErrorCode::INVALID_PARAMS));
	const Object::Ptr pReply = Response::error(Id(1), ErrorCode::INVALID_PARAMS, exc.message());
	assertEqual(std::string("No such note"), pReply->getObject("error")->getValue<std::string>("message"));
}


void EnvelopeTest::testUnknownId()
{
	// An error before the id is known (a parse error) has no id: the MCP
	// schema leaves it out, where JSON-RPC 2.0 writes null.
	const std::string text = Poco::AI::MCP::serialize(Response::error(Id(), ErrorCode::PARSE_ERROR, "x"));
	assertTrue(text.find("\"id\"") == std::string::npos);

	Object::Ptr resp = roundTrip(Response::error(Id(), ErrorCode::PARSE_ERROR, "x"));
	assertTrue(!resp->has("id"));
	assertEqual(-32700, resp->getObject("error")->getValue<int>("code"));
}


void EnvelopeTest::testIdTypeFidelity()
{
	// Numeric ids stay numeric; string ids stay strings.
	Object::Ptr numeric = roundTrip(Response::result(Id(42), Object::Ptr(new Object)));
	assertEqual(42, numeric->getValue<int>("id"));

	Object::Ptr str = roundTrip(Response::result(Id(std::string("id-1")), Object::Ptr(new Object)));
	assertEqual(std::string("id-1"), str->getValue<std::string>("id"));
}


void EnvelopeTest::testSerializeIsSingleLine()
{
	Object::Ptr params = new Object;
	params->set("a", "b");
	params->set("text", "two\nlines");
	const std::string text = Poco::AI::MCP::serialize(Request::make(Id(1), "tools/list", params));
	assertTrue(text.find('\n') == std::string::npos);
}


void EnvelopeTest::testSerializeWellFormed()
{
	const std::string replacement("\xEF\xBF\xBD");
	const std::map<std::string, std::string> texts =
	{
		{"caf\xC3\xA9 \xE2\x82\xAC \xF0\x9F\x98\x80", "caf\xC3\xA9 \xE2\x82\xAC \xF0\x9F\x98\x80"},
		{"/tmp/caf\xE9", "/tmp/caf" + replacement},
		{"\xE9\" is quoted", replacement + "\" is quoted"},
		{"cut \xE2\x82", "cut " + replacement},
		{"\x82\xACuro", replacement + "uro"},
		{"overlong \xC0\xAF", "overlong " + replacement},
		{"surrogate \xED\xA0\x80", "surrogate " + replacement},
		{"too large \xF4\x90\x80\x80", "too large " + replacement},
		{"\xE9t\xE9 \xC3\xA9t\xC3\xA9", replacement + "t" + replacement + " \xC3\xA9t\xC3\xA9"}
	};
	for (const auto& [text, expected]: texts)
	{
		const Object::Ptr pMessage = roundTrip(Response::result(Id(1), text));
		assertEqual(expected, pMessage->getValue<std::string>("result"));
	}
}


void EnvelopeTest::testValidIds()
{
	using Poco::AI::MCP::isValidId;
	assertTrue(isValidId(Id(1)));
	assertTrue(isValidId(Id(static_cast<Poco::Int64>(-5))));
	assertTrue(isValidId(Id(std::string("a"))));
	assertTrue(isValidId(Id(std::string())));
	assertTrue(!isValidId(Id()));
	assertTrue(!isValidId(Id(true)));
	assertTrue(!isValidId(Id(1.5)));
	assertTrue(!isValidId(Id(Object::Ptr(new Object))));
	assertTrue(!isValidId(Id(Poco::JSON::Array::Ptr(new Poco::JSON::Array))));
}


void EnvelopeTest::testIsResponseTo()
{
	using Poco::AI::MCP::isResponseTo;
	const Object::Ptr pResult = roundTrip(Response::result(Id(7), Object::Ptr(new Object)));
	assertTrue(isResponseTo(pResult, Id(7)));
	assertTrue(isResponseTo(pResult, Id(static_cast<Poco::Int64>(7))));
	assertTrue(!isResponseTo(pResult, Id(8)));
	// A string id and a number id never match.
	assertTrue(!isResponseTo(pResult, Id(std::string("7"))));

	const Object::Ptr pError = roundTrip(Response::error(Id(std::string("x")), ErrorCode::INTERNAL_ERROR, "e"));
	assertTrue(isResponseTo(pError, Id(std::string("x"))));
	assertTrue(!isResponseTo(pError, Id(std::string("y"))));

	// A request or a notification is not a response.
	assertTrue(!isResponseTo(roundTrip(Request::make(Id(7), "tools/list")), Id(7)));
	assertTrue(!isResponseTo(Object::Ptr(), Id(7)));
}


void EnvelopeTest::testReadMessage()
{
	std::istringstream in("\n  \r\n{\"a\":1}\r\n{\"b\":2}");
	Object::Ptr pFirst = Poco::AI::MCP::readMessage(in);
	assertTrue(pFirst != nullptr);
	assertEqual(1, pFirst->getValue<int>("a"));
	// The last line needs no newline.
	Object::Ptr pSecond = Poco::AI::MCP::readMessage(in);
	assertTrue(pSecond != nullptr);
	assertEqual(2, pSecond->getValue<int>("b"));
	assertTrue(Poco::AI::MCP::readMessage(in) == nullptr);
	assertTrue(Poco::AI::MCP::readMessage(in) == nullptr);
}


void EnvelopeTest::testReadMessageLimit()
{
	// A line longer than the limit is refused and skipped; the next line is read.
	std::istringstream in(std::string("{\"long\":\"") + std::string(100, 'x') + "\"}\n{\"short\":1}\n");
	assertEqual(static_cast<int>(ErrorCode::INVALID_REQUEST), readError(in, 64));
	Object::Ptr pNext = Poco::AI::MCP::readMessage(in, 64);
	assertTrue(pNext != nullptr);
	assertEqual(1, pNext->getValue<int>("short"));

	// A line of exactly the limit is read, one byte more is refused: the
	// limit counts the line without its newline.
	const std::string atLimit = std::string("{\"k\":\"") + std::string(56, 'x') + "\"}";
	assertEqual(64u, static_cast<unsigned>(atLimit.size()));
	std::istringstream exact(atLimit + "\n");
	assertTrue(Poco::AI::MCP::readMessage(exact, 64) != nullptr);
	std::istringstream over(std::string("{\"k\":\"") + std::string(57, 'x') + "\"}\n{\"after\":1}\n");
	try
	{
		static_cast<void>(Poco::AI::MCP::readMessage(over, 64));
		fail("a line one byte over the limit must be refused");
	}
	catch (const Poco::AI::MCP::MessageTooLargeException& exc)
	{
		assertEqual(static_cast<int>(ErrorCode::INVALID_REQUEST), exc.code());
	}
	assertEqual(1, Poco::AI::MCP::readMessage(over, 64)->getValue<int>("after"));
}


void EnvelopeTest::testReadMessageNotAnObject()
{
	// JSON that is not an object is not a valid request (-32600); what is
	// not JSON at all cannot be parsed (-32700).
	std::istringstream in("not json\n[1,2]\n\"text\"\n42\ntrue\nnull\n1,2\n{\"ok\":true}\n");
	assertEqual(static_cast<int>(ErrorCode::PARSE_ERROR), readError(in, 1024));
	assertEqual(static_cast<int>(ErrorCode::INVALID_REQUEST), readError(in, 1024));
	assertEqual(static_cast<int>(ErrorCode::INVALID_REQUEST), readError(in, 1024));
	assertEqual(static_cast<int>(ErrorCode::INVALID_REQUEST), readError(in, 1024));
	assertEqual(static_cast<int>(ErrorCode::INVALID_REQUEST), readError(in, 1024));
	assertEqual(static_cast<int>(ErrorCode::INVALID_REQUEST), readError(in, 1024));
	assertEqual(static_cast<int>(ErrorCode::PARSE_ERROR), readError(in, 1024));
	assertTrue(Poco::AI::MCP::readMessage(in)->getValue<bool>("ok"));
}


void EnvelopeTest::testUnreadableMessage()
{
	// A message that cannot be parsed is told from a line that is none, such
	// as an object in another notation in the log of a server.
	const std::string broken[] = {
		"{\"jsonrpc\":",
		" \t{\"jsonrpc\":\"2.0\"} x",
		"{\"id\":1,\"result\":25000000000000000000,\"jsonrpc\":\"2.0\"}",
		"{\"id\":1,\"result\":18446744073709551616,\"jsonrpc\":\"2.0\"}",
		"{\"id\":1,\"result\":-9223372036854775809,\"jsonrpc\":\"2.0\"}",
		"{\"id\":1,\"result\":1e309,\"jsonrpc\":\"2.0\"}"
	};
	for (const std::string& line: broken)
	{
		std::istringstream in(line + "\n{\"ok\":true}\n");
		try
		{
			static_cast<void>(Poco::AI::MCP::readMessage(in));
			fail("a broken message must throw: " + line);
		}
		catch (const UnreadableMessageException& exc)
		{
			assertEqual(static_cast<int>(ErrorCode::PARSE_ERROR), exc.code());
		}
		assertTrue(Poco::AI::MCP::readMessage(in)->getValue<bool>("ok"));
	}
	// The largest and the smallest numbers are read.
	const Object::Ptr pLimits = Poco::AI::MCP::parseMessage("{\"most\":18446744073709551615,\"least\":-9223372036854775808,\"real\":1e308}");
	assertTrue(std::numeric_limits<Poco::UInt64>::max() == pLimits->getValue<Poco::UInt64>("most"));
	assertTrue(std::numeric_limits<Poco::Int64>::min() == pLimits->getValue<Poco::Int64>("least"));
	assertTrue(1e308 == pLimits->getValue<double>("real"));

	const std::string noMessage[] = {"not json", "[INFO] {\"jsonrpc\":", "\"text", "}", "{", "{ jsonrpc: '2.0', id: 1 }", "{\"a\":25000000000000000000}"};
	for (const std::string& line: noMessage)
	{
		std::istringstream in(line + "\n");
		try
		{
			static_cast<void>(Poco::AI::MCP::readMessage(in));
			fail("a line that is not JSON must throw: " + line);
		}
		catch (const UnreadableMessageException&)
		{
			fail("a line that is no message must not count as a broken one: " + line);
		}
		catch (const MCPException& exc)
		{
			assertEqual(static_cast<int>(ErrorCode::PARSE_ERROR), exc.code());
		}
	}
}


void EnvelopeTest::testValueLimit()
{
	// Three objects or arrays, the version, the id and three numbers.
	const std::string message("{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{\"list\":[1,2,3]}}");
	assertEqual(static_cast<std::size_t>(3),
		Poco::AI::MCP::parseMessage(message, 8)->getObject("result")->getArray("list")->size());
	try
	{
		static_cast<void>(Poco::AI::MCP::parseMessage(message, 7));
		fail("a message with more values than the limit must throw");
	}
	catch (const UnreadableMessageException& exc)
	{
		assertEqual(static_cast<int>(ErrorCode::PARSE_ERROR), exc.code());
		assertTrue(exc.message().find("Maximum number of values exceeded") != std::string::npos);
	}

	// The stream stays usable.
	std::istringstream in(message + "\n[1,2,3,4,5,6,7]\n42\n{\"ok\":true}\n");
	for (const ErrorCode code: {ErrorCode::PARSE_ERROR, ErrorCode::PARSE_ERROR, ErrorCode::INVALID_REQUEST})
	{
		try
		{
			static_cast<void>(Poco::AI::MCP::readMessage(in, 1024, 7));
			fail("what is no message within the limits must throw");
		}
		catch (const MCPException& exc)
		{
			assertEqual(static_cast<int>(code), exc.code());
		}
	}
	assertTrue(Poco::AI::MCP::readMessage(in, 1024, 7)->getValue<bool>("ok"));

	// There is a limit by default, and none with zero.
	std::string many("{\"list\":[0");
	for (std::size_t i = 1; i < Poco::AI::MCP::DEFAULT_MAX_MESSAGE_VALUES; ++i) many += ",0";
	many += "]}";
	assertEqual(Poco::AI::MCP::DEFAULT_MAX_MESSAGE_VALUES, Poco::AI::MCP::parseMessage(many, 0)->getArray("list")->size());
	std::istringstream manyIn(many + "\n");
	assertEqual(static_cast<int>(ErrorCode::PARSE_ERROR), readError(manyIn, Poco::AI::MCP::DEFAULT_MAX_MESSAGE_SIZE));
}


void EnvelopeTest::testParseMessage()
{
	// The rules of readMessage() for a message that comes whole, as the
	// body of an HTTP request.
	assertTrue(Poco::AI::MCP::parseMessage(" {\"ok\":true} ")->getValue<bool>("ok"));
	const std::string notJSON[] = {"", " ", "not json", "{\"a\":", "{\"a\":1} x", "{\"a\":1}{\"b\":2}"};
	for (const std::string& text: notJSON)
	{
		assertEqual(static_cast<int>(ErrorCode::PARSE_ERROR), parseError(text));
	}
	const std::string notObject[] = {"[{\"a\":1}]", "[]", "\"text\"", "42", "true", "null"};
	for (const std::string& text: notObject)
	{
		assertEqual(static_cast<int>(ErrorCode::INVALID_REQUEST), parseError(text));
	}
}


void EnvelopeTest::testWriteMessageFailure()
{
	// A stream keeps a failure in its state, or throws by itself.
	constexpr std::ios::iostate MASKS[] = {std::ios::goodbit, std::ios::badbit | std::ios::failbit};
	for (const std::ios::iostate mask: MASKS)
	{
		FailingBuf buf;
		std::ostream out(&buf);
		out.exceptions(mask);
		try
		{
			Poco::AI::MCP::writeMessage(out, Request::make(Id(1), "tools/list"));
			fail("a failed stream must throw");
		}
		catch (const Poco::WriteFileException&)
		{
		}
	}

	// Of a message without a JSON form, here one with a value of a type that is
	// no JSON value, nothing is written.
	Object::Ptr pMessage = Request::make(Id(1), "tools/list");
	pMessage->set("params", Poco::Timespan(1, 0));
	std::ostringstream out;
	try
	{
		Poco::AI::MCP::writeMessage(out, pMessage);
		fail("a message without a JSON form must throw");
	}
	catch (const Poco::WriteFileException&)
	{
		fail("the stream did not fail");
	}
	catch (const Poco::Exception&)
	{
	}
	assertTrue(out.str().empty());
}


void EnvelopeTest::setUp()
{
}


void EnvelopeTest::tearDown()
{
}


CppUnit::Test* EnvelopeTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("EnvelopeTest");

	CppUnit_addTest(pSuite, EnvelopeTest, testRequestBuild);
	CppUnit_addTest(pSuite, EnvelopeTest, testNotificationBuild);
	CppUnit_addTest(pSuite, EnvelopeTest, testResultRoundTrip);
	CppUnit_addTest(pSuite, EnvelopeTest, testErrorRoundTrip);
	CppUnit_addTest(pSuite, EnvelopeTest, testErrorWithoutTrace);
	CppUnit_addTest(pSuite, EnvelopeTest, testUnknownId);
	CppUnit_addTest(pSuite, EnvelopeTest, testIdTypeFidelity);
	CppUnit_addTest(pSuite, EnvelopeTest, testSerializeIsSingleLine);
	CppUnit_addTest(pSuite, EnvelopeTest, testSerializeWellFormed);
	CppUnit_addTest(pSuite, EnvelopeTest, testValidIds);
	CppUnit_addTest(pSuite, EnvelopeTest, testIsResponseTo);
	CppUnit_addTest(pSuite, EnvelopeTest, testReadMessage);
	CppUnit_addTest(pSuite, EnvelopeTest, testReadMessageLimit);
	CppUnit_addTest(pSuite, EnvelopeTest, testReadMessageNotAnObject);
	CppUnit_addTest(pSuite, EnvelopeTest, testUnreadableMessage);
	CppUnit_addTest(pSuite, EnvelopeTest, testValueLimit);
	CppUnit_addTest(pSuite, EnvelopeTest, testParseMessage);
	CppUnit_addTest(pSuite, EnvelopeTest, testWriteMessageFailure);

	return pSuite;
}
