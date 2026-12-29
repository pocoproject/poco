//
// AgentLoopTest.cpp
//
// Copyright (c) 2025-2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "AgentLoopTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/AI/AgentLoop.h"
#include "Poco/AI/Cancellation.h"
#include "Poco/AI/LLMProvider.h"
#include "Poco/AI/ToolRegistry.h"
#include "Poco/AI/MCP/MCP.h"
#include "Poco/AI/MCP/RequestContext.h"
#include "Poco/AI/MCP/Resource.h"
#include "Poco/AI/MCP/Tool.h"
#include "Poco/AI/MCP/ToolResult.h"
#include "Poco/JSON/Object.h"
#include "Poco/JSON/Array.h"
#include "Poco/JSON/Parser.h"
#include "Poco/Bugcheck.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/UTF8Encoding.h"
#include "Poco/TextIterator.h"
#include "Poco/Timespan.h"
#include "Poco/Exception.h"
#include "Poco/Net/NetException.h"
#include <algorithm>
#include <cstddef>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>


using namespace Poco::AI;
using Poco::AI::MCP::ToolResult;
using Poco::JSON::Object;
using Poco::JSON::Array;
using ToolChoice = ChatRequest::ToolChoice;
using StopReason = ChatResult::StopReason;
using FailureCode = ContentEvent::FailureCode;


namespace
{
	struct Step
		/// What the scripted provider answers in one call.
	{
		std::string text;
		std::string moreText;
			/// A second piece of the text, in an event of its own.
		bool malformedCall = false;
			/// The model also calls a tool with malformed input: the provider
			/// reports the call and leaves it out of the answer.
		std::vector<std::string> toolNames;
		std::set<std::string> malformedNames;
			/// Those of toolNames that are called with malformed input. The
			/// provider reports the calls and keeps them in the answer.
		StopReason stopReason = StopReason::END_TURN;
		bool throwException = false;
			/// The provider cannot be reached.
		bool throwTimeout = false;
			/// The server does not answer in time.
		bool throwNumber = false;
			/// The provider throws something that is no std::exception.
		FailureCode errorCode = FailureCode::NONE;
		Usage usage;
		std::string stopDetail;
		std::string explanation;
	};


	[[nodiscard]] bool isTaken(const Poco::AI::MCP::ToolResult& result)
		/// Whether the model APIs take the result: they refuse an image
		/// without data, an error with an image, and an error without text.
	{
		for (const auto& block: result.content())
		{
			const Object::Ptr pBlock = block.extract<Object::Ptr>();
			if (pBlock->getValue<std::string>("type") != "image") continue;
			if (result.isError() || pBlock->getValue<std::string>("data").empty()) return false;
		}
		return !result.isError() || !toolResultText(result).empty();
	}


	class ScriptedProvider: public LLMProvider
		/// Answers each call with the next step of its script and keeps the
		/// requests it got. Refuses a request with a tool result the model
		/// APIs do not take. Its message format is a simple one of its own.
	{
	public:
		ScriptedProvider() = delete;
		explicit ScriptedProvider(std::vector<Step> script, Cancellation* pCancelAfterFirst = nullptr);

		void setModel(const std::string& model) override;
		[[nodiscard]] std::string getModel() const override;
		[[nodiscard]] ChatResult chat(const ChatRequest& request, const ContentEventCallback& onEvent, Cancellation& cancellation) override;
		void appendToolResult(Array& messages, const std::string& toolCallId, const Poco::AI::MCP::ToolResult& result) const override;

		std::vector<ChatRequest> requests;
		mutable std::vector<Poco::AI::MCP::ToolResult> results;
			/// The tool results as the model got them.
		mutable int failingResults = 0;
			/// How many of the next tool results appendToolResult() throws for.

	private:
		std::vector<Step> _script;
		Cancellation* _pCancelAfterFirst;
		std::size_t _round = 0;
		int _nextId = 0;
		std::string _model;
	};


	ScriptedProvider::ScriptedProvider(std::vector<Step> script, Cancellation* pCancelAfterFirst):
		_script(std::move(script)),
		_pCancelAfterFirst(pCancelAfterFirst)
	{
	}


	void ScriptedProvider::setModel(const std::string& model)
	{
		_model = model;
	}


	std::string ScriptedProvider::getModel() const
	{
		return _model;
	}


	ChatResult ScriptedProvider::chat(const ChatRequest& request, const ContentEventCallback& onEvent, Cancellation& cancellation)
	{
		requests.push_back(request);
		ChatResult result;
		if (cancellation.cancelled())
		{
			result.stopReason = StopReason::CANCELLED;
			return result;
		}
		if (_round >= _script.size())
		{
			result.stopReason = StopReason::END_TURN;
			return result;
		}
		const Step step = _script[_round++];
		if (step.throwException) throw Poco::Net::ConnectionRefusedException("connection refused");
		if (step.throwTimeout) throw Poco::TimeoutException("no answer in time");
		if (step.throwNumber) throw 42;
		const bool rejected = !std::all_of(results.begin(), results.end(), isTaken);
		if (rejected || step.errorCode != FailureCode::NONE)
		{
			ContentEvent event;
			event.type = ContentEvent::Type::FAILURE;
			event.code = rejected ? FailureCode::REQUEST_REJECTED : step.errorCode;
			event.text = "scripted error";
			onEvent(event);
			result.stopReason = StopReason::FAILURE;
			return result;
		}
		if (!step.text.empty())
		{
			ContentEvent event;
			event.text = step.text;
			onEvent(event);
			result.text = step.text;
		}
		if (!step.moreText.empty())
		{
			ContentEvent event;
			event.text = step.moreText;
			onEvent(event);
			result.text += step.moreText;
		}
		if (step.malformedCall)
		{
			ContentEvent event;
			event.type = ContentEvent::Type::FAILURE;
			event.code = FailureCode::MALFORMED_TOOL_INPUT;
			event.text = "malformed input";
			onEvent(event);
		}
		Array::Ptr pCalls = new Array;
		for (const std::string& name: step.toolNames)
		{
			const bool malformed = step.malformedNames.contains(name);
			ToolCall call;
			call.id = (malformed ? "malformed-" : "call-") + std::to_string(++_nextId);
			call.name = name;
			call.input = new Object;
			call.index = pCalls->size();
			pCalls->add(call.id);
			if (malformed)
			{
				ContentEvent event;
				event.type = ContentEvent::Type::FAILURE;
				event.code = FailureCode::MALFORMED_TOOL_INPUT;
				event.text = "malformed input";
				onEvent(event);
				result.malformedToolCalls.push_back(call);
				continue;
			}
			call.input->set("arg", name);
			result.toolCalls.push_back(call);
		}
		result.stopReason = step.stopReason;
		result.usage = step.usage;
		result.stopDetail = step.stopDetail;
		result.explanation = step.explanation;
		result.assistantMessage = new Object;
		result.assistantMessage->set("role", "assistant");
		result.assistantMessage->set("text", step.text);
		result.assistantMessage->set("calls", pCalls);
		if (_pCancelAfterFirst != nullptr) _pCancelAfterFirst->cancel();
		return result;
	}


	void ScriptedProvider::appendToolResult(Array& messages, const std::string& toolCallId, const Poco::AI::MCP::ToolResult& result) const
	{
		if (failingResults > 0)
		{
			--failingResults;
			throw Poco::RuntimeException("the result cannot be appended");
		}
		Object::Ptr pMessage = new Object;
		pMessage->set("role", "tool");
		pMessage->set("id", toolCallId);
		pMessage->set("text", toolResultText(result));
		pMessage->set("error", result.isError());
		messages.add(pMessage);
		results.push_back(result);
	}


	struct Recorder
	{
		std::vector<AgentEvent> events;

		[[nodiscard]] AgentLoop::EventCallback callback();
		[[nodiscard]] int count(AgentEvent::Type type) const;
		[[nodiscard]] const AgentEvent* first(AgentEvent::Type type) const;
		[[nodiscard]] const AgentEvent& event(AgentEvent::Type type) const;
			/// The first event of that type. Throws if there is none, which
			/// fails the test.
	};


	AgentLoop::EventCallback Recorder::callback()
	{
		return [this](const AgentEvent& event) { events.push_back(event); };
	}


	int Recorder::count(AgentEvent::Type type) const
	{
		int n = 0;
		for (const AgentEvent& event: events)
		{
			if (event.type == type) ++n;
		}
		return n;
	}


	const AgentEvent* Recorder::first(AgentEvent::Type type) const
	{
		for (const AgentEvent& event: events)
		{
			if (event.type == type) return &event;
		}
		return nullptr;
	}


	const AgentEvent& Recorder::event(AgentEvent::Type type) const
	{
		const AgentEvent* pEvent = first(type);
		poco_check_ptr(pEvent);
		return *pEvent;
	}


	[[nodiscard]] Step text(const std::string& value)
	{
		Step step;
		step.text = value;
		return step;
	}


	[[nodiscard]] Step tools(const std::vector<std::string>& names)
	{
		Step step;
		step.toolNames = names;
		step.stopReason = StopReason::TOOL_USE;
		return step;
	}


	[[nodiscard]] Array userTurn(const std::string& message)
	{
		Array conversation;
		Object::Ptr pMessage = new Object;
		pMessage->set("role", "user");
		pMessage->set("text", message);
		conversation.add(pMessage);
		return conversation;
	}


	void registerEcho(ToolRegistry& registry, const std::string& name, int* pRuns = nullptr)
	{
		registry.registerTool(name, "Echoes its input.", nullptr, [name, pRuns](const Object::Ptr& pInput)
		{
			if (pRuns != nullptr) ++*pRuns;
			return name + ":" + pInput->optValue<std::string>("arg", "");
		});
	}


	[[nodiscard]] bool isAnswered(const Array& conversation)
		/// Whether each turn of the model is followed by the results of its tool
		/// calls, in their order.
	{
		std::vector<std::string> called;
		std::vector<std::string> answered;
		for (const auto& entry: conversation)
		{
			const Object::Ptr pTurn = entry.extract<Object::Ptr>();
			if (pTurn->has("calls"))
			{
				if (answered != called) return false;
				for (const auto& id: *pTurn->getArray("calls")) called.push_back(id.toString());
			}
			if (pTurn->getValue<std::string>("role") == "tool") answered.push_back(pTurn->getValue<std::string>("id"));
		}
		return answered == called;
	}


	void registerResult(ToolRegistry& registry, const std::string& name, const Poco::AI::MCP::ToolResult& result)
		/// Registers a tool that gives result.
	{
		Poco::AI::MCP::Tool tool;
		tool.name = name;
		tool.handler = [result](const Object::Ptr&, const Poco::AI::MCP::RequestContext&) { return result; };
		registry.registerTool(tool);
	}


	[[nodiscard]] std::string typeOf(const Poco::AI::MCP::ToolResult& result, unsigned index)
	{
		return result.content().getObject(index)->getValue<std::string>("type");
	}


	[[nodiscard]] std::string textOf(const Poco::AI::MCP::ToolResult& result, unsigned index)
	{
		return result.content().getObject(index)->getValue<std::string>("text");
	}


	[[nodiscard]] std::string passedBack(const std::vector<std::string>& texts, const std::string& structured, std::size_t maxSize)
		/// The text the model gets of a tool result with the text blocks texts
		/// and structured content, given as JSON text, when a result is
		/// limited to maxSize bytes.
	{
		ToolResult result;
		for (const std::string& block: texts) result.addText(block);
		result.setStructuredContent(Poco::JSON::Parser().parse(structured));
		ToolRegistry registry;
		registerResult(registry, "tool", result);
		auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{tools({"tool"}), text("ok")});
		AgentLoop loop(pProvider, registry);
		loop.setMaxToolResultSize(maxSize);
		Array conversation = userTurn("go");
		loop.run(conversation, "", AgentLoop::EventCallback());
		return toolResultText(pProvider->results[0]);
	}


	[[nodiscard]] bool isValidUTF8(const std::string& text)
	{
		Poco::UTF8Encoding utf8;
		Poco::TextIterator it(text, utf8);
		Poco::TextIterator end(text);
		for (; it != end; ++it)
		{
			if (*it < 0) return false;
		}
		return true;
	}
}


AgentLoopTest::AgentLoopTest(const std::string& name):
	CppUnit::TestCase(name)
{
}


AgentLoopTest::~AgentLoopTest() = default;


void AgentLoopTest::testTextOnly()
{
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{text("Hello")});
	ToolRegistry registry;
	AgentLoop loop(pProvider, registry);
	Array conversation = userTurn("hi");
	Recorder recorder;
	loop.run(conversation, "system", recorder.callback());

	assertEqual(1, recorder.count(AgentEvent::Type::TEXT));
	assertEqual(std::string("Hello"), recorder.event(AgentEvent::Type::TEXT).content);
	assertTrue(recorder.events.back().type == AgentEvent::Type::DONE);
	// The model's turn is appended to the conversation.
	assertEqual(2u, static_cast<unsigned>(conversation.size()));
	assertEqual(std::string("assistant"), conversation.getObject(1)->getValue<std::string>("role"));
	assertEqual(std::string("system"), pProvider->requests[0].systemPrompt);
}


void AgentLoopTest::testToolRound()
{
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{tools({"echo"}), text("Done")});
	ToolRegistry registry;
	int runs = 0;
	registerEcho(registry, "echo", &runs);
	AgentLoop loop(pProvider, registry);
	Array conversation = userTurn("go");
	Recorder recorder;
	loop.run(conversation, "", recorder.callback());

	assertEqual(1, runs);
	assertEqual(1, recorder.count(AgentEvent::Type::TOOL_CALL));
	assertEqual(std::string("{\"arg\":\"echo\"}"), recorder.event(AgentEvent::Type::TOOL_CALL).toolInput);
	const AgentEvent* pResult = recorder.first(AgentEvent::Type::TOOL_RESULT);
	assertTrue(pResult != nullptr);
	assertEqual(std::string("echo:echo"), pResult->content);
	assertTrue(!pResult->toolError);
	assertTrue(recorder.events.back().type == AgentEvent::Type::DONE);
	// user, assistant with the call, tool result, assistant with the answer
	assertEqual(4u, static_cast<unsigned>(conversation.size()));
	assertEqual(std::string("tool"), conversation.getObject(2)->getValue<std::string>("role"));
	assertEqual(std::string("Done"), conversation.getObject(3)->getValue<std::string>("text"));
	// The second call sees the tool result.
	assertEqual(3u, static_cast<unsigned>(pProvider->requests[1].messages.size()));
}


void AgentLoopTest::testDoneOnEveryExit()
{
	Step failing;
	failing.throwException = true;
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{tools({"echo"}), failing});
	ToolRegistry registry;
	registerEcho(registry, "echo");
	AgentLoop loop(pProvider, registry);
	Array conversation = userTurn("go");
	Recorder recorder;
	loop.run(conversation, "", recorder.callback());

	const AgentEvent* pError = recorder.first(AgentEvent::Type::FAILURE);
	assertTrue(pError != nullptr);
	assertTrue(pError->code == FailureCode::PROVIDER_FAILED);
	assertTrue(pError->content.find("connection refused") != std::string::npos);
	assertEqual(1, recorder.count(AgentEvent::Type::DONE));
	assertTrue(recorder.events.back().type == AgentEvent::Type::DONE);
}


void AgentLoopTest::testNoAnswer()
{
	// A call that throws something else than a network failure, also what is
	// no std::exception, got no answer, e.g. in time: the provider was
	// reached.
	Step timeout;
	timeout.throwTimeout = true;
	Step number;
	number.throwNumber = true;
	const std::pair<Step, std::string> cases[] = {{timeout, "no answer in time"}, {number, "unknown exception"}};
	for (const auto& [step, expected]: cases)
	{
		auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{step});
		ToolRegistry registry;
		AgentLoop loop(pProvider, registry);
		Array conversation = userTurn("go");
		Recorder recorder;
		loop.run(conversation, "", recorder.callback());
		const AgentEvent* pError = recorder.first(AgentEvent::Type::FAILURE);
		assertTrue(pError != nullptr);
		assertTrue(pError->code == FailureCode::NO_ANSWER);
		assertTrue(pError->content.find(expected) != std::string::npos);
		assertTrue(recorder.events.back().type == AgentEvent::Type::DONE);
		assertTrue(recorder.events.back().stopReason == StopReason::FAILURE);
	}
}


void AgentLoopTest::testProviderError()
{
	Step error;
	error.errorCode = FailureCode::RATE_LIMITED;
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{error, text("never")});
	ToolRegistry registry;
	AgentLoop loop(pProvider, registry);
	Array conversation = userTurn("go");
	Recorder recorder;
	loop.run(conversation, "", recorder.callback());

	assertTrue(recorder.event(AgentEvent::Type::FAILURE).code == FailureCode::RATE_LIMITED);
	assertEqual(1u, static_cast<unsigned>(pProvider->requests.size()));
	assertEqual(1u, static_cast<unsigned>(conversation.size()));
	assertTrue(recorder.events.back().type == AgentEvent::Type::DONE);
}


void AgentLoopTest::testCancelled()
{
	// A token cancelled before the run: no call, and DONE.
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{text("never")});
	ToolRegistry registry;
	AgentLoop loop(pProvider, registry);
	Array conversation = userTurn("go");
	Recorder recorder;
	Cancellation cancellation;
	cancellation.cancel();
	loop.run(conversation, "", recorder.callback(), cancellation);
	assertEqual(0u, static_cast<unsigned>(pProvider->requests.size()));
	assertEqual(0, recorder.count(AgentEvent::Type::FAILURE));
	assertEqual(1, recorder.count(AgentEvent::Type::DONE));
}


void AgentLoopTest::testCancelDuringTools()
{
	// The run is cancelled once the model has asked for two tools: neither
	// runs, both get a result, so that the conversation stays valid. Some
	// servers say "stop" beside tool calls.
	for (const StopReason stopReason: {StopReason::TOOL_USE, StopReason::END_TURN})
	{
		Cancellation cancellation;
		Step calls = tools({"echo", "echo"});
		calls.stopReason = stopReason;
		auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{calls, text("never")}, &cancellation);
		ToolRegistry registry;
		int runs = 0;
		registerEcho(registry, "echo", &runs);
		AgentLoop loop(pProvider, registry);
		Array conversation = userTurn("go");
		Recorder recorder;
		loop.run(conversation, "", recorder.callback(), cancellation);

		assertEqual(0, runs);
		assertEqual(1u, static_cast<unsigned>(pProvider->requests.size()));
		assertEqual(4u, static_cast<unsigned>(conversation.size()));
		assertTrue(conversation.getObject(2)->getValue<bool>("error"));
		assertTrue(conversation.getObject(3)->getValue<bool>("error"));
		// Every call is reported, with its result.
		assertEqual(2, recorder.count(AgentEvent::Type::TOOL_CALL));
		assertEqual(2, recorder.count(AgentEvent::Type::TOOL_RESULT));
		assertEqual(1, recorder.count(AgentEvent::Type::DONE));
		assertTrue(recorder.events.back().stopReason == StopReason::CANCELLED);
	}
}


void AgentLoopTest::testToolResultWellFormed()
{
	// A byte of another encoding becomes a character of three bytes, so that
	// the text reaches the limit of 20000 bytes at 6666 of them.
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{tools({"latin"}), text("ok")});
	ToolRegistry registry;
	registry.registerTool("latin", "", nullptr, [](const Object::Ptr&)
	{
		return std::string(10000, '\xE9');
	});
	AgentLoop loop(pProvider, registry);
	Array conversation = userTurn("go");
	Recorder recorder;
	loop.run(conversation, "", recorder.callback());

	std::string expected;
	for (int i = 0; i < 6666; ++i) expected += "\xEF\xBF\xBD";
	assertEqual(expected + "\n...(truncated)", conversation.getObject(2)->getValue<std::string>("text"));
	assertEqual(expected + "\n...(truncated)", recorder.event(AgentEvent::Type::TOOL_RESULT).content);
}


void AgentLoopTest::testToolResultCutAtCharacter()
{
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{tools({"long"}), text("ok")});
	ToolRegistry registry;
	// 19999 ASCII bytes and then a two-byte character across the limit.
	registry.registerTool("long", "", nullptr, [](const Object::Ptr&)
	{
		return std::string(19999, 'a') + "\xC3\xA9" + "tail";
	});
	AgentLoop loop(pProvider, registry);
	Array conversation = userTurn("go");
	Recorder recorder;
	loop.run(conversation, "", recorder.callback());

	const std::string reported = recorder.event(AgentEvent::Type::TOOL_RESULT).content;
	assertTrue(isValidUTF8(reported));
	assertEqual(std::string(19999, 'a') + "\n...(truncated)", reported);
	const std::string passed = conversation.getObject(2)->getValue<std::string>("text");
	assertEqual(reported, passed);

	// Within the limit nothing is cut.
	auto pShort = std::make_shared<ScriptedProvider>(std::vector<Step>{tools({"long"}), text("ok")});
	AgentLoop wide(pShort, registry);
	wide.setMaxToolResultSize(30000);
	assertEqual(static_cast<std::size_t>(30000), wide.getMaxToolResultSize());
	Array other = userTurn("go");
	Recorder wideRecorder;
	wide.run(other, "", wideRecorder.callback());
	assertEqual(std::string(19999, 'a') + "\xC3\xA9" + "tail", wideRecorder.event(AgentEvent::Type::TOOL_RESULT).content);
}


void AgentLoopTest::testFinalRound()
{
	// The model keeps calling tools: after two rounds one more call, with tool
	// choice none, asks for text; a tool call in it is not run.
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{tools({"echo"}), tools({"echo"}), tools({"echo"})});
	ToolRegistry registry;
	int runs = 0;
	registerEcho(registry, "echo", &runs);
	AgentLoop loop(pProvider, registry, 2);
	Array conversation = userTurn("go");
	Recorder recorder;
	loop.run(conversation, "", recorder.callback());

	assertEqual(2, runs);
	assertEqual(3u, static_cast<unsigned>(pProvider->requests.size()));
	assertTrue(pProvider->requests[0].toolChoice == ToolChoice::AUTO);
	assertTrue(pProvider->requests[1].toolChoice == ToolChoice::AUTO);
	assertTrue(pProvider->requests[2].toolChoice == ToolChoice::NONE);
	// The final call sends the same tools.
	assertEqual(1u, static_cast<unsigned>(pProvider->requests[2].tools.size()));
	const AgentEvent* pError = recorder.first(AgentEvent::Type::FAILURE);
	assertTrue(pError != nullptr && pError->code == FailureCode::ROUND_LIMIT);
	assertEqual(3, recorder.count(AgentEvent::Type::TOOL_CALL));
	assertEqual(3, recorder.count(AgentEvent::Type::TOOL_RESULT));
	// The call of the final round has a result too.
	const Object::Ptr pLast = conversation.getObject(static_cast<unsigned>(conversation.size() - 1));
	assertEqual(std::string("tool"), pLast->getValue<std::string>("role"));
	assertTrue(pLast->getValue<bool>("error"));
	assertTrue(recorder.events.back().type == AgentEvent::Type::DONE);
}


void AgentLoopTest::testToolsUnchangedAcrossRounds()
{
	ToolRegistry registry;
	registerEcho(registry, "echo");
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{tools({"adder"}), text("ok")});
	// The tool registers another tool while the run is on.
	registry.registerTool("adder", "", nullptr, [&registry](const Object::Ptr&)
	{
		registerEcho(registry, "late");
		return std::string("added");
	});
	AgentLoop loop(pProvider, registry);
	Array conversation = userTurn("go");
	loop.run(conversation, "", AgentLoop::EventCallback());
	assertEqual(2u, static_cast<unsigned>(pProvider->requests[0].tools.size()));
	assertEqual(2u, static_cast<unsigned>(pProvider->requests[1].tools.size()));
	assertEqual(3u, static_cast<unsigned>(registry.size()));
}


void AgentLoopTest::testApprover()
{
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{tools({"safe", "risky"}), text("ok")});
	ToolRegistry registry;
	int safeRuns = 0;
	int riskyRuns = 0;
	registerEcho(registry, "safe", &safeRuns);
	Poco::AI::MCP::Tool risky;
	risky.name = "risky";
	risky.annotations = new Object;
	risky.annotations->set("destructiveHint", true);
	risky.handler = [&riskyRuns](const Object::Ptr&, const Poco::AI::MCP::RequestContext&)
	{
		++riskyRuns;
		return Poco::AI::MCP::ToolResult();
	};
	registry.registerTool(risky);
	AgentLoop loop(pProvider, registry);
	loop.setApprover([](const ToolCall&, const Poco::AI::MCP::Tool& tool)
	{
		return tool.annotations == nullptr || !tool.annotations->optValue<bool>("destructiveHint", false);
	});
	Array conversation = userTurn("go");
	Recorder recorder;
	loop.run(conversation, "", recorder.callback());

	assertEqual(1, safeRuns);
	assertEqual(0, riskyRuns);
	assertEqual(std::string("The tool call was refused."), conversation.getObject(3)->getValue<std::string>("text"));
	assertTrue(conversation.getObject(3)->getValue<bool>("error"));
}


void AgentLoopTest::testRequestContext()
{
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{tools({"who"}), text("ok")});
	ToolRegistry registry;
	std::string seen;
	Poco::AI::MCP::Tool who;
	who.name = "who";
	who.handler = [&seen](const Object::Ptr&, const Poco::AI::MCP::RequestContext& context)
	{
		seen = context.identity.principal;
		return Poco::AI::MCP::ToolResult();
	};
	registry.registerTool(who);
	AgentLoop loop(pProvider, registry);
	Poco::AI::MCP::RequestContext context;
	context.identity.principal = "alice";
	loop.setRequestContext(context);
	Array conversation = userTurn("go");
	loop.run(conversation, "", AgentLoop::EventCallback());
	assertEqual(std::string("alice"), seen);

	// A tool may ask cancelled() itself; besides the run's Cancellation it
	// asks what the given context asks.
	auto pAgain = std::make_shared<ScriptedProvider>(std::vector<Step>{tools({"asks"}), text("ok")});
	bool askedCancelled = false;
	Poco::AI::MCP::Tool asks;
	asks.name = "asks";
	asks.handler = [&askedCancelled](const Object::Ptr&, const Poco::AI::MCP::RequestContext& callContext)
	{
		askedCancelled = callContext.cancelled();
		return Poco::AI::MCP::ToolResult();
	};
	ToolRegistry asking;
	asking.registerTool(asks);
	AgentLoop askingLoop(pAgain, asking);
	Poco::AI::MCP::RequestContext cancelling;
	cancelling.cancelled = []() { return true; };
	askingLoop.setRequestContext(cancelling);
	Array again = userTurn("go");
	askingLoop.run(again, "", AgentLoop::EventCallback());
	assertTrue(askedCancelled);
}


void AgentLoopTest::testUnknownTool()
{
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{tools({"nope"}), text("ok")});
	ToolRegistry registry;
	AgentLoop loop(pProvider, registry);
	Array conversation = userTurn("go");
	Recorder recorder;
	loop.run(conversation, "", recorder.callback());
	const AgentEvent* pResult = recorder.first(AgentEvent::Type::TOOL_RESULT);
	assertTrue(pResult != nullptr);
	assertTrue(pResult->toolError);
	assertTrue(pResult->content.find("Unknown tool: nope") != std::string::npos);
}


void AgentLoopTest::testCutByTokenLimit()
{
	// The token limit cut the turn: its tool call may have lost input, so it
	// does not run, gets an error result, and the run ends.
	Step cut = tools({"echo"});
	cut.stopReason = StopReason::MAX_TOKENS;
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{cut, text("never")});
	ToolRegistry registry;
	int runs = 0;
	registerEcho(registry, "echo", &runs);
	AgentLoop loop(pProvider, registry);
	Array conversation = userTurn("go");
	Recorder recorder;
	loop.run(conversation, "", recorder.callback());

	assertEqual(0, runs);
	assertEqual(1u, static_cast<unsigned>(pProvider->requests.size()));
	assertEqual(3u, static_cast<unsigned>(conversation.size()));
	assertTrue(conversation.getObject(2)->getValue<bool>("error"));
	assertTrue(conversation.getObject(2)->getValue<std::string>("text").find("token limit") != std::string::npos);
	assertEqual(1, recorder.count(AgentEvent::Type::TOOL_CALL));
	assertTrue(recorder.events.back().type == AgentEvent::Type::DONE);
	assertTrue(recorder.events.back().stopReason == StopReason::MAX_TOKENS);
}


void AgentLoopTest::testCutByFilterOrStopSequence()
{
	// Whatever cut an answer, no tool call of it runs, each gets an error
	// result that says why, and the run ends.
	const std::vector<std::pair<StopReason, std::string>> cuts =
	{
		{StopReason::CONTENT_FILTER, "a content filter"},
		{StopReason::STOP_SEQUENCE, "a stop sequence"}
	};
	for (const auto& [stopReason, name]: cuts)
	{
		Step cut = tools({"echo", "echo"});
		cut.stopReason = stopReason;
		auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{cut, text("never")});
		ToolRegistry registry;
		int runs = 0;
		registerEcho(registry, "echo", &runs);
		AgentLoop loop(pProvider, registry);
		Array conversation = userTurn("go");
		Recorder recorder;
		loop.run(conversation, "", recorder.callback());

		assertEqual(0, runs);
		assertEqual(1u, static_cast<unsigned>(pProvider->requests.size()));
		assertEqual(2u, static_cast<unsigned>(pProvider->results.size()));
		for (const ToolResult& result: pProvider->results)
		{
			assertTrue(result.isError());
			assertTrue(textOf(result, 0).find(name) != std::string::npos);
		}
		assertTrue(recorder.events.back().type == AgentEvent::Type::DONE);
		assertTrue(recorder.events.back().stopReason == stopReason);
	}
}


void AgentLoopTest::testOtherStopReasonWithTools()
{
	// Compatible servers may say that the model has finished its answer, or
	// nothing, when it calls tools: the calls run. In the final round they do
	// not, and the run has no complete answer.
	for (const StopReason stopReason: {StopReason::END_TURN, StopReason::UNKNOWN})
	{
		Step calls = tools({"echo"});
		calls.stopReason = stopReason;
		auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{calls, text("ok")});
		ToolRegistry registry;
		int runs = 0;
		registerEcho(registry, "echo", &runs);
		AgentLoop loop(pProvider, registry);
		Array conversation = userTurn("go");
		loop.run(conversation, "", AgentLoop::EventCallback());
		assertEqual(1, runs);
		assertEqual(2u, static_cast<unsigned>(pProvider->requests.size()));

		AgentLoop oneRound(std::make_shared<ScriptedProvider>(std::vector<Step>{calls, calls}), registry, 1);
		Array other = userTurn("go");
		Recorder recorder;
		oneRound.run(other, "", recorder.callback());
		assertEqual(2, runs);
		assertTrue(recorder.events.back().type == AgentEvent::Type::DONE);
		assertTrue(recorder.events.back().stopReason == StopReason::TOOL_USE);
	}
}


void AgentLoopTest::testMalformedToolCalls()
{
	// A tool call with malformed input is a failure event. The call beside it
	// runs; an answer that has no other call ends the run.
	Step mixed = tools({"one"});
	mixed.malformedCall = true;
	Step malformed = tools({});
	malformed.malformedCall = true;
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{mixed, malformed, text("not asked for")});
	int runs = 0;
	ToolRegistry registry;
	registerEcho(registry, "one", &runs);
	AgentLoop loop(pProvider, registry);
	Array conversation = userTurn("go");
	Recorder recorder;
	loop.run(conversation, "", recorder.callback());

	assertEqual(1, runs);
	assertEqual(static_cast<std::size_t>(2), pProvider->requests.size());
	assertEqual(2, recorder.count(AgentEvent::Type::FAILURE));
	assertTrue(recorder.event(AgentEvent::Type::FAILURE).code == FailureCode::MALFORMED_TOOL_INPUT);
	assertEqual(0, recorder.count(AgentEvent::Type::TEXT));
	assertTrue(recorder.events.back().type == AgentEvent::Type::DONE);
	assertTrue(recorder.events.back().stopReason == StopReason::TOOL_USE);
}


void AgentLoopTest::testResultByPosition()
{
	// The members keep their places: an application may initialize a result
	// by position.
	const ChatResult result{StopReason::REFUSAL, "refusal", {}, "", {}, "declined", nullptr, {}};
	assertEqual(std::string("declined"), result.explanation);
	assertTrue(result.assistantMessage == nullptr);
}


void AgentLoopTest::testMalformedToolCallAnswered()
{
	// The model gets an error as the result of a call with malformed input,
	// and calls the tool again. The results of an answer come in the order of
	// its calls, wherever the malformed one is.
	Step malformed = tools({"bad"});
	malformed.malformedNames = {"bad"};
	Step mixed = tools({"one", "bad", "one"});
	mixed.malformedNames = {"bad"};
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{malformed, mixed, text("done")});
	int runs = 0;
	ToolRegistry registry;
	registerEcho(registry, "one", &runs);
	AgentLoop loop(pProvider, registry);
	Array conversation = userTurn("go");
	Recorder recorder;
	loop.run(conversation, "", recorder.callback());

	assertEqual(2, runs);
	assertEqual(static_cast<std::size_t>(3), pProvider->requests.size());
	assertEqual(2, recorder.count(AgentEvent::Type::FAILURE));
	assertEqual(2, recorder.count(AgentEvent::Type::TOOL_CALL));
	assertEqual(2, recorder.count(AgentEvent::Type::TOOL_RESULT));
	assertTrue(recorder.events.back().stopReason == StopReason::END_TURN);
	assertTrue(isAnswered(conversation));
	const std::vector<ToolResult>& results = pProvider->results;
	assertEqual(static_cast<std::size_t>(4), results.size());
	for (const std::size_t i: {0, 2})
	{
		assertTrue(results[i].isError());
		assertEqual(std::string("The tool was not run: its input was not a valid JSON object."), toolResultText(results[i]));
	}
	for (const std::size_t i: {1, 3}) assertEqual(std::string("one:one"), toolResultText(results[i]));
}


void AgentLoopTest::testMalformedToolCallCut()
{
	// The error for a malformed call has the size limit of every result.
	Step step = tools({"bad", "unknown"});
	step.malformedNames = {"bad"};
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{step, text("done")});
	ToolRegistry registry;
	AgentLoop loop(pProvider, registry);
	loop.setMaxToolResultSize(8);
	Array conversation = userTurn("go");
	loop.run(conversation, "", AgentLoop::EventCallback());
	assertEqual(static_cast<std::size_t>(2), pProvider->results.size());
	assertEqual(std::string("The tool"), textOf(pProvider->results[0], 0));
	assertEqual(std::string("Unknown "), textOf(pProvider->results[1], 0));
	assertEqual(textOf(pProvider->results[1], 1), textOf(pProvider->results[0], 1));
}


void AgentLoopTest::testMalformedToolCallAfterFailure()
{
	// A run that ends with an exception leaves no call without its result:
	// when the result of a malformed call cannot be appended at first, and
	// when the callback throws before the loop gets to that call.
	for (const bool byProvider: {true, false})
	{
		Step step = byProvider ? tools({"bad", "one"}) : tools({"one", "bad"});
		step.malformedNames = {"bad"};
		auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{step, text("never")});
		if (byProvider) pProvider->failingResults = 1;
		ToolRegistry registry;
		registerEcho(registry, "one");
		AgentLoop loop(pProvider, registry);
		Array conversation = userTurn("go");
		try
		{
			loop.run(conversation, "", [](const AgentEvent& event)
			{
				if (event.type == AgentEvent::Type::TOOL_RESULT) throw Poco::IllegalStateException("callback failed");
			});
			fail("the exception must reach the caller");
		}
		catch (const Poco::RuntimeException&)
		{
			assertTrue(byProvider);
		}
		catch (const Poco::IllegalStateException&)
		{
			assertTrue(!byProvider);
		}
		assertEqual(static_cast<std::size_t>(2), pProvider->results.size());
		assertTrue(isAnswered(conversation));
	}
}


void AgentLoopTest::testMalformedToolCallsLimited()
{
	// A model that never gets its input right is not asked for ever.
	Step malformed = tools({"bad"});
	malformed.malformedNames = {"bad"};
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>(10, malformed));
	ToolRegistry registry;
	AgentLoop loop(pProvider, registry, 2);
	Array conversation = userTurn("go");
	Recorder recorder;
	loop.run(conversation, "", recorder.callback());

	assertEqual(static_cast<std::size_t>(3), pProvider->requests.size());
	assertTrue(pProvider->requests.back().toolChoice == ToolChoice::NONE);
	assertEqual(static_cast<std::size_t>(3), pProvider->results.size());
	assertTrue(recorder.events.back().type == AgentEvent::Type::DONE);
	assertTrue(recorder.events.back().stopReason == StopReason::TOOL_USE);
}


void AgentLoopTest::testToolAddedDuringRun()
{
	// A tool registered while the run is on is not one of the run's tools:
	// a call of it is an unknown tool, and its handler does not run, so
	// that an approver that refuses it cannot be passed by.
	ToolRegistry registry;
	int lateRuns = 0;
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{tools({"adder"}), tools({"late"}), text("ok")});
	registry.registerTool("adder", "", nullptr, [&registry, &lateRuns](const Object::Ptr&)
	{
		registerEcho(registry, "late", &lateRuns);
		return std::string("added");
	});
	AgentLoop loop(pProvider, registry);
	std::vector<std::string> asked;
	loop.setApprover([&asked](const ToolCall& call, const Poco::AI::MCP::Tool&)
	{
		asked.push_back(call.name);
		return call.name != "late";
	});
	Array conversation = userTurn("go");
	loop.run(conversation, "", AgentLoop::EventCallback());
	assertEqual(0, lateRuns);
	assertTrue(pProvider->results[1].isError());
	assertEqual(std::string("Unknown tool: late"), textOf(pProvider->results[1], 0));
	assertEqual(1u, static_cast<unsigned>(asked.size()));
	assertEqual(std::string("adder"), asked[0]);
}


void AgentLoopTest::testToolReplacedDuringRun()
{
	// A tool registered anew while the run is on keeps, for the run, the
	// handler the run took at its start, the one the approver approves.
	ToolRegistry registry;
	int oldRuns = 0;
	int newRuns = 0;
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{tools({"replacer"}), tools({"second"}), text("ok")});
	registerEcho(registry, "second", &oldRuns);
	registry.registerTool("replacer", "", nullptr, [&registry, &newRuns](const Object::Ptr&)
	{
		registerEcho(registry, "second", &newRuns);
		return std::string("replaced");
	});
	AgentLoop loop(pProvider, registry);
	std::vector<std::string> asked;
	loop.setApprover([&asked](const ToolCall& call, const Poco::AI::MCP::Tool&)
	{
		asked.push_back(call.name);
		return true;
	});
	Array conversation = userTurn("go");
	loop.run(conversation, "", AgentLoop::EventCallback());
	assertEqual(1, oldRuns);
	assertEqual(0, newRuns);
	assertTrue(asked == std::vector<std::string>({"replacer", "second"}));
}


void AgentLoopTest::testApproverThrows()
{
	// An approver that throws refuses the call.
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{tools({"echo"}), text("ok")});
	ToolRegistry registry;
	int runs = 0;
	registerEcho(registry, "echo", &runs);
	AgentLoop loop(pProvider, registry);
	loop.setApprover([](const ToolCall&, const Poco::AI::MCP::Tool&) -> bool
	{
		throw Poco::RuntimeException("no decision");
	});
	Array conversation = userTurn("go");
	Recorder recorder;
	loop.run(conversation, "", recorder.callback());
	assertEqual(0, runs);
	assertEqual(std::string("The tool call was refused."), textOf(pProvider->results[0], 0));
	assertTrue(recorder.events.back().type == AgentEvent::Type::DONE);
}


void AgentLoopTest::testCancelWhileApproving()
{
	// The run is cancelled while the approver decides on the first of two
	// calls, which it then allows: neither call runs, and the run ends.
	Cancellation cancellation;
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{tools({"echo", "echo"}), text("never")});
	ToolRegistry registry;
	int runs = 0;
	registerEcho(registry, "echo", &runs);
	AgentLoop loop(pProvider, registry);
	int asked = 0;
	loop.setApprover([&cancellation, &asked](const ToolCall&, const Poco::AI::MCP::Tool&)
	{
		++asked;
		cancellation.cancel();
		return true;
	});
	Array conversation = userTurn("go");
	Recorder recorder;
	loop.run(conversation, "", recorder.callback(), cancellation);

	assertEqual(1, asked);
	assertEqual(0, runs);
	assertEqual(1u, static_cast<unsigned>(pProvider->requests.size()));
	assertEqual(std::string("The tool was not run: the run was cancelled."), textOf(pProvider->results[0], 0));
	assertEqual(std::string("The tool was not run: the run was cancelled."), textOf(pProvider->results[1], 0));
	assertEqual(2, recorder.count(AgentEvent::Type::TOOL_RESULT));
	assertTrue(recorder.events.back().stopReason == StopReason::CANCELLED);
}


void AgentLoopTest::testCallbackThrows()
{
	// The callback throws on the first of two results: run() passes the
	// exception on, yet both calls have their result in the conversation,
	// each before its event, and DONE was delivered.
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{tools({"echo", "echo"}), text("never")});
	ToolRegistry registry;
	int runs = 0;
	registerEcho(registry, "echo", &runs);
	AgentLoop loop(pProvider, registry);
	Array conversation = userTurn("go");
	std::vector<AgentEvent::Type> seen;
	std::size_t sizeAtResult = 0;
	try
	{
		loop.run(conversation, "", [&](const AgentEvent& event)
		{
			seen.push_back(event.type);
			if (event.type == AgentEvent::Type::TOOL_RESULT)
			{
				sizeAtResult = conversation.size();
				throw Poco::IllegalStateException("callback failed");
			}
		});
		fail("the exception of the callback must reach the caller");
	}
	catch (const Poco::IllegalStateException&)
	{
	}
	assertEqual(1, runs);
	assertEqual(static_cast<std::size_t>(3), sizeAtResult);
	assertEqual(4u, static_cast<unsigned>(conversation.size()));
	assertTrue(!conversation.getObject(2)->getValue<bool>("error"));
	assertTrue(conversation.getObject(3)->getValue<bool>("error"));
	assertEqual(1u, static_cast<unsigned>(pProvider->requests.size()));
	assertTrue(seen.back() == AgentEvent::Type::DONE);
}


void AgentLoopTest::testCallbackCancelsAndThrows()
{
	// The callback cancels the run and throws, on the tool call: DONE says
	// that the run was cancelled.
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{tools({"echo"}), text("never")});
	ToolRegistry registry;
	int runs = 0;
	registerEcho(registry, "echo", &runs);
	AgentLoop loop(pProvider, registry);
	Array conversation = userTurn("go");
	Cancellation cancellation;
	AgentEvent last;
	try
	{
		loop.run(conversation, "", [&cancellation, &last](const AgentEvent& event)
		{
			last = event;
			if (event.type != AgentEvent::Type::TOOL_CALL) return;
			cancellation.cancel();
			throw Poco::IllegalStateException("callback failed");
		}, cancellation);
		fail("the exception of the callback must reach the caller");
	}
	catch (const Poco::IllegalStateException&)
	{
	}
	assertEqual(0, runs);
	assertTrue(last.type == AgentEvent::Type::DONE);
	assertTrue(last.stopReason == StopReason::CANCELLED);
}


void AgentLoopTest::testCallbackThrowsDuringCall()
{
	// The callback throws on the first piece of text: no event of the call
	// follows, the tool of the answer does not run and its turn is not kept,
	// and run() passes the exception on after DONE, which tells of the call.
	Step step = tools({"echo"});
	step.text = "first";
	step.moreText = "second";
	step.usage.outputTokens = 5;
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{step, text("never")});
	ToolRegistry registry;
	int runs = 0;
	registerEcho(registry, "echo", &runs);
	AgentLoop loop(pProvider, registry);
	Array conversation = userTurn("go");
	std::vector<AgentEvent> seen;
	try
	{
		loop.run(conversation, "", [&](const AgentEvent& event)
		{
			seen.push_back(event);
			if (event.type == AgentEvent::Type::TEXT) throw Poco::IllegalStateException("callback failed");
		});
		fail("the exception of the callback must reach the caller");
	}
	catch (const Poco::IllegalStateException&)
	{
	}
	assertEqual(2u, static_cast<unsigned>(seen.size()));
	assertEqual(std::string("first"), seen[0].content);
	assertTrue(seen[1].type == AgentEvent::Type::DONE);
	assertTrue(seen[1].stopReason == StopReason::TOOL_USE);
	assertEqual(static_cast<Poco::UInt64>(5), seen[1].usage.outputTokens);
	assertEqual(0, runs);
	assertEqual(1u, static_cast<unsigned>(conversation.size()));
	assertEqual(1u, static_cast<unsigned>(pProvider->requests.size()));
}


void AgentLoopTest::testCallbackThrowsAtRoundLimit()
{
	// The callback throws on the failure of the round limit: the tool calls
	// of the final answer still get their results, so that the conversation
	// stays one the API takes.
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{tools({"echo"}), tools({"echo", "echo"})});
	ToolRegistry registry;
	int runs = 0;
	registerEcho(registry, "echo", &runs);
	AgentLoop loop(pProvider, registry, 1);
	Array conversation = userTurn("go");
	try
	{
		loop.run(conversation, "", [](const AgentEvent& event)
		{
			if (event.type == AgentEvent::Type::FAILURE && event.code == FailureCode::ROUND_LIMIT)
			{
				throw Poco::IllegalStateException("callback failed");
			}
		});
		fail("the exception of the callback must reach the caller");
	}
	catch (const Poco::IllegalStateException&)
	{
	}
	assertEqual(1, runs);
	// user, call, result, final call with two tool calls, and their results
	assertEqual(6u, static_cast<unsigned>(conversation.size()));
	assertTrue(conversation.getObject(4)->getValue<bool>("error"));
	assertTrue(conversation.getObject(5)->getValue<bool>("error"));
}


void AgentLoopTest::testResultLimits()
{
	// Each kind of block has its limit: images of the types the APIs take
	// stay whole up to the image limit, other media and binary resources are
	// named, text is cut, structured content stays while it fits.
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{tools({"media", "big"}), text("ok")});
	ToolRegistry registry;
	Poco::AI::MCP::Tool media;
	media.name = "media";
	media.handler = [](const Object::Ptr&, const Poco::AI::MCP::RequestContext&)
	{
		Poco::AI::MCP::ResourceContents notes;
		notes.uri = "file:///notes.txt";
		notes.text = "notes";
		Poco::AI::MCP::ResourceContents blob;
		blob.uri = "file:///data.bin";
		blob.mimeType = "application/octet-stream";
		blob.blob = "AAAA";
		// A block that a tool builds itself can hold its resource by value.
		Object::Ptr pNotes = new Object;
		pNotes->set("type", "resource");
		pNotes->set("resource", *notes.toObject());
		Poco::AI::MCP::ToolResult result;
		result.addImage("aW1n", "image/png")
			.addImage(std::string(100, 'A'), "image/png")
			.addImage("Qk0=", "image/bmp")
			.addAudio("YXU=", "audio/wav")
			.addContent(pNotes)
			.addResource(blob)
			.addResourceLink("file:///report.pdf", "report");
		result.setStructuredContent(Poco::Dynamic::Var(std::string("fits")));
		return result;
	};
	registry.registerTool(media);
	Poco::AI::MCP::Tool big;
	big.name = "big";
	big.handler = [](const Object::Ptr&, const Poco::AI::MCP::RequestContext&)
	{
		Poco::AI::MCP::ToolResult result;
		result.addText(std::string(500, 'x'));
		result.setStructuredContent(Poco::Dynamic::Var(std::string(500, 'y')));
		return result;
	};
	registry.registerTool(big);
	AgentLoop loop(pProvider, registry);
	loop.setMaxImageSize(50);
	assertEqual(static_cast<std::size_t>(50), loop.getMaxImageSize());
	loop.setMaxToolResultSize(400);
	Array conversation = userTurn("go");
	loop.run(conversation, "", AgentLoop::EventCallback());

	const Poco::AI::MCP::ToolResult& first = pProvider->results[0];
	assertEqual(7u, static_cast<unsigned>(first.content().size()));
	assertEqual(std::string("image"), typeOf(first, 0));
	assertEqual(std::string("[image image/png of 100 bytes left out]"), textOf(first, 1));
	assertEqual(std::string("[image image/bmp of 4 bytes left out]"), textOf(first, 2));
	assertEqual(std::string("[audio audio/wav of 4 bytes left out]"), textOf(first, 3));
	assertEqual(std::string("notes"), textOf(first, 4));
	assertEqual(std::string("[resource file:///data.bin application/octet-stream of 4 bytes left out]"), textOf(first, 5));
	assertEqual(std::string("resource_link"), typeOf(first, 6));
	assertEqual(std::string("fits"), first.structuredContent().convert<std::string>());

	// The text is cut to the limit; the structured content no longer fits.
	const Poco::AI::MCP::ToolResult& second = pProvider->results[1];
	assertEqual(3u, static_cast<unsigned>(second.content().size()));
	assertEqual(std::string(400, 'x'), textOf(second, 0));
	assertEqual(std::string("...(truncated)"), textOf(second, 1));
	assertEqual(std::string("[structured content of 502 bytes left out]"), textOf(second, 2));
	assertTrue(second.structuredContent().isEmpty());
}


void AgentLoopTest::testResultTotals()
{
	// The images of one result share the image limit, its resource links
	// count as text, and structured content that does not fit beside whole
	// text is named, without a mark of cut text.
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{tools({"images", "links", "structured"}), text("ok")});
	ToolRegistry registry;
	Poco::AI::MCP::Tool images;
	images.name = "images";
	images.handler = [](const Object::Ptr&, const Poco::AI::MCP::RequestContext&)
	{
		Poco::AI::MCP::ToolResult result;
		result.addImage(std::string(30, 'A'), "image/png")
			.addImage(std::string(30, 'B'), "image/png")
			.addImage(std::string(30, 'C'), "image/png")
			.addImage(std::string(20, 'D'), "image/png");
		return result;
	};
	registry.registerTool(images);
	Poco::AI::MCP::Tool links;
	links.name = "links";
	links.handler = [](const Object::Ptr&, const Poco::AI::MCP::RequestContext&)
	{
		Poco::AI::MCP::ToolResult result;
		result.addResourceLink("file:///a.txt", "a")
			.addResourceLink("file:///b.txt", std::string(300, 'b'));
		return result;
	};
	registry.registerTool(links);
	Poco::AI::MCP::Tool structured;
	structured.name = "structured";
	structured.handler = [](const Object::Ptr&, const Poco::AI::MCP::RequestContext&)
	{
		Poco::AI::MCP::ToolResult result;
		result.addText("whole");
		result.setStructuredContent(Poco::Dynamic::Var(std::string(300, 's')));
		return result;
	};
	registry.registerTool(structured);
	AgentLoop loop(pProvider, registry);
	loop.setMaxImageSize(50);
	loop.setMaxToolResultSize(200);
	Array conversation = userTurn("go");
	loop.run(conversation, "", AgentLoop::EventCallback());

	const Poco::AI::MCP::ToolResult& first = pProvider->results[0];
	assertEqual(4u, static_cast<unsigned>(first.content().size()));
	assertEqual(std::string("image"), typeOf(first, 0));
	assertEqual(std::string("[image image/png of 30 bytes left out]"), textOf(first, 1));
	assertEqual(std::string("[image image/png of 30 bytes left out]"), textOf(first, 2));
	assertEqual(std::string("image"), typeOf(first, 3));

	const Poco::AI::MCP::ToolResult& second = pProvider->results[1];
	assertEqual(3u, static_cast<unsigned>(second.content().size()));
	assertEqual(std::string("resource_link"), typeOf(second, 0));
	// The second link is cut as text, to what the first left of the limit.
	const std::string cutLink = textOf(second, 1);
	assertTrue(!cutLink.empty() && cutLink[0] == '{' && cutLink.size() < 200);
	assertEqual(std::string("...(truncated)"), textOf(second, 2));

	const Poco::AI::MCP::ToolResult& third = pProvider->results[2];
	assertEqual(2u, static_cast<unsigned>(third.content().size()));
	assertEqual(std::string("whole"), textOf(third, 0));
	assertEqual(std::string("[structured content of 302 bytes left out]"), textOf(third, 1));
	assertTrue(third.structuredContent().isEmpty());
}


void AgentLoopTest::testErrorHasText()
{
	// An error tells the model that the tool failed, also in a format without
	// an error flag: one that has no text gets one.
	Object::Ptr pDetails = new Object;
	pDetails->set("exitCode", 1);
	ToolRegistry registry;
	registerResult(registry, "silent", ToolResult().setError());
	registerResult(registry, "empty", ToolResult::error(""));
	registerResult(registry, "blank", ToolResult::error(" \t\r\n"));
	registerResult(registry, "null", ToolResult().setStructuredContent(Poco::Dynamic::Var()).setError());
	registerResult(registry, "link", ToolResult().addResourceLink("file:///run.log", "log").setError());
	registerResult(registry, "message", ToolResult::error("no such file"));
	registerResult(registry, "structured", ToolResult().setStructuredContent(pDetails).setError());
	registerResult(registry, "success", ToolResult());
	const std::vector<std::string> names = {"silent", "empty", "blank", "null", "link", "message", "structured", "success"};
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{tools(names), text("ok")});
	AgentLoop loop(pProvider, registry);
	Array conversation = userTurn("go");
	Recorder recorder;
	loop.run(conversation, "", recorder.callback());

	const std::string failed("The tool failed without a message.");
	const std::vector<std::string> expected = {failed, failed, failed, failed, "[resource file:///run.log]\n" + failed, "no such file", "{\"exitCode\":1}", ""};
	for (std::size_t i = 0; i < names.size(); ++i)
	{
		assertEqual(names[i] + ": " + expected[i], names[i] + ": " + toolResultText(pProvider->results[i]));
	}
	assertEqual(failed, recorder.event(AgentEvent::Type::TOOL_RESULT).content);
	assertEqual(0, recorder.count(AgentEvent::Type::FAILURE));
	assertTrue(recorder.events.back().stopReason == StopReason::END_TURN);
}


void AgentLoopTest::testErrorWithNullPointer()
{
	// A null pointer as structured content tells the model nothing: the error
	// gets a text, as without structured content.
	ToolRegistry registry;
	registerResult(registry, "object", ToolResult().setStructuredContent(Object::Ptr()).setError());
	registerResult(registry, "array", ToolResult().setStructuredContent(Array::Ptr()).setError());
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{tools({"object", "array"}), text("ok")});
	AgentLoop loop(pProvider, registry);
	Array conversation = userTurn("go");
	Recorder recorder;
	loop.run(conversation, "", recorder.callback());
	assertEqual(std::string("The tool failed without a message."), toolResultText(pProvider->results[0]));
	assertEqual(std::string("The tool failed without a message."), toolResultText(pProvider->results[1]));
}


void AgentLoopTest::testRefusedImages()
{
	// The APIs refuse an error with an image, and an image without data: a
	// line takes its place.
	ToolRegistry registry;
	registerResult(registry, "message", ToolResult::error("The page did not load.").addImage("aW1n", "image/png"));
	registerResult(registry, "image", ToolResult().addImage("aW1n", "image/png").setError());
	registerResult(registry, "empty", ToolResult().addImage("", "image/png").addImage("aW1n", "image/png"));
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{tools({"message", "image", "empty"}), text("ok")});
	AgentLoop loop(pProvider, registry);
	Array conversation = userTurn("go");
	Recorder recorder;
	loop.run(conversation, "", recorder.callback());

	const std::string line("[image image/png of 4 bytes left out]");
	assertEqual("The page did not load.\n" + line, toolResultText(pProvider->results[0]));
	assertEqual(line + "\nThe tool failed without a message.", toolResultText(pProvider->results[1]));
	assertEqual(std::string("[image image/png of 0 bytes left out]"), textOf(pProvider->results[2], 0));
	assertEqual(std::string("image"), typeOf(pProvider->results[2], 1));
	assertEqual(0, recorder.count(AgentEvent::Type::FAILURE));
	assertTrue(recorder.events.back().stopReason == StopReason::END_TURN);
}


void AgentLoopTest::testStructuredContentBesideMedia()
{
	// The line that says what was left out does not hide the structured
	// content, which the model reads when the tool gives no text, nor does
	// that hide what is kept.
	Object::Ptr pOrder = new Object;
	pOrder->set("order", 4711);
	ToolRegistry registry;
	registerResult(registry, "audio", ToolResult().addAudio("YXU=", "audio/wav").setStructuredContent(pOrder));
	registerResult(registry, "error", ToolResult().addImage("aW1n", "image/png").setStructuredContent(pOrder).setError());
	registerResult(registry, "image", ToolResult().addImage("aW1n", "image/png").setStructuredContent(pOrder));
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{tools({"audio", "error", "image"}), text("ok")});
	AgentLoop loop(pProvider, registry);
	Array conversation = userTurn("go");
	loop.run(conversation, "", AgentLoop::EventCallback());

	assertEqual(std::string("[audio audio/wav of 4 bytes left out]\n{\"order\":4711}"), toolResultText(pProvider->results[0]));
	assertEqual(std::string("[image image/png of 4 bytes left out]\n{\"order\":4711}"), toolResultText(pProvider->results[1]));
	assertEqual(std::string("[image image/png, 4 bytes of base64]\n{\"order\":4711}"), toolResultText(pProvider->results[2]));
}


void AgentLoopTest::testStructuredContentRepeatsText()
{
	// Structured content that does not fit is not named as left out when the
	// text blocks have its data: one block its JSON or the string it is, or
	// each block an item of the list it is. {"result": value} is how the MCP
	// SDK for Python wraps a value that is no object.
	const std::string line(300, 'x');
	const std::string quoted = "\"" + line + "\"";
	const std::string first = "{\n  \"total\": 9.50,\n  \"notes\": " + quoted + "\n}";
	const std::string second = "{\"id\": 2}";
	assertEqual(first, passedBack({first}, first, 500));
	assertEqual(first, passedBack({first}, "{\"result\": " + first + "}", 500));
	assertEqual(line, passedBack({line}, "{\"result\": " + quoted + "}", 500));
	assertEqual("[" + quoted + "]", passedBack({"[" + quoted + "]"}, "{\"result\": \"[\\\"" + line + "\\\"]\"}", 500));
	assertEqual(first + "\n" + second, passedBack({first, second}, "{\"result\": [" + first + ", " + second + "]}", 500));
	assertEqual("red\n" + line, passedBack({"red", line}, "{\"result\": [\"red\", " + quoted + "]}", 500));

	// Text that is cut says so, and other data is named.
	assertEqual(std::string(200, 'x') + "\n...(truncated)", passedBack({line}, "{\"result\": " + quoted + "}", 200));
	assertEqual(line + "\n[structured content of 322 bytes left out]", passedBack({line}, "{\"result\": " + quoted + ", \"next\": 2}", 500));
	assertEqual("red\n" + line + "\n[structured content of 322 bytes left out]", passedBack({"red", line}, "{\"result\": [\"blue\", " + quoted + "]}", 500));

	// Data with more values than a message may have is not compared.
	std::string zeros("[0");
	for (std::size_t i = 0; i < Poco::AI::MCP::DEFAULT_MAX_MESSAGE_VALUES; ++i) zeros += ",0";
	zeros += "]";
	assertTrue(passedBack({zeros + " "}, zeros, 500).ends_with("0\n...(truncated)\n[structured content of " + std::to_string(zeros.size()) + " bytes left out]"));
}


void AgentLoopTest::testResultWithoutJSONForm()
{
	// A value of a type that is no JSON value in the structured content of a tool
	// is an error of that tool, which the model reads. The run goes on.
	Object::Ptr pOrder = new Object;
	pOrder->set("order", Poco::Timespan(1, 0));
	ToolRegistry registry;
	registerResult(registry, "order", ToolResult().setStructuredContent(pOrder));
	registerEcho(registry, "echo");
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{tools({"order", "echo"}), text("ok")});
	AgentLoop loop(pProvider, registry);
	Array conversation = userTurn("go");
	Recorder recorder;
	loop.run(conversation, "", recorder.callback());

	assertTrue(pProvider->results[0].isError());
	assertTrue(toolResultText(pProvider->results[0]).starts_with("The result of the tool has no JSON form: Bad cast"));
	assertFalse(pProvider->results[1].isError());
	assertTrue(recorder.events.back().stopReason == StopReason::END_TURN);
}


void AgentLoopTest::testToolThrows()
{
	// The text of the exception reaches the model and the event callback, but
	// not the stack trace that a build with stack traces puts after it.
	ToolRegistry registry;
	registry.registerTool("read", "Reads a note.", nullptr, [](const Object::Ptr&) -> std::string
	{
		throw Poco::NotFoundException("no such note\nStack trace (most recent call first):\n#0 0x00000000004005a0 in handler() at /srv/build/Handler.cpp:42:7\n");
	});
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{tools({"read"}), text("ok")});
	AgentLoop loop(pProvider, registry);
	Array conversation = userTurn("go");
	Recorder recorder;
	loop.run(conversation, "", recorder.callback());

	const std::string expected("Tool execution failed: Not found: no such note");
	assertTrue(pProvider->results[0].isError());
	assertEqual(expected, toolResultText(pProvider->results[0]));
	const AgentEvent* pResult = recorder.first(AgentEvent::Type::TOOL_RESULT);
	assertTrue(pResult != nullptr);
	assertTrue(pResult->toolError);
	assertEqual(expected, pResult->content);
}


void AgentLoopTest::testResultMovedFrom()
{
	// A tool that moves its prepared result out has none for the next call,
	// which is an error of the tool. The run goes on.
	const auto pPrepared = std::make_shared<ToolResult>(ToolResult().addText("ready"));
	Poco::AI::MCP::Tool tool;
	tool.name = "prepared";
	tool.handler = [pPrepared](const Object::Ptr&, const Poco::AI::MCP::RequestContext&) { return std::move(*pPrepared); };
	ToolRegistry registry;
	registry.registerTool(tool);
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{tools({"prepared", "prepared"}), text("ok")});
	AgentLoop loop(pProvider, registry);
	Array conversation = userTurn("go");
	Recorder recorder;
	loop.run(conversation, "", recorder.callback());

	assertFalse(pProvider->results[0].isError());
	assertEqual(std::string("ready"), toolResultText(pProvider->results[0]));
	assertTrue(pProvider->results[1].isError());
	assertTrue(recorder.events.back().stopReason == StopReason::END_TURN);
}


void AgentLoopTest::testDoneCarriesTheOutcome()
{
	// DONE tells how the run ended: the stop reason of the last call, its
	// detail and explanation, and the tokens of all calls.
	Step first = tools({"echo"});
	first.usage.inputTokens = 10;
	first.usage.outputTokens = 2;
	first.usage.cachedInputTokens = 1;
	Step second = text("Done");
	second.usage.inputTokens = 20;
	second.usage.outputTokens = 3;
	second.usage.cachedInputTokens = 15;
	second.stopDetail = "end_turn";
	second.explanation = "finished";
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{first, second});
	ToolRegistry registry;
	registerEcho(registry, "echo");
	AgentLoop loop(pProvider, registry);
	Array conversation = userTurn("go");
	Recorder recorder;
	loop.run(conversation, "", recorder.callback());
	const AgentEvent& done = recorder.events.back();
	assertTrue(done.type == AgentEvent::Type::DONE);
	assertTrue(done.stopReason == StopReason::END_TURN);
	assertEqual(std::string("end_turn"), done.stopDetail);
	assertEqual(std::string("finished"), done.explanation);
	assertEqual(static_cast<Poco::UInt64>(30), done.usage.inputTokens);
	assertEqual(static_cast<Poco::UInt64>(5), done.usage.outputTokens);
	assertEqual(static_cast<Poco::UInt64>(16), done.usage.cachedInputTokens);

	// A call that reaches no server has no stop value: DONE does not give that
	// of the call before.
	first.stopDetail = "tool_calls";
	first.explanation = "calls a tool";
	Step lost;
	lost.throwException = true;
	AgentLoop failing(std::make_shared<ScriptedProvider>(std::vector<Step>{first, lost}), registry);
	Array lostConversation = userTurn("go");
	Recorder failure;
	failing.run(lostConversation, "", failure.callback());
	assertTrue(failure.events.back().stopReason == StopReason::FAILURE);
	assertEqual(std::string(), failure.events.back().stopDetail);
	assertEqual(std::string(), failure.events.back().explanation);
}


void AgentLoopTest::testToolSeesTheCancel()
{
	// A tool learns from its context that the run was cancelled, e.g. to end
	// what it is doing.
	Cancellation cancellation;
	auto pProvider = std::make_shared<ScriptedProvider>(std::vector<Step>{tools({"watch"}), text("never")});
	ToolRegistry registry;
	bool before = true;
	bool after = false;
	Poco::AI::MCP::Tool watch;
	watch.name = "watch";
	watch.handler = [&](const Object::Ptr&, const Poco::AI::MCP::RequestContext& context)
	{
		before = context.isCancelled();
		cancellation.cancel();
		after = context.isCancelled();
		return Poco::AI::MCP::ToolResult();
	};
	registry.registerTool(watch);
	AgentLoop loop(pProvider, registry);
	Array conversation = userTurn("go");
	Recorder recorder;
	loop.run(conversation, "", recorder.callback(), cancellation);
	assertTrue(!before);
	assertTrue(after);
	assertEqual(1u, static_cast<unsigned>(pProvider->requests.size()));
	assertTrue(recorder.events.back().stopReason == StopReason::CANCELLED);
}


void AgentLoopTest::testConstruction()
{
	ToolRegistry registry;
	try
	{
		AgentLoop loop(std::shared_ptr<LLMProvider>(), registry);
		fail("a loop without a provider must be refused");
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}
	try
	{
		AgentLoop loop(std::make_shared<ScriptedProvider>(std::vector<Step>()), registry, 0);
		fail("a loop without rounds must be refused");
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}
}


void AgentLoopTest::setUp()
{
}


void AgentLoopTest::tearDown()
{
}


CppUnit::Test* AgentLoopTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("AgentLoopTest");

	CppUnit_addTest(pSuite, AgentLoopTest, testTextOnly);
	CppUnit_addTest(pSuite, AgentLoopTest, testToolRound);
	CppUnit_addTest(pSuite, AgentLoopTest, testDoneOnEveryExit);
	CppUnit_addTest(pSuite, AgentLoopTest, testProviderError);
	CppUnit_addTest(pSuite, AgentLoopTest, testNoAnswer);
	CppUnit_addTest(pSuite, AgentLoopTest, testCancelled);
	CppUnit_addTest(pSuite, AgentLoopTest, testCancelDuringTools);
	CppUnit_addTest(pSuite, AgentLoopTest, testToolResultCutAtCharacter);
	CppUnit_addTest(pSuite, AgentLoopTest, testToolResultWellFormed);
	CppUnit_addTest(pSuite, AgentLoopTest, testFinalRound);
	CppUnit_addTest(pSuite, AgentLoopTest, testToolsUnchangedAcrossRounds);
	CppUnit_addTest(pSuite, AgentLoopTest, testApprover);
	CppUnit_addTest(pSuite, AgentLoopTest, testRequestContext);
	CppUnit_addTest(pSuite, AgentLoopTest, testUnknownTool);
	CppUnit_addTest(pSuite, AgentLoopTest, testConstruction);
	CppUnit_addTest(pSuite, AgentLoopTest, testCutByTokenLimit);
	CppUnit_addTest(pSuite, AgentLoopTest, testCutByFilterOrStopSequence);
	CppUnit_addTest(pSuite, AgentLoopTest, testOtherStopReasonWithTools);
	CppUnit_addTest(pSuite, AgentLoopTest, testMalformedToolCalls);
	CppUnit_addTest(pSuite, AgentLoopTest, testResultByPosition);
	CppUnit_addTest(pSuite, AgentLoopTest, testMalformedToolCallAnswered);
	CppUnit_addTest(pSuite, AgentLoopTest, testMalformedToolCallCut);
	CppUnit_addTest(pSuite, AgentLoopTest, testMalformedToolCallAfterFailure);
	CppUnit_addTest(pSuite, AgentLoopTest, testMalformedToolCallsLimited);
	CppUnit_addTest(pSuite, AgentLoopTest, testToolAddedDuringRun);
	CppUnit_addTest(pSuite, AgentLoopTest, testApproverThrows);
	CppUnit_addTest(pSuite, AgentLoopTest, testCancelWhileApproving);
	CppUnit_addTest(pSuite, AgentLoopTest, testToolReplacedDuringRun);
	CppUnit_addTest(pSuite, AgentLoopTest, testCallbackThrows);
	CppUnit_addTest(pSuite, AgentLoopTest, testCallbackCancelsAndThrows);
	CppUnit_addTest(pSuite, AgentLoopTest, testCallbackThrowsDuringCall);
	CppUnit_addTest(pSuite, AgentLoopTest, testCallbackThrowsAtRoundLimit);
	CppUnit_addTest(pSuite, AgentLoopTest, testResultLimits);
	CppUnit_addTest(pSuite, AgentLoopTest, testResultTotals);
	CppUnit_addTest(pSuite, AgentLoopTest, testErrorHasText);
	CppUnit_addTest(pSuite, AgentLoopTest, testErrorWithNullPointer);
	CppUnit_addTest(pSuite, AgentLoopTest, testRefusedImages);
	CppUnit_addTest(pSuite, AgentLoopTest, testStructuredContentBesideMedia);
	CppUnit_addTest(pSuite, AgentLoopTest, testStructuredContentRepeatsText);
	CppUnit_addTest(pSuite, AgentLoopTest, testResultWithoutJSONForm);
	CppUnit_addTest(pSuite, AgentLoopTest, testResultMovedFrom);
	CppUnit_addTest(pSuite, AgentLoopTest, testToolThrows);
	CppUnit_addTest(pSuite, AgentLoopTest, testDoneCarriesTheOutcome);
	CppUnit_addTest(pSuite, AgentLoopTest, testToolSeesTheCancel);

	return pSuite;
}
