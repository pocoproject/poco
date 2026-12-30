//
// AnthropicProvider.cpp
//
// Library: AI
// Package: Providers
// Module:  AnthropicProvider
//
// Copyright (c) 2025-2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/AI/AnthropicProvider.h"
#include "Poco/AI/MCP/HTTP/EventStreamReader.h"
#include "ProviderCall.h"
#include "ToolInput.h"
#include "Poco/Ascii.h"
#include "Poco/Format.h"
#include "Poco/Exception.h"
#include <algorithm>
#include <istream>
#include <map>
#include <utility>


using Poco::JSON::Object;
using Poco::JSON::Array;


namespace Poco::AI {


namespace
{
	using StopReason = ChatResult::StopReason;
	using FailureCode = ContentEvent::FailureCode;

	constexpr char MAX_LISTED_MODELS[] = "1000";
		/// The most models the API lists in one answer.


	struct Block
		/// One content block of a streamed response: the block as its start
		/// event gave it, and what its deltas added.
	{
		Object::Ptr pStart;
		std::string type;
		std::string text;
		std::string arguments;
		bool hasArguments = false;
		Object::Ptr pInput;
			/// The arguments once the stream is complete, null if malformed.
		std::string signature;
		Array::Ptr pCitations;
	};


	struct InputTokens
		/// The input tokens of a response, in the three counts the API gives:
		/// those written to the prompt cache and those read from it are not
		/// among the others.
	{
		Poco::UInt64 uncached = 0;
		Poco::UInt64 written = 0;
		Poco::UInt64 read = 0;
	};


	[[nodiscard]] Block& blockAt(int index, std::map<int, Block>& blocks, AnswerSize& kept)
		/// The block with this index, which is added if there is none.
	{
		const auto [it, isNew] = blocks.try_emplace(index);
		if (isNew) kept.addValue(index);
		return it->second;
	}


	void parseInputs(std::map<int, Block>& blocks, AnswerSize& kept)
		/// Parses the arguments of the blocks. All of them count before the
		/// first call is reported.
	{
		for (auto& [index, block]: blocks)
		{
			if (block.type != "tool_use" && !block.hasArguments) continue;
			if (parseToolInput(block.arguments, block.pInput)) kept.addParsed(block.pInput);
			else block.pInput = nullptr;
		}
	}


	void mergeDelta(Object& block, const Object::Ptr& pDelta, AnswerSize& kept)
		/// Sets the members of a delta in a block. The type of the delta does
		/// not stay: blockObject() sets that of the block.
	{
		for (const auto& [name, value]: *pDelta)
		{
			if (block.has(name)) kept.removeValue(block.get(name));
			else kept.addText(name);
			kept.addValue(value);
		}
		mergeMembers(block, pDelta);
	}


	void authorize(ProviderCall& call, const std::string& apiKey)
		/// Sets the key of the API, unless it is empty.
	{
		if (!apiKey.empty())
		{
			call.setHeader("x-api-key", apiKey);
		}
	}


	[[nodiscard]] StopReason stopReasonOf(const std::string& value)
	{
		if (value == "end_turn") return StopReason::END_TURN;
		if (value == "tool_use") return StopReason::TOOL_USE;
		if (value == "max_tokens" || value == "model_context_window_exceeded") return StopReason::MAX_TOKENS;
		if (value == "stop_sequence") return StopReason::STOP_SEQUENCE;
		if (value == "refusal") return StopReason::REFUSAL;
		if (value == "pause_turn" || value == "compaction") return StopReason::PAUSED;
		return StopReason::UNKNOWN;
	}


	void addUsage(const Object::Ptr& pUsage, InputTokens& input, Usage& usage)
		/// Takes over the counts pUsage has. Each is the total so far, not
		/// what was added: with server tools, the input grows while the API
		/// answers. A count that is missing or null stays as it was.
	{
		const auto take = [&pUsage](const std::string& name, Poco::UInt64& count)
		{
			if (memberOf(pUsage, name).isInteger()) count = countOf(pUsage, name);
		};
		take("input_tokens", input.uncached);
		take("cache_creation_input_tokens", input.written);
		take("cache_read_input_tokens", input.read);
		take("output_tokens", usage.outputTokens);
		usage.inputTokens = input.uncached + input.written + input.read;
		usage.cachedInputTokens = input.read;
	}


	void addMessageDelta(const Object::Ptr& pEvent, InputTokens& input, ChatResult& result)
		/// Takes over what a message_delta event carries. A response can have
		/// several of them, and one need not repeat what another said.
	{
		const Object::Ptr pDelta = pEvent->getObject("delta");
		const std::string stopReason = stringOf(pDelta, "stop_reason");
		if (!stopReason.empty())
		{
			result.stopDetail = stopReason;
			result.stopReason = stopReasonOf(stopReason);
		}
		const Object::Ptr pDetails = pDelta == nullptr ? Object::Ptr() : pDelta->getObject("stop_details");
		if (pDetails != nullptr) result.explanation = stringOf(pDetails, "explanation");
		addUsage(pEvent->getObject("usage"), input, result.usage);
	}


	[[nodiscard]] Object::Ptr cacheMarker()
	{
		Object::Ptr pCacheControl = new Object;
		pCacheControl->set("type", "ephemeral");
		return pCacheControl;
	}


	[[nodiscard]] Object::Ptr copyMembers(const Object::Ptr& pObject)
		/// A copy of an object with the same members, in their order.
	{
		Object::Ptr pCopy = new Object(Poco::JSON_PRESERVE_KEY_ORDER);
		if (pObject != nullptr)
		{
			for (const std::string& name: pObject->getNames()) pCopy->set(name, pObject->get(name));
		}
		return pCopy;
	}


	[[nodiscard]] bool blank(const std::string& text)
		/// Returns true if text holds nothing but whitespace.
	{
		return std::all_of(text.begin(), text.end(), [](char c) { return Poco::Ascii::isSpace(c); });
	}


	[[nodiscard]] Object::Ptr blockObject(const Block& block, const Object::Ptr& pInput)
		/// The block as the API sent it, for the assistant turn: what its start
		/// event carried, in that order, with what its deltas added; blocks of
		/// types this provider does not know as they came. Null for what the
		/// API refuses in a request: a thinking block without its signature, and
		/// a text block with nothing but whitespace.
	{
		Object::Ptr pBlock = copyMembers(block.pStart);
		pBlock->set("type", block.type);
		if (block.type == "text")
		{
			if (blank(block.text)) return Object::Ptr();
			pBlock->set("text", block.text);
			if (block.pCitations != nullptr) pBlock->set("citations", block.pCitations);
		}
		else if (block.type == "thinking")
		{
			if (block.signature.empty()) return Object::Ptr();
			pBlock->set("thinking", block.text);
			pBlock->set("signature", block.signature);
		}
		else if (pInput != nullptr)
		{
			pBlock->set("input", pInput);
		}
		return pBlock;
	}


	[[nodiscard]] Array::Ptr withCacheMarker(const Array& messages)
		/// The messages, with a cache marker on the last block of the last one,
		/// so that every call of an agent loop reads the conversation so far
		/// from the prompt cache instead of paying for all of it again. Only
		/// that message and its last block are copied; the caller's objects
		/// stay as they are.
	{
		Array::Ptr pMessages = new Array(messages);
		if (pMessages->size() == 0) return pMessages;
		const unsigned last = static_cast<unsigned>(pMessages->size() - 1);
		const Object::Ptr pLast = pMessages->getObject(last);
		if (pLast == nullptr) return pMessages;
		Array::Ptr pContent = new Array;
		const Poco::Dynamic::Var content = pLast->get("content");
		if (content.isString())
		{
			Object::Ptr pText = new Object(Poco::JSON_PRESERVE_KEY_ORDER);
			pText->set("type", "text");
			pText->set("text", content.extract<std::string>());
			pContent->add(pText);
		}
		else if (const Array::Ptr pBlocks = Poco::AI::MCP::Impl::arrayMember(pLast, "content"); pBlocks != nullptr)
		{
			for (const auto& block: *pBlocks) pContent->add(block);
		}
		if (pContent->size() == 0) return pMessages;
		const unsigned lastBlock = static_cast<unsigned>(pContent->size() - 1);
		const Object::Ptr pBlock = pContent->getObject(lastBlock);
		const std::string type = stringOf(pBlock, "type");
		// Thinking blocks take no marker, nor does an empty text block.
		if (pBlock == nullptr || type == "thinking" || type == "redacted_thinking" || (type == "text" && stringOf(pBlock, "text").empty()))
		{
			return pMessages;
		}
		Object::Ptr pMarked = copyMembers(pBlock);
		pMarked->set("cache_control", cacheMarker());
		pContent->set(lastBlock, pMarked);
		Object::Ptr pCopy = copyMembers(pLast);
		pCopy->set("content", pContent);
		pMessages->set(last, pCopy);
		return pMessages;
	}


	[[nodiscard]] Array::Ptr resultContent(const Poco::AI::MCP::ToolResult& result)
		/// The content of a tool_result block: text and image blocks as they
		/// are, other blocks as JSON text, and so the structured content of a
		/// result without a text block. The API takes only text in an error
		/// result, and refuses an empty one.
	{
		Array::Ptr pContent = new Array;
		bool hasText = false;
		const Array& blocks = result.content();
		for (std::size_t i = 0; i < blocks.size(); ++i)
		{
			const Object::Ptr pBlock = blocks.getObject(static_cast<unsigned>(i));
			const std::string type = stringOf(pBlock, "type");
			Object::Ptr pOut = new Object;
			if (type == "text")
			{
				const std::string text = stringOf(pBlock, "text");
				if (text.empty() || (result.isError() && blank(text))) continue;
				hasText = true;
				pOut->set("type", "text");
				pOut->set("text", text);
			}
			else if (type == "image" && (result.isError() || stringOf(pBlock, "data").empty()))
			{
				// The API takes no image without data either.
				const std::string mimeType = stringOf(pBlock, "mimeType");
				pOut->set("type", "text");
				pOut->set("text", "[image" + (mimeType.empty() ? std::string() : " " + mimeType) + " of " + std::to_string(stringOf(pBlock, "data").size()) + " bytes left out]");
			}
			else if (type == "image")
			{
				Object::Ptr pSource = new Object;
				pSource->set("type", "base64");
				pSource->set("media_type", stringOf(pBlock, "mimeType"));
				pSource->set("data", stringOf(pBlock, "data"));
				pOut->set("type", "image");
				pOut->set("source", pSource);
			}
			else
			{
				pOut->set("type", "text");
				pOut->set("text", serializeJSON(pBlock));
			}
			pContent->add(pOut);
		}
		if (!hasText && result.hasStructuredContent())
		{
			Object::Ptr pOut = new Object;
			pOut->set("type", "text");
			pOut->set("text", serializeJSON(result.structuredContent()));
			pContent->add(pOut);
		}
		if (pContent->size() == 0 && result.isError())
		{
			Object::Ptr pOut = new Object;
			pOut->set("type", "text");
			pOut->set("text", "The tool failed without a message.");
			pContent->add(pOut);
		}
		return pContent;
	}
}


AnthropicProvider::AnthropicProvider(const Params& params, SessionFactory sessionFactory):
	_params(params),
	_sessionFactory(std::move(sessionFactory))
{
	refuseRequestMembers(_params.requestMembers, {"model", "max_tokens", "messages", "system", "stream", "tools", "tool_choice"});
}


AnthropicProvider::~AnthropicProvider() = default;


AnthropicProvider::Params AnthropicProvider::params() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	return _params;
}


void AnthropicProvider::setModel(const std::string& model)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	_params.model = model;
}


std::string AnthropicProvider::getModel() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	return _params.model;
}


std::vector<std::string> AnthropicProvider::listModels(Cancellation& cancellation)
{
	const Params current = params();
	Poco::URI uri = joinURI(current.baseURI, "models");
	uri.addQueryParameter("limit", MAX_LISTED_MODELS);
	ProviderCall call(_sessionFactory, uri, Poco::Net::HTTPRequest::HTTP_GET, current.timeout, current.headers);
	authorize(call, current.apiKey);
	call.setHeader("anthropic-version", current.apiVersion);
	return requestModelIds(call, "Anthropic", current.timeout, current.maxResponseSize, cancellation);
}


Object::Ptr AnthropicProvider::requestBody(const ChatRequest& request, const Params& current) const
{
	Object::Ptr pBody = new Object(Poco::JSON_PRESERVE_KEY_ORDER);
	pBody->set("model", current.model);
	pBody->set("max_tokens", current.maxTokens);
	pBody->set("stream", true);
	if (!request.systemPrompt.empty())
	{
		// The system prompt is one text block with the cache marker.
		Object::Ptr pSystemBlock = new Object;
		pSystemBlock->set("type", "text");
		pSystemBlock->set("text", request.systemPrompt);
		pSystemBlock->set("cache_control", cacheMarker());
		Array::Ptr pSystem = new Array;
		pSystem->add(pSystemBlock);
		pBody->set("system", pSystem);
	}
	if (!request.tools.empty())
	{
		pBody->set("tools", toAnthropicTools(request.tools));
		if (request.toolChoice == ChatRequest::ToolChoice::NONE)
		{
			Object::Ptr pChoice = new Object;
			pChoice->set("type", "none");
			pBody->set("tool_choice", pChoice);
		}
	}
	pBody->set("messages", withCacheMarker(request.messages));
	mergeMembers(*pBody, current.requestMembers);
	return pBody;
}


ChatResult AnthropicProvider::chat(const ChatRequest& request, const ContentEventCallback& onEvent, Cancellation& cancellation)
{
	if (cancellation.cancelled()) return cancelled();
	const Params current = params();
	const std::string body = serializeJSON(requestBody(request, current));

	ProviderCall call(_sessionFactory, joinURI(current.baseURI, "messages"), Poco::Net::HTTPRequest::HTTP_POST, current.timeout, current.headers);
	call.setHeader("Content-Type", "application/json");
	call.setHeader("Accept", "text/event-stream");
	authorize(call, current.apiKey);
	call.setHeader("anthropic-version", current.apiVersion);
	ChatResult result;
	bool streaming = false;
	try
	{
		// From the send on, a cancel shuts the connection down, so that what
		// waits returns.
		call.send(body, cancellation);
		std::istream& stream = call.receive();
		const int status = static_cast<int>(call.response().getStatus());
		if (status != Poco::Net::HTTPResponse::HTTP_OK)
		{
			const std::string text = call.readError(stream);
			if (cancellation.cancelled()) return cancelled();
			reportFailure(onEvent, failureCodeOf(status, text), Poco::format("Anthropic API error %d: %s", status, excerpt(text)), &call.response());
			return failed();
		}
		streaming = true;

		// The Messages API streams typed events. Text arrives in text_delta
		// events and is reported at once; every block is assembled by index
		// from its start event and its deltas: a tool call's input arrives as
		// pieces of JSON text, a thinking block as its text and then its
		// signature, citations one by one.
		std::map<int, Block> blocks;
		InputTokens input;
		AnswerSize kept(current.maxResponseSize);
		bool complete = false;
		Poco::AI::MCP::HTTP::EventStreamReader reader(stream, current.maxResponseSize);
		Poco::AI::MCP::HTTP::EventStreamReader::Event event;
		while (!complete && reader.next(event))
		{
			if (cancellation.cancelled()) return cancelled();
			const Object::Ptr pEvent = parseOrderedObject(event.data);
			const std::string type = stringOf(pEvent, "type");
			const int index = memberOf(pEvent, "index").isInteger() ? pEvent->getValue<int>("index") : 0;

			if (type == "message_start")
			{
				const Object::Ptr pMessage = pEvent->getObject("message");
				addUsage(pMessage == nullptr ? Object::Ptr() : pMessage->getObject("usage"), input, result.usage);
			}
			else if (type == "content_block_start")
			{
				const Object::Ptr pBlock = pEvent->getObject("content_block");
				Block& block = blockAt(index, blocks, kept);
				if (block.pStart != nullptr) kept.removeValue(block.pStart);
				kept.addValue(pBlock);
				block.pStart = pBlock;
				block.type = stringOf(pBlock, "type");
				block.signature = stringOf(pBlock, "signature");
				block.text = block.type == "thinking" ? stringOf(pBlock, "thinking") : stringOf(pBlock, "text");
				if (pBlock != nullptr && pBlock->isArray("citations"))
				{
					block.pCitations = new Array(*pBlock->getArray("citations"));
				}
			}
			else if (type == "content_block_delta")
			{
				const Object::Ptr pDelta = pEvent->getObject("delta");
				const std::string deltaType = stringOf(pDelta, "type");
				Block& block = blockAt(index, blocks, kept);
				if (deltaType == "text_delta")
				{
					const std::string text = stringOf(pDelta, "text");
					kept.addText(text);
					block.text += text;
					result.text += text;
					if (!text.empty() && onEvent != nullptr)
					{
						ContentEvent textEvent;
						textEvent.text = text;
						onEvent(textEvent);
					}
				}
				else if (deltaType == "input_json_delta")
				{
					const std::string piece = stringOf(pDelta, "partial_json");
					kept.addText(piece);
					block.arguments += piece;
					block.hasArguments = true;
				}
				else if (deltaType == "thinking_delta")
				{
					const std::string thinking = stringOf(pDelta, "thinking");
					kept.addText(thinking);
					block.text += thinking;
				}
				else if (deltaType == "signature_delta")
				{
					const std::string signature = stringOf(pDelta, "signature");
					kept.addText(signature);
					block.signature += signature;
				}
				else if (deltaType == "citations_delta")
				{
					if (block.pCitations == nullptr) block.pCitations = new Array;
					kept.addValue(pDelta->get("citation"));
					block.pCitations->add(pDelta->get("citation"));
				}
				else if (deltaType == "compaction_delta" && block.pStart != nullptr)
				{
					// The members the start event left null.
					mergeDelta(*block.pStart, pDelta, kept);
				}
			}
			else if (type == "message_delta")
			{
				addMessageDelta(pEvent, input, result);
			}
			else if (type == "message_stop")
			{
				complete = true;
			}
			else if (type == "error")
			{
				const Object::Ptr pError = pEvent->getObject("error");
				const std::string errorType = stringOf(pError, "type");
				const std::string message = stringOf(pError, "message");
				reportFailure(onEvent, errorType == "overloaded_error" ? FailureCode::OVERLOADED : FailureCode::STREAM_ERROR,
					"Anthropic stream error: " + (message.empty() ? errorType : message), &call.response());
				return failed();
			}
		}
		if (cancellation.cancelled()) return cancelled();
		if (!complete && result.stopDetail.empty())
		{
			// Without its end the response is incomplete: no tool call of it runs.
			const std::string reason = call.networkError();
			reportFailure(onEvent, FailureCode::STREAM_INTERRUPTED, "Anthropic response stream ended before its end" + (reason.empty() ? std::string() : ": " + reason));
			return failed();
		}
		const bool isUnknown = result.stopReason == StopReason::UNKNOWN && !result.stopDetail.empty();
		if (result.stopReason == StopReason::REFUSAL || isUnknown)
		{
			// Such an answer is not kept: no turn to append, no tool to run.
			// The API may want it discarded, as after schema_enforcement_failed.
			return result;
		}

		parseInputs(blocks, kept);
		Array::Ptr pContent = new Array;
		for (const auto& entry: blocks)
		{
			const Block& block = entry.second;
			const bool malformed = block.type == "tool_use" && block.pInput == nullptr;
			if (malformed)
			{
				// The tool does not run on input the model did not give.
				reportFailure(onEvent, FailureCode::MALFORMED_TOOL_INPUT, "Anthropic tool call '" + stringOf(block.pStart, "name") + "' has malformed input");
				if (isCut(result.stopReason)) continue;
			}
			const Object::Ptr pInput = malformed ? Object::Ptr(new Object) : block.pInput;
			const Object::Ptr pBlock = blockObject(block, pInput);
			if (pBlock == nullptr) continue;
			pContent->add(pBlock);
			if (block.type == "tool_use")
			{
				// Compatible servers may say "end_turn" beside a tool call: the
				// answer is not complete, also if the call cannot run.
				if (result.stopReason == StopReason::END_TURN) result.stopReason = StopReason::TOOL_USE;
				ToolCall toolCall;
				toolCall.id = stringOf(block.pStart, "id");
				toolCall.name = stringOf(block.pStart, "name");
				toolCall.index = result.toolCalls.size() + result.malformedToolCalls.size();
				toolCall.input = pInput;
				if (malformed)
				{
					result.malformedToolCalls.push_back(toolCall);
					continue;
				}
				result.toolCalls.push_back(toolCall);
				if (onEvent != nullptr)
				{
					ContentEvent toolEvent;
					toolEvent.type = ContentEvent::Type::TOOL_USE;
					toolEvent.toolCall = toolCall;
					onEvent(toolEvent);
				}
			}
		}
		if (pContent->size() > 0)
		{
			result.assistantMessage = new Object(Poco::JSON_PRESERVE_KEY_ORDER);
			result.assistantMessage->set("role", "assistant");
			result.assistantMessage->set("content", pContent);
		}
		return result;
	}
	catch (const Poco::TimeoutException&)
	{
		if (cancellation.cancelled()) return cancelled();
		if (!streaming) throw;
		reportFailure(onEvent, FailureCode::STREAM_INTERRUPTED, "Anthropic response stream timed out");
		return failed();
	}
	catch (const Poco::Exception& exc)
	{
		if (cancellation.cancelled()) return cancelled();
		if (!streaming) throw;
		reportFailure(onEvent, FailureCode::STREAM_INTERRUPTED, "Anthropic response stream failed: " + exc.displayText());
		return failed();
	}
}


void AnthropicProvider::appendToolResult(Array& messages, const std::string& toolCallId, const Poco::AI::MCP::ToolResult& result) const
{
	Object::Ptr pToolResult = new Object(Poco::JSON_PRESERVE_KEY_ORDER);
	pToolResult->set("type", "tool_result");
	pToolResult->set("tool_use_id", toolCallId);
	const Array::Ptr pContent = resultContent(result);
	if (pContent->size() > 0)
	{
		pToolResult->set("content", pContent);
	}
	else
	{
		pToolResult->set("content", std::string());
	}
	if (result.isError())
	{
		pToolResult->set("is_error", true);
	}

	// The results of one turn's tool calls go together in one user message.
	if (messages.size() > 0)
	{
		const Object::Ptr pLast = messages.getObject(static_cast<unsigned>(messages.size() - 1));
		Array::Ptr pLastContent = stringOf(pLast, "role") == "user" ? pLast->getArray("content") : Array::Ptr();
		if (pLastContent != nullptr && pLastContent->size() > 0 && stringOf(pLastContent->getObject(0), "type") == "tool_result")
		{
			pLastContent->add(pToolResult);
			return;
		}
	}
	Array::Ptr pUserContent = new Array;
	pUserContent->add(pToolResult);
	Object::Ptr pMessage = new Object(Poco::JSON_PRESERVE_KEY_ORDER);
	pMessage->set("role", "user");
	pMessage->set("content", pUserContent);
	messages.add(pMessage);
}


Array::Ptr AnthropicProvider::toAnthropicTools(const std::vector<Poco::AI::MCP::Tool>& tools)
{
	Array::Ptr pTools = new Array;
	for (std::size_t i = 0; i < tools.size(); ++i)
	{
		Object::Ptr pTool = toolDefinition(tools[i], "input_schema", {"oneOf", "anyOf", "allOf"});
		if (i + 1 == tools.size())
		{
			// The cache marker on the last tool ends the cacheable prefix.
			pTool->set("cache_control", cacheMarker());
		}
		pTools->add(pTool);
	}
	return pTools;
}


} // namespace Poco::AI
