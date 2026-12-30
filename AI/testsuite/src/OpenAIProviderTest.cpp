//
// OpenAIProviderTest.cpp
//
// Copyright (c) 2025-2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "OpenAIProviderTest.h"
#include "CannedServer.h"
#include "WaitingSession.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/AI/OpenAIProvider.h"
#include "Poco/AI/AgentLoop.h"
#include "Poco/AI/Cancellation.h"
#include "Poco/AI/LLMProvider.h"
#include "Poco/AI/ToolRegistry.h"
#include "Poco/AI/MCP/MCP.h"
#include "Poco/AI/MCP/Tool.h"
#include "Poco/AI/MCP/ToolResult.h"
#include "Poco/Net/HTTPClientSession.h"
#include "Poco/Net/NetException.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/Socket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/JSON/Object.h"
#include "Poco/JSON/Array.h"
#include "Poco/JSON/Parser.h"
#include "Poco/Bugcheck.h"
#include "Poco/String.h"
#include "Poco/Event.h"
#include "Poco/Thread.h"
#include "Poco/Timespan.h"
#include "Poco/Timestamp.h"
#include "Poco/Exception.h"
#include <chrono>
#include <cstddef>
#include <functional>
#include <future>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>


using namespace Poco::AI;
using Poco::JSON::Object;
using Poco::JSON::Array;
using namespace std::chrono_literals;
using StopReason = ChatResult::StopReason;
using FailureCode = ContentEvent::FailureCode;
using ContentEventCallback = LLMProvider::ContentEventCallback;


namespace
{
	const std::string SSE("text/event-stream");

	constexpr long MAX_WAIT_MILLISECONDS = 10000;
		/// The most a test waits for what comes soon if all is well.
	constexpr Poco::Timestamp::TimeDiff MAX_END_TIME = 5 * Poco::Timestamp::resolution();
		/// The most that a call goes on after its cancel, in microseconds.


	[[nodiscard]] std::string data(const std::string& json)
	{
		return "data: " + json + "\n\n";
	}


	[[nodiscard]] Object::Ptr parse(const std::string& json)
	{
		Poco::JSON::Parser parser;
		return parser.parse(json).extract<Object::Ptr>();
	}


	[[nodiscard]] OpenAIProvider::Params params(const std::string& baseUrl)
	{
		OpenAIProvider::Params params;
		params.baseURI = Poco::URI(baseUrl);
		params.apiKey = "sk-test";
		params.model = "test-model";
		params.maxTokens = 50;
		params.timeout = 30s;
		return params;
	}


	[[nodiscard]] ChatRequest userRequest(const std::string& text, const std::string& systemPrompt = std::string())
	{
		ChatRequest request;
		request.systemPrompt = systemPrompt;
		Object::Ptr pMessage = new Object;
		pMessage->set("role", "user");
		pMessage->set("content", text);
		request.messages.add(pMessage);
		return request;
	}


	[[nodiscard]] Poco::AI::MCP::Tool weatherTool()
	{
		Poco::AI::MCP::Tool tool;
		tool.name = "weather";
		tool.description = "The weather of a city.";
		tool.inputSchema = parse("{\"type\":\"object\",\"properties\":{\"city\":{\"type\":\"string\"}}}");
		return tool;
	}


	struct Events
	{
		std::vector<ContentEvent> events;
		Poco::Event textArrived;
			/// Set once a piece of text has arrived.

		[[nodiscard]] ContentEventCallback callback();
		[[nodiscard]] const ContentEvent* firstError() const;
		[[nodiscard]] const ContentEvent& error() const;
			/// The first error. Throws if there is none, which fails the test.
		[[nodiscard]] std::string text() const;
	};


	ContentEventCallback Events::callback()
	{
		return [this](const ContentEvent& event)
		{
			events.push_back(event);
			if (event.type == ContentEvent::Type::TEXT) textArrived.set();
		};
	}


	const ContentEvent* Events::firstError() const
	{
		for (const ContentEvent& event: events) if (event.type == ContentEvent::Type::FAILURE) return &event;
		return nullptr;
	}


	const ContentEvent& Events::error() const
	{
		const ContentEvent* pError = firstError();
		poco_check_ptr(pError);
		return *pError;
	}


	std::string Events::text() const
	{
		std::string all;
		for (const ContentEvent& event: events) if (event.type == ContentEvent::Type::TEXT) all += event.text;
		return all;
	}


	class LastByteSession: public Poco::Net::HTTPClientSession
		/// A session that cancels a call when the last byte of the response has
		/// arrived, a tab.
	{
	public:
		static constexpr char LAST_BYTE = '\t';

		LastByteSession() = delete;
		LastByteSession(const Poco::URI& uri, Cancellation& cancellation);

	protected:
		[[nodiscard]] int read(char* buffer, std::streamsize length) override;

	private:
		Cancellation& _cancellation;
	};


	LastByteSession::LastByteSession(const Poco::URI& uri, Cancellation& cancellation):
		Poco::Net::HTTPClientSession(uri.getHost(), uri.getPort()),
		_cancellation(cancellation)
	{
	}


	int LastByteSession::read(char* buffer, std::streamsize length)
	{
		const int n = Poco::Net::HTTPClientSession::read(buffer, length);
		if (n > 0 && buffer[n - 1] == LAST_BYTE) _cancellation.cancel();
		return n;
	}


	[[nodiscard]] std::string textStream(bool done = true, bool finish = true)
	{
		// OpenAI sends a null refusal with the first piece of an answer.
		std::string stream = data("{\"choices\":[{\"index\":0,\"delta\":{\"role\":\"assistant\",\"content\":\"Hel\",\"refusal\":null},\"finish_reason\":null}]}")
			+ data("{\"choices\":[{\"index\":0,\"delta\":{\"content\":\"lo\"},\"finish_reason\":null}]}");
		if (finish)
		{
			// With include_usage, the usage comes in a chunk of its own, with
			// no choices, after the one with the finish reason.
			stream += data("{\"choices\":[{\"index\":0,\"delta\":{},\"finish_reason\":\"stop\"}],\"usage\":null}");
			stream += data("{\"choices\":[],\"usage\":{\"prompt_tokens\":11,\"completion_tokens\":2,\"prompt_tokens_details\":{\"cached_tokens\":3}}}");
		}
		if (done) stream += "data: [DONE]\n\n";
		return stream;
	}


	[[nodiscard]] std::string toolStream(const std::string& arguments = "\\\"Paris\\\"}")
	{
		return data("{\"choices\":[{\"index\":0,\"delta\":{\"role\":\"assistant\",\"content\":null,\"tool_calls\":[{\"index\":0,\"id\":\"call_1\",\"type\":\"function\",\"function\":{\"name\":\"weather\",\"arguments\":\"\"}}]},\"finish_reason\":null}]}")
			+ data("{\"choices\":[{\"index\":0,\"delta\":{\"tool_calls\":[{\"index\":0,\"id\":null,\"function\":{\"name\":null,\"arguments\":\"{\\\"city\\\":\"}}]},\"finish_reason\":null}]}")
			+ data("{\"choices\":[{\"index\":0,\"delta\":{\"tool_calls\":[{\"index\":0,\"id\":\"\",\"function\":{\"arguments\":\"" + arguments + "\"}}]},\"finish_reason\":null}]}")
			+ data("{\"choices\":[{\"index\":0,\"delta\":{},\"finish_reason\":\"tool_calls\"}]}")
			+ "data: [DONE]\n\n";
	}


	constexpr int NO_INDEX = -1;


	struct Piece
		/// A piece of a tool call in a stream. It has no index member for
		/// NO_INDEX, and no name member for an empty name.
	{
		int index;
		std::string id;
		std::string name;
		std::string arguments;
	};


	[[nodiscard]] std::string toolCallsChunk(const std::string& toolCalls)
		/// A chunk with a JSON array of pieces of tool calls.
	{
		return data("{\"choices\":[{\"index\":0,\"delta\":{\"tool_calls\":" + toolCalls + "},\"finish_reason\":null}]}");
	}


	[[nodiscard]] std::string toolCallsEnd()
	{
		return data("{\"choices\":[{\"index\":0,\"delta\":{},\"finish_reason\":\"tool_calls\"}]}") + data("[DONE]");
	}


	[[nodiscard]] std::string toolCallsChunk(const std::vector<Piece>& pieces)
	{
		Array toolCalls;
		for (const Piece& piece: pieces)
		{
			Object::Ptr pFunction = new Object;
			if (!piece.name.empty()) pFunction->set("name", piece.name);
			pFunction->set("arguments", piece.arguments);
			Object::Ptr pToolCall = new Object;
			if (piece.index != NO_INDEX) pToolCall->set("index", piece.index);
			pToolCall->set("id", piece.id);
			pToolCall->set("type", "function");
			pToolCall->set("function", pFunction);
			toolCalls.add(pToolCall);
		}
		std::ostringstream json;
		toolCalls.stringify(json);
		return toolCallsChunk(json.str());
	}


	[[nodiscard]] std::string callsOf(const ChatResult& result)
		/// The tool calls of a result as text, each its name and its input.
	{
		std::ostringstream calls;
		for (const ToolCall& call: result.toolCalls)
		{
			if (&call != &result.toolCalls.front()) calls << ' ';
			calls << call.name;
			call.input->stringify(calls);
		}
		return calls.str();
	}


	[[nodiscard]] CannedServer::Response refused(const std::string& message)
	{
		return CannedServer::makeResponse(400, "application/json", "{\"error\":{\"message\":\"" + message + "\",\"type\":\"invalid_request_error\"}}");
	}


	[[nodiscard]] CannedServer::Response answerToValidTools(const std::string& requestBody)
		/// Refuses a tool with a schema whose root OpenAI or a compatible
		/// server does not take.
	{
		const Array::Ptr pTools = parse(requestBody)->getArray("tools");
		for (unsigned i = 0; i < pTools->size(); ++i)
		{
			const Object::Ptr pSchema = pTools->getObject(i)->getObject("function")->getObject("parameters");
			if (pSchema->optValue<std::string>("type", "") != "object") return refused("schema must have type 'object'");
			if (!pSchema->isObject("properties")) return refused("properties: Required");
			for (const char* keyword: {"oneOf", "anyOf", "allOf", "enum", "const", "not"})
			{
				if (pSchema->has(keyword)) return refused(std::string("schema must not have '") + keyword + "' at the top level");
			}
		}
		return CannedServer::makeResponse(200, SSE, textStream());
	}


	[[nodiscard]] CannedServer::Response answerOfReasoningModel(const std::string& requestBody, const std::string& reasoningName)
		/// A model that calls a tool and then answers, and streams its
		/// reasoning under the given name. It refuses a conversation in which
		/// a turn of the model comes without its reasoning.
	{
		const Array::Ptr pMessages = parse(requestBody)->getArray("messages");
		for (unsigned i = 0; i < pMessages->size(); ++i)
		{
			const Object::Ptr pMessage = pMessages->getObject(i);
			const bool isTurn = pMessage->getValue<std::string>("role") == "assistant";
			if (isTurn && pMessage->optValue<std::string>(reasoningName, "") != "Let me see.") return refused("The " + reasoningName + " must be passed back");
		}
		const bool hasResult = pMessages->getObject(static_cast<unsigned>(pMessages->size() - 1))->getValue<std::string>("role") == "tool";
		const std::string reasoning = data(R"({"choices":[{"index":0,"delta":{"role":"assistant","content":null,")" + reasoningName + R"(":""},"finish_reason":null}]})")
			+ data(R"({"choices":[{"index":0,"delta":{"content":null,")" + reasoningName + R"(":"Let me "},"finish_reason":null}]})")
			+ data(R"({"choices":[{"index":0,"delta":{"content":null,")" + reasoningName + R"(":"see."},"finish_reason":null}]})");
		if (!hasResult) return CannedServer::makeResponse(200, SSE, reasoning + toolCallsChunk({{0, "call_1", "weather", R"({"city":"Paris"})"}}) + toolCallsEnd());
		return CannedServer::makeResponse(200, SSE, reasoning + data(R"({"choices":[{"index":0,"delta":{"content":"Sunny.",")" + reasoningName + R"(":null},"finish_reason":"stop"}]})") + data("[DONE]"));
	}


	struct ChatThread
		/// Runs one chat call on a thread of its own.
	{
		ChatThread() = delete;
		ChatThread(OpenAIProvider& provider, ChatRequest request);
		~ChatThread();

		ChatThread(const ChatThread&) = delete;
		ChatThread(ChatThread&&) = delete;
		ChatThread& operator = (const ChatThread&) = delete;
		ChatThread& operator = (ChatThread&&) = delete;

		void join();

		Cancellation cancellation;
		Events events;
		ChatResult result;
		std::string error;

	private:
		OpenAIProvider& _provider;
		ChatRequest _request;
		Poco::Thread _thread;
	};


	ChatThread::ChatThread(OpenAIProvider& provider, ChatRequest request):
		_provider(provider),
		_request(std::move(request))
	{
		_thread.startFunc([this]()
		{
			try
			{
				result = _provider.chat(_request, events.callback(), cancellation);
			}
			catch (const Poco::Exception& exc)
			{
				error = exc.displayText();
			}
		});
	}


	ChatThread::~ChatThread()
	{
		cancellation.cancel();
		_thread.join();
	}


	void ChatThread::join()
	{
		_thread.join();
	}
}


OpenAIProviderTest::OpenAIProviderTest(const std::string& name):
	CppUnit::TestCase(name)
{
}


OpenAIProviderTest::~OpenAIProviderTest() = default;


void OpenAIProviderTest::testRequestBody()
{
	CannedServer server(SSE, textStream());
	OpenAIProvider::Params settings = params(server.baseUrl());
	OpenAIProvider provider(settings);
	ChatRequest request = userRequest("Hi", "Be brief.");
	request.tools.push_back(weatherTool());
	request.toolChoice = ChatRequest::ToolChoice::NONE;
	Cancellation cancellation;
	static_cast<void>(provider.chat(request, ContentEventCallback(), cancellation));

	assertEqual(std::string("/v1/chat/completions"), server.path());
	assertEqual(std::string("Bearer sk-test"), server.header("Authorization"));
	Object::Ptr pBody = parse(server.request());
	assertEqual(50, pBody->getValue<int>("max_completion_tokens"));
	assertTrue(!pBody->has("max_tokens"));
	assertTrue(pBody->getObject("stream_options")->getValue<bool>("include_usage"));
	Array::Ptr pMessages = pBody->getArray("messages");
	assertEqual(std::string("system"), pMessages->getObject(0)->getValue<std::string>("role"));
	assertEqual(std::string("Be brief."), pMessages->getObject(0)->getValue<std::string>("content"));
	assertEqual(std::string("user"), pMessages->getObject(1)->getValue<std::string>("role"));
	Object::Ptr pTool = pBody->getArray("tools")->getObject(0);
	assertEqual(std::string("function"), pTool->getValue<std::string>("type"));
	assertEqual(std::string("weather"), pTool->getObject("function")->getValue<std::string>("name"));
	assertTrue(pTool->getObject("function")->getObject("parameters")->isObject("properties"));
	assertEqual(std::string("none"), pBody->getValue<std::string>("tool_choice"));

	// The deprecated field for a server that knows only it, and no usage
	// option for one that refuses it.
	settings.maxTokensField = "max_tokens";
	settings.streamUsage = false;
	OpenAIProvider older(settings);
	static_cast<void>(older.chat(userRequest("Hi"), ContentEventCallback(), cancellation));
	Object::Ptr pOlder = parse(server.request());
	assertEqual(50, pOlder->getValue<int>("max_tokens"));
	assertTrue(!pOlder->has("max_completion_tokens"));
	assertTrue(!pOlder->has("stream_options"));
}


void OpenAIProviderTest::testRequestMembersAndHeaders()
{
	CannedServer server(SSE, textStream());
	OpenAIProvider::Params settings = params(server.baseUrl());
	settings.requestMembers = parse("{\"reasoning_effort\":\"low\",\"parallel_tool_calls\":false}");
	settings.headers.set("OpenAI-Organization", "org-test");
	OpenAIProvider provider(settings);
	Cancellation cancellation;
	static_cast<void>(provider.chat(userRequest("Hi"), ContentEventCallback(), cancellation));
	Object::Ptr pBody = parse(server.request());
	assertEqual(std::string("low"), pBody->getValue<std::string>("reasoning_effort"));
	assertTrue(!pBody->getValue<bool>("parallel_tool_calls"));
	assertTrue(pBody->getValue<bool>("stream"));
	assertEqual(std::string("org-test"), server.header("OpenAI-Organization"));
	assertTrue(!settings.requestMembers->has("model"));

	// The members the provider builds itself are refused.
	const std::vector<std::string> built = {"model", "messages", "max_tokens", "max_completion_tokens", "stream", "stream_options", "tools", "tool_choice"};
	for (const std::string& name: built)
	{
		OpenAIProvider::Params reserved = params(server.baseUrl());
		reserved.requestMembers = new Object;
		reserved.requestMembers->set(name, 1);
		try
		{
			OpenAIProvider refused(reserved);
			fail("a member the provider builds must be refused: " + name);
		}
		catch (const Poco::InvalidArgumentException& exc)
		{
			assertMessageEqual("The provider builds this request member itself, or cannot work with it: " + name, exc.message());
		}
	}
}


void OpenAIProviderTest::testRequestIsWellFormed()
{
	CannedServer server(SSE, textStream());
	OpenAIProvider provider(params(server.baseUrl()));
	Events events;
	Cancellation cancellation;
	static_cast<void>(provider.chat(userRequest("cannot open /tmp/caf\xE9"), events.callback(), cancellation));
	const Object::Ptr pMessage = parse(server.request())->getArray("messages")->getObject(0);
	assertEqual(std::string("cannot open /tmp/caf\xEF\xBF\xBD"), pMessage->getValue<std::string>("content"));
}


void OpenAIProviderTest::testNoTools()
{
	CannedServer server(SSE, textStream());
	OpenAIProvider::Params settings = params(server.baseUrl());
	settings.supportsTools = false;
	settings.apiKey.clear();
	settings.maxTokens = 0;
	OpenAIProvider provider(settings);
	ChatRequest request = userRequest("Hi");
	request.tools.push_back(weatherTool());
	Cancellation cancellation;
	static_cast<void>(provider.chat(request, ContentEventCallback(), cancellation));
	Object::Ptr pBody = parse(server.request());
	assertTrue(!pBody->has("tools"));
	assertTrue(!pBody->has("tool_choice"));
	assertTrue(!pBody->has("max_tokens"));
	assertEqual(1u, static_cast<unsigned>(pBody->getArray("messages")->size()));
	assertTrue(server.header("Authorization").empty());
}


void OpenAIProviderTest::testToolSchemaRoot()
{
	// What OpenAI refuses at the root of a schema goes into the description.
	// A schema that names no properties goes on allowing any.
	struct Case
	{
		std::string schema;
		std::string description;
		std::string parameters;
	};
	const std::string title = "The weather of a city.";
	const std::string rule = title + "\nThe input must also match this JSON Schema: ";
	const std::string any = R"({"additionalProperties":true,"properties":{},"type":"object"})";
	const Case cases[] = {
		{R"({"oneOf":[{"required":["city"]},{"required":["zip"]}]})", rule + R"({"oneOf":[{"required":["city"]},{"required":["zip"]}]})", any},
		{R"({"anyOf":[{"required":["city"]},{"required":["zip"]}]})", rule + R"({"anyOf":[{"required":["city"]},{"required":["zip"]}]})", any},
		{R"({"allOf":[{"required":["city"]}]})", rule + R"({"allOf":[{"required":["city"]}]})", any},
		{R"({"enum":[{"city":"Paris"},{"city":"Rome"}]})", rule + R"({"enum":[{"city":"Paris"},{"city":"Rome"}]})", any},
		{R"({"const":{"city":"Paris"},"not":{"required":["zip"]}})", rule + R"({"const":{"city":"Paris"},"not":{"required":["zip"]}})", any},
		{R"({"oneOf":[{"properties":{"city":{}}}],"unevaluatedProperties":false})", rule + R"({"oneOf":[{"properties":{"city":{}}}],"unevaluatedProperties":false})", any},
		{R"({"type":["object","null"]})", title, any},
		{R"({"type":"object"})", title, any},
		{R"({"additionalProperties":false,"type":"object"})", title, R"({"additionalProperties":false,"properties":{},"type":"object"})"},
		{R"({"type":"object","unevaluatedProperties":false})", title, R"({"properties":{},"type":"object","unevaluatedProperties":false})"}
	};
	CannedServer server(answerToValidTools);
	OpenAIProvider provider(params(server.baseUrl()));
	ChatRequest request = userRequest("Weather?");
	for (const Case& c: cases)
	{
		request.tools.push_back(weatherTool());
		request.tools.back().inputSchema = parse(c.schema);
	}
	Events events;
	Cancellation cancellation;
	assertEqual(std::string("Hello"), provider.chat(request, events.callback(), cancellation).text);
	const Array::Ptr pTools = parse(server.request())->getArray("tools");
	for (unsigned i = 0; i < pTools->size(); ++i)
	{
		const Object::Ptr pFunction = pTools->getObject(i)->getObject("function");
		assertEqual(cases[i].description, pFunction->getValue<std::string>("description"));
		std::ostringstream parameters;
		pFunction->getObject("parameters")->stringify(parameters);
		assertEqual(cases[i].parameters, parameters.str());
		// The tool itself stays as it is.
		std::ostringstream schema;
		request.tools[i].inputSchema->stringify(schema);
		assertEqual(cases[i].schema, schema.str());
	}

	// Below the root all keywords stay. A tool may have no description and no
	// schema.
	Poco::AI::MCP::Tool nested = weatherTool();
	nested.description.clear();
	nested.inputSchema = parse(R"({"anyOf":[{"required":["city"]}],"properties":{"city":{"oneOf":[{"type":"string"},{"type":"null"}]}}})");
	Poco::AI::MCP::Tool plain;
	plain.name = "now";
	std::ostringstream tools;
	OpenAIProvider::toOpenAITools({nested, plain})->stringify(tools);
	assertEqual(std::string(R"([{"type":"function","function":{"name":"weather","description":"The input must also match this JSON Schema: {\"anyOf\":[{\"required\":[\"city\"]}]}",)")
		+ R"("parameters":{"properties":{"city":{"oneOf":[{"type":"string"},{"type":"null"}]}},"type":"object"}}},)"
		+ R"({"type":"function","function":{"name":"now","parameters":{"properties":{},"type":"object"}}}])", tools.str());
}


void OpenAIProviderTest::testStreamedText()
{
	CannedServer::Response response = CannedServer::makeResponse(200, SSE, textStream());
	response.chunked = true;
	CannedServer server(response);
	OpenAIProvider provider(params(server.baseUrl()));
	Events events;
	Cancellation cancellation;
	ChatResult result = provider.chat(userRequest("Hi"), events.callback(), cancellation);
	assertEqual(std::string("Hello"), events.text());
	assertTrue(events.firstError() == nullptr);
	assertTrue(result.stopReason == StopReason::END_TURN);
	assertEqual(std::string("stop"), result.stopDetail);
	assertEqual(static_cast<Poco::UInt64>(11), result.usage.inputTokens);
	assertEqual(static_cast<Poco::UInt64>(2), result.usage.outputTokens);
	assertEqual(static_cast<Poco::UInt64>(3), result.usage.cachedInputTokens);
	assertEqual(std::string("Hello"), result.assistantMessage->getValue<std::string>("content"));
	assertTrue(!result.assistantMessage->has("tool_calls"));
}


void OpenAIProviderTest::testStreamedToolCalls()
{
	CannedServer server(SSE, toolStream());
	OpenAIProvider provider(params(server.baseUrl()));
	Events events;
	Cancellation cancellation;
	ChatResult result = provider.chat(userRequest("Weather?"), events.callback(), cancellation);
	// Null and empty ids and names of later chunks keep those of the first.
	assertEqual(1u, static_cast<unsigned>(result.toolCalls.size()));
	assertEqual(std::string("call_1"), result.toolCalls[0].id);
	assertEqual(std::string("weather"), result.toolCalls[0].name);
	assertEqual(std::string("Paris"), result.toolCalls[0].input->getValue<std::string>("city"));
	assertTrue(result.stopReason == StopReason::TOOL_USE);
	assertTrue(events.firstError() == nullptr);
	assertTrue(result.assistantMessage->isNull("content"));
	Object::Ptr pCall = result.assistantMessage->getArray("tool_calls")->getObject(0);
	assertEqual(std::string("call_1"), pCall->getValue<std::string>("id"));
	assertEqual(std::string("{\"city\":\"Paris\"}"), pCall->getObject("function")->getValue<std::string>("arguments"));
}


void OpenAIProviderTest::testToolCallPieces()
{
	// Servers differ in which pieces have an index, an id and a name.
	struct Case
	{
		std::string title;
		std::vector<Piece> pieces;
		std::string calls;
	};
	const std::string both = R"(hello{"p":1} world{"p":2})";
	const Case cases[] = {
		{"an index for each call", {{0, "a", "hello", R"({"p":1})"}, {1, "b", "world", R"({"p":2})"}}, both},
		{"index 0 for all calls", {{0, "a", "hello", R"({"p":1})"}, {0, "b", "world", R"({"p":2})"}}, both},
		{"index 0, first call without arguments", {{0, "a", "now", ""}, {0, "b", "world", R"({"p":2})"}}, R"(now{} world{"p":2})"},
		{"index 0, the same tool twice", {{0, "a", "hello", R"({"p":1})"}, {0, "b", "hello", R"({"p":2})"}}, R"(hello{"p":1} hello{"p":2})"},
		{"index 0, the same tool twice, white space", {{0, "a", "hello", "{\"p\":1}\n"}, {0, "b", "hello", R"({"p":2})"}}, R"(hello{"p":1} hello{"p":2})"},
		{"index 0 for all calls, pieces by id", {{0, "a", "hello", ""}, {0, "b", "world", ""}, {0, "a", "", R"({"p":1})"}, {0, "b", "", R"({"p":2})"}}, both},
		{"no index", {{NO_INDEX, "a", "hello", R"({"p":1})"}, {NO_INDEX, "b", "world", R"({"p":2})"}}, both},
		{"no index, the same tool twice", {{NO_INDEX, "a", "hello", R"({"p":1})"}, {NO_INDEX, "b", "hello", R"({"p":2})"}}, R"(hello{"p":1} hello{"p":2})"},
		{"no index, pieces by id", {{NO_INDEX, "a", "hello", ""}, {NO_INDEX, "b", "world", ""}, {NO_INDEX, "a", "", R"({"p":1})"}, {NO_INDEX, "b", "", R"({"p":2})"}}, both},
		{"no index, next pieces without id", {{NO_INDEX, "a", "hello", ""}, {NO_INDEX, "", "", R"({"p")"}, {NO_INDEX, "", "", ":1}"}}, R"(hello{"p":1})"},
		{"index with the next pieces only", {{NO_INDEX, "a", "hello", ""}, {0, "", "", R"({"p":1})"}}, R"(hello{"p":1})"},
		{"the id with every piece", {{0, "a", "hello", ""}, {0, "a", "", R"({"p")"}, {0, "a", "", ":1}"}}, R"(hello{"p":1})"},
		{"another id with every piece", {{0, "a", "hello", ""}, {0, "b", "", R"({"p")"}, {0, "c", "", ":1}"}}, R"(hello{"p":1})"},
		{"another id and the name with every piece", {{0, "a", "hello", ""}, {0, "b", "hello", R"({"p":{"q":1})"}, {0, "c", "hello", "}"}}, R"(hello{"p":{"q":1}})"},
		{"the name with the second piece", {{0, "a", "", ""}, {0, "", "hello", R"({"p":1})"}}, R"(hello{"p":1})"},
		{"no id, index 0 for all calls", {{0, "", "hello", R"({"p":1})"}, {0, "", "world", R"({"p":2})"}}, both},
		{"no id, first call without arguments", {{0, "", "now", ""}, {0, "", "world", R"({"p":2})"}}, R"(now{} world{"p":2})"},
		{"no id and no index, the same tool twice", {{NO_INDEX, "", "hello", R"({"p":1})"}, {NO_INDEX, "", "hello", "\n{\"p\":2}"}}, R"(hello{"p":1} hello{"p":2})"},
		{"no id, the name with every piece", {{0, "", "hello", ""}, {0, "", "hello", R"({"p":{"q":1})"}, {0, "", "hello", "}"}, {0, "", "hello", ""}}, R"(hello{"p":{"q":1}})"}
	};
	std::string answer;
	CannedServer server([&answer](const std::string&) { return CannedServer::makeResponse(200, SSE, answer); });
	OpenAIProvider provider(params(server.baseUrl()));
	for (const Case& c: cases)
	{
		std::string stream;
		for (const Piece& piece: c.pieces) stream += toolCallsChunk({piece});
		// The same pieces, each in a chunk of its own and all in one.
		for (const std::string& pieces: {stream, toolCallsChunk(c.pieces)})
		{
			answer = pieces + toolCallsEnd();
			Events events;
			Cancellation cancellation;
			const ChatResult result = provider.chat(userRequest("Go"), events.callback(), cancellation);
			assertEqual(c.title + ": " + c.calls, c.title + ": " + callsOf(result));
			assertTrue(events.firstError() == nullptr);
			const Array::Ptr pTurnCalls = result.assistantMessage->getArray("tool_calls");
			assertEqual(result.toolCalls.size(), pTurnCalls->size());
			for (std::size_t i = 0; i < result.toolCalls.size(); ++i)
			{
				assertEqual(result.toolCalls[i].id, pTurnCalls->getObject(static_cast<unsigned>(i))->getValue<std::string>("id"));
			}
		}
	}
}


void OpenAIProviderTest::testFinishWithoutDone()
{
	// A finish reason ends the answer, even without [DONE].
	CannedServer server(SSE, textStream(false, true));
	OpenAIProvider provider(params(server.baseUrl()));
	Events events;
	Cancellation cancellation;
	ChatResult result = provider.chat(userRequest("Hi"), events.callback(), cancellation);
	assertTrue(result.stopReason == StopReason::END_TURN);
	assertTrue(events.firstError() == nullptr);
}


void OpenAIProviderTest::testCutStream()
{
	// Neither a finish reason nor [DONE]: the answer is incomplete.
	std::string stream = toolStream();
	stream = stream.substr(0, stream.find("data: {\"choices\":[{\"index\":0,\"delta\":{},\"finish_reason\":\"tool_calls\""));
	CannedServer server(SSE, stream);
	OpenAIProvider provider(params(server.baseUrl()));
	Events events;
	Cancellation cancellation;
	ChatResult result = provider.chat(userRequest("Weather?"), events.callback(), cancellation);
	assertTrue(result.stopReason == StopReason::FAILURE);
	assertTrue(result.toolCalls.empty());
	assertTrue(result.assistantMessage == nullptr);
	assertTrue(events.error().code == FailureCode::STREAM_INTERRUPTED);
	assertEqual(1u, static_cast<unsigned>(events.events.size()));

	// A call cut right after the header of a tool call does not run the tool with no arguments.
	const std::string header = data("{\"choices\":[{\"index\":0,\"delta\":{\"tool_calls\":[{\"index\":0,\"id\":\"call_9\",\"function\":{\"name\":\"weather\",\"arguments\":\"\"}}]},\"finish_reason\":null}]}");
	CannedServer cutServer(SSE, header);
	OpenAIProvider cutProvider(params(cutServer.baseUrl()));
	ChatResult cut = cutProvider.chat(userRequest("Weather?"), ContentEventCallback(), cancellation);
	assertTrue(cut.toolCalls.empty());
	assertTrue(cut.stopReason == StopReason::FAILURE);

	// An event that cannot be read would leave a hole in the answer.
	CannedServer brokenServer(SSE, data("{\"choices\":[{\"index\":0,\"delta\":{\"content\":\"Oh, h") + textStream());
	OpenAIProvider brokenProvider(params(brokenServer.baseUrl()));
	Events broken;
	assertTrue(brokenProvider.chat(userRequest("Hi"), broken.callback(), cancellation).stopReason == StopReason::FAILURE);
	assertTrue(broken.error().code == FailureCode::STREAM_INTERRUPTED);
}


void OpenAIProviderTest::testErrorInStream()
{
	const std::string stream = data("{\"choices\":[{\"index\":0,\"delta\":{\"content\":\"Par\"}}]}")
		+ data("{\"error\":{\"message\":\"model is overloaded\",\"type\":\"server_error\"}}");
	CannedServer server(SSE, stream);
	OpenAIProvider provider(params(server.baseUrl()));
	Events events;
	Cancellation cancellation;
	ChatResult result = provider.chat(userRequest("Hi"), events.callback(), cancellation);
	assertTrue(result.stopReason == StopReason::FAILURE);
	assertTrue(events.error().code == FailureCode::STREAM_ERROR);
	assertTrue(events.error().text.find("model is overloaded") != std::string::npos);

	// A null error, which a gateway sends with every chunk, is none.
	const std::string nullErrors = data("{\"choices\":[{\"index\":0,\"delta\":{\"content\":\"Hi\"},\"finish_reason\":null}],\"error\":null}")
		+ data("{\"choices\":[{\"index\":0,\"delta\":{},\"finish_reason\":\"stop\"}],\"error\":null}")
		+ data("[DONE]");
	CannedServer nullServer(SSE, nullErrors);
	OpenAIProvider nullProvider(params(nullServer.baseUrl()));
	Events answered;
	ChatResult answer = nullProvider.chat(userRequest("Hi"), answered.callback(), cancellation);
	assertTrue(answer.stopReason == StopReason::END_TURN);
	assertEqual(std::string("Hi"), answer.text);
	assertTrue(answered.firstError() == nullptr);
}


void OpenAIProviderTest::testHttpErrors()
{
	struct Case
	{
		int status;
		FailureCode code;
	};
	constexpr Case CASES[] = {
		{401, FailureCode::UNAUTHENTICATED},
		{429, FailureCode::RATE_LIMITED},
		{503, FailureCode::OVERLOADED},
		{502, FailureCode::SERVER_ERROR},
		{404, FailureCode::REQUEST_REJECTED}
	};
	for (const Case& c: CASES)
	{
		// A refusal that names the tools is final too: the provider does not
		// ask again without them.
		CannedServer::Response response = CannedServer::makeResponse(c.status, "application/json", "{\"error\":\"Unsupported param: tools\"}");
		response.headers.emplace_back("retry-after-ms", "1500");
		response.headers.emplace_back("x-request-id", "req_abc");
		CannedServer server(response);
		OpenAIProvider provider(params(server.baseUrl()));
		ChatRequest request = userRequest("Hi");
		request.tools.push_back(weatherTool());
		Events events;
		Cancellation cancellation;
		ChatResult result = provider.chat(request, events.callback(), cancellation);
		assertTrue(result.stopReason == StopReason::FAILURE);
		assertTrue(events.error().code == c.code);
		assertEqual(1, server.requests());
		assertTrue(events.error().retryAfter == 1500ms);
		assertEqual(std::string("req_abc"), events.error().requestId);
	}

	// What a server asks to wait in milliseconds is taken up to a day.
	CannedServer::Response longWait = CannedServer::makeResponse(429, "application/json", "{}");
	longWait.headers.emplace_back("retry-after-ms", "9223372036854775807");
	CannedServer longWaitServer(longWait);
	OpenAIProvider longWaitProvider(params(longWaitServer.baseUrl()));
	Events longWaitEvents;
	Cancellation longWaitCancellation;
	static_cast<void>(longWaitProvider.chat(userRequest("Hi"), longWaitEvents.callback(), longWaitCancellation));
	assertTrue(longWaitEvents.error().retryAfter == 24h);

	// A 429 for a used-up quota is no rate limit: waiting does not help.
	CannedServer quota(CannedServer::makeResponse(429, "application/json", "{\"error\":{\"message\":\"quota\",\"type\":\"insufficient_quota\",\"code\":\"insufficient_quota\"}}"));
	OpenAIProvider quotaProvider(params(quota.baseUrl()));
	Events quotaEvents;
	Cancellation cancellation;
	static_cast<void>(quotaProvider.chat(userRequest("Hi"), quotaEvents.callback(), cancellation));
	assertTrue(quotaEvents.error().code == FailureCode::QUOTA_EXCEEDED);
}


void OpenAIProviderTest::testCutByLength()
{
	// The token limit cut a tool call before its arguments: the call comes
	// with no input and the stop reason says the answer is cut.
	const std::string stream = data("{\"choices\":[{\"index\":0,\"delta\":{\"role\":\"assistant\",\"tool_calls\":[{\"index\":0,\"id\":\"call_cut\",\"type\":\"function\",\"function\":{\"name\":\"weather\",\"arguments\":\"\"}}]},\"finish_reason\":null}]}")
		+ data("{\"choices\":[{\"index\":0,\"delta\":{},\"finish_reason\":\"length\"}]}")
		+ "data: [DONE]\n\n";
	CannedServer server(SSE, stream);
	OpenAIProvider provider(params(server.baseUrl()));
	Cancellation cancellation;
	ChatResult result = provider.chat(userRequest("Weather?"), ContentEventCallback(), cancellation);
	assertTrue(result.stopReason == StopReason::MAX_TOKENS);
	assertEqual(std::string("length"), result.stopDetail);
	assertEqual(1u, static_cast<unsigned>(result.toolCalls.size()));
	assertEqual(0u, static_cast<unsigned>(result.toolCalls[0].input->size()));

	// Text cut by the limit is kept as far as it came.
	std::string text = textStream();
	text.replace(text.find("\"stop\""), 6, "\"length\"");
	CannedServer textServer(SSE, text);
	OpenAIProvider textProvider(params(textServer.baseUrl()));
	ChatResult cut = textProvider.chat(userRequest("Hi"), ContentEventCallback(), cancellation);
	assertTrue(cut.stopReason == StopReason::MAX_TOKENS);
	assertEqual(std::string("Hello"), cut.assistantMessage->getValue<std::string>("content"));
}


void OpenAIProviderTest::testArgumentsAsTheyCame()
{
	// The arguments go back in the turn as the model wrote them; the input
	// keeps the order of their members.
	CannedServer server(SSE, toolStream("\\\"Paris\\\", \\\"alpha\\\": 1}"));
	OpenAIProvider provider(params(server.baseUrl()));
	Cancellation cancellation;
	ChatResult result = provider.chat(userRequest("Weather?"), ContentEventCallback(), cancellation);
	Object::Ptr pFunction = result.assistantMessage->getArray("tool_calls")->getObject(0)->getObject("function");
	assertEqual(std::string("{\"city\":\"Paris\", \"alpha\": 1}"), pFunction->getValue<std::string>("arguments"));
	std::ostringstream input;
	result.toolCalls[0].input->stringify(input);
	assertEqual(std::string("{\"city\":\"Paris\",\"alpha\":1}"), input.str());
}


void OpenAIProviderTest::testReasoningGoesBack()
{
	const std::vector<std::string> names = {"reasoning_content", "reasoning"};
	for (const std::string& name: names)
	{
		CannedServer server([&name](const std::string& requestBody) { return answerOfReasoningModel(requestBody, name); });
		OpenAIProvider provider(params(server.baseUrl()));
		ChatRequest request = userRequest("Weather?");
		Events events;
		Cancellation cancellation;
		const ChatResult call = provider.chat(request, events.callback(), cancellation);
		assertEqual(std::string(R"(weather{"city":"Paris"})"), callsOf(call));
		// It is no text of the answer.
		assertTrue(call.text.empty());
		assertTrue(events.text().empty());
		assertTrue(call.assistantMessage->isNull("content"));

		request.messages.add(call.assistantMessage);
		provider.appendToolResult(request.messages, call.toolCalls[0].id, Poco::AI::MCP::ToolResult().addText("sunny"));
		const ChatResult answer = provider.chat(request, events.callback(), cancellation);
		assertEqual(std::string("Sunny."), answer.text);
		assertEqual(std::string("Sunny."), answer.assistantMessage->getValue<std::string>("content"));

		// A turn without a tool call has it as well.
		request.messages.add(answer.assistantMessage);
		request.messages.add(userRequest("And tomorrow?").messages.getObject(0));
		static_cast<void>(provider.chat(request, events.callback(), cancellation));
		assertEqual(3, server.requests());
		assertTrue(events.firstError() == nullptr);

		// Only the member that came goes back.
		assertEqual(static_cast<std::size_t>(3), answer.assistantMessage->size());
	}
}


void OpenAIProviderTest::testReasoningDetailsGoBack()
{
	// The blocks of all chunks go back in their order.
	const std::string first = R"({"index":0,"text":"Let me see.","type":"reasoning.text"})";
	const std::string second = R"({"data":"c2ln","index":1,"type":"reasoning.encrypted"})";
	const std::string stream = data(R"({"choices":[{"index":0,"delta":{"reasoning":"Let me see.","reasoning_details":[)" + first + R"(]}}]})")
		+ data(R"({"choices":[{"index":0,"delta":{"reasoning_details":[)" + second + R"(]}}]})")
		+ data(R"({"choices":[{"index":0,"delta":{"reasoning_details":null}}]})")
		+ toolCallsChunk({{0, "call_1", "weather", R"({"city":"Paris"})"}}) + toolCallsEnd();
	CannedServer server(SSE, stream);
	OpenAIProvider provider(params(server.baseUrl()));
	ChatRequest request = userRequest("Weather?");
	Events events;
	Cancellation cancellation;
	const ChatResult call = provider.chat(request, events.callback(), cancellation);
	request.messages.add(call.assistantMessage);
	provider.appendToolResult(request.messages, call.toolCalls[0].id, Poco::AI::MCP::ToolResult().addText("sunny"));
	static_cast<void>(provider.chat(request, events.callback(), cancellation));
	const Object::Ptr pTurn = parse(server.request())->getArray("messages")->getObject(1);
	std::ostringstream details;
	pTurn->getArray("reasoning_details")->stringify(details);
	assertEqual("[" + first + "," + second + "]", details.str());
	assertEqual(std::string("Let me see."), pTurn->getValue<std::string>("reasoning"));
}


void OpenAIProviderTest::testToolCallMembersGoBack()
{
	// Gemini signs the first of its parallel calls, and refuses the turn when
	// the signature is missing.
	const std::string signature = R"({"google":{"thought_signature":"c2ln"}})";
	const std::string stream = toolCallsChunk(R"([{"index":0,"id":"a","type":"function","extra_content":)" + signature + R"(,"function":{"name":"weather","arguments":""}}])")
		+ toolCallsChunk(R"([{"index":0,"extra_content":null,"function":{"arguments":"{\"city\":\"Paris\"}"}}])")
		+ toolCallsChunk({{1, "b", "weather", R"({"city":"Rome"})"}})
		+ toolCallsEnd();
	CannedServer server([&stream, &signature](const std::string& requestBody)
	{
		const Array::Ptr pMessages = parse(requestBody)->getArray("messages");
		if (pMessages->size() == 1) return CannedServer::makeResponse(200, SSE, stream);
		const Object::Ptr pSigned = pMessages->getObject(1)->getArray("tool_calls")->getObject(0)->getObject("extra_content");
		std::ostringstream returned;
		if (pSigned != nullptr) pSigned->stringify(returned);
		return returned.str() == signature ? CannedServer::makeResponse(200, SSE, textStream()) : refused("Function call is missing a thought_signature");
	});
	OpenAIProvider provider(params(server.baseUrl()));
	ChatRequest request = userRequest("Weather?");
	Events events;
	Cancellation cancellation;
	const ChatResult calls = provider.chat(request, events.callback(), cancellation);
	assertEqual(std::string(R"(weather{"city":"Paris"} weather{"city":"Rome"})"), callsOf(calls));
	request.messages.add(calls.assistantMessage);
	for (const ToolCall& call: calls.toolCalls)
	{
		provider.appendToolResult(request.messages, call.id, Poco::AI::MCP::ToolResult().addText("sunny"));
	}
	assertEqual(std::string("Hello"), provider.chat(request, events.callback(), cancellation).text);
	assertTrue(events.firstError() == nullptr);

	// A call has only what came with it.
	assertEqual(static_cast<std::size_t>(3), calls.assistantMessage->getArray("tool_calls")->getObject(1)->size());
}


void OpenAIProviderTest::testArgumentsAsValues()
{
	// Some servers send the arguments as a value, not as its JSON text. An
	// object is the input, and goes back as text.
	const std::string start = R"([{"index":0,"id":"call_1","type":"function","function":{"name":"weather","arguments":)";
	CannedServer server(SSE, toolCallsChunk(start + R"({"city":"Paris","alpha":1}}}])") + toolCallsEnd());
	OpenAIProvider provider(params(server.baseUrl()));
	Cancellation cancellation;
	const ChatResult result = provider.chat(userRequest("Weather?"), ContentEventCallback(), cancellation);
	assertEqual(std::string(R"(weather{"city":"Paris","alpha":1})"), callsOf(result));
	const Object::Ptr pFunction = result.assistantMessage->getArray("tool_calls")->getObject(0)->getObject("function");
	assertEqual(std::string(R"({"city":"Paris","alpha":1})"), pFunction->getValue<std::string>("arguments"));

	// An empty object with the first piece says nothing about the text that
	// follows.
	CannedServer lateServer(SSE, toolCallsChunk(start + "{}}}]") + toolCallsChunk({{0, "", "", R"({"city":"Paris"})"}}) + toolCallsEnd());
	OpenAIProvider lateProvider(params(lateServer.baseUrl()));
	assertEqual(std::string(R"(weather{"city":"Paris"})"), callsOf(lateProvider.chat(userRequest("Weather?"), ContentEventCallback(), cancellation)));

	// A tool does not run on a value that is no object.
	for (const char* value: {R"(["Paris"])", "5", "0.5", "true", "false"})
	{
		CannedServer valueServer(SSE, toolCallsChunk(start + value + "}}]") + toolCallsEnd());
		OpenAIProvider valueProvider(params(valueServer.baseUrl()));
		Events events;
		const ChatResult malformed = valueProvider.chat(userRequest("Weather?"), events.callback(), cancellation);
		assertTrue(malformed.toolCalls.empty());
		assertTrue(events.firstError() != nullptr);
		assertTrue(events.error().code == FailureCode::MALFORMED_TOOL_INPUT);
	}
}


void OpenAIProviderTest::testMalformedArguments()
{
	CannedServer server(SSE, toolStream("[1,"));
	OpenAIProvider provider(params(server.baseUrl()));
	Events events;
	Cancellation cancellation;
	ChatResult result = provider.chat(userRequest("Weather?"), events.callback(), cancellation);
	assertTrue(result.toolCalls.empty());
	assertTrue(events.error().code == FailureCode::MALFORMED_TOOL_INPUT);

	// The text beside such a call is part of the turn.
	CannedServer textServer(SSE, data("{\"choices\":[{\"index\":0,\"delta\":{\"content\":\"One moment.\"},\"finish_reason\":null}]}") + toolStream("[1,"));
	OpenAIProvider textProvider(params(textServer.baseUrl()));
	const ChatResult text = textProvider.chat(userRequest("Weather?"), ContentEventCallback(), cancellation);
	assertEqual(std::string("One moment."), text.assistantMessage->getValue<std::string>("content"));

	// A server that says "stop" beside such a call has no complete answer.
	const std::string calls = R"("finish_reason":"tool_calls")";
	std::string stopStream = toolStream("[1,");
	const std::string::size_type reason = stopStream.find(calls);
	assertTrue(reason != std::string::npos);
	stopStream.replace(reason, calls.size(), R"("finish_reason":"stop")");
	CannedServer stopServer(SSE, stopStream);
	OpenAIProvider stopProvider(params(stopServer.baseUrl()));
	assertTrue(stopProvider.chat(userRequest("Weather?"), ContentEventCallback(), cancellation).stopReason == StopReason::TOOL_USE);
}


void OpenAIProviderTest::testMalformedCallInTurn()
{
	// The turn has a call with malformed arguments, with empty ones that every
	// server takes back, so that the model can get an error as its result.
	CannedServer server(SSE, toolStream("[1,"));
	OpenAIProvider provider(params(server.baseUrl()));
	Cancellation cancellation;
	const ChatResult result = provider.chat(userRequest("Weather?"), ContentEventCallback(), cancellation);
	assertTrue(result.stopReason == StopReason::TOOL_USE);
	assertTrue(result.toolCalls.empty());
	assertEqual(static_cast<std::size_t>(1), result.malformedToolCalls.size());
	assertEqual(std::string("call_1"), result.malformedToolCalls[0].id);
	assertEqual(std::string("weather"), result.malformedToolCalls[0].name);
	assertEqual(static_cast<std::size_t>(0), result.malformedToolCalls[0].input->size());
	const Array::Ptr pCalls = result.assistantMessage->getArray("tool_calls");
	assertEqual(static_cast<std::size_t>(1), pCalls->size());
	assertEqual(std::string("call_1"), pCalls->getObject(0)->getValue<std::string>("id"));
	assertEqual(std::string("{}"), pCalls->getObject(0)->getObject("function")->getValue<std::string>("arguments"));

	// The call of an answer that was cut is not kept.
	const std::string calls = R"("finish_reason":"tool_calls")";
	std::string cutStream = toolStream("\\\"Par");
	cutStream.replace(cutStream.find(calls), calls.size(), R"("finish_reason":"length")");
	CannedServer cutServer(SSE, cutStream);
	OpenAIProvider cutProvider(params(cutServer.baseUrl()));
	const ChatResult cut = cutProvider.chat(userRequest("Weather?"), ContentEventCallback(), cancellation);
	assertTrue(cut.stopReason == StopReason::MAX_TOKENS);
	assertTrue(cut.malformedToolCalls.empty());
	assertTrue(cut.assistantMessage == nullptr);

	// That of an answer without a finish reason is, as a valid call then runs.
	std::string openStream = toolStream("[1,");
	openStream.replace(openStream.find(calls), calls.size(), R"("finish_reason":null)");
	CannedServer openServer(SSE, openStream);
	OpenAIProvider openProvider(params(openServer.baseUrl()));
	const ChatResult open = openProvider.chat(userRequest("Weather?"), ContentEventCallback(), cancellation);
	assertTrue(open.stopReason == StopReason::UNKNOWN);
	assertEqual(static_cast<std::size_t>(1), open.malformedToolCalls.size());
	assertEqual(static_cast<std::size_t>(1), open.assistantMessage->getArray("tool_calls")->size());
}


void OpenAIProviderTest::testResultsWithoutIds()
{
	// A server that gives its calls no id takes the results by their order,
	// which is that of the calls, also if the input of one is malformed.
	CannedServer server([](const std::string& body)
	{
		if (parse(body)->getArray("messages")->size() > 1) return CannedServer::makeResponse(200, SSE, textStream());
		return CannedServer::makeResponse(200, SSE, toolCallsChunk({{0, "", "weather", "{}"}, {1, "", "traffic", "[1,"}, {2, "", "time", "{}"}}) + toolCallsEnd());
	});
	ToolRegistry registry;
	for (const std::string name: {"weather", "traffic", "time"})
	{
		registry.registerTool(name, "", nullptr, [name](const Object::Ptr&) { return name + " result"; });
	}
	AgentLoop loop(std::make_shared<OpenAIProvider>(params(server.baseUrl())), registry);
	Array conversation = userRequest("Go").messages;
	loop.run(conversation, "", AgentLoop::EventCallback());

	const Array::Ptr pMessages = parse(server.request())->getArray("messages");
	assertEqual(static_cast<std::size_t>(5), pMessages->size());
	assertEqual(static_cast<std::size_t>(3), pMessages->getObject(1)->getArray("tool_calls")->size());
	assertEqual(std::string("weather result"), pMessages->getObject(2)->getValue<std::string>("content"));
	assertEqual(std::string("The tool was not run: its input was not a valid JSON object."), pMessages->getObject(3)->getValue<std::string>("content"));
	assertEqual(std::string("time result"), pMessages->getObject(4)->getValue<std::string>("content"));
}


void OpenAIProviderTest::testNothingToKeep()
{
	// An answer with neither text nor a tool call makes no turn.
	struct Case
	{
		const char* delta;
		const char* finishReason;
		StopReason stopReason;
	};
	constexpr Case CASES[] = {
		{R"({"role":"assistant","content":""})", "stop", StopReason::END_TURN},
		{R"({"role":"assistant","content":null,"reasoning":"Let me"})", "length", StopReason::MAX_TOKENS}
	};
	for (const Case& c: CASES)
	{
		const std::string choice = std::string(R"({"choices":[{"index":0,"delta":)") + c.delta + R"(,"finish_reason":")" + c.finishReason + R"("}]})";
		CannedServer server(SSE, data(choice) + data("[DONE]"));
		OpenAIProvider provider(params(server.baseUrl()));
		Events events;
		Cancellation cancellation;
		const ChatResult result = provider.chat(userRequest("Hi"), events.callback(), cancellation);
		assertTrue(result.assistantMessage == nullptr);
		assertTrue(result.stopReason == c.stopReason);
		assertTrue(events.events.empty());
	}
}


void OpenAIProviderTest::testAppendToolResult()
{
	const OpenAIProvider provider(params("http://127.0.0.1:1/v1"));
	Array messages;
	Poco::AI::MCP::ToolResult result;
	result.addText("line one").addText("line two");
	provider.appendToolResult(messages, "call_1", result);
	provider.appendToolResult(messages, "call_2", Poco::AI::MCP::ToolResult::error("failed"));
	assertEqual(2u, static_cast<unsigned>(messages.size()));
	assertEqual(std::string("tool"), messages.getObject(0)->getValue<std::string>("role"));
	assertEqual(std::string("call_1"), messages.getObject(0)->getValue<std::string>("tool_call_id"));
	assertEqual(std::string("line one\nline two"), messages.getObject(0)->getValue<std::string>("content"));
	assertEqual(std::string("failed"), messages.getObject(1)->getValue<std::string>("content"));

	// The model learns of an image it does not get.
	Poco::AI::MCP::ToolResult structured;
	structured.addImage("AAAA", "image/png").setStructuredContent(parse(R"({"n":1})"));
	provider.appendToolResult(messages, "call_3", structured);
	assertEqual(std::string("[image image/png, 4 bytes of base64]\n{\"n\":1}"), messages.getObject(2)->getValue<std::string>("content"));
}


void OpenAIProviderTest::testListModels()
{
	CannedServer server("application/json", "{\"object\":\"list\",\"data\":[{\"id\":\"zeta\"},{\"id\":\"text-embedding-3\"},{\"id\":\"alpha\"},{\"id\":null}]}");
	OpenAIProvider provider(params(server.baseUrl()));
	Cancellation cancellation;
	std::vector<std::string> models = provider.listModels(cancellation);
	assertEqual(2u, static_cast<unsigned>(models.size()));
	assertEqual(std::string("alpha"), models[0]);
	assertEqual(std::string("zeta"), models[1]);
	assertEqual(std::string("/v1/models"), server.path());

	CannedServer failing(CannedServer::makeResponse(500, "text/plain", "down"));
	OpenAIProvider down(params(failing.baseUrl()));
	try
	{
		static_cast<void>(down.listModels(cancellation));
		fail("a failed listing must throw");
	}
	catch (const Poco::Net::HTTPException& exc)
	{
		assertEqual(500, exc.code());
	}

	CannedServer malformed("application/json", "[1,2]");
	OpenAIProvider broken(params(malformed.baseUrl()));
	try
	{
		static_cast<void>(broken.listModels(cancellation));
		fail("a malformed listing must throw");
	}
	catch (const Poco::DataFormatException&)
	{
	}

	// The answers of a server that has no listing.
	for (const int status: {404, 405, 501})
	{
		CannedServer without(CannedServer::makeResponse(status, "text/plain", "no such route"));
		OpenAIProvider unlisted(params(without.baseUrl()));
		try
		{
			static_cast<void>(unlisted.listModels(cancellation));
			fail("a server without a listing lists no models");
		}
		catch (const Poco::NotImplementedException& exc)
		{
			assertEqual(status, exc.code());
		}
	}
}


void OpenAIProviderTest::testEmbeddings()
{
	CannedServer server("application/json",
		"{\"data\":[{\"index\":1,\"embedding\":[0.5,0.25]},{\"index\":0,\"embedding\":[1,2]}]}");
	OpenAIProvider provider(params(server.baseUrl()));
	std::vector<std::vector<float>> vectors = provider.embed({"first", "second"}, "embed-model", 2);
	assertEqual(2u, static_cast<unsigned>(vectors.size()));
	assertEqual(1.0f, vectors[0][0]);
	assertEqual(2.0f, vectors[0][1]);
	assertEqual(0.5f, vectors[1][0]);
	Object::Ptr pBody = parse(server.request());
	assertEqual(std::string("embed-model"), pBody->getValue<std::string>("model"));
	assertEqual(2, pBody->getValue<int>("dimensions"));
	assertEqual(2u, static_cast<unsigned>(pBody->getArray("input")->size()));
	assertTrue(provider.embed({}, "embed-model").empty());
}


void OpenAIProviderTest::testEmbeddingsAsServersSendThem()
{
	// Members the provider does not know may stand anywhere, and the index may
	// come after the vector, or not at all.
	constexpr const char* BODIES[] = {
		R"({"object":"list","data":[{"object":"embedding","embedding":[0.5,1],"index":1},{"object":"embedding","embedding":[2,-3e-1],"index":0}],"model":"m","usage":{"prompt_tokens":2,"data":[1]}})",
		R"({"extra":[{"data":[{"embedding":[7]}]},[],null],"data":[{"embedding":[2,-0.3],"meta":{"index":5,"embedding":[9,9]}},{"index":null,"list":[[1],{}],"embedding":[0.5,1]}]})",
		R"({"data":[{"index":"1","embedding":[0.5,1]},{"index":0,"embedding":[2,-0.3]}]})",
		R"({"a":{"data":[],"data":[]},"data":[{"index":1,"b":{"index":7,"index":8,"embedding":[],"embedding":[]},"embedding":[0.5,1]},{"index":0,"embedding":[2,-0.3]}]})"
	};
	for (const char* body: BODIES)
	{
		CannedServer server("application/json", body);
		const OpenAIProvider provider(params(server.baseUrl()));
		const std::vector<std::vector<float>> vectors = provider.embed({"a", "b"}, "m");
		assertTrue(vectors == std::vector<std::vector<float>>({{2.0f, -0.3f}, {0.5f, 1.0f}}));
	}

	for (const char* body: {"[]", "7", "null", "{}", "", "{\"data\":", R"({"data":null})", R"({"data":{"index":0,"embedding":[1]}})", R"({"data":[[1]]})", R"({"data":[1]})",
		R"({"data":[{"index":0}]})", R"({"data":[{"index":0,"embedding":"AACAPw=="}]})", R"({"data":[{"index":0,"embedding":[{}]}]})", R"({"data":[{"index":0,"embedding":[[1]]}]})",
		R"({"data":[{"index":0,"embedding":[1,{}]}]})", R"({"data":[[],{"index":0,"embedding":[1]}]})",
		R"({"data":[],"data":[{"index":0,"embedding":[1]}]})", R"({"data":null,"data":[{"index":0,"embedding":[1]}]})",
		R"({"data":[{"index":0,"embedding":[1],"embedding":null}]})", R"({"data":[{"index":0,"embedding":[1],"index":0}]})",
		R"({"data":[{"index":0,"embedding":[null]}]})", R"({"data":[{"index":0,"embedding":["x"]}]})", R"({"data":[{"index":0,"embedding":[1]},{"index":1,"embedding":[2]}]})"})
	{
		CannedServer server("application/json", body);
		const OpenAIProvider provider(params(server.baseUrl()));
		try
		{
			static_cast<void>(provider.embed({"a"}, "m"));
			fail(std::string("must be refused: ") + body);
		}
		catch (const Poco::DataFormatException&)
		{
		}
	}
}


void OpenAIProviderTest::testEmbeddingsInParts()
{
	// Two members that each have a part of the vectors are no answer.
	for (const char* body: {R"({"data":[{"embedding":[1]}],"data":[{"embedding":[2]}]})", R"({"data":[{"index":0,"embedding":[1]}],"data":[{"index":1,"embedding":[2]}]})"})
	{
		CannedServer server("application/json", body);
		const OpenAIProvider provider(params(server.baseUrl()));
		try
		{
			static_cast<void>(provider.embed({"a", "b"}, "m"));
			fail(std::string("must be refused: ") + body);
		}
		catch (const Poco::DataFormatException&)
		{
		}
	}
}


void OpenAIProviderTest::testCancelEmbeddings()
{
	// A cancel ends the call while the server is silent, and before it is sent.
	CannedServer::Response response;
	response.waitBeforeHeaders = true;
	response.keepConnection = true;
	CannedServer server(response);
	const OpenAIProvider provider(params(server.baseUrl()));
	Cancellation cancellation;
	const auto embed = [&provider, &cancellation]() { return provider.embed({"text"}, "embed-model", 0, cancellation); };
	auto embedding = std::async(std::launch::async, embed);
	const bool hasRequest = server.waitForRequest(MAX_WAIT_MILLISECONDS);
	const Poco::Timestamp cancelled;
	cancellation.cancel();
	try
	{
		static_cast<void>(embedding.get());
		fail("a cancelled call must throw");
	}
	catch (const Poco::Exception&)
	{
	}
	assertTrue(hasRequest);
	assertTrue(cancelled.elapsed() < MAX_END_TIME);
	try
	{
		static_cast<void>(embed());
		fail("a call with a cancelled token must throw");
	}
	catch (const Poco::Exception&)
	{
	}
	assertEqual(1, server.requests());
}


void OpenAIProviderTest::testCancelReceivedEmbeddings()
{
	// The cancel comes with the last byte of the answer: no connection is left
	// whose end stops the call.
	const std::string body = std::string(R"({"data":[{"index":0,"embedding":[1,2]}]})") + LastByteSession::LAST_BYTE;
	CannedServer server("application/json", body);
	Cancellation cancellation;
	const OpenAIProvider provider(params(server.baseUrl()), [&cancellation](const Poco::URI& uri)
	{
		return std::make_unique<LastByteSession>(uri, cancellation);
	});
	try
	{
		static_cast<void>(provider.embed({"text"}, "embed-model", 0, cancellation));
		fail("a cancelled call must throw");
	}
	catch (const Poco::DataFormatException&)
	{
		fail("the answer is not malformed");
	}
	catch (const Poco::IOException&)
	{
	}
	assertTrue(cancellation.cancelled());
}


void OpenAIProviderTest::testMalformedEmbeddings()
{
	constexpr const char* BODIES[] = {
		"{\"data\":[{\"index\":0,\"embedding\":[1]}]}",
		"{\"data\":[{\"index\":0,\"embedding\":[1]},{\"index\":0,\"embedding\":[2]}]}",
		"{\"data\":[{\"index\":0,\"embedding\":[1e300]},{\"index\":1,\"embedding\":[2]}]}",
		"{\"data\":[{\"index\":0,\"embedding\":[1,2]},{\"index\":1,\"embedding\":[3]}]}",
		"{\"data\":[{\"index\":5,\"embedding\":[1]},{\"index\":1,\"embedding\":[2]}]}",
		"{\"data\":[{\"index\":0,\"embedding\":[]},{\"index\":1,\"embedding\":[2]}]}"
	};
	for (const char* body: BODIES)
	{
		CannedServer server("application/json", body);
		OpenAIProvider provider(params(server.baseUrl()));
		try
		{
			static_cast<void>(provider.embed({"a", "b"}, "m"));
			fail(std::string("must be refused: ") + body);
		}
		catch (const Poco::DataFormatException&)
		{
		}
	}
	CannedServer failing(CannedServer::makeResponse(400, "application/json", "{\"error\":\"bad\"}"));
	OpenAIProvider provider(params(failing.baseUrl()));
	try
	{
		static_cast<void>(provider.embed({"a"}, "m"));
		fail("an error status must throw");
	}
	catch (const Poco::Net::HTTPException&)
	{
	}
}


void OpenAIProviderTest::testManyValues()
{
	// Of an answer with more JSON values than a message may have, only the
	// vectors of embed() are read. An event of a stream does not go missing.
	std::string zeros("[0");
	for (std::size_t i = 0; i < Poco::AI::MCP::DEFAULT_MAX_MESSAGE_VALUES; ++i) zeros += ",0";
	zeros += "]";

	CannedServer embedding("application/json", "{\"data\":[{\"index\":0,\"embedding\":" + zeros + "}]}");
	OpenAIProvider embeddingProvider(params(embedding.baseUrl()));
	const std::vector<std::vector<float>> vectors = embeddingProvider.embed({"text"}, "embed-model");
	assertEqual(static_cast<std::size_t>(1), vectors.size());
	assertEqual(Poco::AI::MCP::DEFAULT_MAX_MESSAGE_VALUES + 1, vectors[0].size());

	Cancellation cancellation;
	CannedServer listing("application/json", "{\"data\":[{\"id\":\"model\",\"list\":" + zeros + "}]}");
	OpenAIProvider listingProvider(params(listing.baseUrl()));
	try
	{
		static_cast<void>(listingProvider.listModels(cancellation));
		fail("a listing with too many values must throw");
	}
	catch (const Poco::DataFormatException&)
	{
	}

	CannedServer calling(SSE, toolStream(zeros + "}"));
	OpenAIProvider callingProvider(params(calling.baseUrl()));
	Events events;
	assertTrue(callingProvider.chat(userRequest("Weather?"), events.callback(), cancellation).toolCalls.empty());
	assertTrue(events.error().code == FailureCode::MALFORMED_TOOL_INPUT);

	CannedServer answering(SSE, data("{\"choices\":[{\"index\":0,\"delta\":{\"content\":\"Oh, h\"}}],\"list\":" + zeros + "}") + textStream());
	OpenAIProvider answeringProvider(params(answering.baseUrl()));
	Events answered;
	assertTrue(answeringProvider.chat(userRequest("Hi"), answered.callback(), cancellation).stopReason == StopReason::FAILURE);
	assertTrue(answered.error().code == FailureCode::STREAM_INTERRUPTED);
}


void OpenAIProviderTest::testRefusal()
{
	// A refusal streams in delta.refusal with a null content: the answer is
	// not kept, and the refusal comes as the explanation.
	const std::string stream = data("{\"choices\":[{\"index\":0,\"delta\":{\"role\":\"assistant\",\"content\":null,\"refusal\":\"\"},\"finish_reason\":null}]}")
		+ data("{\"choices\":[{\"index\":0,\"delta\":{\"refusal\":\"I can't help \"},\"finish_reason\":null}]}")
		+ data("{\"choices\":[{\"index\":0,\"delta\":{\"refusal\":\"with that.\"},\"finish_reason\":null}]}")
		+ data("{\"choices\":[{\"index\":0,\"delta\":{},\"finish_reason\":\"stop\"}]}")
		+ "data: [DONE]\n\n";
	CannedServer server(SSE, stream);
	OpenAIProvider provider(params(server.baseUrl()));
	Events events;
	Cancellation cancellation;
	ChatResult result = provider.chat(userRequest("Something"), events.callback(), cancellation);
	assertTrue(result.stopReason == StopReason::REFUSAL);
	assertEqual(std::string("stop"), result.stopDetail);
	assertEqual(std::string("I can't help with that."), result.explanation);
	assertTrue(result.assistantMessage == nullptr);
	assertTrue(result.toolCalls.empty());
	assertTrue(events.text().empty());
	assertTrue(events.firstError() == nullptr);
}


void OpenAIProviderTest::testContentFilter()
{
	for (const char* reason: {"content_filter", "content_filter: RECITATION"})
	{
		std::string stream = textStream();
		stream.replace(stream.find("\"stop\""), 6, "\"" + std::string(reason) + "\"");
		CannedServer server(SSE, stream);
		OpenAIProvider provider(params(server.baseUrl()));
		Cancellation cancellation;
		const ChatResult result = provider.chat(userRequest("Hi"), ContentEventCallback(), cancellation);
		assertTrue(result.stopReason == StopReason::CONTENT_FILTER);
		assertEqual(std::string(reason), result.stopDetail);
	}
}


void OpenAIProviderTest::testCancelBeforeHeaders()
{
	// The server is silent and keeps the connection: nothing but the cancel
	// ends the call.
	CannedServer::Response response;
	response.waitBeforeHeaders = true;
	response.keepConnection = true;
	CannedServer server(response);
	OpenAIProvider provider(params(server.baseUrl()));
	ChatThread chat(provider, userRequest("Hi"));
	assertTrue(server.waitForRequest(MAX_WAIT_MILLISECONDS));
	const Poco::Timestamp cancelled;
	chat.cancellation.cancel();
	chat.join();
	assertTrue(cancelled.elapsed() < MAX_END_TIME);
	assertTrue(chat.result.stopReason == StopReason::CANCELLED);
	assertTrue(chat.error.empty());
	assertTrue(chat.events.firstError() == nullptr);
}


void OpenAIProviderTest::testCancelDuringStream()
{
	// The stream stops after its first text and the server keeps the
	// connection; the cancel comes once the call waits for the rest.
	CannedServer::Response response = CannedServer::makeResponse(200, SSE, textStream());
	response.pauseAt = response.body.find("data: {\"choices\":[{\"index\":0,\"delta\":{\"content\":\"lo\"}");
	response.keepConnection = true;
	CannedServer server(response);
	OpenAIProvider provider(params(server.baseUrl()));
	ChatThread chat(provider, userRequest("Hi"));
	assertTrue(chat.events.textArrived.tryWait(MAX_WAIT_MILLISECONDS));
	Poco::Thread::sleep(200);
	const Poco::Timestamp cancelled;
	chat.cancellation.cancel();
	chat.join();
	assertTrue(cancelled.elapsed() < MAX_END_TIME);
	assertTrue(chat.result.stopReason == StopReason::CANCELLED);
	assertTrue(chat.error.empty());
	assertTrue(chat.events.firstError() == nullptr);
	assertEqual(std::string("Hel"), chat.events.text());
}


void OpenAIProviderTest::testCancelDuringErrorText()
{
	// A part of the text of an error has arrived, and the call waits for the
	// rest: the cancel ends it, and nothing is reported as a failure.
	for (const int status: {500, 429})
	{
		CannedServer server(CannedServer::makeCutError(status));
		Poco::Event waiting;
		OpenAIProvider provider(params(server.baseUrl()), WaitingSession::factory([&waiting](WaitingSession&) { waiting.set(); }));
		ChatThread chat(provider, userRequest("Hi"));
		assertTrue(waiting.tryWait(MAX_WAIT_MILLISECONDS));
		const Poco::Timestamp cancelled;
		chat.cancellation.cancel();
		chat.join();
		assertTrue(cancelled.elapsed() < MAX_END_TIME);
		assertTrue(chat.result.stopReason == StopReason::CANCELLED);
		assertTrue(chat.error.empty());
		assertTrue(chat.events.events.empty());

		// A listing ends as well, and throws.
		Cancellation cancellation;
		auto listing = std::async(std::launch::async, [&provider, &cancellation]() { return provider.listModels(cancellation); });
		assertTrue(waiting.tryWait(MAX_WAIT_MILLISECONDS));
		const Poco::Timestamp listingCancelled;
		cancellation.cancel();
		try
		{
			static_cast<void>(listing.get());
			fail("a cancelled listing must throw");
		}
		catch (const Poco::Exception&)
		{
		}
		assertTrue(listingCancelled.elapsed() < MAX_END_TIME);
	}
}


void OpenAIProviderTest::testAnswerSize()
{
	// A stream that never ends its answer fails once more is kept of it than a
	// response may have. What is not kept does not count.
	const std::string piece(40, 'x');
	const auto delta = [](const std::string& members) { return data("{\"choices\":[{\"index\":0,\"delta\":{" + members + "},\"finish_reason\":null}]}"); };
	const std::string deltas[] = {
		delta("\"content\":\"" + piece + "\""),
		delta("\"refusal\":\"" + piece + "\""),
		delta("\"reasoning_content\":\"" + piece + "\""),
		delta("\"reasoning_details\":[{\"type\":\"" + piece + "\"}]"),
		toolCallsChunk(std::vector<Piece>{{0, "call_1", "weather", piece}}),
		toolCallsChunk(std::vector<Piece>{{NO_INDEX, "", piece, "{}"}, {NO_INDEX, "", "weather", "{}"}}),
		toolCallsChunk("[{\"index\":0,\"id\":\"call_1\",\"extra#\":\"" + piece + "\"}]")
	};
	const auto repeated = [](const std::string& event)
	{
		// Each # is the number of the event.
		std::string events;
		for (int i = 0; i < 100; ++i) events += Poco::replace(event, std::string("#"), std::to_string(i));
		return events;
	};
	for (const std::string& kept: deltas)
	{
		const std::string stream = repeated(kept);
		for (const std::size_t limit: {1000, 100000})
		{
			CannedServer server(SSE, stream + textStream());
			OpenAIProvider::Params settings = params(server.baseUrl());
			settings.maxResponseSize = limit;
			OpenAIProvider provider(settings);
			Events events;
			Cancellation cancellation;
			const ChatResult result = provider.chat(userRequest("Hi"), events.callback(), cancellation);
			assertEqual(limit == 1000, result.stopReason == StopReason::FAILURE);
			if (limit != 1000) continue;
			assertTrue(events.error().code == FailureCode::STREAM_INTERRUPTED);
			assertTrue(events.text().size() <= limit);
		}
	}

	// Nor does what takes the place of the same part.
	for (const std::string& notKept: {delta("\"other\":\"" + piece + "\""), toolCallsChunk("[{\"index\":0,\"id\":\"call_1\",\"extra\":\"" + piece + "\"}]")})
	{
		CannedServer server(SSE, repeated(notKept) + textStream());
		OpenAIProvider::Params settings = params(server.baseUrl());
		settings.maxResponseSize = 1000;
		OpenAIProvider provider(settings);
		Events events;
		Cancellation cancellation;
		assertTrue(provider.chat(userRequest("Hi"), events.callback(), cancellation).stopReason != StopReason::FAILURE);
		assertEqual(std::string("Hello"), events.text());
	}
}


void OpenAIProviderTest::testAnswerSizeOfPieces()
{
	// The size of an answer does not depend on the pieces it comes in: an id
	// or a name counts also when it follows, and once when it is repeated.
	const auto call = [](const std::string& pieces, std::size_t limit, Events& events)
	{
		const std::string text = data("{\"choices\":[{\"index\":0,\"delta\":{\"content\":\"" + std::string(100, 'x') + "\"},\"finish_reason\":null}]}");
		CannedServer server(SSE, text + text + text + pieces + data(R"({"choices":[{"index":0,"delta":{},"finish_reason":"tool_calls"}]})") + "data: [DONE]\n\n");
		OpenAIProvider::Params settings = params(server.baseUrl());
		settings.maxResponseSize = limit;
		OpenAIProvider provider(settings);
		Cancellation cancellation;
		return provider.chat(userRequest("Hi"), events.callback(), cancellation);
	};
	const std::string id = "call_123456";
	const std::string name(32, 'n');
	const std::string pieces[] = {
		toolCallsChunk(std::vector<Piece>{{0, id, name, "{}"}}),
		toolCallsChunk(std::vector<Piece>{{0, id, "", ""}}) + toolCallsChunk(std::vector<Piece>{{0, "", name, "{}"}}),
		toolCallsChunk(std::vector<Piece>{{0, "", name, "{"}}) + toolCallsChunk(std::vector<Piece>{{0, id, "", "}"}}),
		toolCallsChunk(std::vector<Piece>{{0, id, name, "{"}}) + toolCallsChunk(std::vector<Piece>{{0, id, name, "}"}}),
		toolCallsChunk(R"([{"index":0,"id":")" + id + R"(","function":{"name":"other","arguments":""}}])") + toolCallsChunk(std::vector<Piece>{{0, id, name, "{}"}})
	};
	const std::size_t size = 300 + id.size() + name.size() + 2;
	for (const std::string& piece: pieces)
	{
		Events complete;
		const ChatResult result = call(piece, size, complete);
		assertTrue(result.stopReason == StopReason::TOOL_USE);
		assertEqual(static_cast<std::size_t>(1), result.toolCalls.size());
		assertEqual(id, result.toolCalls[0].id);
		assertEqual(name, result.toolCalls[0].name);
		Events cut;
		assertTrue(call(piece, size - 1, cut).stopReason == StopReason::FAILURE);
		assertTrue(cut.error().code == FailureCode::STREAM_INTERRUPTED);
	}
}


void OpenAIProviderTest::testAnswerSizeOfInputs()
{
	// The values in the arguments of all calls count together, and no call is
	// reported of an answer that has too many.
	std::string zeros("{\\\"list\\\":[0");
	for (std::size_t i = 0; i < Poco::AI::MCP::DEFAULT_MAX_MESSAGE_VALUES/2; ++i) zeros += ",0";
	zeros += "]}";
	std::string stream;
	for (const std::string index: {"0", "1"})
	{
		stream += toolCallsChunk(R"([{"index":)" + index + R"(,"id":"call_)" + index + R"(","function":{"name":"probe","arguments":")" + zeros + "\"}}]");
		CannedServer server(SSE, stream + data(R"({"choices":[{"index":0,"delta":{},"finish_reason":"tool_calls"}]})") + "data: [DONE]\n\n");
		OpenAIProvider provider(params(server.baseUrl()));
		Events events;
		Cancellation cancellation;
		const ChatResult result = provider.chat(userRequest("Hi"), events.callback(), cancellation);
		assertEqual(static_cast<std::size_t>(1), events.events.size());
		if (index == "0")
		{
			assertTrue(result.stopReason == StopReason::TOOL_USE);
			assertEqual(static_cast<std::size_t>(1), result.toolCalls.size());
		}
		else
		{
			assertTrue(result.stopReason == StopReason::FAILURE);
			assertTrue(events.error().code == FailureCode::STREAM_INTERRUPTED);
		}
	}
}


void OpenAIProviderTest::testCutErrorText()
{
	// The status tells what failed, also when the rest of the text does not
	// come: the server is silent, or the connection breaks.
	constexpr std::pair<int, FailureCode> ERRORS[] = {{500, FailureCode::SERVER_ERROR}, {429, FailureCode::RATE_LIMITED}};
	for (const auto& [status, code]: ERRORS)
	{
		CannedServer server(CannedServer::makeCutError(status));
		for (const auto end: {WaitingSession::timeOut, WaitingSession::breakOff})
		{
			OpenAIProvider provider(params(server.baseUrl()), WaitingSession::factory(end));
			Events events;
			Cancellation cancellation;
			assertTrue(provider.chat(userRequest("Hi"), events.callback(), cancellation).stopReason == StopReason::FAILURE);
			assertEqual(static_cast<std::size_t>(1), events.events.size());
			const ContentEvent& failure = events.events[0];
			assertTrue(failure.code == code);
			assertEqual("OpenAI API error " + std::to_string(status) + ": " + CannedServer::CUT_TEXT, failure.text);
			assertTrue(failure.retryAfter == 7s);
			assertEqual(std::string("req_123"), failure.requestId);

			const std::pair<std::string, std::function<void ()>> questions[] = {
				{"OpenAI", [&provider, &cancellation]() { static_cast<void>(provider.listModels(cancellation)); }},
				{"embeddings", [&provider]() { static_cast<void>(provider.embed({"text"}, "embed-model")); }}
			};
			for (const auto& [name, ask]: questions)
			{
				try
				{
					ask();
					fail("an error status must throw");
				}
				catch (const Poco::Net::HTTPException& exc)
				{
					assertEqual(status, exc.code());
					assertMessageEqual(name + " API error " + std::to_string(status) + ": " + CannedServer::CUT_TEXT, exc.message());
				}
			}
		}
	}
}


void OpenAIProviderTest::testLocalHostWithoutProxy()
{
	CannedServer server(SSE, textStream());
	Poco::Net::ServerSocket proxy(Poco::Net::SocketAddress("127.0.0.1", 0));
	const Poco::UInt16 proxyPort = proxy.address().port();
	OpenAIProvider::Params settings = params(server.baseUrl());
	settings.timeout = 2s;
	OpenAIProvider provider(settings,
		[proxyPort](const Poco::URI& uri)
		{
			auto pSession = std::make_unique<Poco::Net::HTTPClientSession>(uri.getHost(), uri.getPort());
			pSession->setProxy("127.0.0.1", proxyPort);
			return pSession;
		});
	Events events;
	Cancellation cancellation;
	assertEqual(std::string("Hello"), provider.chat(userRequest("Hi"), events.callback(), cancellation).text);
	// A connection to the proxy would wait in its backlog.
	assertFalse(proxy.poll(Poco::Timespan(0), Poco::Net::Socket::SELECT_READ));
}


void OpenAIProviderTest::setUp()
{
}


void OpenAIProviderTest::tearDown()
{
}


CppUnit::Test* OpenAIProviderTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("OpenAIProviderTest");

	CppUnit_addTest(pSuite, OpenAIProviderTest, testRequestBody);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testRequestIsWellFormed);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testNoTools);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testToolSchemaRoot);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testStreamedText);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testStreamedToolCalls);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testToolCallPieces);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testFinishWithoutDone);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testCutStream);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testErrorInStream);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testHttpErrors);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testMalformedArguments);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testMalformedCallInTurn);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testResultsWithoutIds);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testNothingToKeep);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testAppendToolResult);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testListModels);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testEmbeddings);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testEmbeddingsAsServersSendThem);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testEmbeddingsInParts);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testCancelEmbeddings);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testCancelReceivedEmbeddings);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testMalformedEmbeddings);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testManyValues);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testCancelBeforeHeaders);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testCancelDuringStream);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testCancelDuringErrorText);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testAnswerSize);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testAnswerSizeOfPieces);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testAnswerSizeOfInputs);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testCutErrorText);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testRefusal);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testContentFilter);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testRequestMembersAndHeaders);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testCutByLength);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testArgumentsAsTheyCame);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testArgumentsAsValues);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testReasoningGoesBack);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testReasoningDetailsGoBack);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testToolCallMembersGoBack);
	CppUnit_addTest(pSuite, OpenAIProviderTest, testLocalHostWithoutProxy);

	return pSuite;
}
