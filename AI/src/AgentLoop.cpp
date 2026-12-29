//
// AgentLoop.cpp
//
// Library: AI
// Package: Agent
// Module:  AgentLoop
//
// Copyright (c) 2025-2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/AI/AgentLoop.h"
#include "ProviderCall.h"
#include "Poco/AI/MCP/MCP.h"
#include "Poco/AI/MCP/Message.h"
#include "Poco/AI/MCP/ToolResult.h"
#include "Poco/JSON/Object.h"
#include "Poco/JSON/Parser.h"
#include "Poco/NumberFormatter.h"
#include "Poco/String.h"
#include "Poco/Exception.h"
#include "Poco/Net/NetException.h"
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <exception>
#include <utility>
#include <vector>


namespace Poco::AI {


namespace
{
	using StopReason = ChatResult::StopReason;
	using FailureCode = ContentEvent::FailureCode;


	void emitFailure(const AgentLoop::EventCallback& onEvent, FailureCode code, const std::string& text, std::chrono::milliseconds retryAfter = std::chrono::milliseconds::zero(), const std::string& requestId = std::string())
	{
		AgentEvent event;
		event.type = AgentEvent::Type::FAILURE;
		event.code = code;
		event.content = text;
		event.retryAfter = retryAfter;
		event.requestId = requestId;
		if (onEvent != nullptr) onEvent(event);
	}


	struct AnswerCall
		/// A tool call of an answer.
	{
		const ToolCall* pCall;
		bool malformed;
	};


	[[nodiscard]] std::vector<AnswerCall> callsOf(const ChatResult& result)
		/// The tool calls of the answer in its order, those with malformed
		/// input included. The result must outlive them.
	{
		std::vector<AnswerCall> calls;
		for (const ToolCall& call: result.toolCalls) calls.push_back(AnswerCall{&call, false});
		for (const ToolCall& call: result.malformedToolCalls) calls.push_back(AnswerCall{&call, true});
		std::ranges::stable_sort(calls, {}, [](const AnswerCall& call) { return call.pCall->index; });
		return calls;
	}


	[[nodiscard]] const Poco::AI::MCP::Tool* findTool(const std::vector<Poco::AI::MCP::Tool>& tools, const std::string& name)
	{
		for (const Poco::AI::MCP::Tool& tool: tools)
		{
			if (tool.name == name) return &tool;
		}
		return nullptr;
	}


	[[nodiscard]] std::string cutBy(StopReason stopReason)
		/// What cut an answer that stopped for this reason; empty when
		/// nothing did.
	{
		switch (stopReason)
		{
		case StopReason::MAX_TOKENS:
			return "the token limit";
		case StopReason::STOP_SEQUENCE:
			return "a stop sequence";
		case StopReason::CONTENT_FILTER:
			return "a content filter";
		default:
			return std::string();
		}
	}


	[[nodiscard]] bool takenImage(const std::string& mimeType)
		/// The image types the model APIs take in a tool result.
	{
		return mimeType == "image/png" || mimeType == "image/jpeg" || mimeType == "image/gif" || mimeType == "image/webp";
	}


	[[nodiscard]] std::string leftOut(const std::string& what, const std::string& mimeType, std::size_t size)
	{
		return "[" + what + (mimeType.empty() ? std::string() : " " + mimeType) + " of " + std::to_string(size) + " bytes left out]";
	}


	[[nodiscard]] std::string sortedJSON(const std::string& text)
		/// The JSON text of an object or an array in one form, its members
		/// sorted and without white space; any other text, and one with more
		/// values than a message may have, as it is.
	{
		try
		{
			Poco::JSON::Parser parser;
			parser.setValueLimit(Poco::AI::MCP::DEFAULT_MAX_MESSAGE_VALUES);
			return serializeJSON(parser.parse(text));
		}
		catch (const Poco::Exception&)
		{
			return text;
		}
	}


	[[nodiscard]] bool repeatsText(const std::string& json, const Poco::JSON::Array& content)
		/// Whether structured content, given as JSON text, only repeats the
		/// text blocks of content: a block has its JSON, or is the string it
		/// is, or each block has one item of the list it is. The MCP SDK for
		/// Python gives such blocks, and wraps a value that is no object as
		/// {"result": value}.
	{
		const std::string structured = sortedJSON(json);
		const auto isStructured = [&structured](const std::string& value)
		{
			return structured == value || structured == "{\"result\":" + value + "}";
		};
		std::string values;
		std::string strings;
		for (std::size_t i = 0; i < content.size(); ++i)
		{
			const Poco::JSON::Object::Ptr pBlock = content.getObject(static_cast<unsigned>(i));
			if (stringOf(pBlock, "type") != "text") continue;
			const std::string text = stringOf(pBlock, "text");
			const std::string value = sortedJSON(text);
			const std::string quoted = serializeJSON(text);
			if (isStructured(value) || isStructured(quoted)) return true;
			if (!strings.empty())
			{
				values += ',';
				strings += ',';
			}
			values += value;
			strings += quoted;
		}
		return isStructured("[" + values + "]") || isStructured("[" + strings + "]");
	}


	[[nodiscard]] Poco::AI::MCP::ToolResult limited(const Poco::AI::MCP::ToolResult& result, std::size_t maxText, std::size_t maxImage)
		/// The result as the model gets it: its text (text blocks, embedded
		/// text resources, resource links, structured content) cut to maxText
		/// bytes in all, at a character boundary, and marked as cut, or
		/// structured content that does not fit left out and, unless it only
		/// repeats the text, named; images of the types the APIs take kept
		/// whole while they fit in maxImage bytes in all; other images, audio
		/// and binary resources replaced by a line that says what was left
		/// out. An error keeps no image, and one without text of its own says
		/// that the tool failed.
	{
		Poco::AI::MCP::ToolResult out;
		out.setError(result.isError());
		std::size_t left = maxText;
		std::size_t imageLeft = maxImage;
		bool cut = false;
		bool hasText = false;
		bool hasOwnText = false;
		std::size_t structuredLeftOut = 0;
		const auto addText = [&](std::string text)
		{
			text = wellFormed(std::move(text));
			if (text.size() > left)
			{
				cutAtCharacter(text, left);
				cut = true;
			}
			left -= text.size();
			if (!text.empty())
			{
				out.addText(text);
				hasText = true;
			}
		};
		const auto addOwnText = [&](const std::string& text)
		{
			// White space does not say what failed.
			if (result.isError() && Poco::trim(text).empty()) return;
			if (!text.empty()) hasOwnText = true;
			addText(text);
		};
		const Poco::JSON::Array& content = result.content();
		for (std::size_t i = 0; i < content.size(); ++i)
		{
			const Poco::JSON::Object::Ptr pBlock = content.getObject(static_cast<unsigned>(i));
			const std::string type = stringOf(pBlock, "type");
			if (type == "text")
			{
				addOwnText(stringOf(pBlock, "text"));
			}
			else if (type == "image")
			{
				const std::string mimeType = stringOf(pBlock, "mimeType");
				const std::size_t size = stringOf(pBlock, "data").size();
				// The APIs refuse an image without data, and an error with an image.
				if (!result.isError() && takenImage(mimeType) && size > 0 && size <= imageLeft)
				{
					imageLeft -= size;
					out.addContent(pBlock);
				}
				else addText(leftOut("image", mimeType, size));
			}
			else if (type == "audio")
			{
				addText(leftOut("audio", stringOf(pBlock, "mimeType"), stringOf(pBlock, "data").size()));
			}
			else if (type == "resource")
			{
				const Poco::JSON::Object::Ptr pResource = Poco::AI::MCP::Impl::objectMember(pBlock, "resource");
				if (pResource != nullptr && pResource->has("text")) addOwnText(stringOf(pResource, "text"));
				else addText(leftOut("resource " + stringOf(pResource, "uri"), stringOf(pResource, "mimeType"), stringOf(pResource, "blob").size()));
			}
			else if (type == "resource_link")
			{
				// The model reads a link as text.
				const std::string text = serializeJSON(pBlock);
				if (text.size() <= left)
				{
					left -= text.size();
					out.addContent(pBlock);
				}
				else addText(text);
			}
			else if (pBlock != nullptr)
			{
				addText(serializeJSON(pBlock));
			}
		}
		if (result.hasStructuredContent())
		{
			const std::string text = serializeJSON(result.structuredContent());
			if (!hasOwnText && (hasText || text.size() > left))
			{
				// What the model reads without text of the tool, as text: the
				// providers drop structured content beside a text block, also
				// beside one that says what was left out.
				addText(text);
			}
			else if (text.size() <= left)
			{
				left -= text.size();
				out.setStructuredContent(result.structuredContent());
			}
			else if (!repeatsText(text, content)) structuredLeftOut = text.size();
		}
		if (cut) out.addText("...(truncated)");
		if (structuredLeftOut > 0) out.addText(leftOut("structured content", "", structuredLeftOut));
		if (result.isError() && !hasOwnText && result.structuredContent().isEmpty())
		{
			// Some APIs refuse an error without text, others have no error flag.
			out.addText("The tool failed without a message.");
		}
		return out;
	}
}


AgentLoop::AgentLoop(std::shared_ptr<LLMProvider> pProvider, ToolRegistry& toolRegistry, int maxRounds):
	_pProvider(std::move(pProvider)),
	_toolRegistry(toolRegistry),
	_maxRounds(maxRounds)
{
	if (_pProvider == nullptr)
	{
		throw Poco::InvalidArgumentException("An agent loop needs a provider");
	}
	if (_maxRounds < 1)
	{
		throw Poco::InvalidArgumentException("An agent loop needs at least one round");
	}
}


AgentLoop::~AgentLoop() = default;


void AgentLoop::setMaxToolResultSize(std::size_t maxSize)
{
	_maxToolResultSize = maxSize;
}


void AgentLoop::setMaxImageSize(std::size_t maxSize)
{
	_maxImageSize = maxSize;
}


void AgentLoop::setApprover(Approver approver)
{
	_approver = std::move(approver);
}


void AgentLoop::setRequestContext(const Poco::AI::MCP::RequestContext& context)
{
	_context = context;
}


void AgentLoop::run(Poco::JSON::Array& conversation, const std::string& systemPrompt, const EventCallback& onEvent)
{
	Cancellation cancellation;
	run(conversation, systemPrompt, onEvent, cancellation);
}


void AgentLoop::run(Poco::JSON::Array& conversation, const std::string& systemPrompt, const EventCallback& onEvent, Cancellation& cancellation)
{
	ChatRequest request;
	request.systemPrompt = systemPrompt;
	// Definitions and handlers: only these run in this run.
	request.tools = _toolRegistry.tools();
	Poco::AI::MCP::RequestContext context(_context);
	// The run's Cancellation, and what the given context asks.
	context.cancelled = [&cancellation, given = _context.cancelled]() { return cancellation.cancelled() || (given != nullptr && given()); };

	AgentEvent done;
	done.type = AgentEvent::Type::DONE;

	const auto reportEnd = [&onEvent, &cancellation, &done]()
	{
		// Cancelled before the first call, before the one after the tools, or
		// while its tool calls are reported or refused, a run gets no answer.
		if (cancellation.cancelled() && (done.stopReason == StopReason::UNKNOWN || done.stopReason == StopReason::TOOL_USE))
		{
			done.stopReason = StopReason::CANCELLED;
		}
		if (onEvent != nullptr) onEvent(done);
	};

	// What the callback throws during a model call is kept, not passed to
	// the provider, which would take it for a failure of the stream; no event
	// of the call goes to the callback after it.
	std::exception_ptr pCallbackFailure;
	const auto onContent = [&onEvent, &pCallbackFailure](const ContentEvent& contentEvent)
	{
		if (pCallbackFailure != nullptr) return;
		try
		{
			if (contentEvent.type == ContentEvent::Type::TEXT)
			{
				AgentEvent event;
				event.content = contentEvent.text;
				if (onEvent != nullptr) onEvent(event);
			}
			else if (contentEvent.type == ContentEvent::Type::FAILURE)
			{
				emitFailure(onEvent, contentEvent.code, contentEvent.text, contentEvent.retryAfter, contentEvent.requestId);
			}
			// A tool call is reported when the loop gets to it.
		}
		catch (...)
		{
			pCallbackFailure = std::current_exception();
		}
	};

	try
	{
		for (int round = 0; round <= _maxRounds && !cancellation.cancelled(); ++round)
		{
			// Rounds 0 to maxRounds - 1 may run tools; one more call asks for text.
			const bool finalRound = round == _maxRounds;
			request.messages = conversation;
			request.toolChoice = finalRound ? ChatRequest::ToolChoice::NONE : ChatRequest::ToolChoice::AUTO;

			ChatResult result;
			FailureCode failure = FailureCode::NONE;
			std::string failureText;
			try
			{
				result = _pProvider->chat(request, onContent, cancellation);
			}
			catch (const Poco::Net::NetException& exc)
			{
				failure = FailureCode::PROVIDER_FAILED;
				failureText = exc.displayText();
			}
			catch (const Poco::Exception& exc)
			{
				failure = FailureCode::NO_ANSWER;
				failureText = exc.displayText();
			}
			catch (const std::exception& exc)
			{
				failure = FailureCode::NO_ANSWER;
				failureText = exc.what();
			}
			catch (...)
			{
				failure = FailureCode::NO_ANSWER;
				failureText = "unknown exception";
			}
			if (failure != FailureCode::NONE)
			{
				// There is no stop value of this call.
				done.stopReason = StopReason::FAILURE;
				done.stopDetail.clear();
				done.explanation.clear();
				if (pCallbackFailure != nullptr) std::rethrow_exception(pCallbackFailure);
				emitFailure(onEvent, failure, "LLM error: " + failureText);
				break;
			}
			done.stopReason = result.stopReason;
			done.stopDetail = result.stopDetail;
			done.explanation = result.explanation;
			done.usage.inputTokens += result.usage.inputTokens;
			done.usage.outputTokens += result.usage.outputTokens;
			done.usage.cachedInputTokens += result.usage.cachedInputTokens;
			// The exception of the callback leaves run() after DONE, as on
			// the tool path; the turn of the call is not kept, so that no tool
			// call of it lacks its result.
			if (pCallbackFailure != nullptr) std::rethrow_exception(pCallbackFailure);
			if (result.stopReason == StopReason::CANCELLED || result.stopReason == StopReason::FAILURE) break;
			if (result.assistantMessage != nullptr)
			{
				conversation.add(result.assistantMessage);
			}
			const std::vector<AnswerCall> calls = callsOf(result);
			if (calls.empty()) break;

			// A call of an answer that was cut may have lost part of its input:
			// no tool call of that turn runs, and the run ends.
			const std::string cut = cutBy(result.stopReason);
			// An answer that calls tools is not complete, also if the server
			// said "stop" beside the calls.
			if (cut.empty()) done.stopReason = StopReason::TOOL_USE;
			std::size_t answered = 0;
			try
			{
				if (finalRound)
				{
					emitFailure(onEvent, FailureCode::ROUND_LIMIT, "The model still called tools after " + Poco::NumberFormatter::format(_maxRounds) + " rounds");
				}
				for (const auto& [pCall, malformed]: calls)
				{
					const ToolCall& call = *pCall;
					// A FAILURE event has told of a call with malformed input.
					if (!malformed && onEvent != nullptr)
					{
						AgentEvent callEvent;
						callEvent.type = AgentEvent::Type::TOOL_CALL;
						callEvent.toolName = call.name;
						callEvent.toolInput = serializeJSON(call.input);
						onEvent(callEvent);
					}

					Poco::AI::MCP::ToolResult toolResult;
					const Poco::AI::MCP::Tool* pTool = findTool(request.tools, call.name);
					if (malformed)
					{
						// The model may try again.
						toolResult = Poco::AI::MCP::ToolResult::error("The tool was not run: its input was not a valid JSON object.");
					}
					else if (finalRound)
					{
						toolResult = Poco::AI::MCP::ToolResult::error("The tool was not run: the round limit was reached.");
					}
					else if (!cut.empty())
					{
						toolResult = Poco::AI::MCP::ToolResult::error("The tool was not run: the answer was cut off by " + cut + ", and its input may be incomplete.");
					}
					else if (cancellation.cancelled())
					{
						toolResult = Poco::AI::MCP::ToolResult::error("The tool was not run: the run was cancelled.");
					}
					else if (pTool == nullptr)
					{
						toolResult = Poco::AI::MCP::ToolResult::error("Unknown tool: " + call.name);
					}
					else
					{
						bool approved = true;
						if (_approver != nullptr)
						{
							try
							{
								approved = _approver(call, *pTool);
							}
							catch (...)
							{
								approved = false;
							}
						}
						if (!approved)
						{
							toolResult = Poco::AI::MCP::ToolResult::error("The tool call was refused.");
						}
						else if (cancellation.cancelled())
						{
							toolResult = Poco::AI::MCP::ToolResult::error("The tool was not run: the run was cancelled.");
						}
						else
						{
							toolResult = ToolRegistry::execute(*pTool, call.input, context);
						}
					}
					try
					{
						toolResult = limited(toolResult, _maxToolResultSize, _maxImageSize);
					}
					catch (const Poco::Exception& exc)
					{
						toolResult = Poco::AI::MCP::ToolResult::error("The result of the tool has no JSON form: " + exc.displayText());
					}

					_pProvider->appendToolResult(conversation, call.id, toolResult);
					++answered;
					if (malformed) continue;

					AgentEvent resultEvent;
					resultEvent.type = AgentEvent::Type::TOOL_RESULT;
					resultEvent.toolName = call.name;
					resultEvent.content = toolResultText(toolResult);
					resultEvent.toolError = toolResult.isError();
					if (onEvent != nullptr) onEvent(resultEvent);
				}
			}
			catch (...)
			{
				// Every tool call keeps its result, so that the conversation
				// stays one the API takes.
				for (std::size_t i = answered; i < calls.size(); ++i)
				{
					_pProvider->appendToolResult(conversation, calls[i].pCall->id, Poco::AI::MCP::ToolResult::error("The tool was not run: the run ended with an error."));
				}
				throw;
			}
			if (finalRound || !cut.empty()) break;
		}
	}
	catch (...)
	{
		try
		{
			reportEnd();
		}
		catch (...)
		{
		}
		throw;
	}
	reportEnd();
}


} // namespace Poco::AI
