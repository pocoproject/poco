//
// OpenAIResponsesProviderTest.cpp
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "OpenAIResponsesProviderTest.h"
#include "CannedServer.h"
#include "WaitingSession.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/AI/OpenAIResponsesProvider.h"
#include "Poco/AI/AgentLoop.h"
#include "Poco/AI/Cancellation.h"
#include "Poco/AI/LLMProvider.h"
#include "Poco/AI/SessionFactory.h"
#include "Poco/AI/ToolRegistry.h"
#include "Poco/AI/MCP/RequestContext.h"
#include "Poco/AI/MCP/Tool.h"
#include "Poco/AI/MCP/ToolResult.h"
#include "Poco/JSON/Object.h"
#include "Poco/JSON/Array.h"
#include "Poco/JSON/Parser.h"
#include "Poco/JSON/Stringifier.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/Net/HTTPClientSession.h"
#include "Poco/Net/HTTPRequest.h"
#include "Poco/Net/NetException.h"
#include "Poco/Event.h"
#include "Poco/Thread.h"
#include "Poco/Timestamp.h"
#include "Poco/Exception.h"
#include <chrono>
#include <cstddef>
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


	// Output items, with the members OpenAI sends.
	const std::string REASONING(R"({"type":"reasoning","id":"rs_1","summary":[],"content":[],"encrypted_content":"gAAA"})");
	const std::string PARIS(R"({"type":"function_call","id":"fc_1","call_id":"call_1","name":"weather","arguments":"{\"city\": \"Paris\"}","status":"completed"})");
	const std::string ROME(R"({"type":"function_call","id":"fc_2","call_id":"call_2","name":"weather","arguments":"{\"city\": \"Rome\"}","status":"completed"})");


	[[nodiscard]] std::string message(const std::string& text, const std::string& phase = "final_answer", const std::string& status = "completed")
	{
		return R"({"type":"message","id":"msg_1","role":"assistant","status":")" + status + R"(","content":[{"type":"output_text","text":")" + text + R"(","annotations":[],"logprobs":[]}],"phase":")" + phase + R"("})";
	}


	[[nodiscard]] std::string event(const std::string& type, const std::string& members)
	{
		return "event: " + type + "\ndata: {\"type\":\"" + type + "\"," + members + "}\n\n";
	}


	[[nodiscard]] std::string textDelta(const std::string& text, int index = 0)
	{
		return event("response.output_text.delta", R"("item_id":"msg_1","output_index":)" + std::to_string(index) + R"(,"content_index":0,"delta":")" + text + R"(","logprobs":[],"obfuscation":"x")");
	}


	[[nodiscard]] std::string itemsDone(const std::vector<std::string>& items)
	{
		std::string stream;
		for (const std::string& item: items) stream += event("response.output_item.done", "\"output_index\":" + std::to_string(&item - items.data()) + ",\"item\":" + item);
		return stream;
	}


	[[nodiscard]] std::string completed(const std::string& output = std::string())
	{
		return event("response.completed", R"("response":{"id":"resp_1","object":"response","status":"completed","incomplete_details":null,"output":[)" + output + R"(],"usage":{"input_tokens":11,"input_tokens_details":{"cached_tokens":3},"output_tokens":2,"output_tokens_details":{"reasoning_tokens":0},"total_tokens":13}})");
	}


	[[nodiscard]] std::string incomplete(const std::string& details)
	{
		return event("response.incomplete", R"("response":{"id":"resp_1","object":"response","status":"incomplete","incomplete_details":)" + details + R"(,"output":[],"usage":null})");
	}


	[[nodiscard]] std::string textStream()
	{
		return event("response.created", R"("sequence_number":0,"response":{"id":"resp_1","object":"response","status":"in_progress","output":[]})")
			+ event("response.output_item.added", R"("output_index":0,"item":{"type":"message","id":"msg_1","role":"assistant","status":"in_progress","content":[],"phase":"final_answer"})")
			+ event("response.content_part.added", R"("output_index":0,"content_index":0,"part":{"type":"output_text","text":"","annotations":[],"logprobs":[]})")
			+ textDelta("Hel") + textDelta("lo")
			+ event("response.output_text.done", R"("output_index":0,"content_index":0,"text":"Hello","logprobs":[])")
			+ itemsDone({message("Hello")}) + completed(message("Hello"));
	}


	[[nodiscard]] Object::Ptr parse(const std::string& json)
	{
		Poco::JSON::Parser parser;
		return parser.parse(json).extract<Object::Ptr>();
	}


	[[nodiscard]] std::string textOf(const Poco::Dynamic::Var& value)
	{
		std::ostringstream json;
		Poco::JSON::Stringifier::stringify(value, json);
		return json.str();
	}


	[[nodiscard]] std::string sorted(const std::string& json)
		/// The JSON text in one form, without white space and with the members
		/// of the objects in the order of their names.
	{
		Poco::JSON::Parser parser;
		return textOf(parser.parse(json));
	}


	[[nodiscard]] std::string turn(const std::string& output)
	{
		return R"({"object":"response","output":[)" + output + "]}";
	}


	[[nodiscard]] OpenAIResponsesProvider::Params params(const std::string& baseUrl, int maxTokens = 50)
	{
		OpenAIResponsesProvider::Params params;
		params.baseURI = Poco::URI(baseUrl);
		params.apiKey = "sk-test";
		params.model = "test-model";
		params.maxTokens = maxTokens;
		params.timeout = 30s;
		return params;
	}


	[[nodiscard]] ChatRequest userRequest(const std::string& text)
	{
		ChatRequest request;
		request.messages.add(parse(R"({"role":"user","content":")" + text + "\"}"));
		return request;
	}


	[[nodiscard]] Poco::AI::MCP::Tool weatherTool()
	{
		Poco::AI::MCP::Tool tool;
		tool.name = "weather";
		tool.description = "The weather of a city.";
		tool.inputSchema = parse(R"({"type":"object","properties":{"city":{"type":"string"}}})");
		return tool;
	}


	struct Events
		/// The events of a call.
	{
		[[nodiscard]] ContentEventCallback callback();
			/// The callback that keeps them.

		[[nodiscard]] std::string text() const;
			/// The text of all TEXT events.

		[[nodiscard]] std::string calls() const;
			/// The tool calls, each its id, its name and its input.

		[[nodiscard]] FailureCode failure() const;
			/// The code of the first FAILURE event, or NONE.

		std::vector<ContentEvent> events;
		Poco::Event textArrived;
			/// Set once a piece of text has arrived.
	};


	ContentEventCallback Events::callback()
	{
		return [this](const ContentEvent& event)
		{
			events.push_back(event);
			if (event.type == ContentEvent::Type::TEXT) textArrived.set();
		};
	}


	std::string Events::text() const
	{
		std::string all;
		for (const ContentEvent& event: events) if (event.type == ContentEvent::Type::TEXT) all += event.text;
		return all;
	}


	std::string Events::calls() const
	{
		std::string all;
		for (const ContentEvent& event: events)
		{
			if (event.type != ContentEvent::Type::TOOL_USE) continue;
			if (!all.empty()) all += ' ';
			all += event.toolCall.id + ":" + event.toolCall.name + textOf(event.toolCall.input);
		}
		return all;
	}


	FailureCode Events::failure() const
	{
		for (const ContentEvent& event: events) if (event.type == ContentEvent::Type::FAILURE) return event.code;
		return FailureCode::NONE;
	}


	struct Call
		/// One call of a provider, at a server that answers it with a stream.
	{
		Call() = delete;
		explicit Call(const std::string& stream, int maxTokens = 50);

		[[nodiscard]] std::string turn() const;
			/// The JSON text of the turn, empty for none.

		CannedServer server;
		OpenAIResponsesProvider provider;
		Cancellation cancellation;
		Events events;
		ChatResult result;
	};


	Call::Call(const std::string& stream, int maxTokens):
		server(SSE, stream),
		provider(params(server.baseUrl(), maxTokens)),
		result(provider.chat(userRequest("Weather?"), events.callback(), cancellation))
	{
	}


	std::string Call::turn() const
	{
		return result.assistantMessage == nullptr ? std::string() : textOf(result.assistantMessage);
	}


	class RefusedSession: public Poco::Net::HTTPClientSession
		/// A session to a server that nothing listens at.
	{
	public:
		using Poco::Net::HTTPClientSession::HTTPClientSession;

		std::ostream& sendRequest(Poco::Net::HTTPRequest& request) override;
	};


	std::ostream& RefusedSession::sendRequest(Poco::Net::HTTPRequest&)
	{
		throw Poco::Net::ConnectionRefusedException("192.0.2.1:443");
	}


	[[nodiscard]] CannedServer::Response refused(const std::string& text)
	{
		return CannedServer::makeResponse(400, "application/json", R"({"error":{"message":")" + text + R"(","type":"invalid_request_error"}})");
	}


	[[nodiscard]] CannedServer::Response answerOfModel(const std::string& requestBody)
		/// A model that calls the tool for two cities and then answers. It
		/// refuses what OpenAI refuses: an item it does not know, a call
		/// without a result, and a result without a call.
	{
		const Array::Ptr pInput = parse(requestBody)->getArray("input");
		std::vector<std::string> calls;
		std::vector<std::string> results;
		for (unsigned i = 0; i < pInput->size(); ++i)
		{
			const Object::Ptr pItem = pInput->getObject(i);
			const std::string type = pItem->optValue<std::string>("type", "");
			if (type == "function_call") calls.push_back(pItem->getValue<std::string>("call_id"));
			else if (type == "function_call_output") results.push_back(pItem->getValue<std::string>("call_id"));
			else if (type != "reasoning" && !pItem->has("role")) return refused("Invalid value: ''");
		}
		if (calls != results) return refused("No tool output found for function call");
		if (calls.empty()) return CannedServer::makeResponse(200, SSE, itemsDone({REASONING, PARIS, ROME}) + completed());
		return CannedServer::makeResponse(200, SSE, textStream());
	}
}


OpenAIResponsesProviderTest::OpenAIResponsesProviderTest(const std::string& name):
	CppUnit::TestCase(name)
{
}


OpenAIResponsesProviderTest::~OpenAIResponsesProviderTest() = default;


void OpenAIResponsesProviderTest::testRequestBody()
{
	CannedServer server(SSE, textStream());
	OpenAIResponsesProvider::Params settings = params(server.baseUrl());
	OpenAIResponsesProvider provider(settings);
	ChatRequest request = userRequest("Hi");
	request.systemPrompt = "Be brief.";
	request.tools.push_back(weatherTool());
	Cancellation cancellation;
	static_cast<void>(provider.chat(request, ContentEventCallback(), cancellation));
	assertEqual(std::string("/v1/responses"), server.path());
	assertEqual(std::string("Bearer sk-test"), server.header("Authorization"));
	assertEqual(SSE, server.header("Accept"));
	assertEqual(std::string("application/json"), server.header("Content-Type"));
	assertEqual(sorted(R"({
		"model": "test-model", "max_output_tokens": 50, "store": false, "stream": true,
		"input": [{"role": "system", "content": "Be brief."}, {"role": "user", "content": "Hi"}],
		"tools": [{"type": "function", "name": "weather", "description": "The weather of a city.", "strict": false,
			"parameters": {"type": "object", "properties": {"city": {"type": "string"}}}}]})"), sorted(server.request()));

	// The tools are sent as well when the model must not call them.
	settings.apiKey.clear();
	settings.maxTokens = 0;
	OpenAIResponsesProvider unlimited(settings);
	unlimited.setModel("other-model");
	assertEqual(std::string("other-model"), unlimited.getModel());
	request.systemPrompt.clear();
	request.toolChoice = ChatRequest::ToolChoice::NONE;
	static_cast<void>(unlimited.chat(request, ContentEventCallback(), cancellation));
	Object::Ptr pBody = parse(server.request());
	assertEqual(std::string("other-model"), pBody->getValue<std::string>("model"));
	assertEqual(std::string("none"), pBody->getValue<std::string>("tool_choice"));
	assertEqual(static_cast<std::size_t>(1), pBody->getArray("tools")->size());
	assertEqual(static_cast<std::size_t>(1), pBody->getArray("input")->size());
	assertTrue(!pBody->has("max_output_tokens"));
	assertTrue(!server.hasHeader("Authorization"));

	static_cast<void>(unlimited.chat(userRequest("Hi"), ContentEventCallback(), cancellation));
	pBody = parse(server.request());
	assertTrue(!pBody->has("tools") && !pBody->has("tool_choice"));
}


void OpenAIResponsesProviderTest::testToolSchemaRoot()
{
	// OpenAI refuses these at the root of a schema for some of its models: the
	// model reads them in the description.
	CannedServer server(SSE, textStream());
	OpenAIResponsesProvider provider(params(server.baseUrl()));
	for (const std::string keyword: {"oneOf", "anyOf", "allOf", "enum", "const", "not"})
	{
		ChatRequest request = userRequest("Hi");
		request.tools.push_back(weatherTool());
		request.tools[0].inputSchema = parse("{\"type\":\"object\",\"" + keyword + "\":[{\"required\":[\"city\"]}]}");
		Cancellation cancellation;
		static_cast<void>(provider.chat(request, ContentEventCallback(), cancellation));
		const Object::Ptr pTool = parse(server.request())->getArray("tools")->getObject(0);
		assertTrue(!pTool->getObject("parameters")->has(keyword));
		assertTrue(pTool->getObject("parameters")->isObject("properties"));
		assertTrue(pTool->getValue<std::string>("description").find("\"" + keyword + "\":[{\"required\":[\"city\"]}]") != std::string::npos);
	}
}


void OpenAIResponsesProviderTest::testRequestMembersAndHeaders()
{
	CannedServer server(SSE, textStream());
	OpenAIResponsesProvider::Params settings = params(server.baseUrl());
	settings.requestMembers = parse(R"({"reasoning":{"effort":"low"},"store":true})");
	settings.headers.set("OpenAI-Organization", "org-1");
	OpenAIResponsesProvider provider(settings);
	Cancellation cancellation;
	static_cast<void>(provider.chat(userRequest("Hi"), ContentEventCallback(), cancellation));
	const Object::Ptr pBody = parse(server.request());
	assertEqual(std::string("low"), pBody->getObject("reasoning")->getValue<std::string>("effort"));
	assertTrue(pBody->getValue<bool>("store"));
	assertEqual(std::string("org-1"), server.header("OpenAI-Organization"));

	for (const std::string name: {"model", "input", "max_output_tokens", "stream", "tools", "tool_choice", "previous_response_id", "conversation"})
	{
		settings.requestMembers = new Object;
		settings.requestMembers->set(name, "x");
		try
		{
			const OpenAIResponsesProvider refusing(settings);
			fail("the provider builds this member itself, or cannot work with it: " + name);
		}
		catch (const Poco::InvalidArgumentException&)
		{
		}
	}
}


void OpenAIResponsesProviderTest::testStreamedText()
{
	const Call call(textStream());
	assertEqual(std::string("Hello"), call.result.text);
	assertEqual(std::string("Hello"), call.events.text());
	assertEqual(static_cast<std::size_t>(2), call.events.events.size());
	assertTrue(call.result.stopReason == StopReason::END_TURN);
	assertEqual(std::string("completed"), call.result.stopDetail);
	assertTrue(call.result.toolCalls.empty());
	assertEqual(static_cast<Poco::UInt64>(11), call.result.usage.inputTokens);
	assertEqual(static_cast<Poco::UInt64>(2), call.result.usage.outputTokens);
	assertEqual(static_cast<Poco::UInt64>(3), call.result.usage.cachedInputTokens);
	assertEqual(turn(message("Hello")), call.turn());
}


void OpenAIResponsesProviderTest::testSeveralMessages()
{
	// Nothing in the text of a message says that another one follows it.
	const std::string remark = message("Let me see.", "commentary");
	const Call call(textDelta("Let me ") + textDelta("see.") + textDelta("Sun", 2) + textDelta("ny.", 2) + itemsDone({remark, REASONING, message("Sunny.")}) + completed());
	assertEqual(std::string("Let me see.\n\nSunny."), call.result.text);
	assertEqual(call.result.text, call.events.text());
	assertEqual(turn(remark + "," + REASONING + "," + message("Sunny.")), call.turn());
}


void OpenAIResponsesProviderTest::testToolCalls()
{
	Call call(itemsDone({REASONING, PARIS, ROME}) + completed());
	assertTrue(call.result.stopReason == StopReason::TOOL_USE);
	assertTrue(call.result.text.empty());
	assertEqual(std::string(R"(call_1:weather{"city":"Paris"} call_2:weather{"city":"Rome"})"), call.events.calls());
	assertEqual(static_cast<std::size_t>(2), call.result.toolCalls.size());
	assertEqual(std::string("call_2"), call.result.toolCalls[1].id);
	assertEqual(turn(REASONING + "," + PARIS + "," + ROME), call.turn());

	// The items of the turn go back one by one, also after a host has stored
	// the conversation as JSON text.
	ChatRequest request = userRequest("Weather?");
	request.messages.add(parse(call.turn()));
	call.provider.appendToolResult(request.messages, "call_1", Poco::AI::MCP::ToolResult().addText("sunny"));
	call.provider.appendToolResult(request.messages, "call_2", Poco::AI::MCP::ToolResult::error("no such city"));
	static_cast<void>(call.provider.chat(request, ContentEventCallback(), call.cancellation));
	const std::string expected = R"([{"role":"user","content":"Weather?"},)" + REASONING + "," + PARIS + "," + ROME
		+ R"(,{"type":"function_call_output","call_id":"call_1","output":"sunny"},{"type":"function_call_output","call_id":"call_2","output":"no such city"}])";
	assertEqual(sorted(expected), textOf(parse(call.server.request())->getArray("input")));
}


void OpenAIResponsesProviderTest::testArgumentsAsValue()
{
	// An object in place of its JSON text is the input; no text is none.
	const Call object(itemsDone({R"({"type":"function_call","call_id":"call_1","name":"weather","arguments":{"city":"Paris"}})"}) + completed());
	assertEqual(std::string(R"(call_1:weather{"city":"Paris"})"), object.events.calls());
	const Call none(itemsDone({R"({"type":"function_call","call_id":"call_1","name":"weather","arguments":""})"}) + completed());
	assertEqual(std::string("call_1:weather{}"), none.events.calls());
	const Call array(itemsDone({R"({"type":"function_call","call_id":"call_1","name":"weather","arguments":["Paris"]})"}) + completed());
	assertTrue(array.result.toolCalls.empty());
	assertTrue(array.events.failure() == FailureCode::MALFORMED_TOOL_INPUT);
}


void OpenAIResponsesProviderTest::testMalformedToolCalls()
{
	// A call the model did not finish, or whose arguments are no object. The
	// tool does not run. The turn has the call with empty arguments, so that
	// the model can get an error as its result.
	const std::string emptied = R"({"type":"function_call","id":"fc_1","call_id":"call_1","name":"weather","arguments":"{}","status":"completed"})";
	const std::vector<std::string> malformed = {
		R"({"type":"function_call","id":"fc_1","call_id":"call_1","name":"weather","arguments":"[1,","status":"completed"})",
		R"({"type":"function_call","id":"fc_1","call_id":"call_1","name":"weather","arguments":"{\"city\": \"Pa","status":"incomplete"})",
		R"({"type":"function_call","id":"fc_1","call_id":"call_1","name":"weather","arguments":"","status":"incomplete"})"
	};
	for (const std::string& item: malformed)
	{
		const Call alone(itemsDone({REASONING, item}) + completed());
		assertTrue(alone.result.stopReason == StopReason::TOOL_USE);
		assertTrue(alone.events.failure() == FailureCode::MALFORMED_TOOL_INPUT);
		assertTrue(alone.result.toolCalls.empty());
		assertEqual(static_cast<std::size_t>(1), alone.result.malformedToolCalls.size());
		assertEqual(std::string("call_1"), alone.result.malformedToolCalls[0].id);
		assertEqual(static_cast<std::size_t>(0), alone.result.malformedToolCalls[0].input->size());
		assertEqual(turn(REASONING + "," + emptied), alone.turn());

		const Call beside(itemsDone({REASONING, item, ROME}) + completed());
		assertEqual(std::string(R"(call_2:weather{"city":"Rome"})"), beside.events.calls());
		assertEqual(turn(REASONING + "," + emptied + "," + ROME), beside.turn());
		assertEqual(static_cast<std::size_t>(0), beside.result.malformedToolCalls[0].index);
		assertEqual(static_cast<std::size_t>(1), beside.result.toolCalls[0].index);

		// The call of an answer that was cut is not kept.
		const Call cut(itemsDone({item}) + incomplete(R"({"reason":"max_output_tokens"})"));
		assertTrue(cut.result.stopReason == StopReason::MAX_TOKENS);
		assertTrue(cut.result.malformedToolCalls.empty());
		assertEqual(std::string(), cut.turn());
	}
}


void OpenAIResponsesProviderTest::testIncomplete()
{
	struct Case
	{
		const char* details;
		const char* stopDetail;
		StopReason stopReason;
	};
	constexpr Case CASES[] = {
		{R"({"reason":"max_output_tokens"})", "max_output_tokens", StopReason::MAX_TOKENS},
		{R"({"reason":"content_filter"})", "content_filter", StopReason::CONTENT_FILTER},
		{R"({"reason":"reasoning_deadline_exceeded"})", "reasoning_deadline_exceeded", StopReason::UNKNOWN},
		{"null", "incomplete", StopReason::UNKNOWN}
	};
	const std::string cut = message("Hel", "final_answer", "incomplete");
	for (const Case& c: CASES)
	{
		// The answer is kept as far as it came.
		const Call call(textDelta("Hel") + itemsDone({REASONING, cut}) + incomplete(c.details));
		assertTrue(call.result.stopReason == c.stopReason);
		assertEqual(std::string(c.stopDetail), call.result.stopDetail);
		assertTrue(call.events.failure() == FailureCode::NONE);
		assertEqual(turn(REASONING + "," + cut), call.turn());
	}

	// The limit may cut the reasoning, before any text.
	const Call silent(itemsDone({REASONING}) + incomplete(CASES[0].details));
	assertTrue(silent.result.stopReason == StopReason::MAX_TOKENS);
	assertTrue(silent.events.events.empty());
	assertEqual(turn(REASONING), silent.turn());

	// The agent loop answers the calls of such a turn, and runs none.
	const Call tools(itemsDone({PARIS}) + incomplete(CASES[0].details));
	assertTrue(tools.result.stopReason == StopReason::MAX_TOKENS);
	assertEqual(static_cast<std::size_t>(1), tools.result.toolCalls.size());
	assertEqual(turn(PARIS), tools.turn());

	// It would run those of an answer that stopped for an unknown reason.
	const Call unknown(itemsDone({REASONING, PARIS}) + incomplete("null"));
	assertTrue(unknown.result.stopReason == StopReason::UNKNOWN);
	assertTrue(unknown.result.toolCalls.empty() && unknown.events.events.empty());
	assertEqual(turn(REASONING), unknown.turn());

	// A server may say it only in the status of the response, or only with
	// the event.
	const std::string details(R"("incomplete_details":{"reason":"max_output_tokens"},"output":[]})");
	for (const std::string& end: {event("response.completed", R"("response":{"status":"incomplete",)" + details), event("response.incomplete", R"("response":{)" + details)})
	{
		const Call call(itemsDone({PARIS}) + end);
		assertTrue(call.result.stopReason == StopReason::MAX_TOKENS);
		assertEqual(std::string("max_output_tokens"), call.result.stopDetail);
	}

	// The server has aborted the answer: its call may lack a part.
	const Call aborted(itemsDone({message("Hel"), PARIS}) + event("response.completed", R"("response":{"status":"cancelled","incomplete_details":null,"output":[]})"));
	assertTrue(aborted.result.stopReason == StopReason::UNKNOWN);
	assertEqual(std::string("cancelled"), aborted.result.stopDetail);
	assertTrue(aborted.result.toolCalls.empty() && aborted.events.calls().empty());
	assertEqual(turn(message("Hel")), aborted.turn());

	// ollama does not say it at all, but for the tokens of the answer.
	const Call full(itemsDone({PARIS}) + completed(), 2);
	assertTrue(full.result.stopReason == StopReason::MAX_TOKENS);
	assertEqual(std::string("max_output_tokens"), full.result.stopDetail);
	const Call uncounted(itemsDone({message("Hello")}) + event("response.completed", R"("response":{"status":"completed","output":[]})"), 0);
	assertTrue(uncounted.result.stopReason == StopReason::END_TURN);
}


void OpenAIResponsesProviderTest::testEmptyAnswer()
{
	const Call call(completed());
	assertTrue(call.result.stopReason == StopReason::END_TURN);
	assertTrue(call.events.events.empty());
	assertTrue(call.result.text.empty());
	assertEqual(std::string(), call.turn());
}


void OpenAIResponsesProviderTest::testTextWithoutItems()
{
	// Pieces of text alone are an answer, but no item that could go back.
	const Call call(textDelta("Hel") + textDelta("lo") + completed());
	assertTrue(call.result.stopReason == StopReason::END_TURN);
	assertEqual(std::string("Hello"), call.result.text);
	assertEqual(std::string("Hello"), call.events.text());
	assertEqual(std::string(), call.turn());
}


void OpenAIResponsesProviderTest::testRefusal()
{
	const std::string refusal = R"({"type":"message","id":"msg_1","role":"assistant","status":"completed","content":[{"type":"refusal","refusal":"I can't help with that."}]})";
	const Call call(event("response.refusal.delta", R"("output_index":1,"content_index":0,"delta":"I can't help with that.")") + itemsDone({REASONING, refusal, PARIS}) + completed());
	assertTrue(call.result.stopReason == StopReason::REFUSAL);
	assertEqual(std::string("I can't help with that."), call.result.explanation);
	assertTrue(call.result.toolCalls.empty());
	assertEqual(std::string(), call.turn());
	assertTrue(call.events.events.empty());
}


void OpenAIResponsesProviderTest::testErrorInStream()
{
	struct Case
	{
		std::string stream;
		FailureCode code;
	};
	const auto failedWith = [](const std::string& error) { return event("response.failed", R"("response":{"id":"resp_1","object":"response","status":"failed","error":)" + error + R"(,"output":[]})"); };
	const std::vector<Case> cases = {
		// As OpenAI sends it, and as it documents it.
		{event("error", R"("error":{"message":"No tool output found","type":"invalid_request_error","param":"input","code":"validation_error"})"), FailureCode::REQUEST_REJECTED},
		{event("error", R"("code":"rate_limit_exceeded","message":"Rate limit reached","param":null)"), FailureCode::RATE_LIMITED},
		{event("error", R"("error":{"message":"Rate limit reached","type":"rate_limit_error","code":null})"), FailureCode::RATE_LIMITED},
		{failedWith(R"({"code":"slow_down","message":"Slow down"})"), FailureCode::RATE_LIMITED},
		{event("error", R"("error":{"message":"Overloaded","type":"service_unavailable_error","code":null})"), FailureCode::OVERLOADED},
		{failedWith(R"({"code":"server_is_overloaded","message":"Overloaded"})"), FailureCode::OVERLOADED},
		{event("error", R"("error":{"message":"No balance","type":"insufficient_quota","code":"credit_balance_exhausted"})"), FailureCode::QUOTA_EXCEEDED},
		{failedWith(R"({"code":"project_spend_limit_exceeded","message":"Spend limit"})"), FailureCode::QUOTA_EXCEEDED},
		{failedWith(R"({"code":"context_length_exceeded","message":"Your input exceeds the context window"})"), FailureCode::REQUEST_REJECTED},
		{failedWith(R"({"code":"invalid_prompt","message":"Your prompt was flagged"})"), FailureCode::REQUEST_REJECTED},
		{failedWith(R"({"code":"server_error","message":"The server had an error"})"), FailureCode::STREAM_ERROR},
		{failedWith("null"), FailureCode::STREAM_ERROR},
		// As other servers send it: only the status says it, or no type.
		{event("response.completed", R"("response":{"status":"failed","error":{"code":"rate_limit_exceeded","message":"Rate limit reached"},"output":[]})"), FailureCode::RATE_LIMITED},
		{"data: {\"error\":{\"message\":\"The cache is full\",\"type\":\"server_error\",\"code\":500}}\n\n", FailureCode::STREAM_ERROR}
	};
	for (const Case& c: cases)
	{
		const Call call(textDelta("Hel") + itemsDone({PARIS}) + c.stream);
		assertTrue(call.result.stopReason == StopReason::FAILURE);
		assertTrue(call.events.failure() == c.code);
		// No tool call of such an answer runs.
		assertTrue(call.result.toolCalls.empty() && call.events.calls().empty());
		assertEqual(std::string(), call.turn());
	}
	const Call call(cases[0].stream);
	assertEqual(std::string("OpenAI stream error: No tool output found"), call.events.events.back().text);
	const Call silent(event("error", R"("error":{"type":"server_error"})"));
	assertEqual(std::string(R"(OpenAI stream error: {"type":"server_error"})"), silent.events.events.back().text);
	assertEqual(std::string("OpenAI stream error: The cache is full"), Call(cases.back().stream).events.events.back().text);

	// Other data is passed over.
	assertTrue(Call("data: ping\n\ndata: {\"error\":null}\n\n" + textStream()).result.stopReason == StopReason::END_TURN);
}


void OpenAIResponsesProviderTest::testCutStream()
{
	// An event that cannot be read ends the answer too: it may be a call.
	for (const std::string& end: {std::string(), std::string("data: [DONE]\n\n"), event("response.completed", "\"response\":null"), "data: {\"type\":\n\n" + completed()})
	{
		const Call call(textDelta("Hel") + itemsDone({PARIS}) + end);
		assertTrue(call.result.stopReason == StopReason::FAILURE);
		assertTrue(call.events.failure() == FailureCode::STREAM_INTERRUPTED);
		assertTrue(call.result.toolCalls.empty() && call.events.calls().empty());
		assertEqual(std::string(), call.turn());
	}

	// An event over the size limit ends the answer as well.
	CannedServer server(SSE, textDelta("Hel") + textDelta(std::string(1000, 'x')) + completed());
	OpenAIResponsesProvider::Params settings = params(server.baseUrl());
	settings.maxResponseSize = 1000;
	OpenAIResponsesProvider provider(settings);
	Events events;
	Cancellation cancellation;
	assertTrue(provider.chat(userRequest("Hi"), events.callback(), cancellation).stopReason == StopReason::FAILURE);
	assertEqual(std::string("Hel"), events.text());
	assertTrue(events.failure() == FailureCode::STREAM_INTERRUPTED);
}


void OpenAIResponsesProviderTest::testAnswerSize()
{
	// A stream that never ends its answer fails once more is kept of it than a
	// response may have: bytes, or JSON values. What is not kept does not count.
	const auto call = [](const std::string& stream, std::size_t limit, Events& events)
	{
		CannedServer server(SSE, stream + completed());
		OpenAIResponsesProvider::Params settings = params(server.baseUrl());
		settings.maxResponseSize = limit;
		OpenAIResponsesProvider provider(settings);
		Cancellation cancellation;
		return provider.chat(userRequest("Hi"), events.callback(), cancellation).stopReason;
	};
	const std::string piece(40, 'x');
	std::string texts;
	std::string others;
	for (int i = 0; i < 100; ++i)
	{
		texts += textDelta(piece);
		others += event("response.reasoning_text.delta", "\"delta\":\"" + piece + "\"");
	}
	const std::string items = itemsDone(std::vector<std::string>(20, message(piece)));
	for (const std::string& stream: {texts, items})
	{
		Events complete;
		assertTrue(call(stream, 100000, complete) == StopReason::END_TURN);
		Events cut;
		assertTrue(call(stream, 1000, cut) == StopReason::FAILURE);
		assertTrue(cut.failure() == FailureCode::STREAM_INTERRUPTED);
		assertTrue(cut.text().size() <= 1000);
	}
	Events passed;
	assertTrue(call(others, 1000, passed) == StopReason::END_TURN);

	std::string zeros("[0");
	for (std::size_t i = 0; i < Poco::AI::MCP::DEFAULT_MAX_MESSAGE_VALUES/2; ++i) zeros += ",0";
	const std::string half = R"({"type":"reasoning","list":)" + zeros + "]}";
	Events one;
	assertTrue(call(itemsDone({half}), OpenAIResponsesProvider::DEFAULT_MAX_RESPONSE_SIZE, one) == StopReason::END_TURN);
	Events two;
	assertTrue(call(itemsDone({half, half}), OpenAIResponsesProvider::DEFAULT_MAX_RESPONSE_SIZE, two) == StopReason::FAILURE);
	assertTrue(two.failure() == FailureCode::STREAM_INTERRUPTED);
}


void OpenAIResponsesProviderTest::testAnswerSizeOfEvents()
{
	// The size of an answer does not depend on the events that bring it.
	const auto call = [](const std::string& stream, std::size_t limit, Events& events)
	{
		CannedServer server(SSE, stream);
		OpenAIResponsesProvider::Params settings = params(server.baseUrl());
		settings.maxResponseSize = limit;
		OpenAIResponsesProvider provider(settings);
		Cancellation cancellation;
		return provider.chat(userRequest("Hi"), events.callback(), cancellation).stopReason;
	};
	const auto smallestLimit = [&call](const std::string& stream)
	{
		std::size_t low = 0;
		std::size_t high = 5000;
		while (high - low > 1)
		{
			const std::size_t limit = (low + high)/2;
			Events events;
			if (call(stream, limit, events) == StopReason::FAILURE) low = limit;
			else high = limit;
		}
		return high;
	};
	const std::string half(225, 'x');
	const std::string item = message(half + half);
	const std::size_t size = smallestLimit(textDelta(half + half) + itemsDone({item}) + completed(item));
	assertTrue(size > 900 && size < 5000);
	assertEqual(size, smallestLimit(textDelta(half) + textDelta(half) + itemsDone({item}) + completed()));
	assertEqual(size, smallestLimit(textDelta(half + half) + completed(item)));
	assertEqual(size, smallestLimit(itemsDone({item}) + itemsDone({item}) + completed()));
	assertEqual(size, smallestLimit(completed(item)));

	// The empty line between two messages counts, before it is reported.
	const std::string messages = textDelta(half + half, 0) + textDelta(half + half, 1) + completed();
	Events complete;
	assertTrue(call(messages, 902, complete) == StopReason::END_TURN);
	assertEqual(static_cast<std::size_t>(902), complete.text().size());
	Events cut;
	assertTrue(call(messages, 901, cut) == StopReason::FAILURE);
	assertTrue(cut.failure() == FailureCode::STREAM_INTERRUPTED);
	assertEqual(half + half, cut.text());

	// So do numbers, with their digits.
	std::string numbers("[10000");
	for (int i = 10001; i < 10060; ++i) numbers += "," + std::to_string(i);
	const std::string list = R"({"type":"reasoning","list":)" + numbers + "]}";
	const std::string lists = itemsDone({list, list, list, list}) + completed();
	Events kept;
	assertTrue(call(lists, 1400, kept) == StopReason::END_TURN);
	Events tooMany;
	assertTrue(call(lists, 1200, tooMany) == StopReason::FAILURE);
	assertTrue(tooMany.failure() == FailureCode::STREAM_INTERRUPTED);
}


void OpenAIResponsesProviderTest::testAnswerSizeOfInputs()
{
	// The values in the arguments of all calls count together, and no call is
	// reported of an answer that has too many.
	std::string zeros("{\\\"list\\\":[0");
	for (std::size_t i = 0; i < Poco::AI::MCP::DEFAULT_MAX_MESSAGE_VALUES/2; ++i) zeros += ",0";
	zeros += "]}";
	const std::string call = R"({"type":"function_call","call_id":"call_1","name":"probe","arguments":")" + zeros + R"(","status":"completed"})";
	const std::vector<std::string> answers[] = {{call}, {call, call}};
	for (const std::vector<std::string>& calls: answers)
	{
		CannedServer server(SSE, itemsDone(calls) + completed());
		OpenAIResponsesProvider provider(params(server.baseUrl()));
		Events events;
		Cancellation cancellation;
		const ChatResult result = provider.chat(userRequest("Hi"), events.callback(), cancellation);
		assertEqual(static_cast<std::size_t>(1), events.events.size());
		if (calls.size() == 1)
		{
			assertTrue(result.stopReason == StopReason::TOOL_USE);
			assertEqual(static_cast<std::size_t>(1), result.toolCalls.size());
		}
		else
		{
			assertTrue(result.stopReason == StopReason::FAILURE);
			assertTrue(events.failure() == FailureCode::STREAM_INTERRUPTED);
		}
	}
}


void OpenAIResponsesProviderTest::testOpenStream()
{
	// The last event ends the answer, even if the server keeps the
	// connection open.
	CannedServer::Response response = CannedServer::makeResponse(200, SSE, textStream());
	response.pauseAt = response.body.size();
	response.body += "data: [DONE]\n\n";
	CannedServer server(response);
	OpenAIResponsesProvider provider(params(server.baseUrl()));
	Cancellation cancellation;
	assertTrue(provider.chat(userRequest("Hi"), ContentEventCallback(), cancellation).stopReason == StopReason::END_TURN);
}


void OpenAIResponsesProviderTest::testUnreachable()
{
	OpenAIResponsesProvider provider(params("http://192.0.2.1:443/v1"), [](const Poco::URI& uri)
	{
		return std::make_unique<RefusedSession>(uri.getHost(), uri.getPort());
	});
	Events events;
	Cancellation cancellation;
	try
	{
		static_cast<void>(provider.chat(userRequest("Hi"), events.callback(), cancellation));
		fail("a request that does not go out must throw");
	}
	catch (const Poco::Net::NetException&)
	{
	}
	assertTrue(events.events.empty());
}


void OpenAIResponsesProviderTest::testHttpErrors()
{
	struct Case
	{
		int status;
		std::string error;
		FailureCode code;
	};
	const Case cases[] = {
		{400, "unknown_parameter", FailureCode::REQUEST_REJECTED},
		{401, "invalid_api_key", FailureCode::UNAUTHENTICATED},
		{429, "rate_limit_exceeded", FailureCode::RATE_LIMITED},
		{429, "slow_down", FailureCode::RATE_LIMITED},
		{429, "credit_balance_exhausted", FailureCode::QUOTA_EXCEEDED},
		{429, "organization_spend_limit_exceeded", FailureCode::QUOTA_EXCEEDED},
		{429, "project_spend_limit_exceeded", FailureCode::QUOTA_EXCEEDED},
		{429, "api_key_spend_limit_exceeded", FailureCode::QUOTA_EXCEEDED},
		{429, "organization_usage_limit_exceeded", FailureCode::QUOTA_EXCEEDED},
		{503, "server_is_overloaded", FailureCode::OVERLOADED}
	};
	for (const Case& c: cases)
	{
		CannedServer::Response response = CannedServer::makeResponse(c.status, "application/json", R"({"error":{"message":"No.","type":"some_error","param":null,"code":")" + c.error + "\"}}");
		response.headers.emplace_back("retry-after-ms", "1500");
		response.headers.emplace_back("x-request-id", "req_abc");
		CannedServer server(response);
		OpenAIResponsesProvider provider(params(server.baseUrl()));
		Events events;
		Cancellation cancellation;
		assertTrue(provider.chat(userRequest("Hi"), events.callback(), cancellation).stopReason == StopReason::FAILURE);
		assertEqual(static_cast<std::size_t>(1), events.events.size());
		assertTrue(events.failure() == c.code);
		assertTrue(events.events[0].text.find(c.error) != std::string::npos);
		assertTrue(events.events[0].retryAfter == 1500ms);
		assertEqual(std::string("req_abc"), events.events[0].requestId);
	}
}


void OpenAIResponsesProviderTest::testWholeResponse()
{
	// A gateway in front of a model that does not stream sends no pieces.
	const Call last(completed(REASONING + "," + message("Hello") + "," + PARIS));
	assertEqual(std::string("Hello"), last.result.text);
	assertEqual(std::string("Hello"), last.events.text());
	assertEqual(std::string(R"(call_1:weather{"city":"Paris"})"), last.events.calls());
	assertEqual(turn(REASONING + "," + message("Hello") + "," + PARIS), last.turn());

	const Call items(itemsDone({message("Hello"), message("again")}) + completed());
	assertEqual(std::string("Hello\n\nagain"), items.events.text());

	// Another streams only a part, or gives all items the same index.
	const std::string all = message("Hello") + "," + PARIS + "," + ROME;
	for (const std::string& part: {itemsDone({message("Hello")}), itemsDone({message("Hello")}) + itemsDone({PARIS}) + itemsDone({ROME})})
	{
		const Call call(textDelta("Hello") + part + completed(all));
		assertEqual(std::string("Hello"), call.events.text());
		assertEqual(std::string(R"(call_1:weather{"city":"Paris"} call_2:weather{"city":"Rome"})"), call.events.calls());
		assertEqual(turn(all), call.turn());
	}

	// Nor does the order need the indexes.
	std::string unnumbered = itemsDone({REASONING, PARIS, ROME});
	for (const char* index: {"\"output_index\":0,", "\"output_index\":1,", "\"output_index\":2,"}) unnumbered.erase(unnumbered.find(index), 17);
	assertEqual(turn(REASONING + "," + PARIS + "," + ROME), Call(unnumbered + completed()).turn());
}


void OpenAIResponsesProviderTest::testAppendToolResult()
{
	const OpenAIResponsesProvider provider(params("http://127.0.0.1:1/v1"));
	const auto output = [this, &provider](const Poco::AI::MCP::ToolResult& result)
	{
		Array messages;
		provider.appendToolResult(messages, "call_1", result);
		assertEqual(static_cast<std::size_t>(1), messages.size());
		assertEqual(std::string("function_call_output"), messages.getObject(0)->getValue<std::string>("type"));
		assertEqual(std::string("call_1"), messages.getObject(0)->getValue<std::string>("call_id"));
		return textOf(messages.getObject(0)->get("output"));
	};
	assertEqual(std::string(R"("one\ntwo")"), output(Poco::AI::MCP::ToolResult().addText("one").addText("two")));
	assertEqual(std::string(R"("no such city")"), output(Poco::AI::MCP::ToolResult::error("no such city")));
	assertEqual(std::string(R"("")"), output(Poco::AI::MCP::ToolResult()));

	// The text names each image where it belongs.
	assertEqual(std::string(R"([{"type":"input_text","text":"A map:\n[image image/png, 4 bytes of base64]\nIn colour:\n[image image/jpeg, 8 bytes of base64]"},)")
		+ R"({"type":"input_image","image_url":"data:image/png;base64,AAAA"},{"type":"input_image","image_url":"data:image/jpeg;base64,AAAABBBB"}])",
		output(Poco::AI::MCP::ToolResult().addText("A map:").addImage("AAAA", "image/png").addText("In colour:").addImage("AAAABBBB", "image/jpeg")));
	assertEqual(std::string(R"([{"type":"input_text","text":"[image image/png, 4 bytes of base64]\n{\"n\":1}"},{"type":"input_image","image_url":"data:image/png;base64,AAAA"}])"),
		output(Poco::AI::MCP::ToolResult().addImage("AAAA", "image/png").setStructuredContent(parse(R"({"n":1})"))));
	// An image without data is only named, and so is what is no image.
	assertEqual(std::string(R"("[image image/png, 0 bytes of base64]\n[audio audio/wav, 4 bytes of base64]")"),
		output(Poco::AI::MCP::ToolResult().addImage("", "image/png").addAudio("AAAA", "audio/wav")));
}


void OpenAIResponsesProviderTest::testAgentLoop()
{
	CannedServer server(answerOfModel);
	ToolRegistry registry;
	Poco::AI::MCP::Tool tool = weatherTool();
	tool.handler = [](const Object::Ptr& input, const Poco::AI::MCP::RequestContext&)
	{
		return Poco::AI::MCP::ToolResult().addText("sunny in " + input->getValue<std::string>("city"));
	};
	registry.registerTool(tool);
	AgentLoop loop(std::make_shared<OpenAIResponsesProvider>(params(server.baseUrl())), registry);
	Array conversation;
	for (int turns = 1; turns <= 2; ++turns)
	{
		conversation.add(parse(R"({"role":"user","content":"Weather?"})"));
		std::string text;
		std::string failure;
		loop.run(conversation, "Be brief.", [&text, &failure](const AgentEvent& event)
		{
			if (event.type == AgentEvent::Type::TEXT) text += event.content;
			else if (event.type == AgentEvent::Type::FAILURE) failure = event.content;
		});
		assertEqual(std::string(), failure);
		assertEqual(std::string("Hello"), text);
	}
	// Two calls of the model for the first turn, as it calls the tool.
	assertEqual(3, server.requests());
	const Array::Ptr pInput = parse(server.request())->getArray("input");
	assertEqual(static_cast<std::size_t>(9), pInput->size());
	assertEqual(std::string("sunny in Rome"), pInput->getObject(6)->getValue<std::string>("output"));
}


void OpenAIResponsesProviderTest::testCallbackEndsRun()
{
	// The callback cancels the run and throws, while the server is silent:
	// the call of the model ends, and run() passes the exception on.
	CannedServer::Response response = CannedServer::makeResponse(200, SSE, textStream());
	response.pauseAt = response.body.find(textDelta("lo"));
	CannedServer server(response);
	ToolRegistry registry;
	AgentLoop loop(std::make_shared<OpenAIResponsesProvider>(params(server.baseUrl())), registry);
	Array conversation;
	conversation.add(parse(R"({"role":"user","content":"Hi"})"));
	Cancellation cancellation;
	StopReason stopReason = StopReason::UNKNOWN;
	const Poco::Timestamp started;
	try
	{
		loop.run(conversation, "", [&cancellation, &stopReason](const AgentEvent& event)
		{
			stopReason = event.stopReason;
			if (event.type != AgentEvent::Type::TEXT) return;
			cancellation.cancel();
			throw Poco::IllegalStateException("nobody listens");
		}, cancellation);
		fail("the exception of the callback must reach the caller");
	}
	catch (const Poco::IllegalStateException&)
	{
	}
	assertTrue(started.elapsed() < MAX_END_TIME);
	assertTrue(stopReason == StopReason::CANCELLED);
	assertEqual(static_cast<std::size_t>(1), conversation.size());
}


void OpenAIResponsesProviderTest::testListModels()
{
	CannedServer server("application/json", R"({"object":"list","data":[{"id":"zeta"},{"id":"text-embedding-3"},{"id":"alpha"}]})");
	OpenAIResponsesProvider::Params settings = params(server.baseUrl());
	settings.headers.set("OpenAI-Organization", "org-1");
	int sessions = 0;
	const LLMProvider::SessionFactory factory = [&sessions](const Poco::URI& uri)
	{
		++sessions;
		return createClientSession(uri);
	};
	OpenAIResponsesProvider provider(settings, factory);
	Cancellation cancellation;
	assertTrue(provider.listModels(cancellation) == std::vector<std::string>({"alpha", "zeta"}));
	assertEqual(1, sessions);
	assertEqual(std::string("/v1/models"), server.path());
	assertEqual(std::string("Bearer sk-test"), server.header("Authorization"));
	assertEqual(std::string("org-1"), server.header("OpenAI-Organization"));

	settings.maxResponseSize = 20;
	OpenAIResponsesProvider limited(settings);
	try
	{
		static_cast<void>(limited.listModels(cancellation));
		fail("a listing over the limit must throw");
	}
	catch (const Poco::DataFormatException&)
	{
	}
}


void OpenAIResponsesProviderTest::testCancelBeforeHeaders()
{
	// The server is silent and keeps the connection: nothing but the cancel
	// ends the call.
	CannedServer::Response response;
	response.waitBeforeHeaders = true;
	response.keepConnection = true;
	CannedServer server(response);
	OpenAIResponsesProvider provider(params(server.baseUrl()));
	Cancellation cancellation;
	Events events;
	auto answer = std::async(std::launch::async, [&]() { return provider.chat(userRequest("Hi"), events.callback(), cancellation); });
	assertTrue(server.waitForRequest(MAX_WAIT_MILLISECONDS));
	const Poco::Timestamp cancelled;
	cancellation.cancel();
	assertTrue(answer.get().stopReason == StopReason::CANCELLED);
	assertTrue(cancelled.elapsed() < MAX_END_TIME);
	assertTrue(events.events.empty());

	// A call that is cancelled before it starts makes no request.
	assertTrue(provider.chat(userRequest("Hi"), ContentEventCallback(), cancellation).stopReason == StopReason::CANCELLED);
	assertEqual(1, server.requests());
}


void OpenAIResponsesProviderTest::testCancelDuringStream()
{
	// The stream stops after its first text and the server keeps the
	// connection; the cancel comes once the call waits for the rest.
	CannedServer::Response response = CannedServer::makeResponse(200, SSE, textStream());
	response.pauseAt = response.body.find(textDelta("lo"));
	response.keepConnection = true;
	CannedServer server(response);
	OpenAIResponsesProvider provider(params(server.baseUrl()));
	Cancellation cancellation;
	Events events;
	auto answer = std::async(std::launch::async, [&]() { return provider.chat(userRequest("Hi"), events.callback(), cancellation); });
	assertTrue(events.textArrived.tryWait(MAX_WAIT_MILLISECONDS));
	Poco::Thread::sleep(200);
	const Poco::Timestamp cancelled;
	cancellation.cancel();
	assertTrue(answer.get().stopReason == StopReason::CANCELLED);
	assertTrue(cancelled.elapsed() < MAX_END_TIME);
	assertEqual(std::string("Hel"), events.text());
	assertTrue(events.failure() == FailureCode::NONE);
}


void OpenAIResponsesProviderTest::testCancelDuringErrorText()
{
	// A part of the text of an error has arrived, and the call waits for the
	// rest: the cancel ends it, and nothing is reported as a failure.
	for (const int status: {500, 429})
	{
		CannedServer server(CannedServer::makeCutError(status));
		Poco::Event waiting;
		OpenAIResponsesProvider provider(params(server.baseUrl()), WaitingSession::factory([&waiting](WaitingSession&) { waiting.set(); }));
		Cancellation cancellation;
		Events events;
		auto answer = std::async(std::launch::async, [&]() { return provider.chat(userRequest("Hi"), events.callback(), cancellation); });
		assertTrue(waiting.tryWait(MAX_WAIT_MILLISECONDS));
		const Poco::Timestamp cancelled;
		cancellation.cancel();
		assertTrue(answer.get().stopReason == StopReason::CANCELLED);
		assertTrue(cancelled.elapsed() < MAX_END_TIME);
		assertTrue(events.events.empty());
	}
}


void OpenAIResponsesProviderTest::testCutErrorText()
{
	// The status tells what failed, also when the rest of the text does not
	// come: the server is silent, or the connection breaks.
	constexpr std::pair<int, FailureCode> ERRORS[] = {{500, FailureCode::SERVER_ERROR}, {429, FailureCode::RATE_LIMITED}};
	for (const auto& [status, code]: ERRORS)
	{
		CannedServer server(CannedServer::makeCutError(status));
		for (const auto end: {WaitingSession::timeOut, WaitingSession::breakOff})
		{
			OpenAIResponsesProvider provider(params(server.baseUrl()), WaitingSession::factory(end));
			Events events;
			Cancellation cancellation;
			assertTrue(provider.chat(userRequest("Hi"), events.callback(), cancellation).stopReason == StopReason::FAILURE);
			assertEqual(static_cast<std::size_t>(1), events.events.size());
			const ContentEvent& failure = events.events[0];
			assertTrue(failure.code == code);
			assertEqual("OpenAI API error " + std::to_string(status) + ": " + CannedServer::CUT_TEXT, failure.text);
			assertTrue(failure.retryAfter == 7s);
			assertEqual(std::string("req_123"), failure.requestId);
		}
	}
}


void OpenAIResponsesProviderTest::setUp()
{
}


void OpenAIResponsesProviderTest::tearDown()
{
}


CppUnit::Test* OpenAIResponsesProviderTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("OpenAIResponsesProviderTest");

	CppUnit_addTest(pSuite, OpenAIResponsesProviderTest, testRequestBody);
	CppUnit_addTest(pSuite, OpenAIResponsesProviderTest, testToolSchemaRoot);
	CppUnit_addTest(pSuite, OpenAIResponsesProviderTest, testRequestMembersAndHeaders);
	CppUnit_addTest(pSuite, OpenAIResponsesProviderTest, testStreamedText);
	CppUnit_addTest(pSuite, OpenAIResponsesProviderTest, testSeveralMessages);
	CppUnit_addTest(pSuite, OpenAIResponsesProviderTest, testToolCalls);
	CppUnit_addTest(pSuite, OpenAIResponsesProviderTest, testArgumentsAsValue);
	CppUnit_addTest(pSuite, OpenAIResponsesProviderTest, testMalformedToolCalls);
	CppUnit_addTest(pSuite, OpenAIResponsesProviderTest, testIncomplete);
	CppUnit_addTest(pSuite, OpenAIResponsesProviderTest, testEmptyAnswer);
	CppUnit_addTest(pSuite, OpenAIResponsesProviderTest, testTextWithoutItems);
	CppUnit_addTest(pSuite, OpenAIResponsesProviderTest, testRefusal);
	CppUnit_addTest(pSuite, OpenAIResponsesProviderTest, testErrorInStream);
	CppUnit_addTest(pSuite, OpenAIResponsesProviderTest, testCutStream);
	CppUnit_addTest(pSuite, OpenAIResponsesProviderTest, testAnswerSize);
	CppUnit_addTest(pSuite, OpenAIResponsesProviderTest, testAnswerSizeOfEvents);
	CppUnit_addTest(pSuite, OpenAIResponsesProviderTest, testAnswerSizeOfInputs);
	CppUnit_addTest(pSuite, OpenAIResponsesProviderTest, testOpenStream);
	CppUnit_addTest(pSuite, OpenAIResponsesProviderTest, testUnreachable);
	CppUnit_addTest(pSuite, OpenAIResponsesProviderTest, testHttpErrors);
	CppUnit_addTest(pSuite, OpenAIResponsesProviderTest, testWholeResponse);
	CppUnit_addTest(pSuite, OpenAIResponsesProviderTest, testAppendToolResult);
	CppUnit_addTest(pSuite, OpenAIResponsesProviderTest, testAgentLoop);
	CppUnit_addTest(pSuite, OpenAIResponsesProviderTest, testCallbackEndsRun);
	CppUnit_addTest(pSuite, OpenAIResponsesProviderTest, testListModels);
	CppUnit_addTest(pSuite, OpenAIResponsesProviderTest, testCancelBeforeHeaders);
	CppUnit_addTest(pSuite, OpenAIResponsesProviderTest, testCancelDuringStream);
	CppUnit_addTest(pSuite, OpenAIResponsesProviderTest, testCancelDuringErrorText);
	CppUnit_addTest(pSuite, OpenAIResponsesProviderTest, testCutErrorText);

	return pSuite;
}
